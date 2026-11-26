#pragma once

#include <opencv2/opencv.hpp>

using namespace cv;
using namespace std;

void find_histoPos(Mat img, int& start, int& end, int direct)
{
    reduce(img, img, direct, REDUCE_AVG);

    int minFound = 0;

    // img.total()은 1D로 줄어든 프로파일 길이(행 수 or 열 수)
    for (int i = 0; i < (int)img.total(); i++) {
        if (img.at<uchar>(i) < 250)
        {
            // end는 숫자가 보이는 인덱스를 만날 때마다 갱신
            end = i;

            // 숫자가 처음 나타난 위치를 start로 기록
            if (!minFound) {
                start = i;
                minFound = 1;
            }
        }
    }
}

Mat find_number(Mat part)
{
    Point start, end;

    // direct=0
    // 열 방향 평균 - x축에서 숫자가 시작/끝나는 위치 찾기
    find_histoPos(part, start.x, end.x, 0);
    // direct=1
    // 행 방향 평균 - y축에서 숫자가 시작/끝나는 위치 찾기
    find_histoPos(part, start.y, end.y, 1);
    // 숫자 주변 불필요한거 제거 roi 지정
    return part(Rect(start, end));
}

Mat place_middle(Mat number, Size new_size)
{
    int big = max(number.cols, number.rows);
    Mat square(big, big, number.type(), Scalar(255));
    // 중앙 정렬 시작점 계산 (캔버스 크기 - 숫자 크기)/2 만큼 이동하면 가운데 위치
    Point start = (square.size() - number.size()) / 2;
    // 계산된 중앙 위치에 숫자 크기만큼 ROI를 만들어 붙여넣기
    Rect middle(start, number.size());
    number.copyTo(square(middle));
    // 모든 숫자를 동일한 크기로 통일
    resize(square, square, new_size);
    // KNN 입력 특성 벡터는 보통 float 형태가 안정적이므로 형 변환
    square.convertTo(square, CV_32F);
    // 2D 이미지를 1행짜리 벡터로 평탄화
    return square.reshape(0, 1);
}
