// Basler_StereoDlg.h: 대화상자 UI와 캘리브레이션 코어를 연결합니다.
//

#pragma once

#include "BaslerStereoCamera.h"
#include "CalibrationCore.h"

#include <opencv2/opencv.hpp>

#include <vector>

using namespace cv;
using namespace std;

class CBaslerStereoDlg : public CDialogEx
{
public:
	CBaslerStereoDlg(CWnd* pParent = nullptr);

#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_BASLER_STEREO_DIALOG };
#endif

protected:
	virtual void DoDataExchange(CDataExchange* pDX);

protected:
	HICON m_hIcon;
	CEdit m_calibrationLogEdit;
	CListBox m_sampleList;
	CComboBox m_patternCombo;
	CBaslerStereoCamera m_camera;
	CalibrationSessionResult m_sessionResult;
	CString m_imageFolder;
	Mat m_lastLeftFrame;
	Mat m_lastRightFrame;
	Mat m_lastPreviewLeft;
	Mat m_lastPreviewRight;
	Mat m_leftRectifyMap1;
	Mat m_leftRectifyMap2;
	Mat m_rightRectifyMap1;
	Mat m_rightRectifyMap2;

	virtual BOOL OnInitDialog();
	afx_msg void OnSysCommand(UINT nID, LPARAM lParam);
	afx_msg void OnPaint();
	afx_msg HCURSOR OnQueryDragIcon();
	afx_msg void OnTimer(UINT_PTR nIDEvent);
	afx_msg void OnDestroy();
	afx_msg void OnBnClickedSelectFolder();
	afx_msg void OnBnClickedStartCamera();
	afx_msg void OnBnClickedCaptureBoard();
	afx_msg void OnBnClickedCheckCorners();
	afx_msg void OnBnClickedRunCalibration();
	afx_msg void OnBnClickedSaveResult();
	afx_msg void OnBnClickedClear();
	DECLARE_MESSAGE_MAP()

	void ResetSession();
	void UpdateStatusText(const CString& status);
	void UpdateSummaryText();
	void ClearLog();
	void AppendLogLine(const CString& line);
	void RefreshResultView();
	void RefreshSampleList();
	void DrawEmptyPreview();
	void DrawEmptyCameraPreview();
	void DisplayFrame(int controlId, const Mat& image);
	void DrawDetectedPattern(Mat& image, const CalibrationBoardSpec& boardSpec, const Size& patternSize, const vector<Point2f>& corners, const vector<int>& pointIds) const;
	void DrawChessboardCornersThick(Mat& image, const Size& patternSize, const vector<Point2f>& corners) const;
	void DrawCharucoCornersThick(Mat& image, const vector<Point2f>& corners, const vector<int>& pointIds) const;
	void DrawCalibrationGrid(Mat& image) const;
	void ShowStoredRectifiedPreview();
	void ShowLiveRectifiedPreview(const Mat& leftFrame, const Mat& rightFrame);
	bool EnsureRectificationMaps(const Size& frameSize);

	CString GetDefaultImageFolder() const;
	CString BuildCapturedImagePath(bool isLeft, int sampleIndex) const;
	int GetNextCapturedImageIndex() const;
	bool ReadBoardSettings(CalibrationBoardSpec& boardSpec) const;
	bool SaveImageFile(const CString& path, const Mat& image) const;
	bool SaveCapturedImagePair(const Mat& leftFrame, const Mat& rightFrame, int sampleIndex) const;
	bool LoadImageFile(const CString& path, Mat& image) const;
	bool SaveCalibrationFile(const CString& path) const;
	bool OpenFileStorageForWrite(const CString& path, FileStorage& fileStorage) const;
	CString GetStorageExtension(const CString& path) const;
	CString MakeTempStoragePath(const CString& targetPath) const;
	CString FormatMatrix(const Mat& mat) const;
	CString BuildQualityText() const;
	CString BuildSampleGrade(double error) const;
};
