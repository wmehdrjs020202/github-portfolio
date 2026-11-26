// CTabDlg2.cpp: 구현 파일
//

#include "pch.h"
#include "tabctrl.h"
#include "afxdialogex.h"
#include "CTabDlg2.h"

#include <opencv2/opencv.hpp>
using namespace cv;

// Local reference background image: bg1.jpg

// CTabDlg2 대화 상자

IMPLEMENT_DYNAMIC(CTabDlg2, CDialogEx)

CTabDlg2::CTabDlg2(CWnd* pParent /*=nullptr*/)
	: CDialogEx(IDD_DIALOG2, pParent)
{

}

CTabDlg2::~CTabDlg2()
{
}

void CTabDlg2::DoDataExchange(CDataExchange* pDX)
{
	CDialogEx::DoDataExchange(pDX);
}


BEGIN_MESSAGE_MAP(CTabDlg2, CDialogEx)
	ON_BN_CLICKED(IDC_START3, &CTabDlg2::OnBnClickedStart3)
	ON_BN_CLICKED(IDC_STOP3, &CTabDlg2::OnBnClickedStop3)
	ON_WM_TIMER()
    ON_STN_CLICKED(IDC_PIC3, &CTabDlg2::OnStnClickedPic3)
END_MESSAGE_MAP()

BOOL CTabDlg2::OnInitDialog()
{
	CDialogEx::OnInitDialog();

	// TODO:  여기에 추가 초기화 작업을 추가합니다.
    src = imread("C:/PortfolioData/Desktop/bg1.jpg");
    if (src.empty()) {
        // 경로가 틀려도 바로 보이도록 테스트 패턴 생성
        src.create(480, 640, CV_8UC3);
        for (int y = 0; y < src.rows; ++y) {
            for (int x = 0; x < src.cols; ++x) {
                src.at<cv::Vec3b>(y, x) = cv::Vec3b((x * 255) / src.cols, (y * 255) / src.rows, 180);
            }
        }
    }
    dst.create(src.size(), src.type());
    dst.setTo(cv::Scalar(0, 0, 0));
    angle = 0.0;

	return TRUE;  // return TRUE unless you set the focus to a control
	// 예외: OCX 속성 페이지는 FALSE를 반환해야 합니다.

}


// CTabDlg2 메시지 처리기

void CTabDlg2::OnBnClickedStart3()
{
	// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
    AfxMessageBox(L"버튼클릭됨");

	if (!timerID) timerID = SetTimer(1, 33, nullptr); // ~30fps
}

void CTabDlg2::OnBnClickedStop3()
{
	// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
	if (timerID) { KillTimer(timerID); timerID = 0; }
}

void CTabDlg2::OnTimer(UINT_PTR nIDEvent)
{
    // TODO: 여기에 메시지 처리기 코드를 추가 및/또는 기본값을 호출합니다.
    if (nIDEvent == timerID)
    {
        const int W = src.cols, H = src.rows;
        const double cx = (W - 1) * 0.5, cy = (H - 1) * 0.5;
        angle += 2.0; if (angle >= 360.0) angle -= 360.0;
        double rad = -angle * CV_PI / 180.0;
        double c = cos(rad), s = sin(rad);

        dst.setTo(cv::Scalar(0, 0, 0));
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                double x0 = x - cx, y0 = y - cy;
                double sx = c * x0 - s * y0 + cx;
                double sy = s * x0 + c * y0 + cy;
                int ix = cvRound(sx), iy = cvRound(sy);
                if (0 <= ix && ix < W && 0 <= iy && iy < H)
                    dst.at<cv::Vec3b>(y, x) = src.at<cv::Vec3b>(iy, ix);
            }
        }

        // Picture Control에 그리기
        cv::Mat rgb; cv::cvtColor(dst, rgb, cv::COLOR_BGR2RGB);
        CStatic* pic = (CStatic*)GetDlgItem(IDC_PIC3);
        if (pic) {
            CRect rc; pic->GetClientRect(&rc);
            CDC* dc = pic->GetDC();

            BITMAPINFO bmi = {};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = rgb.cols;
            bmi.bmiHeader.biHeight = -rgb.rows;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 24;
            bmi.bmiHeader.biCompression = BI_RGB;

            StretchDIBits(
                dc->GetSafeHdc(),
                0, 0, rc.Width(), rc.Height(),
                0, 0, rgb.cols, rgb.rows,
                rgb.data, &bmi, DIB_RGB_COLORS, SRCCOPY
            );
            pic->ReleaseDC(dc);
        }
    }
    CDialogEx::OnTimer(nIDEvent);
}

void CTabDlg2::OnStnClickedPic3()
{
    // TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
}
