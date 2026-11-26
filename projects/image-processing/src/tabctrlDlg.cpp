
// tabctrlDlg.cpp: 구현 파일
//

#include "pch.h"
#include "framework.h"
#include "tabctrl.h"
#include "tabctrlDlg.h"
#include "afxdialogex.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#endif


// 응용 프로그램 정보에 사용되는 CAboutDlg 대화 상자입니다.

class CAboutDlg : public CDialogEx
{
public:
	CAboutDlg();

// 대화 상자 데이터입니다.
#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_ABOUTBOX };
#endif

	protected:
	virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV 지원입니다.

// 구현입니다.
protected:
	DECLARE_MESSAGE_MAP()
};

CAboutDlg::CAboutDlg() : CDialogEx(IDD_ABOUTBOX)
{
}

void CAboutDlg::DoDataExchange(CDataExchange* pDX)
{
	CDialogEx::DoDataExchange(pDX);
}

BEGIN_MESSAGE_MAP(CAboutDlg, CDialogEx)
END_MESSAGE_MAP()


// CtabctrlDlg 대화 상자



CtabctrlDlg::CtabctrlDlg(CWnd* pParent /*=nullptr*/)
	: CDialogEx(IDD_TABCTRL_DIALOG, pParent)
{
	m_hIcon = AfxGetApp()->LoadIcon(IDR_MAINFRAME);
}

void CtabctrlDlg::DoDataExchange(CDataExchange* pDX)
{
	CDialogEx::DoDataExchange(pDX);
}

BEGIN_MESSAGE_MAP(CtabctrlDlg, CDialogEx)
	ON_WM_SYSCOMMAND()
	ON_WM_PAINT()
	ON_WM_QUERYDRAGICON()
	ON_NOTIFY(TCN_SELCHANGING, IDC_TAB1, &CtabctrlDlg::OnTcnSelchangingTab1)
	ON_NOTIFY(TCN_SELCHANGE, IDC_TAB1, &CtabctrlDlg::OnTcnSelchangeTab1)
END_MESSAGE_MAP()



// CtabctrlDlg 메시지 처리기

BOOL CtabctrlDlg::OnInitDialog()
{
	CDialogEx::OnInitDialog();

	// 시스템 메뉴에 "정보..." 메뉴 항목을 추가합니다.

	// IDM_ABOUTBOX는 시스템 명령 범위에 있어야 합니다.
	ASSERT((IDM_ABOUTBOX & 0xFFF0) == IDM_ABOUTBOX);
	ASSERT(IDM_ABOUTBOX < 0xF000);

	CMenu* pSysMenu = GetSystemMenu(FALSE);
	if (pSysMenu != nullptr)
	{
		BOOL bNameValid;
		CString strAboutMenu;
		bNameValid = strAboutMenu.LoadString(IDS_ABOUTBOX);
		ASSERT(bNameValid);
		if (!strAboutMenu.IsEmpty())
		{
			pSysMenu->AppendMenu(MF_SEPARATOR);
			pSysMenu->AppendMenu(MF_STRING, IDM_ABOUTBOX, strAboutMenu);
		}
	}

	// 이 대화 상자의 아이콘을 설정합니다.  응용 프로그램의 주 창이 대화 상자가 아닐 경우에는
	//  프레임워크가 이 작업을 자동으로 수행합니다.
	SetIcon(m_hIcon, TRUE);			// 큰 아이콘을 설정합니다.
	SetIcon(m_hIcon, FALSE);		// 작은 아이콘을 설정합니다.

	// TODO: 여기에 추가 초기화 작업을 추가합니다.
	CTabCtrl* tab = (CTabCtrl*)GetDlgItem(IDC_TAB1);  //탭콘트롤을 얻어옴
	CRect rect;
	TC_ITEM item = {};
	item.mask = TCIF_TEXT;
	item.pszText = L"RGB/밝기";	
	tab->InsertItem(tab->GetItemCount(), &item);

	item.pszText = L"크로마키";
	tab->InsertItem(tab->GetItemCount(), &item);

	item.pszText = L"원통회전";
	tab->InsertItem(tab->GetItemCount(), &item);

	item.pszText = L"침입자감시";
	tab->InsertItem(tab->GetItemCount(), &item);

	item.pszText = L"어파인";
	tab->InsertItem(tab->GetItemCount(), &item);

	item.pszText = L"기말";
	tab->InsertItem(tab->GetItemCount(), &item);

	//첫번째 대화상자 생성
	m_pTabDlg1 = new CTabDlg1;
	m_pTabDlg1->Create(IDD_DIALOG1, tab);
	m_pTabDlg1->GetWindowRect(&rect);
	m_pTabDlg1->MoveWindow(5, 25, rect.Width(), rect.Height());
	m_pTabDlg1->ShowWindow(SW_HIDE);  //대화 상자 숨기기

	// 두번째 대화상자 생성
	m_pTabDlg2 = new CTabDlg22;
	m_pTabDlg2->Create(IDD_DIALOG2, tab);
	m_pTabDlg2->GetWindowRect(&rect);
	m_pTabDlg2->MoveWindow(5, 25, rect.Width(), rect.Height());
	m_pTabDlg2->ShowWindow(SW_HIDE);  //대화 상자 숨기기

	// 세번째 대화상자 생성
	m_pTabDlg33 = new CTabDlg33;
	m_pTabDlg33->Create(IDD_DIALOG33, tab);
	m_pTabDlg33->GetWindowRect(&rect);
	m_pTabDlg33->MoveWindow(5, 25, rect.Width(), rect.Height());
	m_pTabDlg33->ShowWindow(SW_HIDE);  //대화 상자 숨기기

	// 4번째 대화상자 생성
	m_pTabDlg4 = new CTabDlg4;
	m_pTabDlg4->Create(IDD_DIALOG4, tab);
	m_pTabDlg4->GetWindowRect(&rect);
	m_pTabDlg4->MoveWindow(5, 25, rect.Width(), rect.Height());
	m_pTabDlg4->ShowWindow(SW_HIDE);  //대화 상자 숨기기

	// 5번째 대화상자 생성
	m_pTabDlg5 = new CTabDlg5;
	m_pTabDlg5->Create(IDD_DIALOG5, tab);
	m_pTabDlg5->GetWindowRect(&rect);
	m_pTabDlg5->MoveWindow(5, 25, rect.Width(), rect.Height());
	m_pTabDlg5->ShowWindow(SW_HIDE);  //대화 상자 숨기기

	// 기말 대화상자 생성
	m_pTabDlg6 = new CTabFinalDlg;
	m_pTabDlg6->Create(IDD_DIALOG6, tab);
	m_pTabDlg6->GetWindowRect(&rect);
	m_pTabDlg6->MoveWindow(5, 25, rect.Width(), rect.Height());
	m_pTabDlg6->ShowWindow(SW_HIDE);  //대화 상자 숨기기

	//첫번째 탭에 포커스
	tab->SetCurSel(0);

	//첫번째 대화 상자를 보이게
	m_pTabDlg1->ShowWindow(SW_SHOW);

	return TRUE;  // 포커스를 컨트롤에 설정하지 않으면 TRUE를 반환합니다.
}

void CtabctrlDlg::OnSysCommand(UINT nID, LPARAM lParam)
{
	if ((nID & 0xFFF0) == IDM_ABOUTBOX)
	{
		CAboutDlg dlgAbout;
		dlgAbout.DoModal();
	}
	else
	{
		CDialogEx::OnSysCommand(nID, lParam);
	}
}

// 대화 상자에 최소화 단추를 추가할 경우 아이콘을 그리려면
//  아래 코드가 필요합니다.  문서/뷰 모델을 사용하는 MFC 애플리케이션의 경우에는
//  프레임워크에서 이 작업을 자동으로 수행합니다.

void CtabctrlDlg::OnPaint()
{
	if (IsIconic())
	{
		CPaintDC dc(this); // 그리기를 위한 디바이스 컨텍스트입니다.

		SendMessage(WM_ICONERASEBKGND, reinterpret_cast<WPARAM>(dc.GetSafeHdc()), 0);

		// 클라이언트 사각형에서 아이콘을 가운데에 맞춥니다.
		int cxIcon = GetSystemMetrics(SM_CXICON);
		int cyIcon = GetSystemMetrics(SM_CYICON);
		CRect rect;
		GetClientRect(&rect);
		int x = (rect.Width() - cxIcon + 1) / 2;
		int y = (rect.Height() - cyIcon + 1) / 2;

		// 아이콘을 그립니다.
		dc.DrawIcon(x, y, m_hIcon);
	}
	else
	{
		CDialogEx::OnPaint();
	}
}

// 사용자가 최소화된 창을 끄는 동안에 커서가 표시되도록 시스템에서
//  이 함수를 호출합니다.
HCURSOR CtabctrlDlg::OnQueryDragIcon()
{
	return static_cast<HCURSOR>(m_hIcon);
}



void CtabctrlDlg::OnTcnSelchangingTab1(NMHDR* pNMHDR, LRESULT* pResult)
{
	// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
	CTabCtrl* tab = (CTabCtrl*)GetDlgItem(IDC_TAB1);   // 탭 컨트롤의 포인터를 얻어옴
	int nTab = tab->GetCurSel();    // 선택 되기 이전의 탭의 번호를 얻어옴

	switch (nTab)    // 선택되기전의 탭의 대화 상자를 않보이게 함
	{
	case 0:
		m_pTabDlg1->ShowWindow(SW_HIDE);
		break;
	case 1:
		m_pTabDlg2->ShowWindow(SW_HIDE);
		break;
	case 2:
		m_pTabDlg33->ShowWindow(SW_HIDE);
		break;
	case 3:
		m_pTabDlg4->ShowWindow(SW_HIDE);
		break;
	case 4:
		m_pTabDlg5->ShowWindow(SW_HIDE);
		break;
	case 5:
		m_pTabDlg6->ShowWindow(SW_HIDE);

		*pResult = 0;
	}
}

	void CtabctrlDlg::OnTcnSelchangeTab1(NMHDR * pNMHDR, LRESULT * pResult)
	{
		CTabCtrl* tab = (CTabCtrl*)GetDlgItem(IDC_TAB1);   // 탭컨트롤 포인터 얻어옴
		int nTab = tab->GetCurSel();    // 현재 선택한 탭의 값을 얻어옴

		switch (nTab)    // 선택한 탭의 대화 상자를 보이게함
		{
		case 0:
			m_pTabDlg1->ShowWindow(SW_SHOW);
			break;
		case 1:
			m_pTabDlg2->ShowWindow(SW_SHOW);
			break;
		case 2:
			m_pTabDlg33->ShowWindow(SW_SHOW);
			break;
		case 3:
			m_pTabDlg4->ShowWindow(SW_SHOW);
			break;
		case 4:
			m_pTabDlg5->ShowWindow(SW_SHOW);
			break;
		case 5:
			m_pTabDlg6->ShowWindow(SW_SHOW);
			break;
		}

		*pResult = 0;
	}
