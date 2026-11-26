// CalibrationCore.h: 스테레오 캘리브레이션의 데이터, 검출, 품질검사, 보정, 정렬 평가를 분리한 코어입니다.
//

#pragma once

#include <opencv2/opencv.hpp>

#include <string>
#include <vector>

using namespace cv;
using namespace std;

enum class CalibrationPatternType
{
	ChessboardSB,
	Charuco,
	SymmetricCircles,
	AsymmetricCircles
};

enum class CalibrationViewState
{
	NotDetected,
	Detected,
	Excluded,
	Used
};

enum class CalibrationSelectionStatus
{
	NotEvaluated,
	Detected,
	Used,
	RejectedPrecheck,
	RejectedMono,
	RejectedStereo,
	RejectedRectify
};

struct CalibrationBoardSpec
{
	CalibrationPatternType patternType = CalibrationPatternType::ChessboardSB;
	int cornersX = 9;
	int cornersY = 6;
	double squareSizeMm = 10.0;
	double markerSizeMm = 0.0;
	int minUsableViews = 8;
};

struct PatternDetectionResult
{
	bool found = false;
	CalibrationPatternType patternType = CalibrationPatternType::ChessboardSB;
	Size detectedPatternSize;
	vector<Point2f> orderedImagePoints;
	vector<Point3f> orderedObjectPoints;
	vector<int> orderedPointIds;
	int detectedCount = 0;
	int detectedMarkerCount = 0;
	double boardCoverageRatio = 0.0;
	double minMarginRatio = 0.0;
	double sharpness = 0.0;
	CString detectorConfigText;
	CString qualityFlags;
};

struct StereoView
{
	int sampleIndex = 0;
	CString leftPath;
	CString rightPath;
	Size imageSize;
	CalibrationViewState state = CalibrationViewState::NotDetected;
	CString stateText;
	CString metadataText;
	CString qualityFlags;
	CalibrationSelectionStatus selectionStatus = CalibrationSelectionStatus::NotEvaluated;
	CString rejectionReason;
	vector<Point3f> objectPoints;
	vector<Point2f> leftImagePoints;
	vector<Point2f> rightImagePoints;
	vector<int> pointIds;
	int commonPointCount = 0;
	int leftDetectedPointCount = 0;
	int rightDetectedPointCount = 0;
	int leftDetectedMarkerCount = 0;
	int rightDetectedMarkerCount = 0;
	double leftBoardCoverageRatio = 0.0;
	double rightBoardCoverageRatio = 0.0;
	double leftMinMarginRatio = 0.0;
	double rightMinMarginRatio = 0.0;
	double leftSharpness = 0.0;
	double rightSharpness = 0.0;
	double leftMonoError = 0.0;
	double rightMonoError = 0.0;
	double stereoError = 0.0;
	double rectifiedMeanYDiff = 0.0;
	double rectifiedMaxYDiff = 0.0;
};

struct MonoCalibrationResult
{
	bool isValid = false;
	double rms = 0.0;
	Mat cameraMatrix;
	Mat distCoeffs;
	vector<Mat> rvecs;
	vector<Mat> tvecs;
	Mat stdDeviationsIntrinsics;
	Mat stdDeviationsExtrinsics;
	Mat perViewErrors;
};

struct StereoCalibrationResult
{
	bool isValid = false;
	double rms = 0.0;
	Mat rotation;
	Mat translation;
	Mat essential;
	Mat fundamental;
	vector<Mat> rvecs;
	vector<Mat> tvecs;
	Mat perViewErrors;
};

struct RectificationResult
{
	bool isValid = false;
	Mat rectificationLeft;
	Mat rectificationRight;
	Mat projectionLeft;
	Mat projectionRight;
	Mat disparityToDepth;
	double meanYDiff = 0.0;
	double maxYDiff = 0.0;
};

struct CalibrationSessionResult
{
	bool isValid = false;
	CString sourceFolder;
	Size imageSize;
	CalibrationBoardSpec boardSpec;
	vector<StereoView> views;
	vector<int> usedViewIndices;
	vector<int> excludedViewIndices;
	MonoCalibrationResult leftMono;
	MonoCalibrationResult rightMono;
	StereoCalibrationResult stereo;
	RectificationResult rectification;
	CString reportText;
};

class PatternDetector
{
public:
	PatternDetectionResult Detect(const Mat& image, const CalibrationBoardSpec& boardSpec) const;

private:
	PatternDetectionResult DetectChessboard(const Mat& image, const CalibrationBoardSpec& boardSpec) const;
	PatternDetectionResult DetectCharucoAuto(const Mat& image, const CalibrationBoardSpec& boardSpec) const;
	PatternDetectionResult DetectCharuco(const Mat& image, const CalibrationBoardSpec& boardSpec) const;
	double MeasureSharpness(const Mat& grayImage, const Rect& boardRect) const;
};

class StereoDatasetManager
{
public:
	bool LoadAndDetect(
		const CString& folder,
		const CalibrationBoardSpec& boardSpec,
		vector<StereoView>& views,
		Size& imageSize,
		CString& reportText) const;

	bool LoadImageFile(const CString& path, Mat& image) const;
	CString BuildPairPath(const CString& folder, bool isLeft, int sampleIndex) const;

private:
	vector<Point3f> BuildObjectPoints(const Size& patternSize, double squareSizeMm) const;
	CString BuildMetadataText(const Mat& image, const CalibrationBoardSpec& boardSpec) const;
};

class ViewQualityInspector
{
public:
	void InspectBeforeCalibration(vector<StereoView>& views, const CalibrationBoardSpec& boardSpec, CString& reportText) const;
	vector<int> SelectDetectedViews(const vector<StereoView>& views) const;
	vector<int> PruneByMonoError(vector<StereoView>& views, const vector<int>& candidateIndices, const CalibrationBoardSpec& boardSpec, CString& reportText) const;
	vector<int> PruneByStereoError(vector<StereoView>& views, const vector<int>& candidateIndices, const CalibrationBoardSpec& boardSpec, CString& reportText) const;
	vector<int> PruneByRectifiedError(vector<StereoView>& views, const vector<int>& candidateIndices, const CalibrationBoardSpec& boardSpec, CString& reportText) const;

private:
	double BuildAdaptiveLimit(const vector<double>& values, double baseLimit) const;
	int GetMaxRemovalCount(int currentCandidateCount, const CalibrationBoardSpec& boardSpec) const;
	void RejectView(StereoView& view, CalibrationSelectionStatus status, LPCTSTR stateText, const CString& reason) const;
};

class MonoCalibrator
{
public:
	MonoCalibrationResult Calibrate(
		const vector<StereoView>& views,
		const vector<int>& viewIndices,
		bool useLeftCamera,
		const Size& imageSize) const;
};

class StereoCalibrator
{
public:
	StereoCalibrationResult Calibrate(
		const vector<StereoView>& views,
		const vector<int>& viewIndices,
		const Size& imageSize,
		const MonoCalibrationResult& leftMono,
		const MonoCalibrationResult& rightMono) const;
};

class RectificationManager
{
public:
	RectificationResult BuildAndEvaluate(
		vector<StereoView>& views,
		const vector<int>& usedViewIndices,
		const Size& imageSize,
		const MonoCalibrationResult& leftMono,
		const MonoCalibrationResult& rightMono,
		const StereoCalibrationResult& stereo) const;
};

class CalibrationReportWriter
{
public:
	CString BuildReport(const CalibrationSessionResult& result) const;
};

class CalibrationSession
{
public:
	bool Run(
		const CString& folder,
		const CalibrationBoardSpec& boardSpec,
		CalibrationSessionResult& result,
		CString& errorMessage) const;
};
