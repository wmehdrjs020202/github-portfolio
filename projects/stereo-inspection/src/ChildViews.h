#pragma once

#include <string>
#include <vector>

#include <opencv2/opencv.hpp>

#include "DepthGraph3D.h"
#include "resource.h"
#include "StereoMatching.h"

enum ViewIndex
{
	VIEW_LEFT = 0,
	VIEW_RIGHT = 1,
	VIEW_SELECTED_ROI = 2,
	VIEW_BINARY_MASK = 3,
	VIEW_CONTOUR_RESULT = 4,
	VIEW_WARPED_BOARD = 5,
	VIEW_MATCH_LEFT = 6,
	VIEW_MATCH_RIGHT = 7,
	VIEW_RAW_DISPARITY = 8,
	VIEW_RAW_DEPTH = 9,
	VIEW_FILTERED_DEPTH = 10,
	VIEW_FINAL_DEPTH = 11,
	VIEW_ROI_HISTOGRAM = 12,
	VIEW_REFERENCE_HISTOGRAM = 13,
	VIEW_ROI_PROFILE = 14,
	VIEW_ERROR_HEATMAP = 15,
	VIEW_CLAHE_DEPTH = 16,
	VIEW_CLAHE_DIFF = 17,
	VIEW_WLS_DEPTH = 18,
	VIEW_CLAHE_WLS_DEPTH = 19
};

constexpr int kPipelineViewCount = 20;

constexpr UINT WM_FINAL_DEPTH_ROI_MOUSE = WM_APP + 120;
constexpr UINT FINAL_DEPTH_ROI_BEGIN = 1;
constexpr UINT FINAL_DEPTH_ROI_MOVE = 2;
constexpr UINT FINAL_DEPTH_ROI_END = 3;

class CMatStatic : public CStatic
{
public:
	void SetFrame(const cv::Mat& frame);

protected:
	afx_msg void OnPaint();
	afx_msg BOOL OnEraseBkgnd(CDC* pDC);

private:
	cv::Mat m_frame;

	DECLARE_MESSAGE_MAP()
};

class CFinalDepthView : public CDialogEx
{
public:
	CFinalDepthView();

	BOOL Create(CWnd* pParent);
	void DisplayCameraFrame(int viewIndex, const cv::Mat& frame);
	void DisplayFinalDepth(const cv::Mat& frame);
	void DisplayErrorHeatmap(const cv::Mat& frame);
	void DisplayRoiDetailFrames(const cv::Mat& cropFrame, const cv::Mat& histogramFrame, const cv::Mat& profileFrame);
	void InitializeSampleSummaryTable();
	void SetSampleSummaryRows(const std::vector<std::vector<CString>>& rows);
	void SetManualRoiText(const CString& text);
	bool TryConvertPointToImagePoint(const CPoint& screenPoint, const cv::Mat& sourceImage, cv::Point& imagePoint) const;
	bool HandleMouseWheel(UINT nFlags, short zDelta, CPoint screenPoint);

protected:
	virtual BOOL OnInitDialog();
	virtual BOOL PreTranslateMessage(MSG* pMsg);
	afx_msg void OnSize(UINT nType, int cx, int cy);
	afx_msg void OnShowWindow(BOOL bShow, UINT nStatus);
	afx_msg void OnBnClickedMainCommand(UINT controlId);
	afx_msg void OnBnClickedAutoSequence();
	afx_msg void OnBnClickedHomeSequence();
	afx_msg void OnHScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar);
	afx_msg void OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar);
	afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);

private:
	int CalculateContentHeight() const;
	void UpdateVerticalScrollBar();
	void ScrollDialogTo(int newScrollPos);
	void RedrawStoredFrames();
	void ForwardCommand(UINT controlId);
	bool IsFinalDepthMapPoint(const CPoint& screenPoint) const;
	void ForwardFinalDepthRoiMouse(UINT action, const CPoint& screenPoint);

	CMatStatic m_leftCameraMap;
	CMatStatic m_rightCameraMap;
	CMatStatic m_finalDepthMap;
	CMatStatic m_errorHeatmapMap;
	CListCtrl m_sampleSummaryTable;
	cv::Mat m_lastLeftFrame;
	cv::Mat m_lastRightFrame;
	cv::Mat m_lastFinalFrame;
	cv::Mat m_lastErrorHeatmapFrame;
	cv::Mat m_lastRoiCropFrame;
	cv::Mat m_lastRoiHistogramFrame;
	cv::Mat m_lastRoiProfileFrame;
	bool m_isForwardingFinalDepthDrag;
	int m_scrollPosY;
	int m_contentHeight;

	DECLARE_MESSAGE_MAP()
};

class CPipelineView : public CDialogEx
{
public:
	CPipelineView();

	BOOL Create(CWnd* pParent);
	void DisplayFrame(int viewIndex, const cv::Mat& frame);
	void ConfigureSgbmOnlyView();
	void RefreshViewRects();
	void InitializeResultTable();
	void InitializeRoiResultTable();
	void InitializeRoiDecisionDetailTable();
	void AppendMetricRow(int runIndex, const CString& methodName, const StereoMatchingMetrics& metrics);
	void AppendInspectionRoiRow(
		const CString& roiName,
		double averageHeightMm,
		double maxHeightMm);
	void SetSampleSummaryRows(const std::vector<std::vector<CString>>& rows);
	void SetRoiDecisionDetailRows(const std::vector<std::vector<CString>>& rows);
	void SetManualRoiText(const CString& text);
	void UpdateDepth3DGraph(const cv::Mat& depth32f, double referenceDepthMm);
	void DisplayRoiDetailFrames(
		const cv::Mat& cropFrame,
		const cv::Mat& histogramFrame,
		const cv::Mat& profileXFrame,
		const cv::Mat& profileYFrame);
	void DisplayRoiBoardOverviewFrame(const cv::Mat& frame);
	void DisplayRoiBaselineCropFrame(const cv::Mat& frame);
	bool TryConvertFinalDepthPointToImagePoint(const CPoint& screenPoint, const cv::Mat& sourceImage, cv::Point& imagePoint) const;
	bool ForwardGraphMouseWheel(UINT nFlags, short zDelta, CPoint screenPoint);
	bool HandleMouseWheel(UINT nFlags, short zDelta, CPoint screenPoint);

protected:
	virtual BOOL OnInitDialog();
	afx_msg void OnDestroy();
	afx_msg void OnSize(UINT nType, int cx, int cy);
	afx_msg void OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar);
	afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
	afx_msg void OnShowWindow(BOOL bShow, UINT nStatus);
	afx_msg void OnBnClickedMainCommand(UINT controlId);

private:
	int CalculateContentHeight() const;
	void UpdateVerticalScrollBar();
	void ScrollDialogTo(int newScrollPos);
	void RedrawStoredFrames();
	void ForwardCommand(UINT controlId);

	CListCtrl m_resultTable;
	CListCtrl m_roiResultTable;
	CListCtrl m_roiDecisionDetailTable;
	CDepthGraph3D m_graph3D;
	CMatStatic m_imageMaps[kPipelineViewCount];
	CMatStatic m_roiBoardOverviewMap;
	CMatStatic m_roiDetailCropMap;
	CMatStatic m_roiBaselineCropMap;
	CMatStatic m_roiDetailHistogramMap;
	CMatStatic m_roiDetailProfileMap;
	CMatStatic m_roiDetailProfileYMap;
	cv::Mat m_lastFrames[kPipelineViewCount];
	cv::Mat m_lastRoiBoardOverviewFrame;
	cv::Mat m_lastRoiCropFrame;
	cv::Mat m_lastRoiBaselineCropFrame;
	cv::Mat m_lastRoiHistogramFrame;
	cv::Mat m_lastRoiProfileFrame;
	cv::Mat m_lastRoiProfileYFrame;
	int m_scrollPosY;
	int m_contentHeight;

	DECLARE_MESSAGE_MAP()
};

class CHistoryView : public CDialogEx
{
public:
	CHistoryView();

	BOOL Create(CWnd* pParent);
	void RefreshHistory();
	bool HandleMouseWheel(UINT nFlags, short zDelta, CPoint screenPoint);

protected:
	virtual BOOL OnInitDialog();
	afx_msg void OnBnClickedHistoryRefresh();
	afx_msg void OnLvnItemchangedHistoryList(NMHDR* pNMHDR, LRESULT* pResult);
	afx_msg void OnLvnItemchangedHistoryDetailList(NMHDR* pNMHDR, LRESULT* pResult);
	afx_msg void OnSize(UINT nType, int cx, int cy);
	afx_msg void OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar);
	afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
	afx_msg void OnShowWindow(BOOL bShow, UINT nStatus);

private:
	int CalculateContentHeight() const;
	void UpdateVerticalScrollBar();
	void ScrollDialogTo(int newScrollPos);
	void RedrawStoredFrames();
	void InitializeTables();
	void SetStatusText(const CString& text);
	void LoadDetail(int runId);
	void ClearDetailImages();
	void DisplayHistoryImage(UINT controlId, const cv::Mat& frame);
	void DisplayHistoryRoiImages(int logicalRoiIndex);

	CListCtrl m_historyList;
	CListCtrl m_detailList;
	CMatStatic m_finalDepthMap;
	CMatStatic m_boardRoiMap;
	CMatStatic m_roiCropMap;
	CMatStatic m_normalRoiMap;
	CMatStatic m_histogramMap;
	CMatStatic m_profileXMap;
	CMatStatic m_profileYMap;
	cv::Mat m_lastFinalDepthFrame;
	cv::Mat m_lastBoardRoiFrame;
	cv::Mat m_lastRoiCropFrame;
	cv::Mat m_lastNormalRoiFrame;
	cv::Mat m_lastHistogramFrame;
	cv::Mat m_lastProfileXFrame;
	cv::Mat m_lastProfileYFrame;
	std::string m_lastDetailResponseUtf8;
	bool m_isRefreshing;
	int m_scrollPosY;
	int m_contentHeight;

	DECLARE_MESSAGE_MAP()
};
