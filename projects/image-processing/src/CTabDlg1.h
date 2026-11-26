#pragma once
#include "afxdialogex.h"
#include <opencv2/opencv.hpp>

using namespace cv;
// CTabDlg1 대화 상자

class CTabDlg1 : public CDialogEx
{
	DECLARE_DYNAMIC(CTabDlg1)

public:
	CTabDlg1(CWnd* pParent = nullptr);   // 표준 생성자입니다.
	virtual ~CTabDlg1();

// 대화 상자 데이터입니다.
#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_DIALOG1 };
#endif

protected:
	virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV 지원입니다.

	DECLARE_MESSAGE_MAP()
public:
	virtual BOOL OnInitDialog();
	afx_msg void OnHScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar);
	afx_msg void OnTimer(UINT_PTR nIDEvent);
	afx_msg void OnDestroy();
	CStatic m_pCam;
	CSliderCtrl m_sldR;
	CSliderCtrl m_sldG;
	CSliderCtrl m_sldB;
	CSliderCtrl m_sldBR;

	cv::VideoCapture m_cap;
	cv::Mat m_frame;
	cv::Mat m_rgb;

	void CamCtrl(CStatic& ctrl, const cv::Mat& bgr); // 캠 출력용
	
	UINT_PTR m_tid = 0; //타이머

	// 슬라이드 컨트롤 값들
	int m_offR = 0;
	int m_offG = 0;
	int m_offB = 0;
	int m_offBR = 0;
	
	afx_msg void OnBnClickedReset1();
	afx_msg void OnBnClickedBtnOpen();
	afx_msg void OnBnClickedBtnStop();
};
