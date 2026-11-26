#pragma once
#include "afxdialogex.h"

#include <opencv2/opencv.hpp>

// CTabDlg2 대화 상자

class CTabDlg33 : public CDialogEx
{
	DECLARE_DYNAMIC(CTabDlg33)

public:
	CTabDlg33(CWnd* pParent = nullptr);   // 표준 생성자입니다.
	virtual ~CTabDlg33();

	
	cv::Mat m_front; // 앞면 이미지
	cv::Mat m_back; // 뒷면 이미지

	//프레임
	cv::Mat m_frame;

	UINT_PTR m_tid = 0;
	int m_phaseDeg = 0;

	void EllipseDraw();
	void Picturecontorl(CStatic& wnd, const cv::Mat& bgr);

	// 대화 상자 데이터입니다.
#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_DIALOG33 };
#endif

protected:
	virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV 지원입니다.

	DECLARE_MESSAGE_MAP()
public:
	afx_msg void OnBnClickedStart33();
	afx_msg void OnBnClickedStop33();
	virtual BOOL OnInitDialog();
	afx_msg void OnTimer(UINT_PTR nIDEvent);
	CStatic m_pic;
};
