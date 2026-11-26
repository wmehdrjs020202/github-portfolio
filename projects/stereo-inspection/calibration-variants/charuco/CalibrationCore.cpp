// CalibrationCore.cpp: 데이터셋 구성, 패턴 검출, 품질 정제, 단안/스테레오 보정, 정렬 평가를 수행합니다.
//

#include "pch.h"
#include "CalibrationCore.h"

#include <opencv2/objdetect/aruco_board.hpp>
#include <opencv2/objdetect/charuco_detector.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace
{
	constexpr int kMaxPairIndex = 9999;
	constexpr int kStopAfterMissingPairs = 50;
	constexpr double kMonoBaseErrorLimit = 1.2;
	constexpr double kStereoBaseErrorLimit = 1.2;
	constexpr double kRectifiedBaseYDiffLimit = 0.7;
	constexpr double kRobustSigmaFactor = 2.5;
	constexpr double kMadToSigma = 1.4826;
	constexpr double kMaxPruneRatio = 0.25;
	constexpr double kMinSevereBoardCoverageRatio = 0.02;
	constexpr double kMaxSevereBoardCoverageRatio = 0.75;
	constexpr double kMinSevereMarginRatio = 0.005;
	constexpr double kMinSevereSharpness = 20.0;
	constexpr double kDefaultCharucoMarkerRatio = 0.7;

	struct CharucoPoint
	{
		int id = -1;
		Point2f imagePoint;
		Point3f objectPoint;
	};

	struct CharucoDictionaryCandidate
	{
		aruco::PredefinedDictionaryType dictionaryType;
		LPCTSTR dictionaryName = _T("");
	};

	struct CharucoDetectionAttempt
	{
		PatternDetectionResult result;
		int markerCount = 0;
		int charucoCount = 0;
		CString dictionaryName;
		bool legacyPattern = false;
	};

	void AppendReport(CString& reportText, const CString& line)
	{
		if (!reportText.IsEmpty())
		{
			reportText += _T("\r\n");
		}
		reportText += line;
	}

	double ReadPerViewError(const Mat& perViewErrors, int row)
	{
		if (perViewErrors.empty() || row < 0 || row >= perViewErrors.rows)
		{
			return 0.0;
		}

		if (perViewErrors.cols >= 2)
		{
			return max(perViewErrors.at<double>(row, 0), perViewErrors.at<double>(row, 1));
		}
		return perViewErrors.at<double>(row, 0);
	}

	CString JoinFlag(const CString& left, const CString& right)
	{
		if (left.IsEmpty())
		{
			return right;
		}
		if (right.IsEmpty())
		{
			return left;
		}

		CString joined = left;
		joined += _T(", ");
		joined += right;
		return joined;
	}

	CString GetPatternName(CalibrationPatternType patternType)
	{
		switch (patternType)
		{
		case CalibrationPatternType::ChessboardSB:
			return _T("ChessboardSB");
		case CalibrationPatternType::Charuco:
			return _T("ChArUco");
		case CalibrationPatternType::SymmetricCircles:
			return _T("SymmetricCircles");
		case CalibrationPatternType::AsymmetricCircles:
			return _T("AsymmetricCircles");
		default:
			return _T("Unknown");
		}
	}

	LPCTSTR GetSelectionStatusText(CalibrationSelectionStatus status)
	{
		switch (status)
		{
		case CalibrationSelectionStatus::Detected:
			return _T("DETECTED");
		case CalibrationSelectionStatus::Used:
			return _T("USED");
		case CalibrationSelectionStatus::RejectedPrecheck:
			return _T("REJECTED_PRECHECK");
		case CalibrationSelectionStatus::RejectedMono:
			return _T("REJECTED_MONO");
		case CalibrationSelectionStatus::RejectedStereo:
			return _T("REJECTED_STEREO");
		case CalibrationSelectionStatus::RejectedRectify:
			return _T("REJECTED_RECTIFY");
		case CalibrationSelectionStatus::NotEvaluated:
		default:
			return _T("NOT_EVALUATED");
		}
	}

	void MarkRejectedView(StereoView& view, CalibrationSelectionStatus status, const CString& reason)
	{
		view.state = CalibrationViewState::Excluded;
		view.selectionStatus = status;
		view.stateText = GetSelectionStatusText(status);
		view.rejectionReason = reason;
		view.qualityFlags = JoinFlag(view.qualityFlags, reason);
	}

	double CalculateMedian(vector<double> values)
	{
		if (values.empty())
		{
			return 0.0;
		}

		sort(values.begin(), values.end());
		const size_t center = values.size() / 2;
		if ((values.size() % 2) == 0)
		{
			return (values[center - 1] + values[center]) * 0.5;
		}
		return values[center];
	}

	double ResolveMarkerSizeMm(const CalibrationBoardSpec& boardSpec)
	{
		if (boardSpec.markerSizeMm > 0.0)
		{
			return boardSpec.markerSizeMm;
		}
		return boardSpec.squareSizeMm * kDefaultCharucoMarkerRatio;
	}

	Size GetCharucoSquareCount(const CalibrationBoardSpec& boardSpec)
	{
		// UI의 X/Y는 실제 검출되는 내부 코너 수입니다. ChArUco 보드는 그보다 사각형이 한 칸씩 더 많습니다.
		return Size(boardSpec.cornersX + 1, boardSpec.cornersY + 1);
	}

	CString BuildCharucoConfigText(const CString& dictionaryName, bool legacyPattern, int markerCount, int charucoCount)
	{
		CString text;
		text.Format(
			_T("검출 설정: %s, legacy=%s, inverted=true, markers=%d, charuco=%d"),
			dictionaryName.GetString(),
			legacyPattern ? _T("true") : _T("false"),
			markerCount,
			charucoCount);
		return text;
	}

	bool IsBetterCharucoAttempt(const CharucoDetectionAttempt& candidate, const CharucoDetectionAttempt& best)
	{
		if (candidate.result.found != best.result.found)
		{
			return candidate.result.found;
		}
		if (candidate.charucoCount != best.charucoCount)
		{
			return candidate.charucoCount > best.charucoCount;
		}
		return candidate.markerCount > best.markerCount;
	}

	aruco::Dictionary BuildCharucoDictionary()
	{
		return aruco::getPredefinedDictionary(aruco::DICT_4X4_50);
	}

	bool HasBoardArea(const vector<Point3f>& objectPoints)
	{
		if (objectPoints.size() < 4)
		{
			return false;
		}

		double minX = numeric_limits<double>::max();
		double maxX = -numeric_limits<double>::max();
		double minY = numeric_limits<double>::max();
		double maxY = -numeric_limits<double>::max();
		for (const Point3f& point : objectPoints)
		{
			minX = min(minX, static_cast<double>(point.x));
			maxX = max(maxX, static_cast<double>(point.x));
			minY = min(minY, static_cast<double>(point.y));
			maxY = max(maxY, static_cast<double>(point.y));
		}

		return (maxX - minX) > 1e-6 && (maxY - minY) > 1e-6;
	}

	bool MatchCharucoStereoPoints(
		const PatternDetectionResult& leftDetection,
		const PatternDetectionResult& rightDetection,
		vector<Point3f>& objectPoints,
		vector<Point2f>& leftImagePoints,
		vector<Point2f>& rightImagePoints,
		vector<int>& pointIds)
	{
		objectPoints.clear();
		leftImagePoints.clear();
		rightImagePoints.clear();
		pointIds.clear();

		size_t leftIndex = 0;
		size_t rightIndex = 0;
		while (leftIndex < leftDetection.orderedPointIds.size() &&
			rightIndex < rightDetection.orderedPointIds.size())
		{
			const int leftId = leftDetection.orderedPointIds[leftIndex];
			const int rightId = rightDetection.orderedPointIds[rightIndex];
			if (leftId == rightId)
			{
				if (leftIndex < leftDetection.orderedObjectPoints.size() &&
					leftIndex < leftDetection.orderedImagePoints.size() &&
					rightIndex < rightDetection.orderedImagePoints.size())
				{
					objectPoints.push_back(leftDetection.orderedObjectPoints[leftIndex]);
					leftImagePoints.push_back(leftDetection.orderedImagePoints[leftIndex]);
					rightImagePoints.push_back(rightDetection.orderedImagePoints[rightIndex]);
					pointIds.push_back(leftId);
				}
				++leftIndex;
				++rightIndex;
			}
			else if (leftId < rightId)
			{
				++leftIndex;
			}
			else
			{
				++rightIndex;
			}
		}

		return pointIds.size() >= 4 && HasBoardArea(objectPoints);
	}
}

PatternDetectionResult PatternDetector::Detect(const Mat& image, const CalibrationBoardSpec& boardSpec) const
{
	switch (boardSpec.patternType)
	{
	case CalibrationPatternType::ChessboardSB:
		return DetectChessboard(image, boardSpec);
	case CalibrationPatternType::Charuco:
		return DetectCharucoAuto(image, boardSpec);
	default:
	{
		PatternDetectionResult result;
		result.patternType = boardSpec.patternType;
		result.qualityFlags = _T("현재 구현은 ChessboardSB와 ChArUco 모드만 지원합니다.");
		return result;
	}
	}
}

PatternDetectionResult PatternDetector::DetectChessboard(const Mat& image, const CalibrationBoardSpec& boardSpec) const
{
	PatternDetectionResult result;
	result.patternType = CalibrationPatternType::ChessboardSB;
	if (image.empty() || boardSpec.cornersX < 2 || boardSpec.cornersY < 2)
	{
		result.qualityFlags = _T("이미지 또는 보드 설정이 올바르지 않음");
		return result;
	}

	Mat grayImage;
	if (image.channels() == 1)
	{
		grayImage = image;
	}
	else
	{
		cvtColor(image, grayImage, COLOR_BGR2GRAY);
	}

	Mat normalizedImage;
	equalizeHist(grayImage, normalizedImage);

	const Size candidatePatterns[] = {
		Size(boardSpec.cornersX, boardSpec.cornersY),
		Size(boardSpec.cornersY, boardSpec.cornersX)
	};

	for (const Size& patternSize : candidatePatterns)
	{
		vector<Point2f> corners;

		// SB 검출은 일반 체커보드 검출보다 흐림과 조명 변화에 강해서 기본 경로로 사용합니다.
		bool found = findChessboardCornersSB(
			normalizedImage,
			patternSize,
			corners,
			CALIB_CB_NORMALIZE_IMAGE);

		// SB가 실패하면 기존 검출기를 한 번 더 시도해서 캡처 단계의 불안정한 실패를 줄입니다.
		if (!found)
		{
			corners.clear();
			found = findChessboardCorners(
				normalizedImage,
				patternSize,
				corners,
				CALIB_CB_ADAPTIVE_THRESH | CALIB_CB_NORMALIZE_IMAGE);
			if (found)
			{
				cornerSubPix(
					normalizedImage,
					corners,
					Size(11, 11),
					Size(-1, -1),
					TermCriteria(TermCriteria::EPS | TermCriteria::COUNT, 30, 0.01));
			}
		}

		if (!found)
		{
			continue;
		}

		const Rect boardRect = boundingRect(corners);
		const double imageArea = static_cast<double>(image.cols) * static_cast<double>(image.rows);
		const int minMarginPx = min(
			min(boardRect.x, image.cols - boardRect.x - boardRect.width),
			min(boardRect.y, image.rows - boardRect.y - boardRect.height));
		const double minSide = static_cast<double>(max(1, min(image.cols, image.rows)));

		result.found = true;
		result.detectedPatternSize = patternSize;
		result.orderedImagePoints = corners;
		result.detectedCount = static_cast<int>(corners.size());
		result.boardCoverageRatio = imageArea <= 0.0 ? 0.0 : static_cast<double>(boardRect.area()) / imageArea;
		result.minMarginRatio = static_cast<double>(max(0, minMarginPx)) / minSide;
		result.sharpness = MeasureSharpness(grayImage, boardRect);

		result.orderedPointIds.reserve(corners.size());
		for (int index = 0; index < static_cast<int>(corners.size()); ++index)
		{
			result.orderedPointIds.push_back(index);
		}

		if (result.boardCoverageRatio < 0.03)
		{
			result.qualityFlags = JoinFlag(result.qualityFlags, _T("보드가 너무 작음"));
		}
		else if (result.boardCoverageRatio > 0.65)
		{
			result.qualityFlags = JoinFlag(result.qualityFlags, _T("보드가 너무 큼"));
		}

		if (result.minMarginRatio < 0.02)
		{
			result.qualityFlags = JoinFlag(result.qualityFlags, _T("가장자리 여백 부족"));
		}

		if (result.sharpness < 35.0)
		{
			result.qualityFlags = JoinFlag(result.qualityFlags, _T("초점/흔들림 확인"));
		}

		return result;
	}

	result.qualityFlags = _T("코너 검출 실패");
	return result;
}

PatternDetectionResult PatternDetector::DetectCharucoAuto(const Mat& image, const CalibrationBoardSpec& boardSpec) const
{
	PatternDetectionResult result;
	result.patternType = CalibrationPatternType::Charuco;
	result.detectedPatternSize = Size(boardSpec.cornersX, boardSpec.cornersY);
	if (image.empty() || boardSpec.cornersX < 2 || boardSpec.cornersY < 2 || boardSpec.squareSizeMm <= 0.0)
	{
		result.qualityFlags = _T("이미지 또는 ChArUco 보드 설정이 올바르지 않음");
		return result;
	}

	const double markerSizeMm = ResolveMarkerSizeMm(boardSpec);
	if (markerSizeMm <= 0.0 || markerSizeMm >= boardSpec.squareSizeMm)
	{
		result.qualityFlags = _T("ChArUco 마커 한 변은 사각형 한 변보다 작아야 합니다.");
		return result;
	}

	Mat grayImage;
	if (image.channels() == 1)
	{
		grayImage = image;
	}
	else
	{
		cvtColor(image, grayImage, COLOR_BGR2GRAY);
	}

	const Size squareCount = GetCharucoSquareCount(boardSpec);
	const int markerSlots = (squareCount.width * squareCount.height + 1) / 2;
	// 여러 ArUco dictionary를 시도하고, sub-pixel 코너 보정을
	// 적용해서 코너 좌표를 더 정밀하게 잡음
	const CharucoDictionaryCandidate dictionaryCandidates[] = {
		{ aruco::DICT_4X4_50, _T("DICT_4X4_50") },
		{ aruco::DICT_4X4_100, _T("DICT_4X4_100") },
		{ aruco::DICT_4X4_250, _T("DICT_4X4_250") },
		{ aruco::DICT_4X4_1000, _T("DICT_4X4_1000") }
	};
	const bool legacyCandidates[] = { false, true };

	CharucoDetectionAttempt bestAttempt;
	bool attempted = false;
	bool hasBestAttempt = false;
	for (const CharucoDictionaryCandidate& dictionaryCandidate : dictionaryCandidates)
	{
		const aruco::Dictionary dictionary = aruco::getPredefinedDictionary(dictionaryCandidate.dictionaryType);
		if (markerSlots > dictionary.bytesList.rows)
		{
			continue;
		}

		for (const bool legacyPattern : legacyCandidates)
		{
			attempted = true;

			aruco::CharucoBoard charucoBoard(
				squareCount,
				static_cast<float>(boardSpec.squareSizeMm),
				static_cast<float>(markerSizeMm),
				dictionary);
			charucoBoard.setLegacyPattern(legacyPattern);

			aruco::DetectorParameters detectorParameters;
			detectorParameters.cornerRefinementMethod = aruco::CORNER_REFINE_SUBPIX;
			detectorParameters.detectInvertedMarker = true;

			aruco::CharucoParameters charucoParameters;
			charucoParameters.tryRefineMarkers = true;
			aruco::CharucoDetector detector(charucoBoard, charucoParameters, detectorParameters);

			Mat charucoCornersMat;
			Mat charucoIdsMat;
			vector<vector<Point2f>> markerCorners;
			Mat markerIds;
			detector.detectBoard(grayImage, charucoCornersMat, charucoIdsMat, markerCorners, markerIds);

			CharucoDetectionAttempt attempt;
			attempt.result.patternType = CalibrationPatternType::Charuco;
			attempt.result.detectedPatternSize = Size(boardSpec.cornersX, boardSpec.cornersY);
			attempt.markerCount = static_cast<int>(markerCorners.size());
			attempt.charucoCount = charucoCornersMat.empty() || charucoIdsMat.empty()
				? 0
				: static_cast<int>(min(charucoCornersMat.total(), charucoIdsMat.total()));
			attempt.dictionaryName = dictionaryCandidate.dictionaryName;
			attempt.legacyPattern = legacyPattern;

			if (attempt.charucoCount > 0)
			{
				const vector<Point3f> boardCorners = charucoBoard.getChessboardCorners();
				const Mat cornersRow = charucoCornersMat.reshape(2, 1);
				const Mat idsRow = charucoIdsMat.reshape(1, 1);

				vector<CharucoPoint> detectedPoints;
				detectedPoints.reserve(attempt.charucoCount);
				for (int index = 0; index < attempt.charucoCount; ++index)
				{
					const int id = idsRow.at<int>(0, index);
					if (id < 0 || id >= static_cast<int>(boardCorners.size()))
					{
						continue;
					}

					CharucoPoint point;
					point.id = id;
					point.imagePoint = cornersRow.at<Point2f>(0, index);
					point.objectPoint = boardCorners[id];
					detectedPoints.push_back(point);
				}

				sort(detectedPoints.begin(), detectedPoints.end(), [](const CharucoPoint& left, const CharucoPoint& right)
					{
						return left.id < right.id;
					});

				for (const CharucoPoint& point : detectedPoints)
				{
					attempt.result.orderedPointIds.push_back(point.id);
					attempt.result.orderedImagePoints.push_back(point.imagePoint);
					attempt.result.orderedObjectPoints.push_back(point.objectPoint);
				}

				attempt.result.detectedCount = static_cast<int>(attempt.result.orderedImagePoints.size());
				attempt.result.detectedMarkerCount = attempt.markerCount;
				attempt.result.detectorConfigText = BuildCharucoConfigText(
					attempt.dictionaryName,
					attempt.legacyPattern,
					attempt.markerCount,
					attempt.result.detectedCount);
				attempt.result.found = HasBoardArea(attempt.result.orderedObjectPoints);
			}

			if (!hasBestAttempt || IsBetterCharucoAttempt(attempt, bestAttempt))
			{
				bestAttempt = attempt;
				hasBestAttempt = true;
			}
		}
	}

	if (!attempted)
	{
		result.qualityFlags = _T("4x4 계열 사전으로 표현하기에는 ChArUco 마커 수가 너무 많음");
		return result;
	}

	if (!bestAttempt.result.found)
	{
		result.detectedCount = bestAttempt.charucoCount;
		result.detectedMarkerCount = bestAttempt.markerCount;
		result.detectorConfigText = BuildCharucoConfigText(
			bestAttempt.dictionaryName,
			bestAttempt.legacyPattern,
			bestAttempt.markerCount,
			bestAttempt.charucoCount);
		result.qualityFlags = _T("ChArUco 자동 탐색 실패");
		result.qualityFlags = JoinFlag(result.qualityFlags, result.detectorConfigText);
		if (bestAttempt.charucoCount > 0)
		{
			result.qualityFlags = JoinFlag(result.qualityFlags, _T("코너가 4개 미만이거나 한 줄에만 검출됨"));
		}
		return result;
	}

	result = bestAttempt.result;
	const Rect boardRect = boundingRect(result.orderedImagePoints);
	const double imageArea = static_cast<double>(image.cols) * static_cast<double>(image.rows);
	const int minMarginPx = min(
		min(boardRect.x, image.cols - boardRect.x - boardRect.width),
		min(boardRect.y, image.rows - boardRect.y - boardRect.height));
	const double minSide = static_cast<double>(max(1, min(image.cols, image.rows)));
	const int expectedCornerCount = max(1, boardSpec.cornersX * boardSpec.cornersY);

	result.boardCoverageRatio = imageArea <= 0.0 ? 0.0 : static_cast<double>(boardRect.area()) / imageArea;
	result.minMarginRatio = static_cast<double>(max(0, minMarginPx)) / minSide;
	result.sharpness = MeasureSharpness(grayImage, boardRect);

	if (result.detectedCount < max(4, expectedCornerCount / 4))
	{
		result.qualityFlags = JoinFlag(result.qualityFlags, _T("ChArUco 코너 수가 적음"));
	}
	if (result.boardCoverageRatio < 0.03)
	{
		result.qualityFlags = JoinFlag(result.qualityFlags, _T("보드가 너무 작음"));
	}
	else if (result.boardCoverageRatio > 0.65)
	{
		result.qualityFlags = JoinFlag(result.qualityFlags, _T("보드가 너무 큼"));
	}
	if (result.minMarginRatio < 0.02)
	{
		result.qualityFlags = JoinFlag(result.qualityFlags, _T("가장자리 여백 부족"));
	}
	if (result.sharpness < 35.0)
	{
		result.qualityFlags = JoinFlag(result.qualityFlags, _T("초점/흔들림 확인"));
	}
	result.qualityFlags = JoinFlag(result.qualityFlags, result.detectorConfigText);
	return result;
}

PatternDetectionResult PatternDetector::DetectCharuco(const Mat& image, const CalibrationBoardSpec& boardSpec) const
{
	PatternDetectionResult result;
	result.patternType = CalibrationPatternType::Charuco;
	result.detectedPatternSize = Size(boardSpec.cornersX, boardSpec.cornersY);
	if (image.empty() || boardSpec.cornersX < 2 || boardSpec.cornersY < 2 || boardSpec.squareSizeMm <= 0.0)
	{
		result.qualityFlags = _T("이미지 또는 ChArUco 보드 설정이 올바르지 않음");
		return result;
	}

	const double markerSizeMm = ResolveMarkerSizeMm(boardSpec);
	if (markerSizeMm <= 0.0 || markerSizeMm >= boardSpec.squareSizeMm)
	{
		result.qualityFlags = _T("ChArUco 마커 한 변은 사각형 한 변보다 작아야 합니다.");
		return result;
	}

	Mat grayImage;
	if (image.channels() == 1)
	{
		grayImage = image;
	}
	else
	{
		cvtColor(image, grayImage, COLOR_BGR2GRAY);
	}

	const Size squareCount = GetCharucoSquareCount(boardSpec);
	const int markerSlots = (squareCount.width * squareCount.height + 1) / 2;
	const aruco::Dictionary dictionary = BuildCharucoDictionary();
	if (markerSlots > dictionary.bytesList.rows)
	{
		result.qualityFlags = _T("DICT_4X4_50으로 표현하기에는 ChArUco 마커 수가 너무 많음");
		return result;
	}
	// ChArUco 검출
	const aruco::CharucoBoard charucoBoard(
		squareCount,
		static_cast<float>(boardSpec.squareSizeMm),
		static_cast<float>(markerSizeMm),
		dictionary);

	aruco::DetectorParameters detectorParameters;
	detectorParameters.cornerRefinementMethod = aruco::CORNER_REFINE_SUBPIX;
	aruco::CharucoParameters charucoParameters;
	charucoParameters.tryRefineMarkers = true;
	aruco::CharucoDetector detector(charucoBoard, charucoParameters, detectorParameters);

	Mat charucoCornersMat;
	Mat charucoIdsMat;
	detector.detectBoard(grayImage, charucoCornersMat, charucoIdsMat);
	if (charucoCornersMat.empty() || charucoIdsMat.empty())
	{
		result.qualityFlags = _T("ChArUco 코너 검출 실패");
		return result;
	}

	const vector<Point3f> boardCorners = charucoBoard.getChessboardCorners();
	const int detectedCount = static_cast<int>(min(charucoCornersMat.total(), charucoIdsMat.total()));
	const Mat cornersRow = charucoCornersMat.reshape(2, 1);
	const Mat idsRow = charucoIdsMat.reshape(1, 1);

	vector<CharucoPoint> detectedPoints;
	detectedPoints.reserve(detectedCount);
	for (int index = 0; index < detectedCount; ++index)
	{
		const int id = idsRow.at<int>(0, index);
		if (id < 0 || id >= static_cast<int>(boardCorners.size()))
		{
			continue;
		}

		CharucoPoint point;
		point.id = id;
		point.imagePoint = cornersRow.at<Point2f>(0, index);
		point.objectPoint = boardCorners[id];
		detectedPoints.push_back(point);
	}

	sort(detectedPoints.begin(), detectedPoints.end(), [](const CharucoPoint& left, const CharucoPoint& right)
		{
			return left.id < right.id;
		});

	for (const CharucoPoint& point : detectedPoints)
	{
		result.orderedPointIds.push_back(point.id);
		result.orderedImagePoints.push_back(point.imagePoint);
		result.orderedObjectPoints.push_back(point.objectPoint);
	}

	if (!HasBoardArea(result.orderedObjectPoints))
	{
		result.qualityFlags = _T("ChArUco 코너가 4개 미만이거나 한 줄에만 검출됨");
		return result;
	}

	const Rect boardRect = boundingRect(result.orderedImagePoints);
	const double imageArea = static_cast<double>(image.cols) * static_cast<double>(image.rows);
	const int minMarginPx = min(
		min(boardRect.x, image.cols - boardRect.x - boardRect.width),
		min(boardRect.y, image.rows - boardRect.y - boardRect.height));
	const double minSide = static_cast<double>(max(1, min(image.cols, image.rows)));
	const int expectedCornerCount = max(1, boardSpec.cornersX * boardSpec.cornersY);

	result.found = true;
	result.detectedCount = static_cast<int>(result.orderedImagePoints.size());
	result.boardCoverageRatio = imageArea <= 0.0 ? 0.0 : static_cast<double>(boardRect.area()) / imageArea;
	result.minMarginRatio = static_cast<double>(max(0, minMarginPx)) / minSide;
	result.sharpness = MeasureSharpness(grayImage, boardRect);

	if (result.detectedCount < max(4, expectedCornerCount / 4))
	{
		result.qualityFlags = JoinFlag(result.qualityFlags, _T("ChArUco 코너 수가 적음"));
	}
	if (result.boardCoverageRatio < 0.03)
	{
		result.qualityFlags = JoinFlag(result.qualityFlags, _T("보드가 너무 작음"));
	}
	else if (result.boardCoverageRatio > 0.65)
	{
		result.qualityFlags = JoinFlag(result.qualityFlags, _T("보드가 너무 큼"));
	}
	if (result.minMarginRatio < 0.02)
	{
		result.qualityFlags = JoinFlag(result.qualityFlags, _T("가장자리 여백 부족"));
	}
	if (result.sharpness < 35.0)
	{
		result.qualityFlags = JoinFlag(result.qualityFlags, _T("초점/흔들림 확인"));
	}

	return result;
}

double PatternDetector::MeasureSharpness(const Mat& grayImage, const Rect& boardRect) const
{
	const Rect safeRect = boardRect & Rect(0, 0, grayImage.cols, grayImage.rows);
	if (safeRect.width < 3 || safeRect.height < 3)
	{
		return 0.0;
	}

	Mat laplacianImage;
	Laplacian(grayImage(safeRect), laplacianImage, CV_64F);
	Scalar meanValue;
	Scalar stddevValue;
	meanStdDev(laplacianImage, meanValue, stddevValue);
	return stddevValue[0] * stddevValue[0];
}

CString StereoDatasetManager::BuildPairPath(const CString& folder, bool isLeft, int sampleIndex) const
{
	CString path;
	path.Format(
		_T("%s\\%s_%04d.png"),
		folder.GetString(),
		isLeft ? _T("left") : _T("right"),
		sampleIndex);
	return path;
}

bool StereoDatasetManager::LoadImageFile(const CString& path, Mat& image) const
{
	CFile file;
	CFileException exception;
	if (!file.Open(path, CFile::modeRead | CFile::typeBinary, &exception))
	{
		return false;
	}

	const ULONGLONG fileSize = file.GetLength();
	if (fileSize == 0 || fileSize > numeric_limits<UINT>::max())
	{
		file.Close();
		return false;
	}

	vector<uchar> imageBuffer(static_cast<size_t>(fileSize));
	file.Read(imageBuffer.data(), static_cast<UINT>(imageBuffer.size()));
	file.Close();

	image = imdecode(imageBuffer, IMREAD_COLOR);
	return !image.empty();
}

bool StereoDatasetManager::LoadAndDetect(
	const CString& folder,
	const CalibrationBoardSpec& boardSpec,
	vector<StereoView>& views,
	Size& imageSize,
	CString& reportText) const
{
	views.clear();
	imageSize = Size();

	const DWORD attributes = ::GetFileAttributes(folder);
	if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
	{
		AppendReport(reportText, _T("이미지 폴더가 존재하지 않습니다."));
		return false;
	}

	PatternDetector detector;
	int missingPairCount = 0;
	for (int sampleIndex = 1; sampleIndex <= kMaxPairIndex; ++sampleIndex)
	{
		const CString leftPath = BuildPairPath(folder, true, sampleIndex);
		const CString rightPath = BuildPairPath(folder, false, sampleIndex);
		const bool hasLeft = ::GetFileAttributes(leftPath) != INVALID_FILE_ATTRIBUTES;
		const bool hasRight = ::GetFileAttributes(rightPath) != INVALID_FILE_ATTRIBUTES;
		if (!hasLeft && !hasRight)
		{
			++missingPairCount;
			if (!views.empty() && missingPairCount >= kStopAfterMissingPairs)
			{
				break;
			}
			continue;
		}
		missingPairCount = 0;

		StereoView view;
		view.sampleIndex = sampleIndex;
		view.leftPath = leftPath;
		view.rightPath = rightPath;

		if (!hasLeft || !hasRight)
		{
			MarkRejectedView(view, CalibrationSelectionStatus::RejectedPrecheck, _T("좌/우 이미지 쌍이 완전하지 않음"));
			views.push_back(view);
			continue;
		}

		Mat leftImage;
		Mat rightImage;
		if (!LoadImageFile(leftPath, leftImage) || !LoadImageFile(rightPath, rightImage))
		{
			MarkRejectedView(view, CalibrationSelectionStatus::RejectedPrecheck, _T("이미지 파일 로드 실패"));
			views.push_back(view);
			continue;
		}

		if (leftImage.size() != rightImage.size())
		{
			MarkRejectedView(view, CalibrationSelectionStatus::RejectedPrecheck, _T("좌/우 해상도 불일치"));
			views.push_back(view);
			continue;
		}

		if (imageSize.width == 0 || imageSize.height == 0)
		{
			imageSize = leftImage.size();
		}
		if (leftImage.size() != imageSize)
		{
			MarkRejectedView(view, CalibrationSelectionStatus::RejectedPrecheck, _T("데이터셋 내 해상도 불일치"));
			views.push_back(view);
			continue;
		}

		const PatternDetectionResult leftDetection = detector.Detect(leftImage, boardSpec);
		const PatternDetectionResult rightDetection = detector.Detect(rightImage, boardSpec);
		view.imageSize = imageSize;
		view.metadataText = BuildMetadataText(leftImage, boardSpec);
		view.qualityFlags = JoinFlag(leftDetection.qualityFlags, rightDetection.qualityFlags);
		view.leftDetectedPointCount = leftDetection.detectedCount;
		view.rightDetectedPointCount = rightDetection.detectedCount;
		view.leftDetectedMarkerCount = leftDetection.detectedMarkerCount;
		view.rightDetectedMarkerCount = rightDetection.detectedMarkerCount;
		view.leftBoardCoverageRatio = leftDetection.boardCoverageRatio;
		view.rightBoardCoverageRatio = rightDetection.boardCoverageRatio;
		view.leftMinMarginRatio = leftDetection.minMarginRatio;
		view.rightMinMarginRatio = rightDetection.minMarginRatio;
		view.leftSharpness = leftDetection.sharpness;
		view.rightSharpness = rightDetection.sharpness;

		if (!leftDetection.found || !rightDetection.found)
		{
			MarkRejectedView(view, CalibrationSelectionStatus::RejectedPrecheck, _T("좌/우 중 하나 이상 패턴 검출 실패"));
			views.push_back(view);
			continue;
		}

		if (leftDetection.detectedPatternSize != rightDetection.detectedPatternSize)
		{
			MarkRejectedView(view, CalibrationSelectionStatus::RejectedPrecheck, _T("좌/우 검출 패턴 크기 불일치"));
			views.push_back(view);
			continue;
		}

		if (boardSpec.patternType == CalibrationPatternType::Charuco)
		{
			// ChArUco는 사진마다 보이는 코너가 다를 수 있으므로 같은 ID만 골라 스테레오 대응점으로 사용합니다.
			if (!MatchCharucoStereoPoints(
				leftDetection,
				rightDetection,
				view.objectPoints,
				view.leftImagePoints,
				view.rightImagePoints,
				view.pointIds))
			{
				MarkRejectedView(view, CalibrationSelectionStatus::RejectedPrecheck, _T("좌/우 공통 ChArUco 코너 부족"));
				views.push_back(view);
				continue;
			}
		}
		else
		{
			if (leftDetection.orderedImagePoints.size() != rightDetection.orderedImagePoints.size())
			{
				MarkRejectedView(view, CalibrationSelectionStatus::RejectedPrecheck, _T("좌/우 검출 코너 개수 불일치"));
				views.push_back(view);
				continue;
			}

			view.objectPoints = BuildObjectPoints(leftDetection.detectedPatternSize, boardSpec.squareSizeMm);
			view.leftImagePoints = leftDetection.orderedImagePoints;
			view.rightImagePoints = rightDetection.orderedImagePoints;
			view.pointIds = leftDetection.orderedPointIds;
		}

		view.commonPointCount = static_cast<int>(view.leftImagePoints.size());
		view.state = CalibrationViewState::Detected;
		view.selectionStatus = CalibrationSelectionStatus::Detected;
		view.stateText = GetSelectionStatusText(view.selectionStatus);
		if (view.qualityFlags.IsEmpty())
		{
			view.qualityFlags = _T("검출 성공");
		}
		views.push_back(view);
	}

	CString line;
	line.Format(_T("Dataset Manager: 총 %d개 view를 확인했습니다."), static_cast<int>(views.size()));
	AppendReport(reportText, line);
	return !views.empty() && imageSize.width > 0 && imageSize.height > 0;
}

vector<Point3f> StereoDatasetManager::BuildObjectPoints(const Size& patternSize, double squareSizeMm) const
{
	vector<Point3f> objectPoints;
	objectPoints.reserve(patternSize.width * patternSize.height);
	for (int y = 0; y < patternSize.height; ++y)
	{
		for (int x = 0; x < patternSize.width; ++x)
		{
			objectPoints.emplace_back(
				static_cast<float>(x * squareSizeMm),
				static_cast<float>(y * squareSizeMm),
				0.0f);
		}
	}
	return objectPoints;
}

CString StereoDatasetManager::BuildMetadataText(const Mat& image, const CalibrationBoardSpec& boardSpec) const
{
	CString text;
	
	if (boardSpec.patternType == CalibrationPatternType::Charuco)
	{
		text.Format(
			_T("size=%dx%d, pattern=ChArUco(DICT_4X4_50), inner=%dx%d, square=%.3fmm, marker=%.3fmm"),
			image.cols,
			image.rows,
			boardSpec.cornersX,
			boardSpec.cornersY,
			boardSpec.squareSizeMm,
			ResolveMarkerSizeMm(boardSpec));
	}
	else
	{
		text.Format(
			_T("size=%dx%d, pattern=%s, inner=%dx%d, square=%.3fmm"),
			image.cols,
			image.rows,
			GetPatternName(boardSpec.patternType).GetString(),
			boardSpec.cornersX,
			boardSpec.cornersY,
			boardSpec.squareSizeMm);
	}
	return text;
}

void ViewQualityInspector::InspectBeforeCalibration(vector<StereoView>& views, const CalibrationBoardSpec& boardSpec, CString& reportText) const
{
	int detectedCount = 0;
	int excludedCount = 0;
	const int expectedPointCount = max(1, boardSpec.cornersX * boardSpec.cornersY);
	for (StereoView& view : views)
	{
		if (view.state != CalibrationViewState::Detected)
		{
			++excludedCount;
			continue;
		}

		const bool pointCountOk =
			!view.objectPoints.empty() &&
			view.objectPoints.size() == view.leftImagePoints.size() &&
			view.leftImagePoints.size() == view.rightImagePoints.size();
		if (!pointCountOk)
		{
			RejectView(view, CalibrationSelectionStatus::RejectedPrecheck, _T("REJECTED_PRECHECK"), _T("점 개수 검증 실패"));
			++excludedCount;
			continue;
		}

		const int expectedCorners = max(expectedPointCount, view.commonPointCount);
		const int minCharucoCommonPoints = max(12, static_cast<int>(ceil(expectedCorners * 0.35)));
		if (boardSpec.patternType == CalibrationPatternType::Charuco && view.commonPointCount < minCharucoCommonPoints)
		{
			CString reason;
			reason.Format(_T("공통 ChArUco 코너 부족 %d개 < 최소 %d개"), view.commonPointCount, minCharucoCommonPoints);
			RejectView(view, CalibrationSelectionStatus::RejectedPrecheck, _T("REJECTED_PRECHECK"), reason);
			++excludedCount;
			continue;
		}

		const double minCoverage = min(view.leftBoardCoverageRatio, view.rightBoardCoverageRatio);
		const double maxCoverage = max(view.leftBoardCoverageRatio, view.rightBoardCoverageRatio);
		if (minCoverage < kMinSevereBoardCoverageRatio)
		{
			CString reason;
			reason.Format(_T("보드가 너무 작음 coverage %.3f < %.3f"), minCoverage, kMinSevereBoardCoverageRatio);
			RejectView(view, CalibrationSelectionStatus::RejectedPrecheck, _T("REJECTED_PRECHECK"), reason);
			++excludedCount;
			continue;
		}
		if (maxCoverage > kMaxSevereBoardCoverageRatio)
		{
			CString reason;
			reason.Format(_T("보드가 너무 큼 coverage %.3f > %.3f"), maxCoverage, kMaxSevereBoardCoverageRatio);
			RejectView(view, CalibrationSelectionStatus::RejectedPrecheck, _T("REJECTED_PRECHECK"), reason);
			++excludedCount;
			continue;
		}

		const double minMargin = min(view.leftMinMarginRatio, view.rightMinMarginRatio);
		if (minMargin < kMinSevereMarginRatio)
		{
			CString reason;
			reason.Format(_T("가장자리 여백 부족 margin %.3f < %.3f"), minMargin, kMinSevereMarginRatio);
			RejectView(view, CalibrationSelectionStatus::RejectedPrecheck, _T("REJECTED_PRECHECK"), reason);
			++excludedCount;
			continue;
		}

		const double minSharpness = min(view.leftSharpness, view.rightSharpness);
		if (minSharpness > 0.0 && minSharpness < kMinSevereSharpness)
		{
			CString reason;
			reason.Format(_T("초점/흔들림 심함 sharpness %.1f < %.1f"), minSharpness, kMinSevereSharpness);
			RejectView(view, CalibrationSelectionStatus::RejectedPrecheck, _T("REJECTED_PRECHECK"), reason);
			++excludedCount;
			continue;
		}

		++detectedCount;
	}

	CString line;
	line.Format(_T("View Quality Inspector: 검출 성공 %d개, 제외 %d개"), detectedCount, excludedCount);
	AppendReport(reportText, line);
}

vector<int> ViewQualityInspector::SelectDetectedViews(const vector<StereoView>& views) const
{
	vector<int> indices;
	for (int i = 0; i < static_cast<int>(views.size()); ++i)
	{
		if (views[i].state == CalibrationViewState::Detected)
		{
			indices.push_back(i);
		}
	}
	return indices;
}

double ViewQualityInspector::BuildAdaptiveLimit(const vector<double>& values, double baseLimit) const
{
	if (values.empty())
	{
		return baseLimit;
	}

	vector<double> cleanValues;
	for (const double value : values)
	{
		if (isfinite(value) && value >= 0.0)
		{
			cleanValues.push_back(value);
		}
	}
	if (cleanValues.empty())
	{
		return baseLimit;
	}
	// Medain/MAD 기반 ourlier 제거
	const double median = CalculateMedian(cleanValues);
	vector<double> deviations;
	deviations.reserve(cleanValues.size());
	for (const double value : cleanValues)
	{
		deviations.push_back(abs(value - median));
	}

	const double robustSigma = kMadToSigma * CalculateMedian(deviations);
	return max(baseLimit, median + kRobustSigmaFactor * robustSigma);
}

int ViewQualityInspector::GetMaxRemovalCount(int currentCandidateCount, const CalibrationBoardSpec& boardSpec) const
{
	const int removableByMinimum = max(0, currentCandidateCount - boardSpec.minUsableViews);
	const int removableByRatio = max(1, static_cast<int>(ceil(currentCandidateCount * kMaxPruneRatio)));
	return min(removableByMinimum, removableByRatio);
}

void ViewQualityInspector::RejectView(StereoView& view, CalibrationSelectionStatus status, LPCTSTR stateText, const CString& reason) const
{
	view.state = CalibrationViewState::Excluded;
	view.selectionStatus = status;
	view.stateText = stateText;
	view.rejectionReason = reason;
	view.qualityFlags = JoinFlag(view.qualityFlags, reason);
}

vector<int> ViewQualityInspector::PruneByMonoError(vector<StereoView>& views, const vector<int>& candidateIndices, const CalibrationBoardSpec& boardSpec, CString& reportText) const
{
	vector<double> worstErrors;
	vector<pair<int, double>> removableViews;
	for (const int index : candidateIndices)
	{
		const double worstError = max(views[index].leftMonoError, views[index].rightMonoError);
		worstErrors.push_back(worstError);
	}
	const double limit = BuildAdaptiveLimit(worstErrors, kMonoBaseErrorLimit);
	for (const int index : candidateIndices)
	{
		const double worstError = max(views[index].leftMonoError, views[index].rightMonoError);
		if (worstError > limit)
		{
			removableViews.emplace_back(index, worstError);
		}
	}

	sort(removableViews.begin(), removableViews.end(), [](const pair<int, double>& left, const pair<int, double>& right)
	{
		return left.second > right.second;
	});

	vector<int> rejectedIndices;
	const int maxRemovalCount = GetMaxRemovalCount(static_cast<int>(candidateIndices.size()), boardSpec);
	const int removalCount = min(maxRemovalCount, static_cast<int>(removableViews.size()));
	for (int i = 0; i < removalCount; ++i)
	{
		const int index = removableViews[i].first;
		const double worstError = removableViews[i].second;
		CString reason;
		reason.Format(_T("단안 per-view 오차 %.3fpx > 기준 %.3fpx"), worstError, limit);
		RejectView(views[index], CalibrationSelectionStatus::RejectedMono, _T("REJECTED_MONO"), reason);
		rejectedIndices.push_back(index);
	}

	vector<int> keptIndices;
	for (const int index : candidateIndices)
	{
		if (find(rejectedIndices.begin(), rejectedIndices.end(), index) == rejectedIndices.end())
		{
			keptIndices.push_back(index);
		}
	}

	CString line;
	line.Format(_T("Robust Mono Pruner: 기준 %.3fpx 초과 %d개 중 %d개 제외, %d개 유지"),
		limit,
		static_cast<int>(removableViews.size()),
		removalCount,
		static_cast<int>(keptIndices.size()));
	AppendReport(reportText, line);
	return keptIndices;
}

vector<int> ViewQualityInspector::PruneByStereoError(vector<StereoView>& views, const vector<int>& candidateIndices, const CalibrationBoardSpec& boardSpec, CString& reportText) const
{
	vector<double> errors;
	vector<pair<int, double>> removableViews;
	for (const int index : candidateIndices)
	{
		errors.push_back(views[index].stereoError);
	}
	const double limit = BuildAdaptiveLimit(errors, kStereoBaseErrorLimit);
	for (const int index : candidateIndices)
	{
		if (views[index].stereoError > limit)
		{
			removableViews.emplace_back(index, views[index].stereoError);
		}
	}

	sort(removableViews.begin(), removableViews.end(), [](const pair<int, double>& left, const pair<int, double>& right)
	{
		return left.second > right.second;
	});

	vector<int> rejectedIndices;
	const int maxRemovalCount = GetMaxRemovalCount(static_cast<int>(candidateIndices.size()), boardSpec);
	const int removalCount = min(maxRemovalCount, static_cast<int>(removableViews.size()));
	for (int i = 0; i < removalCount; ++i)
	{
		const int index = removableViews[i].first;
		const double stereoError = removableViews[i].second;
		CString reason;
		reason.Format(_T("스테레오 per-view 오차 %.3fpx > 기준 %.3fpx"), stereoError, limit);
		RejectView(views[index], CalibrationSelectionStatus::RejectedStereo, _T("REJECTED_STEREO"), reason);
		rejectedIndices.push_back(index);
	}

	vector<int> keptIndices;
	for (const int index : candidateIndices)
	{
		if (find(rejectedIndices.begin(), rejectedIndices.end(), index) == rejectedIndices.end())
		{
			keptIndices.push_back(index);
		}
	}

	CString line;
	line.Format(_T("Robust Stereo Pruner: 기준 %.3fpx 초과 %d개 중 %d개 제외, %d개 유지"),
		limit,
		static_cast<int>(removableViews.size()),
		removalCount,
		static_cast<int>(keptIndices.size()));
	AppendReport(reportText, line);
	return keptIndices;
}

vector<int> ViewQualityInspector::PruneByRectifiedError(vector<StereoView>& views, const vector<int>& candidateIndices, const CalibrationBoardSpec& boardSpec, CString& reportText) const
{
	vector<double> errors;
	vector<pair<int, double>> removableViews;
	for (const int index : candidateIndices)
	{
		errors.push_back(views[index].rectifiedMeanYDiff);
	}
	const double limit = BuildAdaptiveLimit(errors, kRectifiedBaseYDiffLimit);
	for (const int index : candidateIndices)
	{
		if (views[index].rectifiedMeanYDiff > limit)
		{
			removableViews.emplace_back(index, views[index].rectifiedMeanYDiff);
		}
	}

	sort(removableViews.begin(), removableViews.end(), [](const pair<int, double>& left, const pair<int, double>& right)
	{
		return left.second > right.second;
	});

	vector<int> rejectedIndices;
	const int maxRemovalCount = GetMaxRemovalCount(static_cast<int>(candidateIndices.size()), boardSpec);
	const int removalCount = min(maxRemovalCount, static_cast<int>(removableViews.size()));
	for (int i = 0; i < removalCount; ++i)
	{
		const int index = removableViews[i].first;
		const double meanYDiff = removableViews[i].second;
		CString reason;
		reason.Format(_T("정렬 mean Y diff %.3fpx > 기준 %.3fpx"), meanYDiff, limit);
		RejectView(views[index], CalibrationSelectionStatus::RejectedRectify, _T("REJECTED_RECTIFY"), reason);
		rejectedIndices.push_back(index);
	}

	vector<int> keptIndices;
	for (const int index : candidateIndices)
	{
		if (find(rejectedIndices.begin(), rejectedIndices.end(), index) == rejectedIndices.end())
		{
			keptIndices.push_back(index);
		}
	}

	CString line;
	line.Format(_T("Rectification Pruner: mean Y 기준 %.3fpx 초과 %d개 중 %d개 제외, %d개 유지"),
		limit,
		static_cast<int>(removableViews.size()),
		removalCount,
		static_cast<int>(keptIndices.size()));
	AppendReport(reportText, line);
	return keptIndices;
}

MonoCalibrationResult MonoCalibrator::Calibrate(
	const vector<StereoView>& views,
	const vector<int>& viewIndices,
	bool useLeftCamera,
	const Size& imageSize) const
{
	MonoCalibrationResult result;
	vector<vector<Point3f>> objectPoints;
	vector<vector<Point2f>> imagePoints;
	for (const int index : viewIndices)
	{
		objectPoints.push_back(views[index].objectPoints);
		imagePoints.push_back(useLeftCamera ? views[index].leftImagePoints : views[index].rightImagePoints);
	}

	if (objectPoints.empty())
	{
		return result;
	}
	// 단안 캘리브레이션
	result.cameraMatrix = initCameraMatrix2D(objectPoints, imagePoints, imageSize, 0.0);
	result.distCoeffs = Mat::zeros(5, 1, CV_64F);
	const int flags = CALIB_USE_INTRINSIC_GUESS | CALIB_ZERO_TANGENT_DIST | CALIB_FIX_K3;
	result.rms = calibrateCamera(
		objectPoints,
		imagePoints,
		imageSize,
		result.cameraMatrix,
		result.distCoeffs,
		result.rvecs,
		result.tvecs,
		result.stdDeviationsIntrinsics,
		result.stdDeviationsExtrinsics,
		result.perViewErrors,
		flags,
		TermCriteria(TermCriteria::COUNT | TermCriteria::EPS, 100, 1e-6));
	result.isValid = true;
	return result;
}

StereoCalibrationResult StereoCalibrator::Calibrate(
	const vector<StereoView>& views,
	const vector<int>& viewIndices,
	const Size& imageSize,
	const MonoCalibrationResult& leftMono,
	const MonoCalibrationResult& rightMono) const
{
	StereoCalibrationResult result;
	if (!leftMono.isValid || !rightMono.isValid || viewIndices.empty())
	{
		return result;
	}

	vector<vector<Point3f>> objectPoints;
	vector<vector<Point2f>> leftImagePoints;
	vector<vector<Point2f>> rightImagePoints;
	for (const int index : viewIndices)
	{
		objectPoints.push_back(views[index].objectPoints);
		leftImagePoints.push_back(views[index].leftImagePoints);
		rightImagePoints.push_back(views[index].rightImagePoints);
	}

	Mat leftCameraMatrix = leftMono.cameraMatrix.clone();
	Mat leftDistCoeffs = leftMono.distCoeffs.clone();
	Mat rightCameraMatrix = rightMono.cameraMatrix.clone();
	Mat rightDistCoeffs = rightMono.distCoeffs.clone();
	// Stereo 캘리브레이션
	result.rms = stereoCalibrate(
		objectPoints,
		leftImagePoints,
		rightImagePoints,
		leftCameraMatrix,
		leftDistCoeffs,
		rightCameraMatrix,
		rightDistCoeffs,
		imageSize,
		result.rotation,
		result.translation,
		result.essential,
		result.fundamental,
		result.rvecs,
		result.tvecs,
		result.perViewErrors,
		CALIB_FIX_INTRINSIC,
		TermCriteria(TermCriteria::COUNT | TermCriteria::EPS, 100, 1e-6));
	result.isValid = true;
	return result;
}

RectificationResult RectificationManager::BuildAndEvaluate(
	vector<StereoView>& views,
	const vector<int>& usedViewIndices,
	const Size& imageSize,
	const MonoCalibrationResult& leftMono,
	const MonoCalibrationResult& rightMono,
	const StereoCalibrationResult& stereo) const
{
	RectificationResult result;
	if (!leftMono.isValid || !rightMono.isValid || !stereo.isValid)
	{
		return result;
	}

	Rect validRoiLeft;
	Rect validRoiRight;
	// Stereo 정렬
	stereoRectify(
		leftMono.cameraMatrix,
		leftMono.distCoeffs,
		rightMono.cameraMatrix,
		rightMono.distCoeffs,
		imageSize,
		stereo.rotation,
		stereo.translation,
		result.rectificationLeft,
		result.rectificationRight,
		result.projectionLeft,
		result.projectionRight,
		result.disparityToDepth,
		CALIB_ZERO_DISPARITY,
		0.0,
		imageSize,
		&validRoiLeft,
		&validRoiRight);

	double totalYDiff = 0.0;
	double maxYDiff = 0.0;
	int totalPointCount = 0;
	for (const int index : usedViewIndices)
	{
		vector<Point2f> rectifiedLeftPoints;
		vector<Point2f> rectifiedRightPoints;
		undistortPoints(
			views[index].leftImagePoints,
			rectifiedLeftPoints,
			leftMono.cameraMatrix,
			leftMono.distCoeffs,
			result.rectificationLeft,
			result.projectionLeft);
		undistortPoints(
			views[index].rightImagePoints,
			rectifiedRightPoints,
			rightMono.cameraMatrix,
			rightMono.distCoeffs,
			result.rectificationRight,
			result.projectionRight);

		double viewTotalDiff = 0.0;
		double viewMaxDiff = 0.0;
		const size_t pointCount = min(rectifiedLeftPoints.size(), rectifiedRightPoints.size());
		for (size_t pointIndex = 0; pointIndex < pointCount; ++pointIndex)
		{
			// 정렬이 잘 되면 같은 3D 점의 좌/우 y 좌표 차이가 거의 0에 가까워집니다.
			const double yDiff = abs(rectifiedLeftPoints[pointIndex].y - rectifiedRightPoints[pointIndex].y);
			viewTotalDiff += yDiff;
			viewMaxDiff = max(viewMaxDiff, yDiff);
			totalYDiff += yDiff;
			maxYDiff = max(maxYDiff, yDiff);
			++totalPointCount;
		}

		views[index].rectifiedMeanYDiff = pointCount == 0 ? 0.0 : viewTotalDiff / static_cast<double>(pointCount);
		views[index].rectifiedMaxYDiff = viewMaxDiff;
	}

	result.meanYDiff = totalPointCount == 0 ? 0.0 : totalYDiff / static_cast<double>(totalPointCount);
	result.maxYDiff = maxYDiff;
	result.isValid = true;
	return result;
}

CString CalibrationReportWriter::BuildReport(const CalibrationSessionResult& result) const
{
	CString report;
	CString line;
	line.Format(_T("Source Folder: %s"), result.sourceFolder.GetString());
	AppendReport(report, line);
	line.Format(_T("Image Size: %d x %d"), result.imageSize.width, result.imageSize.height);
	AppendReport(report, line);
	if (result.boardSpec.patternType == CalibrationPatternType::Charuco)
	{
		line.Format(
			_T("Board: ChArUco DICT_4X4_50 %d x %d inner, square %.3f mm, marker %.3f mm"),
			result.boardSpec.cornersX,
			result.boardSpec.cornersY,
			result.boardSpec.squareSizeMm,
			ResolveMarkerSizeMm(result.boardSpec));
	}
	else
	{
		line.Format(
			_T("Board: %s %d x %d, square %.3f mm"),
			GetPatternName(result.boardSpec.patternType).GetString(),
			result.boardSpec.cornersX,
			result.boardSpec.cornersY,
			result.boardSpec.squareSizeMm);
	}
	AppendReport(report, line);
	line.Format(_T("Views: total %d / used %d / excluded %d"),
		static_cast<int>(result.views.size()),
		static_cast<int>(result.usedViewIndices.size()),
		static_cast<int>(result.excludedViewIndices.size()));
	AppendReport(report, line);

	int rejectedPrecheckCount = 0;
	int rejectedMonoCount = 0;
	int rejectedStereoCount = 0;
	int rejectedRectifyCount = 0;
	for (const StereoView& view : result.views)
	{
		switch (view.selectionStatus)
		{
		case CalibrationSelectionStatus::RejectedPrecheck:
			++rejectedPrecheckCount;
			break;
		case CalibrationSelectionStatus::RejectedMono:
			++rejectedMonoCount;
			break;
		case CalibrationSelectionStatus::RejectedStereo:
			++rejectedStereoCount;
			break;
		case CalibrationSelectionStatus::RejectedRectify:
			++rejectedRectifyCount;
			break;
		default:
			break;
		}
	}
	line.Format(
		_T("Selection: precheck reject %d / mono reject %d / stereo reject %d / rectify reject %d"),
		rejectedPrecheckCount,
		rejectedMonoCount,
		rejectedStereoCount,
		rejectedRectifyCount);
	AppendReport(report, line);
	line.Format(_T("Mono RMS: Left %.6f / Right %.6f"), result.leftMono.rms, result.rightMono.rms);
	AppendReport(report, line);
	line.Format(_T("Stereo RMS: %.6f"), result.stereo.rms);
	AppendReport(report, line);
	line.Format(_T("Rectified y-diff: mean %.6f px / max %.6f px"), result.rectification.meanYDiff, result.rectification.maxYDiff);
	AppendReport(report, line);
	AppendReport(report, _T("Flags: mono=USE_INTRINSIC_GUESS|ZERO_TANGENT_DIST|FIX_K3, stereo=FIX_INTRINSIC"));
	return report;
}

bool CalibrationSession::Run(
	const CString& folder,
	const CalibrationBoardSpec& boardSpec,
	CalibrationSessionResult& result,
	CString& errorMessage) const
{
	result = {};
	result.sourceFolder = folder;
	result.boardSpec = boardSpec;

	StereoDatasetManager datasetManager;
	ViewQualityInspector qualityInspector;
	MonoCalibrator monoCalibrator;
	StereoCalibrator stereoCalibrator;
	RectificationManager rectificationManager;
	CalibrationReportWriter reportWriter;

	try
	{
		if (!datasetManager.LoadAndDetect(folder, boardSpec, result.views, result.imageSize, result.reportText))
		{
			errorMessage = _T("이미지 로드 또는 패턴 검출 준비에 실패했습니다.");
			return false;
		}

		qualityInspector.InspectBeforeCalibration(result.views, boardSpec, result.reportText);
		vector<int> validIndices = qualityInspector.SelectDetectedViews(result.views);
		if (static_cast<int>(validIndices.size()) < boardSpec.minUsableViews)
		{
			errorMessage.Format(
				_T("유효 view가 부족합니다. 최소 %d개 필요, 현재 %d개"),
				boardSpec.minUsableViews,
				static_cast<int>(validIndices.size()));
			return false;
		}

		auto hasEnoughViews = [&]() -> bool
		{
			if (static_cast<int>(validIndices.size()) >= boardSpec.minUsableViews)
			{
				return true;
			}

			errorMessage.Format(
				_T("자동 선별 후 유효 view가 부족합니다. 최소 %d개 필요, 현재 %d개"),
				boardSpec.minUsableViews,
				static_cast<int>(validIndices.size()));
			return false;
		};

		auto calibrateMonoAndAssignErrors = [&]() -> bool
		{
			result.leftMono = monoCalibrator.Calibrate(result.views, validIndices, true, result.imageSize);
			result.rightMono = monoCalibrator.Calibrate(result.views, validIndices, false, result.imageSize);
			if (!result.leftMono.isValid || !result.rightMono.isValid)
			{
				errorMessage = _T("단안 캘리브레이션 계산에 실패했습니다.");
				return false;
			}

			for (int i = 0; i < static_cast<int>(validIndices.size()); ++i)
			{
				result.views[validIndices[i]].leftMonoError = ReadPerViewError(result.leftMono.perViewErrors, i);
				result.views[validIndices[i]].rightMonoError = ReadPerViewError(result.rightMono.perViewErrors, i);
			}
			return true;
		};

		auto calibrateStereoAndAssignErrors = [&]() -> bool
		{
			result.stereo = stereoCalibrator.Calibrate(result.views, validIndices, result.imageSize, result.leftMono, result.rightMono);
			if (!result.stereo.isValid)
			{
				errorMessage = _T("스테레오 캘리브레이션 계산에 실패했습니다.");
				return false;
			}

			for (int i = 0; i < static_cast<int>(validIndices.size()); ++i)
			{
				result.views[validIndices[i]].stereoError = ReadPerViewError(result.stereo.perViewErrors, i);
			}
			return true;
		};

		AppendReport(result.reportText, _T("자동 선별: median/MAD robust 기준으로 단계별 outlier를 제거합니다."));

		for (int pass = 0; pass < 2; ++pass)
		{
			if (!calibrateMonoAndAssignErrors())
			{
				return false;
			}

			const vector<int> refinedIndices = qualityInspector.PruneByMonoError(result.views, validIndices, boardSpec, result.reportText);
			if (refinedIndices.size() == validIndices.size())
			{
				break;
			}

			validIndices = refinedIndices;
			if (!hasEnoughViews())
			{
				return false;
			}
		}

		if (!calibrateMonoAndAssignErrors())
		{
			return false;
		}
		if (!calibrateStereoAndAssignErrors())
		{
			return false;
		}

		for (int pass = 0; pass < 2; ++pass)
		{
			const vector<int> refinedIndices = qualityInspector.PruneByStereoError(result.views, validIndices, boardSpec, result.reportText);
			if (refinedIndices.size() == validIndices.size())
			{
				break;
			}

			validIndices = refinedIndices;
			if (!hasEnoughViews())
			{
				return false;
			}
			if (!calibrateMonoAndAssignErrors())
			{
				return false;
			}
			if (!calibrateStereoAndAssignErrors())
			{
				return false;
			}
		}

		result.rectification = rectificationManager.BuildAndEvaluate(
			result.views,
			validIndices,
			result.imageSize,
			result.leftMono,
			result.rightMono,
			result.stereo);
		if (!result.rectification.isValid)
		{
			errorMessage = _T("정렬 맵 계산 또는 평가에 실패했습니다.");
			return false;
		}

		const vector<int> rectifiedRefinedIndices = qualityInspector.PruneByRectifiedError(result.views, validIndices, boardSpec, result.reportText);
		if (rectifiedRefinedIndices.size() != validIndices.size())
		{
			validIndices = rectifiedRefinedIndices;
			if (!hasEnoughViews())
			{
				return false;
			}
			if (!calibrateMonoAndAssignErrors())
			{
				return false;
			}
			if (!calibrateStereoAndAssignErrors())
			{
				return false;
			}
			result.rectification = rectificationManager.BuildAndEvaluate(
				result.views,
				validIndices,
				result.imageSize,
				result.leftMono,
				result.rightMono,
				result.stereo);
			if (!result.rectification.isValid)
			{
				errorMessage = _T("최종 정렬 맵 계산 또는 평가에 실패했습니다.");
				return false;
			}
		}

		result.usedViewIndices = validIndices;
		for (const int index : result.usedViewIndices)
		{
			result.views[index].state = CalibrationViewState::Used;
			result.views[index].selectionStatus = CalibrationSelectionStatus::Used;
			result.views[index].stateText = GetSelectionStatusText(result.views[index].selectionStatus);
		}

		for (int index = 0; index < static_cast<int>(result.views.size()); ++index)
		{
			if (find(result.usedViewIndices.begin(), result.usedViewIndices.end(), index) == result.usedViewIndices.end())
			{
				result.excludedViewIndices.push_back(index);
			}
		}

		result.isValid = true;
		AppendReport(result.reportText, reportWriter.BuildReport(result));
		return true;
	}
	catch (const Exception& e)
	{
		errorMessage = _T("캘리브레이션 계산 중 OpenCV 예외가 발생했습니다: ");
		errorMessage += CString(e.what());
		return false;
	}
}
