#pragma once
#include "afxdialogex.h"
#include "opencv2/opencv.hpp"

// CTabDlg22 대화 상자

class CTabDlg22 : public CDialogEx
{
	DECLARE_DYNAMIC(CTabDlg22)

public:
	CTabDlg22(CWnd* pParent = nullptr);   // 표준 생성자입니다.
	virtual ~CTabDlg22();

	cv::VideoCapture m_cap; // 카메라
	cv::Mat m_frame; //프레임
	UINT_PTR m_tid = 0; // 타이머

	cv::Mat m_rgb;
	CStatic m_cam;
	void Cam(CStatic& ctrl, const cv::Mat& bgr); // 캠 출력

	CStatic m_cam3;
	CStatic m_cam2;
	CStatic m_cam1;

	cv::Mat m_bg1, m_bg2, m_bg3;
	int m_qorud = 1; // 1, 2, 3

	void Chroma(const cv::Mat& frameBGR, cv::Mat& outBGR);


// 대화 상자 데이터입니다.
#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_DIALOG2 };
#endif

protected:
	virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV 지원입니다.

	DECLARE_MESSAGE_MAP()
public:
	virtual BOOL OnInitDialog();
	afx_msg void OnBnClickedOpen2();
	afx_msg void OnBnClickedStop2();
	afx_msg void OnTimer(UINT_PTR nIDEvent);

	afx_msg void OnBnClickedMask1();
	afx_msg void OnBnClickedMask2();
	afx_msg void OnBnClickedMask3();
	
};
