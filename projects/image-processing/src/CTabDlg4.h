#pragma once
#include "afxdialogex.h"
#include <opencv2/opencv.hpp>

// CTabDlg4 대화 상자

class CTabDlg4 : public CDialogEx
{
	DECLARE_DYNAMIC(CTabDlg4)

public:
	CTabDlg4(CWnd* pParent = nullptr);   // 표준 생성자입니다.
	virtual ~CTabDlg4();

	cv::VideoCapture m_cap;
	cv::Mat m_rgb;
	cv::Mat frame;
	UINT_PTR m_tid = 0;


	cv::Mat m_bgColor;
	cv::Mat m_bgGray;
	bool m_hasBG = false;

	void Cam(CStatic& ctrl, const cv::Mat& bgr);

// 대화 상자 데이터입니다.
#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_DIALOG4 };
#endif

protected:
	virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV 지원입니다.

	DECLARE_MESSAGE_MAP()
	
public:
	CStatic m_pic41;
	CStatic m_pic42;
	CStatic m_pic43;
	CStatic m_pic44;
	virtual BOOL OnInitDialog();
	afx_msg void OnTimer(UINT_PTR nIDEvent);
	afx_msg void OnBnClickedStart4();
	afx_msg void OnBnClickedStop4();
};
