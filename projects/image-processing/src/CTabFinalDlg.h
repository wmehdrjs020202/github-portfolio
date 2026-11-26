#pragma once
#include "afxdialogex.h"
#include <opencv2/opencv.hpp>

// CTabFinalDlg 대화 상자

class CTabFinalDlg : public CDialogEx
{
	DECLARE_DYNAMIC(CTabFinalDlg)

public:
	CTabFinalDlg(CWnd* pParent = nullptr);   // 표준 생성자입니다.
	virtual ~CTabFinalDlg();

	cv::VideoCapture m_cap;
	bool             m_bCamOn = false;
	cv::Mat          m_lastFrame;

	cv::CascadeClassifier m_faceCascade;

	CString m_lastCardText;

	int a = 31;
	int b = 10;

	// KNN
	cv::Ptr<cv::ml::KNearest> m_knn;
	cv::Size m_digitSize = cv::Size(40, 40);

	int m_K = 15;
	int m_Nclass = 10;
	int m_Nsample = 20;

	// 카드번호 인식 함수
	std::string CardNumber(const cv::Mat& gray, const cv::Rect& cardNumRect);

	void Cam(CStatic& ctrl, const cv::Mat& bgr);

// 대화 상자 데이터입니다.
#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_DIALOG6 };
#endif

protected:
	virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV 지원입니다.

	DECLARE_MESSAGE_MAP()
public:
	virtual BOOL OnInitDialog();
	afx_msg void OnBnClickedBtnF1();
	afx_msg void OnBnClickedBtnF2();
	afx_msg void OnBnClickedBtnF3();
	afx_msg void OnTimer(UINT_PTR nIDEvent);
	CStatic m_picF1;
	CStatic m_picF2;
	CEdit m_cardnum;
	CStatic m_picF3;
	CStatic m_picface;
	CStatic m_picnum;
};
