#pragma once
#include "afxdialogex.h"

#include <opencv2/opencv.hpp>

// CTabDlg2 대화 상자

class CTabDlg2 : public CDialogEx
{
	DECLARE_DYNAMIC(CTabDlg2)

public:
	CTabDlg2(CWnd* pParent = nullptr);   // 표준 생성자입니다.
	virtual ~CTabDlg2();

	cv::Mat src, dst;     // 원본/출력
	UINT    timerID = 0;  // 타이머
	double  angle = 0;  // 회전각(도)

// 대화 상자 데이터입니다.
#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_DIALOG3 };
#endif

protected:
	virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV 지원입니다.

	DECLARE_MESSAGE_MAP()
public:
	afx_msg void OnBnClickedStart3();
	afx_msg void OnBnClickedStop3();
	afx_msg void OnTimer(UINT_PTR nIDEvent);
	virtual BOOL OnInitDialog();
	afx_msg void OnStnClickedPic3();
};
