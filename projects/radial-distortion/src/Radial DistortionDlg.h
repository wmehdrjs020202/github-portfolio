#pragma once

#include "afxdialogex.h"
#include <opencv2/opencv.hpp>
#include <vector>

class CRadialDistortionDlg : public CDialogEx
{
public:
	CRadialDistortionDlg(CWnd* pParent = nullptr);

#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_RADIAL_DISTORTION_DIALOG };
#endif

protected:
	virtual void DoDataExchange(CDataExchange* pDX);

protected:
	HICON m_hIcon;

	virtual BOOL OnInitDialog();
	afx_msg void OnSysCommand(UINT nID, LPARAM lParam);
	afx_msg void OnPaint();
	afx_msg HCURSOR OnQueryDragIcon();
	DECLARE_MESSAGE_MAP()

private:
	cv::Mat m_imgSrc;      // 원본
	cv::Mat m_imgDist;     // 왜곡 영상
	cv::Mat m_imgUndist;   // 복원 영상

private:
	bool LoadImageUnicode(const CString& path, cv::Mat& outImg);
	bool GetKValues(double& k1, double& k2, double& k3);
	bool EstimateCalibrationKValues(const cv::Mat& original, const cv::Mat& distorted,
		double& k1, double& k2, double& k3);
	void ShowOnPic(const cv::Mat& img, UINT picID);
	void UpdateCalibrationKDisplay(double k1, double k2, double k3);
	void ClearCalibrationKDisplay();

	cv::Mat DistortImage(const cv::Mat& src, double k1, double k2, double k3);
	cv::Mat UndistortImage(const cv::Mat& src, double k1, double k2, double k3);

public:
	afx_msg void OnBnClickedBtnLoad();
	afx_msg void OnBnClickedBtnDistort();
	afx_msg void OnBnClickedBtnUndistort();
};
