// CTabDlg1.cpp: 구현 파일
//

#include "pch.h"
#include "tabctrl.h"
#include "afxdialogex.h"
#include "CTabDlg1.h"

using namespace cv;
// CTabDlg1 대화 상자

IMPLEMENT_DYNAMIC(CTabDlg1, CDialogEx)

CTabDlg1::CTabDlg1(CWnd* pParent /*=nullptr*/)
	: CDialogEx(IDD_DIALOG1, pParent)
{

}

CTabDlg1::~CTabDlg1()
{
}

void CTabDlg1::DoDataExchange(CDataExchange* pDX)
{
    CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_CAM, m_pCam);
    DDX_Control(pDX, IDC_SLDR, m_sldR);
    DDX_Control(pDX, IDC_SLDG, m_sldG);
    DDX_Control(pDX, IDC_SLDB, m_sldB);
    DDX_Control(pDX, IDC_SLDBR, m_sldBR);
}


BEGIN_MESSAGE_MAP(CTabDlg1, CDialogEx)
	ON_WM_HSCROLL()
	ON_WM_TIMER()
	ON_WM_DESTROY()
    ON_BN_CLICKED(IDC_RESET1, &CTabDlg1::OnBnClickedReset1)
    ON_BN_CLICKED(IDC_BTN_OPEN, &CTabDlg1::OnBnClickedBtnOpen)
    ON_BN_CLICKED(IDC_BTN_STOP, &CTabDlg1::OnBnClickedBtnStop)
END_MESSAGE_MAP()


// CTabDlg1 메시지 처리기

BOOL CTabDlg1::OnInitDialog()
{
	CDialogEx::OnInitDialog();

	// TODO:  여기에 추가 초기화 작업을 추가합니다.
    m_sldR.SetRange(-128, 127);
    m_sldG.SetRange(-128, 127);
    m_sldB.SetRange(-128, 127);
    m_sldBR.SetRange(-128, 127);
    m_sldR.SetPos(0);
    m_sldG.SetPos(0);
    m_sldB.SetPos(0);
    m_sldBR.SetPos(0);
	
    m_cap.open(0, cv::CAP_ANY);

    /* 동영상에서는 처음부터 카메라를 열었는데 OPEN 과 CLOSE 버튼을 추가하여 다른 탭 컨트롤 시 안 꼬이게 하려했습니다.
    if (m_cap.isOpened())
        m_tid = SetTimer(1, 33, nullptr);
        */

	return TRUE;  // return TRUE unless you set the focus to a control
	// 예외: OCX 속성 페이지는 FALSE를 반환해야 합니다.
}

void CTabDlg1::OnHScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar)
{
	// TODO: 여기에 메시지 처리기 코드를 추가 및/또는 기본값을 호출합니다.
    m_offR = m_sldR.GetPos();
    m_offG = m_sldG.GetPos();
    m_offB = m_sldB.GetPos();
    m_offBR = m_sldBR.GetPos();

    SetDlgItemInt(IDC_EDITR, m_sldR.GetPos(), TRUE);
    SetDlgItemInt(IDC_EDITG, m_sldG.GetPos(), TRUE);
    SetDlgItemInt(IDC_EDITB, m_sldB.GetPos(), TRUE);
    SetDlgItemInt(IDC_EDITBR, m_sldBR.GetPos(), TRUE);
	CDialogEx::OnHScroll(nSBCode, nPos, pScrollBar);
}

void CTabDlg1::CamCtrl(CStatic& ctrl, const cv::Mat& rgb)
{
    if (rgb.empty()) return;

    cv::cvtColor(rgb, m_rgb, cv::COLOR_RGB2BGRA);

    CRect rc; ctrl.GetClientRect(&rc);

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = m_rgb.cols;
    bmi.bmiHeader.biHeight = -m_rgb.rows;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    if (CDC* pDC = ctrl.GetDC()) {
        int old = pDC->SetStretchBltMode(HALFTONE); // 화질최적화

        ::StretchDIBits(
            pDC->m_hDC,
            0, 0, rc.Width(), rc.Height(),
            0, 0, m_rgb.cols, m_rgb.rows,
            m_rgb.data, &bmi, DIB_RGB_COLORS, SRCCOPY
        );

        pDC->SetStretchBltMode(old);
        ctrl.ReleaseDC(pDC);
    }
}

void CTabDlg1::OnTimer(UINT_PTR nIDEvent)
{
	// TODO: 여기에 메시지 처리기 코드를 추가 및/또는 기본값을 호출합니다.

    if (nIDEvent == m_tid && m_cap.isOpened()) {
        if (m_cap.read(m_frame) && !m_frame.empty()) {

            cv::Mat rgb;
            cv::cvtColor(m_frame, rgb, cv::COLOR_BGR2RGB);

            cv::add(rgb, cv::Scalar(m_sldR.GetPos()  + m_sldBR.GetPos(), 
                m_sldG.GetPos() + m_sldBR.GetPos(),
                m_sldB.GetPos()  + m_sldBR.GetPos()), rgb);
            CamCtrl(m_pCam, rgb);   
        }
    }

	CDialogEx::OnTimer(nIDEvent);
}

void CTabDlg1::OnDestroy()
{
	CDialogEx::OnDestroy();

	// TODO: 여기에 메시지 처리기 코드를 추가합니다. 
    if (m_tid) { KillTimer(m_tid); m_tid = 0; }
    if (m_cap.isOpened()) m_cap.release();
}

void CTabDlg1::OnBnClickedReset1()
{
    // TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
    m_sldR.SetPos(0);
    m_sldG.SetPos(0);
    m_sldB.SetPos(0);
    m_sldBR.SetPos(0);

    SetDlgItemInt(IDC_EDITR, m_sldR.GetPos(), TRUE);
    SetDlgItemInt(IDC_EDITG, m_sldG.GetPos(), TRUE);
    SetDlgItemInt(IDC_EDITB, m_sldB.GetPos(), TRUE);
    SetDlgItemInt(IDC_EDITBR, m_sldBR.GetPos(), TRUE);
}

void CTabDlg1::OnBnClickedBtnOpen()
{
    // TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
   
    if (!m_tid) m_tid = SetTimer(1, 33, nullptr); // 화면 주사율 33FPS 정도로 타이머 실행
}

void CTabDlg1::OnBnClickedBtnStop()
{
    // TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
    if (m_tid) { KillTimer(m_tid); m_tid = 0; } // 타이머 정지
    if (m_cap.isOpened()) m_cap.release(); // 캡처 해제
}
