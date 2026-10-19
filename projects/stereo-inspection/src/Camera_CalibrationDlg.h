



#pragma once

#include <limits>
#include <string>

#include "ArduinoSerialController.h"
#include "ChildViews.h"
#include "CStereo.h"
#include "StereoMatching.h"

using namespace cv;
using namespace std;

#define MAX_CAMERA 2
#define TIMER_CAM 1


class CCameraCalibrationDlg : public CDialogEx
{

public:
	CCameraCalibrationDlg(CWnd* pParent = nullptr);	


#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_CAMERA_CALIBRATION_DIALOG };
#endif

	protected:
	virtual void DoDataExchange(CDataExchange* pDX);	



protected:
	HICON m_hIcon;
	CStereo m_stereo;
	CStereoMatching m_matcher;
	CArduinoSerialController m_arduinoSerial;
	CTabCtrl m_mainTab;
	CSliderCtrl m_ledBrightnessSlider;
	CFinalDepthView m_finalDepthView;
	CPipelineView m_pipelineView;
	CHistoryView m_historyView;
	Mat m_selectedRoiView;
	Mat m_binaryMaskView;
	Mat m_contourResultView;
	Mat m_matchingLeftView;
	Mat m_matchingRightView;
	Mat m_leftBlurView;
	Mat m_rightBlurView;
	Mat m_leftBinaryView;
	Mat m_rightBinaryView;
	Mat m_leftContourView;
	Mat m_rightContourView;
	Mat m_boardLeftView;
	Mat m_boardRightView;
	Mat m_rawDisparityView;
	Mat m_rawDepthView;
	Mat m_planeDisparityView;
	Mat m_planeDepthView;
	Mat m_gaussianDepthView;
	Mat m_bilateralDepthView;
	Mat m_roiHistogramView;
	Mat m_referenceHistogramView;
	Mat m_roiProfileView;
	Mat m_roiProfileYView;
	Mat m_heightErrorHeatmapView;
	Mat m_claheDepthView;
	Mat m_claheDifferenceView;
	Mat m_wlsDepthView;
	Mat m_claheWlsDepthView;
	Mat m_currentHeightMap32f;
	Mat m_referenceHeightMap32f;
	Mat m_referenceBoardView;
	Mat m_pendingRectifiedLeftView;
	Mat m_pendingRectifiedRightView;
	Mat m_pendingWarpedBoardLeftView;
	Mat m_pendingWarpedBoardRightView;
	Mat m_pendingBasicDepthView;
	Mat m_pendingPlaneDepthView;
	Mat m_pendingGaussianDepthView;
	Mat m_pendingBilateralDepthView;
	Mat m_pendingFinalDepthMapView;
	vector<Mat> m_pendingRoiBoardOverviewViews;
	vector<Mat> m_pendingRoiCropViews;
	vector<Mat> m_pendingRoiBaselineCropViews;
	vector<Mat> m_pendingRoiHistogramViews;
	vector<Mat> m_pendingRoiProfileXViews;
	vector<Mat> m_pendingRoiProfileYViews;
	Mat m_lastDepth3DMap32f;
	struct ComponentRoiConfig
	{
		CString componentCode;
		CString componentName;
		Rect rect;
	};
	struct ComponentMeasurement
	{
		ComponentRoiConfig roi;
		bool valid = false;
		bool tiltValid = false;
		bool planeValid = false;
		double meanHeightMm = 0.0;
		double medianHeightMm = 0.0;
		double stdHeightMm = 0.0;
		double minHeightMm = 0.0;
		double p05HeightMm = 0.0;
		double p10HeightMm = 0.0;
		double p90HeightMm = 0.0;
		double p95HeightMm = 0.0;
		double maxHeightMm = 0.0;
		double rangeHeightMm = 0.0;
		double tiltXMm = 0.0;
		double tiltYMm = 0.0;
		double tiltMagnitudeMm = 0.0;
		double planeTiltXMm = 0.0;
		double planeTiltYMm = 0.0;
		double planeTiltMagnitudeMm = 0.0;
		double planeAngleDeg = 0.0;
		double validPercent = 0.0;
		double holePercent = 100.0;
	};
	struct ComponentBaseline
	{
		ComponentRoiConfig roi;
		double meanHeightMm = 0.0;
		double medianHeightMm = 0.0;
		double stdHeightMm = 0.0;
		double madHeightMm = 0.0;
		double robustSigmaMm = 0.0;
		double maxHeightMm = 0.0;
		double validPercentMean = 0.0;
		double validPercentMad = 0.0;
		double holePercentMean = 0.0;
		double holePercentMad = 0.0;
		double tiltXMedianMm = 0.0;
		double tiltXMADMm = 0.0;
		double tiltXRobustSigmaMm = 0.0;
		double tiltYMedianMm = 0.0;
		double tiltYMADMm = 0.0;
		double tiltYRobustSigmaMm = 0.0;
		double tiltMagnitudeMedianMm = 0.0;
		double tiltMagnitudeMADMm = 0.0;
		double tiltMagnitudeRobustSigmaMm = 0.0;
		double planeTiltXMedianMm = 0.0;
		double planeTiltXMADMm = 0.0;
		double planeTiltXRobustSigmaMm = 0.0;
		double planeTiltYMedianMm = 0.0;
		double planeTiltYMADMm = 0.0;
		double planeTiltYRobustSigmaMm = 0.0;
		double planeTiltMagnitudeMedianMm = 0.0;
		double planeTiltMagnitudeMADMm = 0.0;
		double planeTiltMagnitudeRobustSigmaMm = 0.0;
		double planeAngleMedianDeg = 0.0;
		double planeAngleMADDeg = 0.0;
		double planeAngleRobustSigmaDeg = 0.0;
	};
	struct ComponentDefect
	{
		ComponentMeasurement measurement;
		CString defectType;
		CString note;
		double defectScore = 0.0;
		double thresholdMm = 0.0;
	};
	struct SampleSummaryDisplayRow
	{
		CString partName;
		CString defectStatus;
		double averageHeightMm = numeric_limits<double>::quiet_NaN();
		double maxHeightMm = numeric_limits<double>::quiet_NaN();
		double stddevMm = numeric_limits<double>::quiet_NaN();
		double baselineHeightMm = numeric_limits<double>::quiet_NaN();
		double differenceMm = numeric_limits<double>::quiet_NaN();
		double baselineValidPercent = numeric_limits<double>::quiet_NaN();
		double inspectionValidPercent = numeric_limits<double>::quiet_NaN();
		CString decisionReason;
	};
	enum class InspectionAlgorithmMode
	{
		Sgbm,
		SgmAdCensus
	};
	Rect m_boardRoiRect;
	Rect m_manualPartRoiRect;
	Rect m_pendingUploadMatchingRoi;
	Point m_manualPartRoiStart;
	Point m_manualPartRoiEnd;
	vector<Point2f> m_boardLeftQuad;
	vector<ComponentRoiConfig> m_componentRois;
	vector<vector<ComponentMeasurement>> m_normalBaselineSamples;
	vector<ComponentBaseline> m_activeBaselineRois;
	vector<SampleSummaryDisplayRow> m_lastSampleSummaryRows;
	double m_boardYAlignmentError;
	double m_boardDisparityEstimate;
	double m_pendingUploadDisparityEstimate;
	double m_pendingUploadYAlignmentError;
	double m_lastDepth3DReferenceDepthMm;
	ULONGLONG m_pendingUploadSgbmElapsedMs;
	string m_pendingMetricResultsJson;
	string m_pendingRoiResultsJson;
	string m_pendingDefectResultsJson;
	string m_pendingSampleSummaryJson;
	string m_pendingRoiDecisionDetailsJson;
	CString m_pendingUploadResultStatus;
	CString m_pendingUploadAlgorithmName;
	int m_activeBaselineId;
	int m_activeBaselineVersion;
	int m_pendingUploadBaselineId;
	int m_lastBaselineSampleRunIndex;
	bool m_hasBoardRoi;
	bool m_hasManualPartRoi;
	bool m_isSelectingManualPartRoi;
	bool m_hasPendingUpload;
	bool m_pendingUploadPlaneCorrectionApplied;
	int m_runIndex;
	int m_pendingUploadRunIndex;
	int m_scrollPosY;
	int m_contentHeight;
	int m_activeChildViewIndex;
	int m_selectedComponentRoiIndex;
	int m_selectedLogicalRoiIndex;
	InspectionAlgorithmMode m_inspectionAlgorithmMode;

	void DisplayFrame(int idx, const Mat& frame);
	bool CaptureLiveFrameForInspection(bool showMessage);
	bool PrepareBoardWarpPair(const Mat& leftFrame, const Mat& rightFrame, Mat& warpedLeft, Mat& warpedRight) const;
	bool UpdateBoardWarpViews(bool showMessage);
	void ConfigureSgbmOnlyView();
	void ConfigureGraphDescriptionLabels();
	int CalculateContentHeight() const;
	void UpdateVerticalScrollBar();
	void ScrollDialogTo(int newScrollPos);
	void InitializeResultTable();
	void InitializeRoiResultTable();
	void AppendMetricRow(const CString& methodName, const StereoMatchingMetrics& metrics);
	void AppendInspectionRoiRow(const CString& roiName, double averageHeightMm, double maxHeightMm);
	void UpdateSampleSummaryTable(const vector<ComponentMeasurement>& measurements, const vector<ComponentDefect>& defects);
	const SampleSummaryDisplayRow* GetSampleSummaryDisplayRow(int logicalRoiIndex) const;
	void UpdateDepth3DGraph(const Mat& depth32f, double referenceDepthMm);
	void DisplayFinalDepthWithManualRoi();
	void UpdateManualRoiInspectionViews();
	void UpdateManualRoiCoordinateText();
	void UpdateRoiDetailViews(const ComponentRoiConfig& roi);
	void UpdateRoiDecisionDetailTable(int roiIndex);
	void RefreshRoiOverviewDisplay();
	void ResetComponentRoisToPresetLayout();
	void ApplyPresetLayoutToActiveBaselines();
	vector<ComponentRoiConfig> GetInspectionRoisForCurrentRun() const;
	vector<ComponentMeasurement> MeasureComponentRois(const Mat& height32f, const Mat& depth32f) const;
	bool UploadRegisteredComponentRois(CString& responseText, CString& errorMessage) const;
	bool UploadNormalBaseline(CString& responseText, CString& errorMessage);
	bool LoadActiveBaselineFromFlask(CString& responseText, CString& errorMessage);
	vector<ComponentDefect> ClassifyComponentDefects(const vector<ComponentMeasurement>& measurements, const Mat& height32f) const;
	CString DetermineInspectionStatusWithDefects(const StereoMatchingMetrics& metrics, const vector<ComponentDefect>& defects) const;
	CString BuildInspectionResultDialogMessage(const CString& resultStatus, const vector<ComponentDefect>& defects) const;
	string BuildDefectResultsJson(const vector<ComponentDefect>& defects) const;
	string BuildSampleSummaryResultsJson() const;
	string BuildRoiDecisionDetailsJson() const;
	vector<vector<CString>> BuildRoiDecisionDetailRows(int logicalRoiIndex) const;
	void PreparePendingUploadDetailImages();
	void ClearPendingUploadPayload();
	void SetActiveBaselineFromSamples(const vector<vector<ComponentMeasurement>>& samples);
	bool TryConvertFinalDepthPointToImagePoint(const CPoint& screenPoint, Point& imagePoint) const;
	bool HandleManualRoiMouseAction(UINT action, const CPoint& screenPoint, bool manageCapture);
	Mat CreateManualRoiOverlay(const Mat& baseFrame) const;
	void DrawRegisteredRoiOverlay(Mat& view) const;
	void RefreshDisplayedRoiOverlays();
	void RedisplayCurrentInspectionViews();
	void UpdateUploadButtonState();
	bool InitializeChildViews();
	void LayoutChildViews();
	void ShowActiveChildView();
	void SendArduinoCommand(const char* commandText);
	void SendLedBrightness(int pwmValue);
	void UpdateLedBrightnessText(int pwmValue);
	CString GetSelectedInspectionAlgorithmName() const;
	void SyncInspectionAlgorithmRadioButtons();

	
	virtual BOOL OnInitDialog();
	virtual BOOL PreTranslateMessage(MSG* pMsg);
	afx_msg void OnSysCommand(UINT nID, LPARAM lParam);
	afx_msg void OnPaint();
	afx_msg HCURSOR OnQueryDragIcon();
	afx_msg void OnTimer(UINT_PTR nIDEvent);
	afx_msg void OnBnClickedCamStart();
	afx_msg void OnBnClickedSelectBoardRoi();
	afx_msg void OnBnClickedRunMatching();
	afx_msg void OnBnClickedUploadResult();
	afx_msg void OnBnClickedRegisterRoi();
	afx_msg void OnBnClickedCaptureBaseline();
	afx_msg void OnBnClickedLoadBaseline();
	afx_msg void OnBnClickedAlgorithmSgbm();
	afx_msg void OnBnClickedAlgorithmSgmAdvanced();
	afx_msg void OnBnClickedAutoSequence();
	afx_msg void OnBnClickedHomeSequence();
	afx_msg void OnBnClickedRoiSelect(UINT controlId);
	afx_msg void OnBnClickedShow3dWindow();
	afx_msg void OnBnClickedAutoRectify();
	afx_msg void OnBnClickedActForward();
	afx_msg void OnBnClickedActBackward();
	afx_msg void OnBnClickedStep1Forward();
	afx_msg void OnBnClickedStep1Backward();
	afx_msg void OnBnClickedStep2Forward();
	afx_msg void OnBnClickedStep2Backward();
	afx_msg LRESULT OnFinalDepthRoiMouse(WPARAM wParam, LPARAM lParam);
	afx_msg LRESULT OnRedisplayInspectionViews(WPARAM wParam, LPARAM lParam);
	afx_msg void OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar);
	afx_msg void OnHScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar);
	afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
	afx_msg void OnSize(UINT nType, int cx, int cy);
	afx_msg void OnDestroy();
	afx_msg void OnTcnSelchangeMainTab(NMHDR* pNMHDR, LRESULT* pResult);
	DECLARE_MESSAGE_MAP()
};

