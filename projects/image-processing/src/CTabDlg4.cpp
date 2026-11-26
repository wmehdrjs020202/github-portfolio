// CTabDlg4.cpp: 구현 파일
//

#include "pch.h"
#include "tabctrl.h"
#include "afxdialogex.h"
#include "CTabDlg4.h"

using namespace cv;
using namespace std;
// CTabDlg4 대화 상자

IMPLEMENT_DYNAMIC(CTabDlg4, CDialogEx)

CTabDlg4::CTabDlg4(CWnd* pParent /*=nullptr*/)
	: CDialogEx(IDD_DIALOG4, pParent)
{

}

CTabDlg4::~CTabDlg4()
{
}

void CTabDlg4::DoDataExchange(CDataExchange* pDX)
{
	CDialogEx::DoDataExchange(pDX);
	DDX_Control(pDX, IDC_PIC4_1, m_pic41);
	DDX_Control(pDX, IDC_PIC4_2, m_pic42);
	DDX_Control(pDX, IDC_PIC4_3, m_pic43);
	DDX_Control(pDX, IDC_PIC4_4, m_pic44);
}


BEGIN_MESSAGE_MAP(CTabDlg4, CDialogEx)
	ON_WM_TIMER()
	ON_BN_CLICKED(IDC_START4, &CTabDlg4::OnBnClickedStart4)
	ON_BN_CLICKED(IDC_STOP4, &CTabDlg4::OnBnClickedStop4)
END_MESSAGE_MAP()


// CTabDlg4 메시지 처리기

BOOL CTabDlg4::OnInitDialog()
{
	CDialogEx::OnInitDialog();

	// TODO:  여기에 추가 초기화 작업을 추가합니다.
	if (!m_bgColor.empty()) {
		Mat g; cvtColor(m_bgColor, g, COLOR_BGR2GRAY);
		GaussianBlur(g, g, Size(7, 7), 0);
		m_bgGray = g;
		Cam(m_pic41, m_bgColor);
	}
	

	return TRUE;  // return TRUE unless you set the focus to a control
	// 예외: OCX 속성 페이지는 FALSE를 반환해야 합니다.
}


void CTabDlg4::OnTimer(UINT_PTR nIDEvent)
{
	// TODO: 여기에 메시지 처리기 코드를 추가 및/또는 기본값을 호출합니다.
	if (nIDEvent == m_tid && m_cap.isOpened()) {
		if (m_cap.read(frame) && !frame.empty()) {

			//카메라 원본
			Cam(m_pic42, frame);

			// 배경 크기 맞춤
			Mat bgGrayFit = m_bgGray, bgColorFit = m_bgColor;
			if (m_bgGray.size() != frame.size()) {
				resize(m_bgGray, bgGrayFit, frame.size(), 0, 0, INTER_AREA);
				resize(m_bgColor, bgColorFit, frame.size(), 0, 0, INTER_AREA);
			}

			// 전처리 - 차분 - 이진 - 모폴로지
			Mat gray, blurF, diff, bin;
			cvtColor(frame, gray, COLOR_BGR2GRAY);
			GaussianBlur(gray, blurF, Size(7, 7), 0);
			absdiff(blurF, bgGrayFit, diff);
			threshold(diff, bin, 30, 255, THRESH_BINARY);
			morphologyEx(bin, bin, MORPH_OPEN, getStructuringElement(MORPH_RECT, Size(3, 3)));
			morphologyEx(bin, bin, MORPH_CLOSE, getStructuringElement(MORPH_RECT, Size(3, 3)), Point(-1, -1), 2);

			// 이진 마스크
			Cam(m_pic43, bin);

			// 컨투어 검출 결과 사각형으로 표시
			Mat vis = frame.clone();
			vector<vector<Point>> cs;
			findContours(bin, cs, RETR_EXTERNAL, CHAIN_APPROX_SIMPLE);
			for (const auto& c : cs) {
				if (contourArea(c) < 500.0) continue;
				rectangle(vis, boundingRect(c), Scalar(0, 255, 0), 2);
			}
			Cam(m_pic44, vis);

		}
	}
	CDialogEx::OnTimer(nIDEvent);
}

void CTabDlg4::Cam(CStatic& ctrl, const Mat& bgr)
{
	if (bgr.empty() || !ctrl.GetSafeHwnd()) return;

	cvtColor(bgr, m_rgb, COLOR_BGR2BGRA);

	CRect rc; ctrl.GetClientRect(&rc);

	BITMAPINFO bmi = {};
	bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bmi.bmiHeader.biWidth = m_rgb.cols;
	bmi.bmiHeader.biHeight = -m_rgb.rows;
	bmi.bmiHeader.biPlanes = 1;
	bmi.bmiHeader.biBitCount = 32;
	bmi.bmiHeader.biCompression = BI_RGB;

	if (CDC* pDC = ctrl.GetDC()) {
		int old = pDC->SetStretchBltMode(COLORONCOLOR);

		::StretchDIBits(
			pDC->GetSafeHdc(),
			0, 0, rc.Width(), rc.Height(),          // dest
			0, 0, m_rgb.cols, m_rgb.rows,           // src
			m_rgb.data,
			&bmi,
			DIB_RGB_COLORS,
			SRCCOPY
		);

		pDC->SetStretchBltMode(old);
		ctrl.ReleaseDC(pDC);
	}
}



void CTabDlg4::OnBnClickedStart4()
{
	// 카메라 열기
	if (!m_cap.isOpened()) {
		if (!m_cap.open(0)) { AfxMessageBox(L"카메라를 열 수 없습니다."); return; }
	}
	// 카메라 캡처
	Mat first;
	m_cap.read(first);
	if (!m_cap.read(first) || first.empty()) {
		AfxMessageBox(L"배경 캡처 실패");
		return;
	}

	// 배경 저장(표시/차분용으로 각각 보관)
	m_bgColor = first.clone();
	Mat g; cvtColor(m_bgColor, g, COLOR_BGR2GRAY);
	GaussianBlur(g, g, Size(7, 7), 0);
	m_bgGray = g;
	m_hasBG = true;

	// 1번: 배경 표시
	Cam(m_pic41, m_bgColor);

	// 타이머 시작
	if (!m_tid) m_tid = SetTimer(1, 60, nullptr);
}

void CTabDlg4::OnBnClickedStop4()
{
	// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
	if (m_tid) { KillTimer(m_tid); m_tid = 0; }
	if (m_cap.isOpened()) m_cap.release();
}

