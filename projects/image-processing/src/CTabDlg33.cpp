// CTabDlg33.cpp: 구현 파일
//

#include "pch.h"
#include "tabctrl.h"
#include "afxdialogex.h"
#include "CTabDlg33.h"

#include <cmath>
#include <opencv2/opencv.hpp>
using namespace cv;


// CTabDlg33 대화 상자

IMPLEMENT_DYNAMIC(CTabDlg33, CDialogEx)

CTabDlg33::CTabDlg33(CWnd* pParent /*=nullptr*/)
	: CDialogEx(IDD_DIALOG33, pParent)
{

}

CTabDlg33::~CTabDlg33()
{
}

void CTabDlg33::DoDataExchange(CDataExchange* pDX)
{
	CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_PIC33, m_pic);
}

BEGIN_MESSAGE_MAP(CTabDlg33, CDialogEx)
	ON_BN_CLICKED(IDC_START33, &CTabDlg33::OnBnClickedStart33)
	ON_BN_CLICKED(IDC_STOP33, &CTabDlg33::OnBnClickedStop33)
	ON_WM_TIMER()
END_MESSAGE_MAP()


// CTabDlg33 메시지 처리기

BOOL CTabDlg33::OnInitDialog()
{
    CDialogEx::OnInitDialog();

    // TODO:  여기에 추가 초기화 작업을 추가합니다.
    m_front = cv::imread("C:/PortfolioData/Desktop/bg1.jpg", cv::IMREAD_COLOR);
    m_back = cv::imread("C:/PortfolioData/Desktop/bg2.jpg", cv::IMREAD_COLOR);

   

    return TRUE;  // return TRUE unless you set the focus to a control
    // 예외: OCX 속성 페이지는 FALSE를 반환해야 합니다.
}

void CTabDlg33::OnBnClickedStart33()
{
	// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
    if (!m_tid) m_tid = SetTimer(1, 33, nullptr);
}

void CTabDlg33::OnBnClickedStop33()
{
	// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
    if (m_tid) { KillTimer(m_tid); m_tid = 0; }
}

void CTabDlg33::OnTimer(UINT_PTR nIDEvent)
{
    if (nIDEvent == m_tid) {
        m_phaseDeg = (m_phaseDeg + 4) % 360; // 회전 속도
        EllipseDraw();
        Picturecontorl(m_pic, m_frame);
    }

    CDialogEx::OnTimer(nIDEvent);
}

void CTabDlg33::EllipseDraw()
{
    CRect rc; m_pic.GetClientRect(&rc);
    int W = rc.Width() > 0 ? rc.Width() : 540; // 출력 폭(0이면 기본값 540)
    int H = rc.Height() > 0 ? rc.Height() : 360; // 출력 높이(0이면 기본값 360)
    m_frame.create(H, W, CV_8UC3);
    m_frame.setTo(cv::Scalar(0, 0, 0)); // 배경 검정
    if (m_front.empty() || m_back.empty()) return;

    int L = W / 7; // 원통 좌측 x
    int R = W - W / 7; // 원통 우측 x
    int T = (H * 22 + 50) / 100; // 원통 상단 y
    int B = (H * 78 + 50) / 100; // 원통 하단 y

    int CX = (L + R) / 2; // 원통 중심 x
    int RX = (R - L) / 2; // 타원 가로 반지름
    int RY = std::max(2, RX / 3); // 타원 세로 반지름(최소 2)
    double phase = m_phaseDeg * CV_PI / 180.0;

    for (int x = L; x < R; ++x)
    {
        double kx = (x - CX) / (double)RX;
        double inside = 1.0 - kx * kx; if (inside < 0.0) inside = 0.0;

        int yTop = T + (int)std::lround(RY * std::sqrt(inside)); // 윗 타원의 아래쪽 경계
        int yCapTop = T - (int)std::lround(RY * std::sqrt(inside)); // 윗 타원의 위쪽 경계
        if (yCapTop < 0) yCapTop = 0; if (yTop > H - 1) yTop = H - 1;

        if (yCapTop <= yTop)
        {
            for (int y = yCapTop; y <= yTop; ++y)
            {
                double th = ((x - L) / (double)(R - L)) * 2.0 * CV_PI - phase; // 가로 각도(반대 회전)
                int ub = (int)std::llround((th / (2.0 * CV_PI)) * m_back.cols);
                ub = ((ub % m_back.cols) + m_back.cols) % m_back.cols;
                int vb = (int)std::lround(0.55 * (m_back.rows - 1));
                m_frame.at<cv::Vec3b>(y, x) = m_back.ptr<cv::Vec3b>(vb)[m_back.cols - 1 - ub];
            }
        }

        int yBot = B + (int)std::lround(RY * std::sqrt(inside));
        if (yBot > H - 1) yBot = H - 1;

        for (int y = yTop + 1; y <= yBot; ++y)
        {
            double th = ((x - L) / (double)(R - L)) * 2.0 * CV_PI + phase;
            int uf = (int)std::llround((th / (2.0 * CV_PI)) * m_front.cols);
            uf = ((uf % m_front.cols) + m_front.cols) % m_front.cols;
            int vf = (int)(((y - yTop) / (double)std::max(1, yBot - yTop))
                * (m_front.rows - 1));
            m_frame.at<cv::Vec3b>(y, x) = m_front.ptr<cv::Vec3b>(vf)[uf];
        }
    }
}

void CTabDlg33::Picturecontorl(CStatic& wnd, const cv::Mat& bgr)
{
    HWND h = wnd.GetSafeHwnd();
    CRect rc; wnd.GetClientRect(&rc);

    cv::Mat tmp, bgra;
    cv::resize(bgr, tmp, cv::Size(rc.Width(), rc.Height()), 0, 0, cv::INTER_LINEAR); // 컨트롤 크기에 맞게 리사이즈
    cv::cvtColor(tmp, bgra, cv::COLOR_BGR2BGRA); // BGRA로 변환

    BITMAPINFO bmi = { sizeof(BITMAPINFOHEADER), bgra.cols, -bgra.rows, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };

    CClientDC dc(&wnd);
    ::SetDIBitsToDevice(dc.m_hDC, 0, 0, bgra.cols, bgra.rows, 0, 0, 0, bgra.rows, bgra.data, &bmi, DIB_RGB_COLORS);                                      // 픽셀 데이터와 포맷
}
