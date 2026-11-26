// CTabFinalDlg.cpp: 구현 파일
//

#include "pch.h"
#include "resource.h"
#include "afxdialogex.h"
#include "CTabFinalDlg.h"

#include <opencv2/opencv.hpp>
#include "KNN.hpp"

using namespace std;
using namespace cv;

// CTabFinalDlg 대화 상자

IMPLEMENT_DYNAMIC(CTabFinalDlg, CDialogEx)

CTabFinalDlg::CTabFinalDlg(CWnd* pParent /*=nullptr*/)
	: CDialogEx(IDD_DIALOG6, pParent)
{

}

CTabFinalDlg::~CTabFinalDlg()
{
}

void CTabFinalDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_PIC_F1, m_picF1);
    DDX_Control(pDX, IDC_PIC_F2, m_picF2);
    DDX_Control(pDX, IDC_EDIT_CARD, m_cardnum);
    DDX_Control(pDX, IDC_PIC_F3, m_picF3);
    DDX_Control(pDX, IDC_PIC_F4, m_picface);
    DDX_Control(pDX, IDC_PIC_F5, m_picnum);
}


BEGIN_MESSAGE_MAP(CTabFinalDlg, CDialogEx)
	ON_BN_CLICKED(IDC_BTN_F1, &CTabFinalDlg::OnBnClickedBtnF1)
	ON_BN_CLICKED(IDC_BTN_F2, &CTabFinalDlg::OnBnClickedBtnF2)
	ON_BN_CLICKED(IDC_BTN_F3, &CTabFinalDlg::OnBnClickedBtnF3)
    ON_WM_TIMER()
END_MESSAGE_MAP()


// CTabFinalDlg 메시지 처리기

BOOL CTabFinalDlg::OnInitDialog()
{
	CDialogEx::OnInitDialog();

	// TODO:  여기에 추가 초기화 작업을 추가합니다.

	// 얼굴분류기 파일 로드 (haar)
    string faceModel = "C:/opencv/build/etc/haarcascades/haarcascade_frontalface_default.xml";

    if (!m_faceCascade.load(faceModel)) {
        AfxMessageBox(L"얼굴 분류기 로드 안됨");
    }

    string trainFile = "C:/PortfolioData/Desktop/tabctrl/num/train_data2.png";
    Mat train_image = imread(trainFile, IMREAD_GRAYSCALE);
    if (train_image.empty()) {
        AfxMessageBox(L"KNN 학습 이미지 로드 실패");
        return TRUE;
    }

    threshold(train_image, train_image, 32, 255, THRESH_BINARY);

    Mat trainData, classLabel;
    
    // m_Nclass: 클래스 개수(기본 10 = 0~9)
    // m_Nsample: 클래스당 샘플 수
    // m_digitSize: 각 숫자 타일의 고정 크기
    for (int i = 0; i < m_Nclass; i++) {
        for (int j = 0; j < m_Nsample; j++) {

            // (j, i) 위치에 있는 숫자 타일 가져오기
            Point start(j * m_digitSize.width, i * m_digitSize.height);
            Rect roi(start, m_digitSize);

            Mat part = train_image(roi);
            Mat num = find_number(part);
            Mat data = place_middle(num, m_digitSize);
            trainData.push_back(data);
            
            classLabel.push_back(i); // 행 번호 i
        }
    }

    m_knn = ml::KNearest::create();

    m_knn->setDefaultK(m_K);

    m_knn->setIsClassifier(true);

    if (!m_knn->train(trainData, ml::ROW_SAMPLE, classLabel)) {
        AfxMessageBox(L"KNN 학습 실패");
    }

    m_cardnum.SetWindowTextW(L"");

	return TRUE;  // return TRUE unless you set the focus to a control
	// 예외: OCX 속성 페이지는 FALSE를 반환해야 합니다.

}

void CTabFinalDlg::OnBnClickedBtnF1()
{
	// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
    if (m_bCamOn) return;

    if (!m_cap.open(0)) {
        MessageBox(L"카메라 열기 실패");
        return;
    }

    m_bCamOn = true;
    SetTimer(1, 33, NULL);
}

void CTabFinalDlg::OnBnClickedBtnF2()
{
	// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
    if (!m_bCamOn) return;

    KillTimer(1);
    m_cap.release();
    m_bCamOn = false;
}




void CTabFinalDlg::Cam(CStatic& ctrl, const Mat& bgr)
{
    if (bgr.empty() || !ctrl.GetSafeHwnd()) return;

    Mat bgra; cvtColor(bgr, bgra, COLOR_BGR2BGRA);
    CRect rc; ctrl.GetClientRect(&rc);

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = bgra.cols;
    bmi.bmiHeader.biHeight = -bgra.rows;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    if (CDC* pDC = ctrl.GetDC()) {
        int old = pDC->SetStretchBltMode(COLORONCOLOR);
        ::StretchDIBits(
            pDC->GetSafeHdc(),
            0, 0, rc.Width(), rc.Height(),
            0, 0, bgra.cols, bgra.rows,
            bgra.data, &bmi, DIB_RGB_COLORS, SRCCOPY
        );
        pDC->SetStretchBltMode(old);
        ctrl.ReleaseDC(pDC);
    }
}

string CTabFinalDlg::CardNumber(const Mat& gray, const Rect& cardNumRect)
{
    if (m_knn.empty()) return "";
    if (cardNumRect.width <= 0 || cardNumRect.height <= 0) return "";

    Mat roiGray = gray(cardNumRect).clone();
    if (roiGray.empty()) return "";

    GaussianBlur(roiGray, roiGray, Size(3, 3), 0);

    // 흰 배경 + 검은 숫자 (find_number용)
    Mat binNorm;
    threshold(roiGray, binNorm, 0, 255, THRESH_BINARY | THRESH_OTSU);

    // 검은 배경 + 흰 숫자 (contour용)
    Mat binInv;
    bitwise_not(binNorm, binInv);

    Mat k = getStructuringElement(MORPH_RECT, Size(3, 3));
    //morphologyEx(binInv, binInv, MORPH_CLOSE, k);

    // 숫자 영역 후보중 컨투어로 탐색
    vector<vector<Point>> contours;
    findContours(binInv, contours, RETR_EXTERNAL, CHAIN_APPROX_SIMPLE);

    vector<Rect> digitRects;
    digitRects.reserve(contours.size());

    
    for (auto& c : contours) {
        Rect r = boundingRect(c);
        // 작은 잡음 제거
        if (r.area() < 50) continue;

        // 임계값으로 숫자영역 검출
        double hRatio = (double)r.height / binInv.rows;
        double wRatio = (double)r.width / binInv.cols;
        double aspect = (double)r.width / r.height;
        //너무 작거나 크면 제외
        if (hRatio < 0.35 || hRatio > 0.95) continue;
        if (wRatio > 0.25) continue;
        if (aspect < 0.15 || aspect > 1.2) continue;

        digitRects.push_back(r);
    }

    if (digitRects.empty()) return "";

    sort(digitRects.begin(), digitRects.end(),
        [](const Rect& a, const Rect& b) { return a.x < b.x; });

    string digits;

    // 각 숫자 후보를 KNN 입력 형태로 변환 후 분류
    for (auto& r : digitRects) {
        Rect safe = r & Rect(0, 0, binNorm.cols, binNorm.rows);
        if (safe.area() <= 0) continue;
        // 숫자 후보 부분만 추출(흰 배경+검은 숫자)
        Mat part = binNorm(safe).clone();
        // 숫자 본체 여백 제거
        Mat num = find_number(part);
        if (num.empty()) continue;
        // 정사각 중앙 배치 + 고정 크기 + 1행 벡터화
        Mat data = place_middle(num, m_digitSize);
        // KNN 분류 수행
        Mat result;
        m_knn->findNearest(data, m_K, result);
        int d = (int)result.at<float>(0);
        // 0~9 범위 외는 무시
        if (d < 0 || d > 9) continue;

        digits.push_back(char('0' + d));
    }

    if (digits.empty()) return "";
    return digits;
}

void CTabFinalDlg::OnBnClickedBtnF3()
{
    Mat frame;

    if (!m_lastFrame.empty()) {
        frame = m_lastFrame.clone();
    }
    else {
        if (m_bCamOn) {
            m_cap >> frame;
        }
    }

    Mat proc = frame.clone();
    Mat gray;
    cvtColor(proc, gray, COLOR_BGR2GRAY);

    // 얼굴 검출
    Rect Face;

    if (!m_faceCascade.empty()) {
        vector<Rect> faces;
        m_faceCascade.detectMultiScale(gray, faces, 1.1, 3, 0, Size(80, 80));

        int bestA = 0;
        for (auto& r : faces) {
            rectangle(proc, r, Scalar(0, 255, 0), 2);
            if (r.area() > bestA) { bestA = (int)r.area(); Face = r; }
        }
    }

    if (Face.area() > 0) {
        Rect safe = Face & Rect(0, 0, frame.cols, frame.rows);
        Mat faceRoi = frame(safe).clone();
        Cam(m_picface, faceRoi);
    }

    // 카드번호 줄 영역 검출
    Mat search = gray.clone();
    Rect searchRoi(0, 0, gray.cols, gray.rows);

    GaussianBlur(search, search, Size(5, 5), 0);

    Mat bin;
    adaptiveThreshold(gray, bin, 255,
        ADAPTIVE_THRESH_GAUSSIAN_C, THRESH_BINARY_INV,
        a, b);

    Mat kernel = getStructuringElement(MORPH_RECT, Size(20, 10));
    morphologyEx(bin, bin, MORPH_CLOSE, kernel);

    vector<vector<Point>> contours;
    findContours(bin, contours, RETR_EXTERNAL, CHAIN_APPROX_SIMPLE);

    Rect bestRect;
    double bestScore = 0.0;

    for (auto& c : contours) {
        Rect r = boundingRect(c);
        double aspect = (double)r.width / r.height;
        double area = r.area();

        if (aspect > 5.0 && aspect < 25.0 && area > 2000) {
            double score = area * aspect;
            if (score > bestScore) {
                bestScore = score;
                bestRect = r;
            }
        }
    }

    Rect safe = bestRect & Rect(0, 0, frame.cols, frame.rows);
    Mat numRoi = frame(safe).clone();
    Cam(m_picnum, numRoi);

    // 카드번호 인식 / 에딧 출력
    if (bestRect.area() > 0) {
        Rect cardNumRect(
            bestRect.x + searchRoi.x,
            bestRect.y + searchRoi.y,
            bestRect.width,
            bestRect.height
        );

        rectangle(proc, cardNumRect, Scalar(255, 0, 0), 2);

        // KNN 인식
        string cardText = CardNumber(gray, cardNumRect);

        if (!cardText.empty()) {
            CString w(cardText.c_str());

            if (w != m_lastCardText) {
                m_lastCardText = w;
                m_cardnum.SetWindowTextW(w);
            }
        }
    }

    Cam(m_picF2, proc);
}

void CTabFinalDlg::OnTimer(UINT_PTR nIDEvent)
{
    if (nIDEvent == 1 && m_bCamOn) {
        Mat frame;
        m_cap >> frame;
        if (frame.empty()) return;

        m_lastFrame = frame.clone();

        Cam(m_picF1, frame);

        Mat gray;
        cvtColor(frame, gray, COLOR_BGR2GRAY);

        Mat search = gray.clone();
        GaussianBlur(search, search, Size(5, 5), 0);

        Mat bin;
        adaptiveThreshold(gray, bin, 255, ADAPTIVE_THRESH_GAUSSIAN_C, THRESH_BINARY_INV, a, b);

        Mat kernel = getStructuringElement(MORPH_RECT, Size(11, 3));
        morphologyEx(bin, bin, MORPH_CLOSE, kernel);

        Cam(m_picF3, bin);

    }

    CDialogEx::OnTimer(nIDEvent);
}

