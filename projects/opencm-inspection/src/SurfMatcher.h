#pragma once

#pragma once
#include <opencv2/opencv.hpp>
#include <opencv2/xfeatures2d.hpp>
#include <string>
#include <vector>

using namespace std;
using namespace cv;

struct SurfMatchParams {
    double hessian = 1000.0;
    float  ratio = 0.75f;
    int    topN = 300;
    double ransacReproj = 2.5;
    int    resizeH = 900;
    int    diffThresh = 36;
    int    morphK = 5;
    double minArea = 400.0;
};

struct SurfMatchStats {
    int nKpRef = 0;
    int nKpTest = 0;
    int nGood = 0;
    int nDefects = 0;
    double hessian = 0.0;
};

struct SurfMatchResult {
    Mat vis;
   Mat H;
    Mat inlierMask; 
    vector<DMatch>  good;
    vector<KeyPoint> kpRef, kpTest;
    SurfMatchStats stats;
    bool ok = false;
    wstring err; 
};

class SurfMatcher {
public:
    explicit SurfMatcher(const SurfMatchParams& p = {}) : P(p) {}

    SurfMatchResult Run(const cv::Mat& refBGR, const cv::Mat& testBGR) {
        SurfMatchResult R; R.ok = false;

        if (refBGR.empty() || testBGR.empty()) {
            R.err = L"입력 영상이 비어 있습니다.";
            return R;
        }

        Mat ref = resizeToH(refBGR, P.resizeH);
        Mat tes = resizeToH(testBGR, P.resizeH);

        // Gray / Blur
        Mat gR, gT;
        cvtColor(ref, gR, COLOR_BGR2GRAY);
        cvtColor(tes, gT, COLOR_BGR2GRAY);
        GaussianBlur(gR, gR, { 3,3 }, 0.6);
        GaussianBlur(gT, gT, { 3,3 }, 0.6);

        // SURF
        auto surf = cv::xfeatures2d::SURF::create(P.hessian, 4, 3, true, false);
        R.stats.hessian = surf->getHessianThreshold();

        cv::Mat dR, dT;
        surf->detectAndCompute(gR, cv::noArray(), R.kpRef, dR);
        surf->detectAndCompute(gT, cv::noArray(), R.kpTest, dT);
        R.stats.nKpRef = (int)R.kpRef.size();
        R.stats.nKpTest = (int)R.kpTest.size();

        if (dR.empty() || dT.empty()) {
            R.err = L"SURF 디스크립터 생성 실패";
            return R;
        }

        // KNN + ratio
        std::vector<std::vector<cv::DMatch>> knn;
        FlannBasedMatcher matcher;
        matcher.knnMatch(dR, dT, knn, 2);

        R.good.reserve(knn.size());
        for (auto& v : knn) {
            if (v.size() < 2) continue;
            const auto& m0 = v[0];
            const auto& m1 = v[1];
            if (m0.distance < P.ratio * m1.distance) R.good.push_back(m0);
        }
        std::sort(R.good.begin(), R.good.end(),
            [](const cv::DMatch& a, const cv::DMatch& b) { return a.distance < b.distance; });
        if ((int)R.good.size() > P.topN) R.good.resize(P.topN);
        R.stats.nGood = (int)R.good.size();

        if (R.good.size() < 4) {
            R.err = L"유효 매칭 수가 부족합니다.";
            return R;
        }

        // 좌표 모으기 (안전 범위 체크 포함)
        std::vector<cv::Point2f> pR, pT;
        pR.reserve(R.good.size()); pT.reserve(R.good.size());
        for (const auto& m : R.good) {
            if ((unsigned)m.queryIdx >= R.kpRef.size() ||
                (unsigned)m.trainIdx >= R.kpTest.size()) continue;
            pR.push_back(R.kpRef[m.queryIdx].pt);
            pT.push_back(R.kpTest[m.trainIdx].pt);
        }
        if (pR.size() < 4) {
            R.err = L"유효 매칭 수(좌표)가 부족합니다.";
            return R;
        }

        // RANSAC Homography (+ inlierMask 정규화)
        R.H = findHomography(pR, pT, RANSAC, P.ransacReproj, R.inlierMask);
        if (R.H.empty()) {
            R.err = L"호모그래피 계산 실패";
            return R;
        }
        if (!R.inlierMask.empty()) {
            if (R.inlierMask.type() != CV_8U)
                R.inlierMask.convertTo(R.inlierMask, CV_8U);
            R.inlierMask = R.inlierMask.reshape(1, 1).clone();
            if ((int)R.inlierMask.total() != (int)R.good.size()) {
                // 불일치면 마스크 무효화 (전부 인라이어 취급)
                R.inlierMask.release();
            }
        }

        // 정합 & 차분
        cv::Mat refWarp, refWarpG;
        cv::warpPerspective(ref, refWarp, R.H, tes.size(), cv::INTER_LINEAR, cv::BORDER_REPLICATE);
        cv::cvtColor(refWarp, refWarpG, cv::COLOR_BGR2GRAY);

        cv::Mat diff; cv::absdiff(gT, refWarpG, diff);
        cv::medianBlur(diff, diff, 3);

        // 이진화 + 형태학
        cv::Mat bin;
        cv::threshold(diff, bin, P.diffThresh, 255, cv::THRESH_BINARY);
        cv::Mat K = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(P.morphK, P.morphK));
        cv::morphologyEx(bin, bin, cv::MORPH_CLOSE, K);
        cv::morphologyEx(bin, bin, cv::MORPH_OPEN, K);

        // 컨투어 라벨링
        std::vector<std::vector<cv::Point>> cs;
        cv::findContours(bin, cs, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

        R.vis = tes.clone();
        R.stats.nDefects = 0;
        for (auto& c : cs) {
            double a = cv::contourArea(c);
            if (a < P.minArea) continue;
            cv::Rect r = cv::boundingRect(c);
            cv::rectangle(R.vis, r, cv::Scalar(0, 0, 255), 2);
            ++R.stats.nDefects;
        }

        R.ok = true;
        return R;
    }

private:
    SurfMatchParams P;

    static cv::Mat resizeToH(const cv::Mat& src, int H) {
        if (src.empty() || H <= 0) return src;
        double k = H / (double)src.rows;
        cv::Mat dst; cv::resize(src, dst, cv::Size(), k, k, cv::INTER_AREA);
        return dst;
    }
};

