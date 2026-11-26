
// tabctrlDlg.h: 헤더 파일
//

#pragma once

#include "CTabDlg1.h"
#include "CTabDlg22.h"
#include "CTabDlg33.h"
#include "CTabDlg4.h"
#include "CTabDlg5.h"
#include "CTabFinalDlg.h"

// CtabctrlDlg 대화 상자
class CtabctrlDlg : public CDialogEx
{
// 생성입니다.
public:
	CtabctrlDlg(CWnd* pParent = nullptr);	// 표준 생성자입니다.

// 대화 상자 데이터입니다.
#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_TABCTRL_DIALOG };
#endif

	protected:
	virtual void DoDataExchange(CDataExchange* pDX);	// DDX/DDV 지원입니다.


// 구현입니다.
protected:
	HICON m_hIcon;

	// 생성된 메시지 맵 함수
	virtual BOOL OnInitDialog();
	afx_msg void OnSysCommand(UINT nID, LPARAM lParam);
	afx_msg void OnPaint();
	afx_msg HCURSOR OnQueryDragIcon();
	DECLARE_MESSAGE_MAP()
	
public:
	afx_msg void OnTcnSelchangingTab1(NMHDR* pNMHDR, LRESULT* pResult);
	afx_msg void OnTcnSelchangeTab1(NMHDR* pNMHDR, LRESULT* pResult);
	CTabDlg1* m_pTabDlg1;
	CTabDlg22* m_pTabDlg2;
	CTabDlg33* m_pTabDlg33;
	CTabDlg4* m_pTabDlg4;
	CTabDlg5* m_pTabDlg5;
	CTabFinalDlg* m_pTabDlg6;

};
