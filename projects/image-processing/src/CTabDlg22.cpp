// CTabDlg22.cpp: 구현 파일
//

#include "pch.h"
#include "tabctrl.h"
#include "afxdialogex.h"
#include "CTabDlg22.h"

#include <opencv2/opencv.hpp>
using namespace cv;


// CTabDlg22 대화 상자

IMPLEMENT_DYNAMIC(CTabDlg22, CDialogEx)

CTabDlg22::CTabDlg22(CWnd* pParent /*=nullptr*/)
	: CDialogEx(IDD_DIALOG2, pParent)
{

}

CTabDlg22::~CTabDlg22()
{
}

void CTabDlg22::DoDataExchange(CDataExchange* pDX)
{
	CDialogEx::DoDataExchange(pDX);
	DDX_Control(pDX, IDC_CAM22, m_cam2);
	DDX_Control(pDX, IDC_CAM2, m_cam1);
	DDX_Control(pDX, IDC_CAM222, m_cam3);
}


BEGIN_MESSAGE_MAP(CTabDlg22, CDialogEx)
	ON_BN_CLICKED(IDC_OPEN2, &CTabDlg22::OnBnClickedOpen2)
	ON_BN_CLICKED(IDC_STOP2, &CTabDlg22::OnBnClickedStop2)
	ON_WM_TIMER()
	ON_BN_CLICKED(IDC_MASK1, &CTabDlg22::OnBnClickedMask1)
	ON_BN_CLICKED(IDC_MASK2, &CTabDlg22::OnBnClickedMask2)
	ON_BN_CLICKED(IDC_MASK3, &CTabDlg22::OnBnClickedMask3)
END_MESSAGE_MAP()


// CTabDlg22 메시지 처리기

BOOL CTabDlg22::OnInitDialog()
{
	CDialogEx::OnInitDialog();

	// TODO:  여기에 추가 초기화 작업을 추가합니다.
	m_bg1 = cv::imread("C:/PortfolioData/Desktop/bg1.jpg");
	m_bg2 = cv::imread("C:/PortfolioData/Desktop/bg2.jpg");
	m_bg3 = cv::imread("C:/PortfolioData/Desktop/bg3.jpg");

	return TRUE;  // return TRUE unless you set the focus to a control
	// 예외: OCX 속성 페이지는 FALSE를 반환해야 합니다.
}

void CTabDlg22::OnBnClickedOpen2()
{
	// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
	AfxMessageBox(L"카메라를 열었습니다.");
	if (!m_cap.isOpened()) {
		if (!m_cap.open(0)) {
			AfxMessageBox(L"카메라를 열 수 없습니다.");
			return;
		}
		m_tid = SetTimer(1, 33, nullptr);
	}
}

void CTabDlg22::OnBnClickedStop2()
{
	// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
	if (m_tid) {
		KillTimer(m_tid);
		m_tid = 0;
	}
}

void CTabDlg22::OnTimer(UINT_PTR nIDEvent)
{
	// TODO: 여기에 메시지 처리기 코드를 추가 및/또는 기본값을 호출합니다.
	if (nIDEvent == m_tid && m_cap.isOpened()) {
		if (m_cap.read(m_frame) && !m_frame.empty()) {

			Cam(m_cam2, m_frame);

			cv::Mat r; // 결과
			Chroma(m_frame, r);
			Cam(m_cam1, r);

			cv::Mat mask;
			cv::cvtColor(m_frame, m_rgb, cv::COLOR_BGR2HSV);
			cv::inRange(m_rgb, cv::Scalar(0, 0, 100), cv::Scalar(179, 40, 255), mask); // 흰색 부분
			cv::bitwise_not(mask, mask); // 흰색 아닌부분
			m_rgb = cv::Mat::zeros(m_frame.size(), m_frame.type());
			m_frame.copyTo(m_rgb, mask);
			Cam(m_cam3, m_rgb);
		}
	}
	CDialogEx::OnTimer(nIDEvent);
}

void CTabDlg22::Cam(CStatic& ctrl, const cv::Mat& bgr)
{
	if (bgr.empty() || !ctrl.GetSafeHwnd()) return;

	cvtColor(bgr, m_rgb, cv::COLOR_BGR2BGRA);

	CRect rc; ctrl.GetClientRect(&rc);

	BITMAPINFO bmi = { sizeof(BITMAPINFOHEADER), m_rgb.cols, -m_rgb.rows, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };

	if (CDC* pDC = ctrl.GetDC()) {
		int old = pDC->SetStretchBltMode(COLORONCOLOR); // COLORONCOLOR: 속도, HALFTONE: 품질
		::StretchDIBits(pDC->m_hDC, 0, 0, rc.Width(), rc.Height(), 0, 0, m_rgb.cols, m_rgb.rows,
			m_rgb.data, &bmi, DIB_RGB_COLORS, SRCCOPY);
		pDC->SetStretchBltMode(old);
		ctrl.ReleaseDC(pDC);
	}
}

void CTabDlg22::OnBnClickedMask1()
{
	// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
	m_qorud = 1;
}

void CTabDlg22::OnBnClickedMask2()
{
	// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
	m_qorud = 2;
}

void CTabDlg22::OnBnClickedMask3()
{
	// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
	m_qorud = 3;
}

void CTabDlg22::Chroma(const cv::Mat& frameBGR, cv::Mat& outBGR)
{
	
	//배경 선택
	cv::Mat bg;
	switch (m_qorud) {
	case 1: bg = m_bg1; 
		break;
	case 2: bg = m_bg2; 
		break;
	case 3: bg = m_bg3; 
		break;
	}

	//배경 크기 프레임에 맞추기
	cv::Mat bgsize;
	if (bg.size() != frameBGR.size())
		cv::resize(bg, bgsize, frameBGR.size());
	else
		bgsize = bg;

	cv::Mat mask;
	cv::cvtColor(frameBGR, outBGR, cv::COLOR_BGR2HSV);
	cv::inRange(outBGR, cv::Scalar(0, 0, 100), cv::Scalar(179, 40, 255), mask);
	cv::bitwise_not(mask, mask);

	outBGR = bgsize.clone(); // 배경 복사
	frameBGR.copyTo(outBGR, mask);
}