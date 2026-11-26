
// LaserDlg.h: 헤더 파일
//


#include "opencv2/opencv.hpp"
#include "glGraphWnd.h"
using namespace cv;


#pragma once
#define WM_UPDATE_IMAGE (WM_APP + 1)



// CLaserDlg 대화 상자
class CLaserDlg : public CDialogEx
{
// 생성입니다.
public:
	CLaserDlg(CWnd* pParent = nullptr);	// 표준 생성자입니다.

	Mat m_Image; //이미지 객체
	VideoCapture m_Capture; //캡처 객체
	
	BOOL m_bThreadFlag = FALSE; //스레드 플레그

	void FillBitmapInfo(BITMAPINFO* bmi, int width, int height, int bpp, int origin);// 비트맵에 그림그리기
	void DisplayImage(CDC* pDC, CRect rect, Mat& srcimg);// 이미지 비트맵에 그리기

	void InitSocket(); //소캣 사용을 위한 함수 생성
	double x = 0;
	char C_theta_rad = '\0';

	
	CglGraphWnd m_Graph3D;
	//제작 함수들

	void DrawLaserCenterLine(cv::Mat& img, const std::vector<cv::Point2d>& centers);
	void SaveLaserCenterCSV(const std::string& filename,
		int scanIndex,
		double motorAngleDeg,
		const std::vector<cv::Point2d>& centers);
	
	void CLaserDlg::ExtractLaserCenter(
		const cv::Mat& src,
		std::vector<cv::Point2d>& centers);

	void CLaserDlg::MakeLaplacianEdgeImage(const cv::Mat& src, cv::Mat& dst);
	void CLaserDlg::SmoothCentersMovingAverage(
		const std::vector<cv::Point2d>& input,
		std::vector<cv::Point2d>& output,
		int windowSize);

	void RunAutoScan(const std::string& outputPointCloudName);

	void ConvertScanCSVToPointCloud(
		const std::string& scanCsvName,
		const std::string& pointCloudName);
	void CLaserDlg::RunCameraCalibration();

	
	void CLaserDlg::DrawPointCloudPreview();
	void CLaserDlg::LoadPointCloudToGL();
	void CLaserDlg::MakeHeightMap();
	void CLaserDlg::LoadCamparePointCloudToGL();
	
// 대화 상자 데이터입니다.
#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_LASER_DIALOG };
#endif

	protected:
	virtual void DoDataExchange(CDataExchange* pDX);	// DDX/DDV 지원입니다.


// 구현입니다.
protected:
	HICON m_hIcon;
//소켓을 쓰기위한 객체 만들기
	SOCKET sock = INVALID_SOCKET;
	


	// 생성된 메시지 맵 함수
	virtual BOOL OnInitDialog();
	afx_msg void OnSysCommand(UINT nID, LPARAM lParam);
	afx_msg void OnPaint();
	afx_msg HCURSOR OnQueryDragIcon();
	DECLARE_MESSAGE_MAP()
public:
	afx_msg void OnBnClickedmotorsetangle();
	CStatic m_View;
	afx_msg void OnBnClickedCamStart();
	afx_msg void OnBnClickedCamStop();
	afx_msg void OnBnClickedImgLoad();
	afx_msg void OnBnClickedImgSave();
	CStatic m_BinView;
//	afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
	afx_msg void OnBnClickedAutoScan();
	afx_msg LRESULT OnUpdateImage(WPARAM wParam, LPARAM lParam);
	afx_msg void OnBnClickedCalibration();
	
	afx_msg void OnBnClickedCalibRun();
	afx_msg void OnBnClickedTriangulate();
	afx_msg void OnStnClickedViewBin();
	afx_msg void OnBnClickedPointpreview();
	afx_msg void OnBnClickedGlviewbutton();
	afx_msg void OnBnClickedMakeHeightmap();
	afx_msg void OnBnClickedReferencescan();
	afx_msg void OnBnClickedObjectscan();
	afx_msg void OnBnClickedGlviewbuttoncompare();
};
