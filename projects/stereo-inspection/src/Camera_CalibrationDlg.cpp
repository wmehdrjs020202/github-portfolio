



#include "pch.h"
#include "framework.h"
#include "Camera_Calibration.h"
#include "Camera_CalibrationDlg.h"
#include "afxdialogex.h"

#include <opencv2/aruco/charuco.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cfloat>
#include <iomanip>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include <winhttp.h>

#pragma comment(lib, "winhttp.lib")

using namespace cv;
using namespace std;

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace
{
	const Size kWarpedBoardSize(640, 360);
	const Size kGraphViewSize(640, 360);
	const double kHistogramToleranceMm = 1.0;
	const Size kCharucoBoardSize(7, 10);
	const float kCharucoSquareLengthMm = 10.0f;
	const float kCharucoMarkerLengthMm = 7.0f;
	const int kMinimumSharedCharucoCorners = 12;
	const double kAcceptedMeanYErrorPx = 0.7;
	const double kAcceptedMaxYErrorPx = 2.0;
	const double kRequiredYErrorImproveRatio = 0.5;
	const double kAllowedSmallYErrorWorseningPx = 0.1;
	
	const Scalar kGraphBlack(0, 0, 0);
	const Scalar kGraphRed(0, 0, 220);
	const Scalar kGraphBlue(220, 0, 0);
	const Scalar kGraphGrid(225, 225, 225);
	const Scalar kGraphPanelBorder(0, 0, 0);

	struct DisparitySearchRange
	{
		int minDisparity = 0;
		int numDisparities = 0;
	};

	struct InspectionRoi
	{
		const wchar_t* tableName;
		const char* drawName;
		Rect rect;
	};

	struct BoardPlaneModel
	{
		double a = 0.0;
		double b = 0.0;
		double c = 0.0;
	};

	struct BoardDetectionDebugViews
	{
		Mat blurredView;
		Mat binaryView;
		Mat contourView;
	};

	struct RoiHeightStats
	{
		bool valid = false;
		double averageHeightMm = 0.0;
		double maxHeightMm = 0.0;
		double medianHeightMm = 0.0;
	};

	struct ManualRoiHeightStats
	{
		bool valid = false;
		int totalPixels = 0;
		int validPixels = 0;
		double validPercent = 0.0;
		double holePercent = 100.0;
		double averageHeightMm = 0.0;
		double medianHeightMm = 0.0;
		double maxHeightMm = 0.0;
		double minHeightMm = 0.0;
		double p05HeightMm = 0.0;
		double p10HeightMm = 0.0;
		double p90HeightMm = 0.0;
		double p95HeightMm = 0.0;
		double stddevHeightMm = 0.0;
		double rangeHeightMm = 0.0;
	};

	struct RoiTiltStats
	{
		bool valid = false;
		double tiltXMm = 0.0;
		double tiltYMm = 0.0;
		double tiltMagnitudeMm = 0.0;
		double leftMedianMm = 0.0;
		double rightMedianMm = 0.0;
		double topMedianMm = 0.0;
		double bottomMedianMm = 0.0;
	};

	struct RoiPlaneStats
	{
		bool valid = false;
		double tiltXMm = 0.0;
		double tiltYMm = 0.0;
		double tiltMagnitudeMm = 0.0;
		double angleDeg = 0.0;
	};

	struct RoiThresholdAreaStats
	{
		double pixelPercent = 0.0;
		double largestConnectedPercent = 0.0;
	};

	enum class ComponentClass
	{
		General,
		Relay,
		Pin,
		Diode,
		DiodePin,
		Terminal,
		TiltCheck
	};

	struct ComponentDecisionThresholds
	{
		double minimumHeightThresholdMm = 0.35;
		double damageDropMm = 0.45;
		double damageAreaPercent = 15.0;
		double damageConnectedPercent = 5.0;
		double damageRelativeDropRatio = 0.35;
		double liftHeightMm = 0.40;
		double liftAreaPercent = 15.0;
		double missingRelativeDropRatio = 0.60;
		double missingAreaPercent = 45.0;
		double minimumTiltThresholdMm = 0.30;
		double minimumPlaneTiltThresholdMm = 0.30;
		double minimumPlaneAngleThresholdDeg = 2.0;
		bool tiltSensitive = true;
	};

	struct UploadMetricResult
	{
		CString methodName;
		StereoMatchingMetrics metrics;
	};

	struct UploadRoiResult
	{
		CString partName;
		StereoMatchingMetrics metrics;
		double averageHeightMm = numeric_limits<double>::quiet_NaN();
		double medianHeightMm = numeric_limits<double>::quiet_NaN();
		double stddevHeightMm = numeric_limits<double>::quiet_NaN();
		double maxHeightMm = numeric_limits<double>::quiet_NaN();
	};

	struct MultipartField
	{
		string name;
		string valueUtf8;
	};

	struct MultipartFile
	{
		string fieldName;
		string fileName;
		string contentType;
		vector<BYTE> bytes;
	};

	struct CharucoPoseResult
	{
		bool valid = false;
		vector<Point2f> corners;
		vector<int> ids;
		Mat rvec;
		Mat tvec;
		Mat rotation;
	};

	struct CharucoYErrorResult
	{
		bool valid = false;
		int commonCornerCount = 0;
		double meanErrorPx = 0.0;
		double maxErrorPx = 0.0;
	};

	
	
	const bool kUsePresetInspectionRois = true;
	const vector<InspectionRoi> kInspectionRois =
	{
		{ L"스위치", "switch", Rect(14, 25, 87, 41) },
		{ L"터미널 블록 1", "terminal_block_1", Rect(29, 147, 57, 156) },
		{ L"릴레이 1", "relay_1", Rect(111, 174, 204, 60) },
		{ L"릴레이 2", "relay_2", Rect(349, 243, 207, 63) },
		{ L"터미널 블록2", "terminal_block_2", Rect(576, 146, 51, 154) },
		{ L"다이오드", "diode", Rect(515, 66, 47, 19) },
		{ L"기울기 검사", "tilt_check", Rect(115, 245, 202, 62) },
		{ L"핀1", "pin_1", Rect(258, 86, 38, 44) },
		{ L"릴레이 3", "relay_3", Rect(352, 182, 203, 56) },
		{ L"다이오드 핀", "diode_pin", Rect(444, 70, 51, 15) },
		{ L"핀2", "pin_2", Rect(195, 93, 33, 43) },
		{ L"핀3", "pin_3", Rect(564, 94, 37, 30) }
	};

	const wchar_t* kInspectionUploadApiUrl = L"http://127.0.0.1:5000/api/inspection";
	const wchar_t* kComponentRoiApiUrl = L"http://127.0.0.1:5000/api/component-rois";
	const wchar_t* kBaselineApiUrl = L"http://127.0.0.1:5000/api/baseline";
	const wchar_t* kActiveBaselineApiUrl = L"http://127.0.0.1:5000/api/baseline/active?board_name=Arduino%204%EC%B1%84%EB%84%90%20relay%20shiled";
	const wchar_t* kDefaultBoardName = L"Arduino 4채널 relay shiled";
	const wchar_t* kDefaultAlgorithmName = L"stereo vision";
	const int kRequiredNormalBaselineSamples = 5;
	const double kMinimumHeightThresholdMm = 0.35;
	const double kMinimumTiltThresholdMm = 0.30;
	const double kMissingHeightDropMm = 0.8;
	const double kDefaultDamageDropMm = 0.45;
	const double kDefaultDamageAreaPercent = 15.0;
	const double kDefaultDamageConnectedPercent = 5.0;
	const double kDefaultDamageRelativeDropRatio = 0.35;
	const double kDefaultLiftHeightMm = 0.40;
	const double kDefaultLiftAreaPercent = 15.0;
	const double kDefaultMissingRelativeDropRatio = 0.60;
	const double kDefaultMissingAreaPercent = 45.0;
	const double kMinimumPlaneTiltThresholdMm = 0.30;
	const double kMinimumPlaneAngleThresholdDeg = 2.0;
	const int kInspectionDialogMaxRows = 8;
	constexpr int kLogicalRoiCount = 12;
	const int kLogicalRoiToStoredIndex[kLogicalRoiCount] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
	const UINT kRoiSelectButtonIds[kLogicalRoiCount] =
	{
		IDC_ROI_SELECT_1,
		IDC_ROI_SELECT_2,
		IDC_ROI_SELECT_3,
		IDC_ROI_SELECT_4,
		IDC_ROI_SELECT_5,
		IDC_ROI_SELECT_6,
		IDC_ROI_SELECT_7,
		IDC_ROI_SELECT_8,
		IDC_ROI_SELECT_9,
		IDC_ROI_SELECT_10,
		IDC_ROI_SELECT_11,
		IDC_ROI_SELECT_12
	};
	constexpr DWORD kAutoSequenceSettleMs = 700;
	constexpr UINT WM_REDISPLAY_INSPECTION_VIEWS = WM_APP + 121;

	string CStringToUtf8(const CString& text);

	Mat MakeGrayForCharuco(const Mat& frame)
	{
		if (frame.empty())
		{
			return Mat();
		}

		Mat gray;
		if (frame.channels() == 1)
		{
			gray = frame.clone();
		}
		else
		{
			cvtColor(frame, gray, COLOR_BGR2GRAY);
		}
		return gray;
	}

	bool DetectCharucoPose(const Mat& rawFrame, const Mat& cameraMatrix, const Mat& distortion, CharucoPoseResult& result)
	{
		result = CharucoPoseResult();

		const Mat gray = MakeGrayForCharuco(rawFrame);
		if (gray.empty() || cameraMatrix.empty() || distortion.empty())
		{
			return false;
		}

		
		
		aruco::Dictionary dictionary = aruco::getPredefinedDictionary(aruco::DICT_4X4_50);
		aruco::CharucoBoard board(kCharucoBoardSize, kCharucoSquareLengthMm, kCharucoMarkerLengthMm, dictionary);
		aruco::CharucoDetector detector(board);

		Mat charucoCorners;
		Mat charucoIds;
		detector.detectBoard(gray, charucoCorners, charucoIds);
		if (charucoCorners.empty() || charucoIds.empty() ||
			static_cast<int>(charucoIds.total()) < kMinimumSharedCharucoCorners)
		{
			return false;
		}

		Mat objectPoints;
		Mat imagePoints;
		board.matchImagePoints(charucoCorners, charucoIds, objectPoints, imagePoints);
		if (objectPoints.empty() || imagePoints.empty() ||
			static_cast<int>(objectPoints.total()) < 4 ||
			static_cast<int>(imagePoints.total()) < 4)
		{
			return false;
		}

		Mat cameraMatrix64;
		Mat distortion64;
		cameraMatrix.convertTo(cameraMatrix64, CV_64F);
		distortion.convertTo(distortion64, CV_64F);

		if (!solvePnP(objectPoints, imagePoints, cameraMatrix64, distortion64, result.rvec, result.tvec, false, SOLVEPNP_ITERATIVE))
		{
			return false;
		}

		Rodrigues(result.rvec, result.rotation);
		const int cornerCount = static_cast<int>(charucoIds.total());
		result.corners.reserve(cornerCount);
		result.ids.reserve(cornerCount);
		for (int i = 0; i < cornerCount; ++i)
		{
			result.ids.push_back(charucoIds.at<int>(i));
			result.corners.push_back(charucoCorners.at<Point2f>(i));
		}

		result.valid = true;
		return true;
	}

	bool ComputeRectifiedCharucoYError(
		const CharucoPoseResult& leftPose,
		const CharucoPoseResult& rightPose,
		const Mat& leftCameraMatrix,
		const Mat& leftDistortion,
		const Mat& rightCameraMatrix,
		const Mat& rightDistortion,
		const Mat& rotation,
		const Mat& translation,
		Size imageSize,
		CharucoYErrorResult& result)
	{
		result = CharucoYErrorResult();
		if (!leftPose.valid || !rightPose.valid ||
			leftCameraMatrix.empty() || leftDistortion.empty() ||
			rightCameraMatrix.empty() || rightDistortion.empty() ||
			rotation.empty() || translation.empty() ||
			imageSize.width <= 0 || imageSize.height <= 0)
		{
			return false;
		}

		map<int, Point2f> leftById;
		for (size_t i = 0; i < leftPose.ids.size() && i < leftPose.corners.size(); ++i)
		{
			leftById[leftPose.ids[i]] = leftPose.corners[i];
		}

		vector<Point2f> leftPoints;
		vector<Point2f> rightPoints;
		for (size_t i = 0; i < rightPose.ids.size() && i < rightPose.corners.size(); ++i)
		{
			const auto found = leftById.find(rightPose.ids[i]);
			if (found != leftById.end())
			{
				leftPoints.push_back(found->second);
				rightPoints.push_back(rightPose.corners[i]);
			}
		}

		if (static_cast<int>(leftPoints.size()) < kMinimumSharedCharucoCorners)
		{
			return false;
		}

		Mat rotation64;
		if (rotation.rows == 3 && rotation.cols == 1)
		{
			Mat rotationVector64;
			rotation.convertTo(rotationVector64, CV_64F);
			Rodrigues(rotationVector64, rotation64);
		}
		else
		{
			rotation.convertTo(rotation64, CV_64F);
		}

		Mat translation64;
		translation.reshape(1, 3).convertTo(translation64, CV_64F);

		Mat leftCameraMatrix64;
		Mat rightCameraMatrix64;
		Mat leftDistortion64;
		Mat rightDistortion64;
		leftCameraMatrix.convertTo(leftCameraMatrix64, CV_64F);
		rightCameraMatrix.convertTo(rightCameraMatrix64, CV_64F);
		leftDistortion.convertTo(leftDistortion64, CV_64F);
		rightDistortion.convertTo(rightDistortion64, CV_64F);

		Mat R1, R2, P1, P2, Q;
		stereoRectify(
			leftCameraMatrix64, leftDistortion64,
			rightCameraMatrix64, rightDistortion64,
			imageSize, rotation64, translation64,
			R1, R2, P1, P2, Q,
			CALIB_ZERO_DISPARITY,
			0.0,
			imageSize);

		vector<Point2f> rectifiedLeftPoints;
		vector<Point2f> rectifiedRightPoints;
		undistortPoints(leftPoints, rectifiedLeftPoints, leftCameraMatrix64, leftDistortion64, R1, P1);
		undistortPoints(rightPoints, rectifiedRightPoints, rightCameraMatrix64, rightDistortion64, R2, P2);

		double sumError = 0.0;
		double maxError = 0.0;
		for (size_t i = 0; i < rectifiedLeftPoints.size() && i < rectifiedRightPoints.size(); ++i)
		{
			const double error = abs(rectifiedLeftPoints[i].y - rectifiedRightPoints[i].y);
			sumError += error;
			maxError = max(maxError, error);
		}

		result.valid = !rectifiedLeftPoints.empty();
		result.commonCornerCount = static_cast<int>(rectifiedLeftPoints.size());
		result.meanErrorPx = result.valid ? sumError / static_cast<double>(rectifiedLeftPoints.size()) : 0.0;
		result.maxErrorPx = maxError;
		return result.valid;
	}

	bool EstimateStereoExtrinsicsFromCharuco(
		const CharucoPoseResult& leftPose,
		const CharucoPoseResult& rightPose,
		const Mat& originalTranslation,
		Mat& rotation,
		Mat& translation)
	{
		if (!leftPose.valid || !rightPose.valid ||
			leftPose.rotation.empty() || rightPose.rotation.empty() ||
			leftPose.tvec.empty() || rightPose.tvec.empty())
		{
			return false;
		}

		Mat leftRotation64;
		Mat rightRotation64;
		Mat leftT64;
		Mat rightT64;
		leftPose.rotation.convertTo(leftRotation64, CV_64F);
		rightPose.rotation.convertTo(rightRotation64, CV_64F);
		leftPose.tvec.reshape(1, 3).convertTo(leftT64, CV_64F);
		rightPose.tvec.reshape(1, 3).convertTo(rightT64, CV_64F);

		rotation = rightRotation64 * leftRotation64.t();
		translation = rightT64 - rotation * leftT64;

		
		if (!originalTranslation.empty())
		{
			Mat originalT64;
			originalTranslation.reshape(1, 3).convertTo(originalT64, CV_64F);
			const double originalBaseline = norm(originalT64);
			const double candidateBaseline = norm(translation);
			if (originalBaseline <= 0.0 || candidateBaseline <= 0.0)
			{
				return false;
			}
			translation *= originalBaseline / candidateBaseline;
		}

		return !rotation.empty() && !translation.empty();
	}

	string CStringToUtf8(const CString& text)
	{
#ifdef UNICODE
		const wchar_t* wideText = text.GetString();
		const int requiredBytes = WideCharToMultiByte(
			CP_UTF8,
			0,
			wideText,
			-1,
			nullptr,
			0,
			nullptr,
			nullptr);
		if (requiredBytes <= 1)
		{
			return string();
		}

		string utf8Text(static_cast<size_t>(requiredBytes - 1), '\0');
		WideCharToMultiByte(
			CP_UTF8,
			0,
			wideText,
			-1,
			&utf8Text[0],
			requiredBytes,
			nullptr,
			nullptr);
		return utf8Text;
#else
		const char* ansiText = text.GetString();
		const int wideLength = MultiByteToWideChar(CP_ACP, 0, ansiText, -1, nullptr, 0);
		if (wideLength <= 1)
		{
			return string();
		}

		vector<wchar_t> wideText(static_cast<size_t>(wideLength), L'\0');
		MultiByteToWideChar(CP_ACP, 0, ansiText, -1, wideText.data(), wideLength);

		const int requiredBytes = WideCharToMultiByte(CP_UTF8, 0, wideText.data(), -1, nullptr, 0, nullptr, nullptr);
		if (requiredBytes <= 1)
		{
			return string();
		}

		string utf8Text(static_cast<size_t>(requiredBytes - 1), '\0');
		WideCharToMultiByte(CP_UTF8, 0, wideText.data(), -1, &utf8Text[0], requiredBytes, nullptr, nullptr);
		return utf8Text;
#endif
	}

	CString Utf8ToCString(const string& text)
	{
		if (text.empty())
		{
			return CString();
		}

		const int wideLength = MultiByteToWideChar(
			CP_UTF8,
			0,
			text.data(),
			static_cast<int>(text.size()),
			nullptr,
			0);
		if (wideLength <= 0)
		{
			return CString(text.c_str());
		}

		vector<wchar_t> wideText(static_cast<size_t>(wideLength + 1), L'\0');
		MultiByteToWideChar(
			CP_UTF8,
			0,
			text.data(),
			static_cast<int>(text.size()),
			wideText.data(),
			wideLength);

		return CString(wideText.data());
	}

	void AppendAscii(vector<BYTE>& body, const string& text)
	{
		body.insert(body.end(), text.begin(), text.end());
	}

	void AppendBinary(vector<BYTE>& body, const vector<BYTE>& bytes)
	{
		body.insert(body.end(), bytes.begin(), bytes.end());
	}

	string EscapeJsonString(const string& value)
	{
		ostringstream escaped;
		for (const unsigned char ch : value)
		{
			switch (ch)
			{
			case '\"':
				escaped << "\\\"";
				break;
			case '\\':
				escaped << "\\\\";
				break;
			case '\b':
				escaped << "\\b";
				break;
			case '\f':
				escaped << "\\f";
				break;
			case '\n':
				escaped << "\\n";
				break;
			case '\r':
				escaped << "\\r";
				break;
			case '\t':
				escaped << "\\t";
				break;
			default:
				if (ch < 0x20)
				{
					escaped << "\\u"
						<< hex << setw(4) << setfill('0') << static_cast<int>(ch)
						<< dec << setfill(' ');
				}
				else
				{
					escaped << static_cast<char>(ch);
				}
				break;
			}
		}

		return escaped.str();
	}

	string UnescapeJsonString(const string& value)
	{
		string result;
		result.reserve(value.size());
		for (size_t i = 0; i < value.size(); ++i)
		{
			if (value[i] == '\\' && i + 1 < value.size())
			{
				const char next = value[++i];
				switch (next)
				{
				case 'n':
					result.push_back('\n');
					break;
				case 'r':
					result.push_back('\r');
					break;
				case 't':
					result.push_back('\t');
					break;
				default:
					result.push_back(next);
					break;
				}
			}
			else
			{
				result.push_back(value[i]);
			}
		}
		return result;
	}

	string ExtractJsonValue(const string& objectJson, const string& fieldName)
	{
		const string key = "\"" + fieldName + "\"";
		size_t pos = objectJson.find(key);
		if (pos == string::npos)
		{
			return string();
		}

		pos = objectJson.find(':', pos + key.size());
		if (pos == string::npos)
		{
			return string();
		}
		++pos;

		while (pos < objectJson.size() && isspace(static_cast<unsigned char>(objectJson[pos])))
		{
			++pos;
		}
		if (pos >= objectJson.size())
		{
			return string();
		}

		if (objectJson[pos] == '"')
		{
			++pos;
			string value;
			bool escaped = false;
			for (; pos < objectJson.size(); ++pos)
			{
				const char ch = objectJson[pos];
				if (escaped)
				{
					value.push_back('\\');
					value.push_back(ch);
					escaped = false;
				}
				else if (ch == '\\')
				{
					escaped = true;
				}
				else if (ch == '"')
				{
					break;
				}
				else
				{
					value.push_back(ch);
				}
			}
			return UnescapeJsonString(value);
		}

		const size_t valueStart = pos;
		while (pos < objectJson.size() &&
			objectJson[pos] != ',' &&
			objectJson[pos] != '}' &&
			objectJson[pos] != '\r' &&
			objectJson[pos] != '\n')
		{
			++pos;
		}

		string value = objectJson.substr(valueStart, pos - valueStart);
		while (!value.empty() && isspace(static_cast<unsigned char>(value.back())))
		{
			value.pop_back();
		}
		return value;
	}

	vector<string> ExtractJsonObjects(const string& json, const string& arrayKey)
	{
		vector<string> objects;
		const string key = "\"" + arrayKey + "\"";
		size_t pos = json.find(key);
		if (pos == string::npos)
		{
			return objects;
		}

		pos = json.find('[', pos);
		if (pos == string::npos)
		{
			return objects;
		}

		bool inString = false;
		bool escaped = false;
		int objectDepth = 0;
		size_t objectStart = string::npos;
		for (size_t i = pos + 1; i < json.size(); ++i)
		{
			const char ch = json[i];
			if (inString)
			{
				if (escaped)
				{
					escaped = false;
				}
				else if (ch == '\\')
				{
					escaped = true;
				}
				else if (ch == '"')
				{
					inString = false;
				}
				continue;
			}

			if (ch == '"')
			{
				inString = true;
				continue;
			}
			if (ch == '{')
			{
				if (objectDepth == 0)
				{
					objectStart = i;
				}
				++objectDepth;
			}
			else if (ch == '}')
			{
				--objectDepth;
				if (objectDepth == 0 && objectStart != string::npos)
				{
					objects.push_back(json.substr(objectStart, i - objectStart + 1));
					objectStart = string::npos;
				}
			}
			else if (ch == ']' && objectDepth == 0)
			{
				break;
			}
		}
		return objects;
	}

	int ExtractJsonInt(const string& objectJson, const string& fieldName)
	{
		const string value = ExtractJsonValue(objectJson, fieldName);
		if (value.empty() || value == "null")
		{
			return 0;
		}
		return atoi(value.c_str());
	}

	double ExtractJsonDouble(const string& objectJson, const string& fieldName)
	{
		const string value = ExtractJsonValue(objectJson, fieldName);
		if (value.empty() || value == "null")
		{
			return numeric_limits<double>::quiet_NaN();
		}
		return atof(value.c_str());
	}

	void AppendJsonNumberOrNull(ostringstream& json, double value, int precision = 2)
	{
		if (!isfinite(value))
		{
			json << "null";
			return;
		}

		json << fixed << setprecision(precision) << value;
	}

	string BuildMetricResultsJson(const vector<UploadMetricResult>& results)
	{
		ostringstream json;
		json << "[";
		for (size_t i = 0; i < results.size(); ++i)
		{
			if (i > 0)
			{
				json << ",";
			}

			const UploadMetricResult& result = results[i];
			json << "{";
			json << "\"method_name\":\"" << EscapeJsonString(CStringToUtf8(result.methodName)) << "\",";
			json << "\"valid_percent\":";
			AppendJsonNumberOrNull(json, result.metrics.validPercent);
			json << ",\"hole_percent\":";
			AppendJsonNumberOrNull(json, result.metrics.holePercent);
			json << ",\"lr_fail_percent\":";
			AppendJsonNumberOrNull(json, result.metrics.lrFailPercent);
			json << "}";
		}
		json << "]";
		return json.str();
	}

	string BuildRoiResultsJson(const vector<UploadRoiResult>& results)
	{
		ostringstream json;
		json << "[";
		for (size_t i = 0; i < results.size(); ++i)
		{
			if (i > 0)
			{
				json << ",";
			}

			const UploadRoiResult& result = results[i];
			json << "{";
			json << "\"part_name\":\"" << EscapeJsonString(CStringToUtf8(result.partName)) << "\",";
			json << "\"avg_height_mm\":";
			AppendJsonNumberOrNull(json, result.averageHeightMm);
			json << ",\"median_height_mm\":";
			AppendJsonNumberOrNull(json, result.medianHeightMm);
			json << ",\"std_height_mm\":";
			AppendJsonNumberOrNull(json, result.stddevHeightMm);
			json << ",\"max_height_mm\":";
			AppendJsonNumberOrNull(json, result.maxHeightMm);
			json << ",\"valid_percent\":";
			AppendJsonNumberOrNull(json, result.metrics.validPercent);
			json << ",\"hole_percent\":";
			AppendJsonNumberOrNull(json, result.metrics.holePercent);
			json << "}";
		}
		json << "]";
		return json.str();
	}

	CString BuildWinHttpErrorMessage(const CString& actionText, DWORD errorCode)
	{
		CString errorText;
		errorText.Format(_T("%s 실패. WinHTTP 오류 코드: %lu"), actionText.GetString(), errorCode);
		return errorText;
	}

	bool AddPngUploadFile(
		vector<MultipartFile>& files,
		const string& fieldName,
		const string& fileName,
		const Mat& image,
		CString& errorMessage)
	{
		if (image.empty())
		{
			return true;
		}

		vector<uchar> encodedImage;
		try
		{
			if (!imencode(".png", image, encodedImage))
			{
				errorMessage.Format(_T("이미지 PNG 인코딩 실패: %S"), fileName.c_str());
				return false;
			}
		}
		catch (const Exception& ex)
		{
			errorMessage.Format(_T("이미지 PNG 인코딩 예외: %S"), ex.what());
			return false;
		}

		MultipartFile file;
		file.fieldName = fieldName;
		file.fileName = fileName;
		file.contentType = "image/png";
		file.bytes.assign(encodedImage.begin(), encodedImage.end());
		files.push_back(file);
		return true;
	}

	void BuildMultipartBody(
		const vector<MultipartField>& fields,
		const vector<MultipartFile>& files,
		const string& boundary,
		vector<BYTE>& body)
	{
		for (const MultipartField& field : fields)
		{
			AppendAscii(body, "--" + boundary + "\r\n");
			AppendAscii(body, "Content-Disposition: form-data; name=\"" + field.name + "\"\r\n\r\n");
			AppendAscii(body, field.valueUtf8);
			AppendAscii(body, "\r\n");
		}

		for (const MultipartFile& file : files)
		{
			AppendAscii(body, "--" + boundary + "\r\n");
			AppendAscii(body, "Content-Disposition: form-data; name=\"" + file.fieldName + "\"; filename=\"" + file.fileName + "\"\r\n");
			AppendAscii(body, "Content-Type: " + file.contentType + "\r\n\r\n");
			AppendBinary(body, file.bytes);
			AppendAscii(body, "\r\n");
		}

		AppendAscii(body, "--" + boundary + "--\r\n");
	}

	bool PostMultipartToFlaskApi(
		const CString& apiUrl,
		const vector<MultipartField>& fields,
		const vector<MultipartFile>& files,
		CString& responseText,
		CString& errorMessage)
	{
		URL_COMPONENTS urlComponents = {};
		urlComponents.dwStructSize = sizeof(urlComponents);
		urlComponents.dwSchemeLength = static_cast<DWORD>(-1);
		urlComponents.dwHostNameLength = static_cast<DWORD>(-1);
		urlComponents.dwUrlPathLength = static_cast<DWORD>(-1);
		urlComponents.dwExtraInfoLength = static_cast<DWORD>(-1);

		if (!WinHttpCrackUrl(apiUrl.GetString(), 0, 0, &urlComponents))
		{
			errorMessage = BuildWinHttpErrorMessage(_T("API URL 분석"), GetLastError());
			return false;
		}

		const CString hostName(urlComponents.lpszHostName, urlComponents.dwHostNameLength);
		CString requestPath(urlComponents.lpszUrlPath, urlComponents.dwUrlPathLength);
		if (urlComponents.dwExtraInfoLength > 0)
		{
			requestPath += CString(urlComponents.lpszExtraInfo, urlComponents.dwExtraInfoLength);
		}
		if (requestPath.IsEmpty())
		{
			requestPath = _T("/");
		}

		const bool useHttps = (urlComponents.nScheme == INTERNET_SCHEME_HTTPS);
		const string boundary = "----StereoInspectionBoundary" + to_string(::GetTickCount64());
		vector<BYTE> requestBody;
		BuildMultipartBody(fields, files, boundary, requestBody);

		HINTERNET session = WinHttpOpen(
			L"StereoInspectionMFC/1.0",
			WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
			WINHTTP_NO_PROXY_NAME,
			WINHTTP_NO_PROXY_BYPASS,
			0);
		if (session == nullptr)
		{
			errorMessage = BuildWinHttpErrorMessage(_T("WinHTTP 세션 생성"), GetLastError());
			return false;
		}

		bool success = false;
		HINTERNET connect = nullptr;
		HINTERNET request = nullptr;

		do
		{
			WinHttpSetTimeouts(session, 3000, 3000, 5000, 10000);

			connect = WinHttpConnect(session, hostName.GetString(), urlComponents.nPort, 0);
			if (connect == nullptr)
			{
				errorMessage = BuildWinHttpErrorMessage(_T("Flask 서버 연결"), GetLastError());
				break;
			}

			request = WinHttpOpenRequest(
				connect,
				L"POST",
				requestPath.GetString(),
				nullptr,
				WINHTTP_NO_REFERER,
				WINHTTP_DEFAULT_ACCEPT_TYPES,
				useHttps ? WINHTTP_FLAG_SECURE : 0);
			if (request == nullptr)
			{
				errorMessage = BuildWinHttpErrorMessage(_T("HTTP 요청 생성"), GetLastError());
				break;
			}

			CString headers;
			headers.Format(_T("Content-Type: multipart/form-data; boundary=%S\r\nAccept: application/json\r\n"), boundary.c_str());

			const DWORD bodySize = static_cast<DWORD>(requestBody.size());
			const BOOL sent = WinHttpSendRequest(
				request,
				headers.GetString(),
				static_cast<DWORD>(-1),
				requestBody.empty() ? WINHTTP_NO_REQUEST_DATA : requestBody.data(),
				bodySize,
				bodySize,
				0);
			if (!sent)
			{
				errorMessage = BuildWinHttpErrorMessage(_T("검사 결과 전송"), GetLastError());
				break;
			}

			if (!WinHttpReceiveResponse(request, nullptr))
			{
				errorMessage = BuildWinHttpErrorMessage(_T("Flask 응답 수신"), GetLastError());
				break;
			}

			DWORD statusCode = 0;
			DWORD statusCodeSize = sizeof(statusCode);
			WinHttpQueryHeaders(
				request,
				WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
				WINHTTP_HEADER_NAME_BY_INDEX,
				&statusCode,
				&statusCodeSize,
				WINHTTP_NO_HEADER_INDEX);

			string responseUtf8;
			DWORD availableBytes = 0;
			while (WinHttpQueryDataAvailable(request, &availableBytes) && availableBytes > 0)
			{
				vector<char> buffer(static_cast<size_t>(availableBytes) + 1, '\0');
				DWORD readBytes = 0;
				if (!WinHttpReadData(request, buffer.data(), availableBytes, &readBytes))
				{
					errorMessage = BuildWinHttpErrorMessage(_T("Flask 응답 읽기"), GetLastError());
					break;
				}
				responseUtf8.append(buffer.data(), readBytes);
			}

			responseText = Utf8ToCString(responseUtf8);
			if (statusCode < 200 || statusCode >= 300)
			{
				errorMessage.Format(_T("Flask API가 HTTP %lu를 반환했습니다.\n응답: %s"), statusCode, responseText.GetString());
				break;
			}

			success = true;
		} while (false);

		if (request != nullptr)
		{
			WinHttpCloseHandle(request);
		}
		if (connect != nullptr)
		{
			WinHttpCloseHandle(connect);
		}
		WinHttpCloseHandle(session);

		return success;
	}

	bool GetTextFromFlaskApi(
		const CString& apiUrl,
		CString& responseText,
		CString& errorMessage)
	{
		URL_COMPONENTS urlComponents = {};
		urlComponents.dwStructSize = sizeof(urlComponents);
		urlComponents.dwSchemeLength = static_cast<DWORD>(-1);
		urlComponents.dwHostNameLength = static_cast<DWORD>(-1);
		urlComponents.dwUrlPathLength = static_cast<DWORD>(-1);
		urlComponents.dwExtraInfoLength = static_cast<DWORD>(-1);

		if (!WinHttpCrackUrl(apiUrl.GetString(), 0, 0, &urlComponents))
		{
			errorMessage = BuildWinHttpErrorMessage(_T("API URL 분석"), GetLastError());
			return false;
		}

		const CString hostName(urlComponents.lpszHostName, urlComponents.dwHostNameLength);
		CString requestPath(urlComponents.lpszUrlPath, urlComponents.dwUrlPathLength);
		if (urlComponents.dwExtraInfoLength > 0)
		{
			requestPath += CString(urlComponents.lpszExtraInfo, urlComponents.dwExtraInfoLength);
		}
		if (requestPath.IsEmpty())
		{
			requestPath = _T("/");
		}

		const bool useHttps = (urlComponents.nScheme == INTERNET_SCHEME_HTTPS);
		HINTERNET session = WinHttpOpen(
			L"StereoInspectionMFC/1.0",
			WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
			WINHTTP_NO_PROXY_NAME,
			WINHTTP_NO_PROXY_BYPASS,
			0);
		if (session == nullptr)
		{
			errorMessage = BuildWinHttpErrorMessage(_T("WinHTTP 세션 생성"), GetLastError());
			return false;
		}

		bool success = false;
		HINTERNET connect = nullptr;
		HINTERNET request = nullptr;

		do
		{
			WinHttpSetTimeouts(session, 3000, 3000, 5000, 10000);

			connect = WinHttpConnect(session, hostName.GetString(), urlComponents.nPort, 0);
			if (connect == nullptr)
			{
				errorMessage = BuildWinHttpErrorMessage(_T("Flask 서버 연결"), GetLastError());
				break;
			}

			request = WinHttpOpenRequest(
				connect,
				L"GET",
				requestPath.GetString(),
				nullptr,
				WINHTTP_NO_REFERER,
				WINHTTP_DEFAULT_ACCEPT_TYPES,
				useHttps ? WINHTTP_FLAG_SECURE : 0);
			if (request == nullptr)
			{
				errorMessage = BuildWinHttpErrorMessage(_T("HTTP 요청 생성"), GetLastError());
				break;
			}

			CString headers(_T("Accept: application/json\r\n"));
			if (!WinHttpSendRequest(request, headers.GetString(), static_cast<DWORD>(-1), nullptr, 0, 0, 0))
			{
				errorMessage = BuildWinHttpErrorMessage(_T("HTTP 요청 전송"), GetLastError());
				break;
			}

			if (!WinHttpReceiveResponse(request, nullptr))
			{
				errorMessage = BuildWinHttpErrorMessage(_T("Flask 응답 수신"), GetLastError());
				break;
			}

			DWORD statusCode = 0;
			DWORD statusCodeSize = sizeof(statusCode);
			WinHttpQueryHeaders(
				request,
				WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
				WINHTTP_HEADER_NAME_BY_INDEX,
				&statusCode,
				&statusCodeSize,
				WINHTTP_NO_HEADER_INDEX);

			string responseUtf8;
			DWORD availableBytes = 0;
			while (WinHttpQueryDataAvailable(request, &availableBytes) && availableBytes > 0)
			{
				vector<char> buffer(static_cast<size_t>(availableBytes) + 1, '\0');
				DWORD readBytes = 0;
				if (!WinHttpReadData(request, buffer.data(), availableBytes, &readBytes))
				{
					errorMessage = BuildWinHttpErrorMessage(_T("Flask 응답 읽기"), GetLastError());
					break;
				}
				responseUtf8.append(buffer.data(), readBytes);
			}

			responseText = Utf8ToCString(responseUtf8);
			if (statusCode < 200 || statusCode >= 300)
			{
				errorMessage.Format(_T("Flask API가 HTTP %lu를 반환했습니다.\n응답: %s"), statusCode, responseText.GetString());
				break;
			}

			success = true;
		} while (false);

		if (request != nullptr)
		{
			WinHttpCloseHandle(request);
		}
		if (connect != nullptr)
		{
			WinHttpCloseHandle(connect);
		}
		WinHttpCloseHandle(session);

		return success;
	}

	CString DetermineInspectionStatus(const StereoMatchingMetrics& metrics)
	{
		if (metrics.validPercent >= 90.0 &&
			metrics.holePercent <= 10.0 &&
			metrics.lrFailPercent <= 15.0)
		{
			return _T("PASS");
		}

		return _T("FAIL");
	}

	bool UploadInspectionResultToFlask(
		int runIndex,
		const Rect& matchingRoi,
		double boardDisparityEstimate,
		double boardYAlignmentError,
		ULONGLONG sgbmElapsedMs,
		bool planeCorrectionApplied,
		const CString& resultStatus,
		const CString& algorithmName,
		int baselineId,
		const string& metricResultsJson,
		const string& roiResultsJson,
		const string& defectResultsJson,
		const string& sampleSummaryJson,
		const string& roiDecisionDetailsJson,
		const Mat& rectifiedLeft,
		const Mat& rectifiedRight,
		const Mat& warpedBoardLeft,
		const Mat& warpedBoardRight,
		const Mat& basicDepthView,
		const Mat& planeDepthView,
		const Mat& gaussianDepthView,
		const Mat& bilateralDepthView,
		const Mat& finalDepthMapView,
		const vector<Mat>& roiBoardOverviewViews,
		const vector<Mat>& roiCropViews,
		const vector<Mat>& roiBaselineCropViews,
		const vector<Mat>& roiHistogramViews,
		const vector<Mat>& roiProfileXViews,
		const vector<Mat>& roiProfileYViews,
		CString& responseText,
		CString& errorMessage)
	{
		if (metricResultsJson.empty())
		{
			errorMessage = _T("업로드할 알고리즘 결과가 없습니다.");
			return false;
		}

		vector<MultipartField> fields;
		fields.push_back({ "board_name", CStringToUtf8(CString(kDefaultBoardName)) });
		fields.push_back({ "algorithm_name", CStringToUtf8(algorithmName.IsEmpty() ? CString(kDefaultAlgorithmName) : algorithmName) });
		fields.push_back({ "result_status", CStringToUtf8(resultStatus) });
		fields.push_back({ "baseline_id", baselineId > 0 ? to_string(baselineId) : "" });
		fields.push_back({ "run_index", to_string(runIndex) });
		fields.push_back({ "roi_x", to_string(matchingRoi.x) });
		fields.push_back({ "roi_y", to_string(matchingRoi.y) });
		fields.push_back({ "roi_w", to_string(matchingRoi.width) });
		fields.push_back({ "roi_h", to_string(matchingRoi.height) });
		fields.push_back({ "board_disparity_estimate", to_string(boardDisparityEstimate) });
		fields.push_back({ "board_y_alignment_error", to_string(boardYAlignmentError) });
		fields.push_back({ "sgbm_elapsed_ms", to_string(sgbmElapsedMs) });
		fields.push_back({ "plane_correction_applied", planeCorrectionApplied ? "1" : "0" });
		fields.push_back({ "metrics_json", metricResultsJson });
		fields.push_back({ "roi_results_json", roiResultsJson });
		fields.push_back({ "defect_results_json", defectResultsJson });
		fields.push_back({ "sample_summary_json", sampleSummaryJson });
		fields.push_back({ "roi_decision_details_json", roiDecisionDetailsJson });

		vector<MultipartFile> files;
		const string prefix = "run_" + to_string(runIndex) + "_";
		if (!AddPngUploadFile(files, "rectified_left", prefix + "rectified_left.png", rectifiedLeft, errorMessage) ||
			!AddPngUploadFile(files, "rectified_right", prefix + "rectified_right.png", rectifiedRight, errorMessage) ||
			!AddPngUploadFile(files, "warped_board_left", prefix + "warped_board_left.png", warpedBoardLeft, errorMessage) ||
			!AddPngUploadFile(files, "warped_board_right", prefix + "warped_board_right.png", warpedBoardRight, errorMessage) ||
			!AddPngUploadFile(files, "depth_basic", prefix + "depth_basic.png", basicDepthView, errorMessage) ||
			!AddPngUploadFile(files, "depth_plane", prefix + "depth_plane.png", planeDepthView, errorMessage) ||
			!AddPngUploadFile(files, "depth_gaussian", prefix + "depth_gaussian.png", gaussianDepthView, errorMessage) ||
			!AddPngUploadFile(files, "depth_bilateral", prefix + "depth_bilateral.png", bilateralDepthView, errorMessage) ||
			!AddPngUploadFile(files, "final_depth_map", prefix + "final_depth_map.png", finalDepthMapView, errorMessage))
		{
			return false;
		}

		const auto addRoiImages = [&](const vector<Mat>& images, const string& imageType)
		{
			for (size_t i = 0; i < images.size(); ++i)
			{
				const string fieldName = "roi_" + to_string(i + 1) + "_" + imageType;
				const string fileName = prefix + fieldName + ".png";
				if (!AddPngUploadFile(files, fieldName, fileName, images[i], errorMessage))
				{
					return false;
				}
			}
			return true;
		};

		if (!addRoiImages(roiBoardOverviewViews, "board_overview") ||
			!addRoiImages(roiCropViews, "crop") ||
			!addRoiImages(roiBaselineCropViews, "normal_roi") ||
			!addRoiImages(roiHistogramViews, "histogram") ||
			!addRoiImages(roiProfileXViews, "x_profile") ||
			!addRoiImages(roiProfileYViews, "y_profile"))
		{
			return false;
		}

		return PostMultipartToFlaskApi(
			CString(kInspectionUploadApiUrl),
			fields,
			files,
			responseText,
			errorMessage);
	}

	bool UploadInspectionResultToFlask(
		int runIndex,
		const Rect& matchingRoi,
		double boardDisparityEstimate,
		double boardYAlignmentError,
		ULONGLONG sgbmElapsedMs,
		bool planeCorrectionApplied,
		const vector<UploadMetricResult>& metricResults,
		const vector<UploadRoiResult>& roiResults,
		int baselineId,
		const string& defectResultsJson,
		const Mat& rectifiedLeft,
		const Mat& rectifiedRight,
		const Mat& warpedBoardLeft,
		const Mat& warpedBoardRight,
		const Mat& basicDepthView,
		const Mat& planeDepthView,
		const Mat& gaussianDepthView,
		const Mat& bilateralDepthView,
		CString& responseText,
		CString& errorMessage)
	{
		if (metricResults.empty())
		{
			errorMessage = _T("업로드할 알고리즘 결과가 없습니다.");
			return false;
		}

		const CString resultStatus = DetermineInspectionStatus(metricResults.back().metrics);
		return UploadInspectionResultToFlask(
			runIndex,
			matchingRoi,
			boardDisparityEstimate,
			boardYAlignmentError,
			sgbmElapsedMs,
			planeCorrectionApplied,
			resultStatus,
			CString(kDefaultAlgorithmName),
			baselineId,
			BuildMetricResultsJson(metricResults),
			BuildRoiResultsJson(roiResults),
			defectResultsJson,
			string(),
			string(),
			rectifiedLeft,
			rectifiedRight,
			warpedBoardLeft,
			warpedBoardRight,
			basicDepthView,
			planeDepthView,
			gaussianDepthView,
			bilateralDepthView,
			Mat(),
			vector<Mat>(),
			vector<Mat>(),
			vector<Mat>(),
			vector<Mat>(),
			vector<Mat>(),
			vector<Mat>(),
			responseText,
			errorMessage);
	}

	Mat ConvertToGrayForBoard(const Mat& image)
	{
		if (image.empty())
		{
			return Mat();
		}

		if (image.channels() == 1)
		{
			return image.clone();
		}

		Mat gray;
		cvtColor(image, gray, COLOR_BGR2GRAY);
		return gray;
	}

	Mat ApplyClaheForStereoMatching(const Mat& image)
	{
		Mat gray = ConvertToGrayForBoard(image);
		if (gray.empty())
		{
			return Mat();
		}

		
		
		
		Ptr<CLAHE> clahe = createCLAHE(0.5, Size(8, 8));
		Mat enhanced;
		clahe->apply(gray, enhanced);
		return enhanced;
	}

	vector<Point2f> OrderQuadCorners(const vector<Point2f>& points)
	{
		vector<Point2f> ordered(4);
		double minSum = DBL_MAX;
		double maxSum = -DBL_MAX;
		double minDiff = DBL_MAX;
		double maxDiff = -DBL_MAX;

		for (const Point2f& point : points)
		{
			const double sum = point.x + point.y;
			const double diff = point.x - point.y;
			if (sum < minSum)
			{
				minSum = sum;
				ordered[0] = point;
			}
			if (sum > maxSum)
			{
				maxSum = sum;
				ordered[2] = point;
			}
			if (diff > maxDiff)
			{
				maxDiff = diff;
				ordered[1] = point;
			}
			if (diff < minDiff)
			{
				minDiff = diff;
				ordered[3] = point;
			}
		}

		return ordered;
	}

	bool FindBoardQuad(const Mat& frame, vector<Point2f>& orderedQuad, BoardDetectionDebugViews* debugViews = nullptr)
	{
		Mat gray = ConvertToGrayForBoard(frame);
		if (gray.empty())
		{
			return false;
		}

		Mat blurred;
		GaussianBlur(gray, blurred, Size(5, 5), 0.0);

		
		Mat darkMask;
		threshold(blurred, darkMask, 0.0, 255.0, THRESH_BINARY_INV | THRESH_OTSU);
		morphologyEx(darkMask, darkMask, MORPH_OPEN, getStructuringElement(MORPH_RECT, Size(3, 3)));
		
		morphologyEx(darkMask, darkMask, MORPH_CLOSE, getStructuringElement(MORPH_RECT, Size(21, 21)));
		dilate(darkMask, darkMask, getStructuringElement(MORPH_RECT, Size(11, 11)));

		if (debugViews != nullptr)
		{
			debugViews->blurredView = blurred.clone();
			debugViews->binaryView = darkMask.clone();
		}

		vector<vector<Point>> contours;
		findContours(darkMask, contours, RETR_EXTERNAL, CHAIN_APPROX_SIMPLE);

		const double imageArea = static_cast<double>(frame.cols) * static_cast<double>(frame.rows);
		const int borderMargin = max(4, min(frame.cols, frame.rows) / 150);
		const Point2f imageCenter(static_cast<float>(frame.cols) * 0.5f, static_cast<float>(frame.rows) * 0.5f);
		const double maxCenterDistance = sqrt(
			static_cast<double>(frame.cols) * static_cast<double>(frame.cols) +
			static_cast<double>(frame.rows) * static_cast<double>(frame.rows)) * 0.5;
		double bestScore = 0.0;
		vector<Point2f> bestQuad;
		int bestContourIndex = -1;

		for (int contourIndex = 0; contourIndex < static_cast<int>(contours.size()); ++contourIndex)
		{
			const vector<Point>& contour = contours[contourIndex];
			const double area = contourArea(contour);
			
			if (area < imageArea * 0.003 || area > imageArea * 0.45)
			{
				continue;
			}

			RotatedRect rect = minAreaRect(contour);
			const float longSide = max(rect.size.width, rect.size.height);
			const float shortSide = min(rect.size.width, rect.size.height);
			if (longSide <= 0.0f || shortSide <= 0.0f)
			{
				continue;
			}

			const double aspect = static_cast<double>(longSide) / static_cast<double>(shortSide);
			
			if (aspect < 1.0 || aspect > 5.5)
			{
				continue;
			}

			const Rect bounds = boundingRect(contour);
			if (bounds.width < frame.cols * 0.04 || bounds.height < frame.rows * 0.04)
			{
				continue;
			}

			
			if (bounds.x <= borderMargin ||
				bounds.y <= borderMargin ||
				bounds.x + bounds.width >= frame.cols - borderMargin ||
				bounds.y + bounds.height >= frame.rows - borderMargin)
			{
				continue;
			}

			const double rectangularity = area / max(1.0, static_cast<double>(rect.size.area()));
			const Point2f boardCenter = rect.center;
			const double centerDistance = sqrt(
				pow(static_cast<double>(boardCenter.x - imageCenter.x), 2.0) +
				pow(static_cast<double>(boardCenter.y - imageCenter.y), 2.0));
			const double centerWeight = 1.0 - min(0.7, centerDistance / max(1.0, maxCenterDistance));
			const double score = area * rectangularity * centerWeight;
			if (score <= bestScore)
			{
				continue;
			}

			Point2f corners[4];
			rect.points(corners);
			bestScore = score;
			bestQuad.assign(corners, corners + 4);
			bestContourIndex = contourIndex;
		}

		if (debugViews != nullptr)
		{
			Mat contourView;
			cvtColor(gray, contourView, COLOR_GRAY2BGR);

			for (const vector<Point>& contour : contours)
			{
				drawContours(contourView, vector<vector<Point>>{ contour }, -1, Scalar(255, 180, 0), 1, LINE_AA);
			}

			if (bestContourIndex >= 0)
			{
				drawContours(contourView, contours, bestContourIndex, Scalar(0, 255, 255), 3, LINE_AA);
			}

			if (!bestQuad.empty())
			{
				vector<Point> bestQuadPoints;
				bestQuadPoints.reserve(bestQuad.size());
				for (const Point2f& point : bestQuad)
				{
					bestQuadPoints.emplace_back(cvRound(point.x), cvRound(point.y));
				}

				polylines(contourView, vector<vector<Point>>{ bestQuadPoints }, true, Scalar(0, 255, 0), 3, LINE_AA);
			}

			debugViews->contourView = contourView;
		}

		if (bestQuad.empty())
		{
			return false;
		}

		orderedQuad = OrderQuadCorners(bestQuad);
		return true;
	}

	bool WarpBoardFromQuad(const Mat& frame, const vector<Point2f>& orderedQuad, Mat& warped)
	{
		if (frame.empty() || orderedQuad.size() != 4)
		{
			return false;
		}

		const vector<Point2f> target =
		{
			Point2f(0.0f, 0.0f),
			Point2f(static_cast<float>(kWarpedBoardSize.width - 1), 0.0f),
			Point2f(static_cast<float>(kWarpedBoardSize.width - 1), static_cast<float>(kWarpedBoardSize.height - 1)),
			Point2f(0.0f, static_cast<float>(kWarpedBoardSize.height - 1))
		};

		Mat perspective = getPerspectiveTransform(orderedQuad, target);
		warpPerspective(frame, warped, perspective, kWarpedBoardSize, INTER_LINEAR, BORDER_CONSTANT);
		return !warped.empty();
	}

	bool WarpRoiResultToBoardView(
		const Mat& roiResult,
		const vector<Point2f>& fullImageQuad,
		const Rect& roiRect,
		Mat& warped,
		int interpolation = INTER_LINEAR)
	{
		if (roiResult.empty() || fullImageQuad.size() != 4 || roiRect.width <= 0 || roiRect.height <= 0)
		{
			return false;
		}

		vector<Point2f> roiQuad;
		roiQuad.reserve(4);
		for (const Point2f& point : fullImageQuad)
		{
			roiQuad.emplace_back(
				point.x - static_cast<float>(roiRect.x),
				point.y - static_cast<float>(roiRect.y));
		}

		
		const vector<Point2f> target =
		{
			Point2f(0.0f, 0.0f),
			Point2f(static_cast<float>(kWarpedBoardSize.width - 1), 0.0f),
			Point2f(static_cast<float>(kWarpedBoardSize.width - 1), static_cast<float>(kWarpedBoardSize.height - 1)),
			Point2f(0.0f, static_cast<float>(kWarpedBoardSize.height - 1))
		};

		Mat perspective = getPerspectiveTransform(roiQuad, target);
		warpPerspective(roiResult, warped, perspective, kWarpedBoardSize, interpolation, BORDER_CONSTANT);
		return !warped.empty();
	}

	bool CollectDepthDisplayRange(const Mat& depth32f, double& lowValue, double& highValue)
	{
		vector<float> samples;
		samples.reserve(static_cast<size_t>(depth32f.rows) * static_cast<size_t>(depth32f.cols) / 2);

		for (int y = 0; y < depth32f.rows; ++y)
		{
			const float* row = depth32f.ptr<float>(y);
			for (int x = 0; x < depth32f.cols; ++x)
			{
				if (row[x] > 0.0f && isfinite(row[x]))
				{
					samples.push_back(row[x]);
				}
			}
		}

		if (samples.empty())
		{
			return false;
		}

		sort(samples.begin(), samples.end());
		const size_t lowIndex = static_cast<size_t>(0.05 * static_cast<double>(samples.size() - 1));
		const size_t highIndex = static_cast<size_t>(0.95 * static_cast<double>(samples.size() - 1));
		lowValue = samples[lowIndex];
		highValue = samples[highIndex];
		return highValue > lowValue;
	}

	Mat CreateDepthVisualizationForDisplay(const Mat& depth32f)
	{
		if (depth32f.empty())
		{
			return Mat();
		}

		double lowValue = 0.0;
		double highValue = 0.0;
		if (!CollectDepthDisplayRange(depth32f, lowValue, highValue))
		{
			return Mat(depth32f.size(), CV_8UC3, Scalar(0, 0, 0));
		}

		Mat normalized(depth32f.size(), CV_8UC1, Scalar(0));
		Mat validMask(depth32f.size(), CV_8UC1, Scalar(0));
		const double scale = 255.0 / (highValue - lowValue);

		for (int y = 0; y < depth32f.rows; ++y)
		{
			const float* depthRow = depth32f.ptr<float>(y);
			unsigned char* normalizedRow = normalized.ptr<unsigned char>(y);
			unsigned char* maskRow = validMask.ptr<unsigned char>(y);
			for (int x = 0; x < depth32f.cols; ++x)
			{
				if (depthRow[x] <= 0.0f || !isfinite(depthRow[x]))
				{
					continue;
				}

				const double inverted = (highValue - depthRow[x]) * scale;
				normalizedRow[x] = static_cast<unsigned char>(max(0.0, min(inverted, 255.0)));
				maskRow[x] = 255;
			}
		}

		Mat colorized;
		applyColorMap(normalized, colorized, COLORMAP_JET);
		colorized.setTo(Scalar(0, 0, 0), validMask == 0);
		return colorized;
	}

	Mat CreateDisparityVisualizationForDisplay(const Mat& disparity32f)
	{
		if (disparity32f.empty())
		{
			return Mat();
		}

		vector<float> samples;
		samples.reserve(static_cast<size_t>(disparity32f.rows) * static_cast<size_t>(disparity32f.cols) / 2);

		for (int y = 0; y < disparity32f.rows; ++y)
		{
			const float* row = disparity32f.ptr<float>(y);
			for (int x = 0; x < disparity32f.cols; ++x)
			{
				if (row[x] > 0.0f && isfinite(row[x]))
				{
					samples.push_back(row[x]);
				}
			}
		}

		if (samples.empty())
		{
			return Mat(disparity32f.size(), CV_8UC3, Scalar(0, 0, 0));
		}

		sort(samples.begin(), samples.end());
		const size_t lowIndex = static_cast<size_t>(0.02 * static_cast<double>(samples.size() - 1));
		const size_t highIndex = static_cast<size_t>(0.98 * static_cast<double>(samples.size() - 1));
		const double lowValue = samples[lowIndex];
		double highValue = samples[highIndex];
		if (highValue <= lowValue)
		{
			highValue = lowValue + 1.0;
		}

		Mat normalized(disparity32f.size(), CV_8UC1, Scalar(0));
		Mat validMask(disparity32f.size(), CV_8UC1, Scalar(0));
		const double scale = 255.0 / (highValue - lowValue);

		for (int y = 0; y < disparity32f.rows; ++y)
		{
			const float* disparityRow = disparity32f.ptr<float>(y);
			unsigned char* normalizedRow = normalized.ptr<unsigned char>(y);
			unsigned char* maskRow = validMask.ptr<unsigned char>(y);
			for (int x = 0; x < disparity32f.cols; ++x)
			{
				if (disparityRow[x] <= 0.0f || !isfinite(disparityRow[x]))
				{
					continue;
				}

				const double scaled = (disparityRow[x] - lowValue) * scale;
				normalizedRow[x] = static_cast<unsigned char>(max(0.0, min(scaled, 255.0)));
				maskRow[x] = 255;
			}
		}

		Mat colorized;
		applyColorMap(normalized, colorized, COLORMAP_TURBO);
		colorized.setTo(Scalar(0, 0, 0), validMask == 0);
		return colorized;
	}

	Mat MakeDepthValidMask(const Mat& depth32f)
	{
		Mat validMask(depth32f.size(), CV_8UC1, Scalar(0));
		if (depth32f.empty() || depth32f.type() != CV_32FC1)
		{
			return validMask;
		}

		for (int y = 0; y < depth32f.rows; ++y)
		{
			const float* depthRow = depth32f.ptr<float>(y);
			unsigned char* maskRow = validMask.ptr<unsigned char>(y);
			for (int x = 0; x < depth32f.cols; ++x)
			{
				if (depthRow[x] > 0.0f && isfinite(depthRow[x]))
				{
					maskRow[x] = 255;
				}
			}
		}

		return validMask;
	}

	Mat FillDepthHolesByNeighborAverage(const Mat& depth32f, int iterationCount)
	{
		if (depth32f.empty() || depth32f.type() != CV_32FC1)
		{
			return Mat();
		}

		Mat filledDepth = depth32f.clone();
		const int safeIterationCount = max(0, iterationCount);
		for (int iteration = 0; iteration < safeIterationCount; ++iteration)
		{
			Mat nextDepth = filledDepth.clone();
			for (int y = 1; y < filledDepth.rows - 1; ++y)
			{
				float* nextRow = nextDepth.ptr<float>(y);
				for (int x = 1; x < filledDepth.cols - 1; ++x)
				{
					const float currentDepth = filledDepth.at<float>(y, x);
					if (currentDepth > 0.0f && isfinite(currentDepth))
					{
						continue;
					}

					double neighborSum = 0.0;
					int neighborCount = 0;
					for (int dy = -1; dy <= 1; ++dy)
					{
						const float* neighborRow = filledDepth.ptr<float>(y + dy);
						for (int dx = -1; dx <= 1; ++dx)
						{
							if (dx == 0 && dy == 0)
							{
								continue;
							}

							const float neighborDepth = neighborRow[x + dx];
							if (neighborDepth > 0.0f && isfinite(neighborDepth))
							{
								neighborSum += neighborDepth;
								++neighborCount;
							}
						}
					}

					
					if (neighborCount >= 4)
					{
						nextRow[x] = static_cast<float>(neighborSum / static_cast<double>(neighborCount));
					}
				}
			}

			filledDepth = nextDepth;
		}

		return filledDepth;
	}

	Mat MedianSmoothDepthKeepingHoles(const Mat& depth32f)
	{
		if (depth32f.empty() || depth32f.type() != CV_32FC1)
		{
			return Mat();
		}

		Mat validMask = MakeDepthValidMask(depth32f);
		Mat preparedDepth = FillDepthHolesByNeighborAverage(depth32f, 1);
		Mat smoothedDepth;
		medianBlur(preparedDepth, smoothedDepth, 3);
		smoothedDepth.setTo(0.0f, validMask == 0);
		return smoothedDepth;
	}

	Mat GaussianSmoothDepthKeepingHoles(const Mat& depth32f)
	{
		if (depth32f.empty() || depth32f.type() != CV_32FC1)
		{
			return Mat();
		}

		Mat validMask = MakeDepthValidMask(depth32f);
		Mat preparedDepth = FillDepthHolesByNeighborAverage(depth32f, 1);
		Mat smoothedDepth;
		GaussianBlur(preparedDepth, smoothedDepth, Size(5, 5), 1.2, 1.2);
		smoothedDepth.setTo(0.0f, validMask == 0);
		return smoothedDepth;
	}

	Mat BilateralSmoothDepthKeepingHoles(const Mat& depth32f)
	{
		if (depth32f.empty() || depth32f.type() != CV_32FC1)
		{
			return Mat();
		}

		Mat validMask = MakeDepthValidMask(depth32f);
		Mat preparedDepth = FillDepthHolesByNeighborAverage(depth32f, 1);
		Mat smoothedDepth;
		bilateralFilter(preparedDepth, smoothedDepth, 5, 12.0, 5.0);
		smoothedDepth.setTo(0.0f, validMask == 0);
		return smoothedDepth;
	}

	Mat FillAndBilateralSmoothDepth(const Mat& depth32f)
	{
		if (depth32f.empty() || depth32f.type() != CV_32FC1)
		{
			return Mat();
		}

		Mat filledDepth = FillDepthHolesByNeighborAverage(depth32f, 3);
		Mat medianDepth;
		medianBlur(filledDepth, medianDepth, 3);

		Mat smoothedDepth;
		bilateralFilter(medianDepth, smoothedDepth, 5, 12.0, 5.0);
		return smoothedDepth;
	}

	bool IsInInspectionRoi(int x, int y, int inflatePixels)
	{
		if (!kUsePresetInspectionRois)
		{
			return false;
		}

		const Point point(x, y);
		const Rect imageBounds(0, 0, kWarpedBoardSize.width, kWarpedBoardSize.height);
		for (const InspectionRoi& roi : kInspectionRois)
		{
			Rect expanded(
				roi.rect.x - inflatePixels,
				roi.rect.y - inflatePixels,
				roi.rect.width + inflatePixels * 2,
				roi.rect.height + inflatePixels * 2);
			expanded = expanded & imageBounds;
			if (expanded.contains(point))
			{
				return true;
			}
		}

		return false;
	}

	double EvaluateBoardPlane(const BoardPlaneModel& plane, double x, double y)
	{   
		return plane.a * x + plane.b * y + plane.c;
	}

	bool FitBoardPlaneLeastSquares(const vector<Point3d>& samples, BoardPlaneModel& plane)
	{
		if (samples.size() < 50)
		{
			return false;
		}

		Mat aMatrix(static_cast<int>(samples.size()), 3, CV_64F);
		Mat zVector(static_cast<int>(samples.size()), 1, CV_64F);
		for (int i = 0; i < static_cast<int>(samples.size()); ++i)
		{
			aMatrix.at<double>(i, 0) = samples[i].x;
			aMatrix.at<double>(i, 1) = samples[i].y;
			aMatrix.at<double>(i, 2) = 1.0;
			zVector.at<double>(i, 0) = samples[i].z;
		}

		Mat coefficients;
		if (!solve(aMatrix, zVector, coefficients, DECOMP_SVD))
		{
			return false;
		}

		plane.a = coefficients.at<double>(0, 0);
		plane.b = coefficients.at<double>(1, 0);
		plane.c = coefficients.at<double>(2, 0);
		return true;
	}

	bool EstimateBoardPlane(const Mat& warpedDepth32f, BoardPlaneModel& plane)
	{
		if (warpedDepth32f.empty() || warpedDepth32f.type() != CV_32FC1)
		{
			return false;
		}

		vector<Point3d> samples;
		
		const int sampleStep = 4;
		const int borderMargin = 8;
		const int roiInflate = 10;
		for (int y = borderMargin; y < warpedDepth32f.rows - borderMargin; y += sampleStep)
		{
			const float* row = warpedDepth32f.ptr<float>(y);
			for (int x = borderMargin; x < warpedDepth32f.cols - borderMargin; x += sampleStep)
			{
				if (IsInInspectionRoi(x, y, roiInflate))
				{
					continue;
				}

				const float depth = row[x];
				if (depth > 0.0f && isfinite(depth))
				{
					samples.emplace_back(static_cast<double>(x), static_cast<double>(y), static_cast<double>(depth));
				}
			}
		}

		if (samples.size() < 50)
		{
			return false;
		}

		vector<Point3d> workingSamples = samples;
		for (int iteration = 0; iteration < 3; ++iteration)
		{
			BoardPlaneModel iterationPlane;
			if (!FitBoardPlaneLeastSquares(workingSamples, iterationPlane))
			{
				return false;
			}

			vector<double> residuals;
			residuals.reserve(workingSamples.size());
			for (const Point3d& sample : workingSamples)
			{
				residuals.push_back(abs(sample.z - EvaluateBoardPlane(iterationPlane, sample.x, sample.y)));
			}

			sort(residuals.begin(), residuals.end());
			const size_t thresholdIndex = static_cast<size_t>(0.70 * static_cast<double>(residuals.size() - 1));
			const double residualThreshold = max(1.0, residuals[thresholdIndex]);

			vector<Point3d> filteredSamples;
			filteredSamples.reserve(workingSamples.size());
			for (const Point3d& sample : workingSamples)
			{
				const double residual = abs(sample.z - EvaluateBoardPlane(iterationPlane, sample.x, sample.y));
				if (residual <= residualThreshold)
				{
					filteredSamples.push_back(sample);
				}
			}

			if (filteredSamples.size() < 50 || filteredSamples.size() == workingSamples.size())
			{
				plane = iterationPlane;
				return true;
			}

			workingSamples.swap(filteredSamples);
		}

		return FitBoardPlaneLeastSquares(workingSamples, plane);
	}

	bool CorrectBoardPlaneDepth(const Mat& warpedDepth32f, Mat& correctedDepth32f)
	{
		BoardPlaneModel plane;
		if (!EstimateBoardPlane(warpedDepth32f, plane))
		{
			return false;
		}

		correctedDepth32f = Mat(warpedDepth32f.size(), CV_32FC1, Scalar(0.0f));
		const double referencePlaneDepth = EvaluateBoardPlane(
			plane,
			static_cast<double>(warpedDepth32f.cols - 1) * 0.5,
			static_cast<double>(warpedDepth32f.rows - 1) * 0.5);

		for (int y = 0; y < warpedDepth32f.rows; ++y)
		{
			const float* srcRow = warpedDepth32f.ptr<float>(y);
			float* dstRow = correctedDepth32f.ptr<float>(y);
			for (int x = 0; x < warpedDepth32f.cols; ++x)
			{
				const float depth = srcRow[x];
				if (depth <= 0.0f || !isfinite(depth))
				{
					continue;
				}

				const double planeDepth = EvaluateBoardPlane(plane, static_cast<double>(x), static_cast<double>(y));
				const double planeOffset = planeDepth - referencePlaneDepth;
				dstRow[x] = static_cast<float>(depth - planeOffset);
			}
		}

		return true;
	}

	bool EstimateDisparityPlane(const Mat& warpedDisparity32f, BoardPlaneModel& plane)
	{
		if (warpedDisparity32f.empty() || warpedDisparity32f.type() != CV_32FC1)
		{
			return false;
		}

		auto collectPlaneSamples = [&](bool excludeInspectionRois, int minCellSamples, double basePercentile)
		{
			vector<Point3d> collectedSamples;
			const int cellSize = 20;
			const int borderMargin = 10;
			const int roiInflate = 8;
			for (int cellY = borderMargin; cellY < warpedDisparity32f.rows - borderMargin; cellY += cellSize)
			{
				for (int cellX = borderMargin; cellX < warpedDisparity32f.cols - borderMargin; cellX += cellSize)
				{
					vector<Point3d> cellSamples;
					const int endY = min(cellY + cellSize, warpedDisparity32f.rows - borderMargin);
					const int endX = min(cellX + cellSize, warpedDisparity32f.cols - borderMargin);
					for (int y = cellY; y < endY; y += 2)
					{
						const float* row = warpedDisparity32f.ptr<float>(y);
						for (int x = cellX; x < endX; x += 2)
						{
							if (excludeInspectionRois && IsInInspectionRoi(x, y, roiInflate))
							{
								continue;
							}

							const float disparity = row[x];
							if (disparity > 0.0f && isfinite(disparity))
							{
								cellSamples.emplace_back(static_cast<double>(x), static_cast<double>(y), static_cast<double>(disparity));
							}
						}
					}

					if (cellSamples.size() < static_cast<size_t>(minCellSamples))
					{
						continue;
					}

					
					
					sort(
						cellSamples.begin(),
						cellSamples.end(),
						[](const Point3d& lhs, const Point3d& rhs)
						{
							return lhs.z < rhs.z;
						});
					const size_t baseIndex = static_cast<size_t>(basePercentile * static_cast<double>(cellSamples.size() - 1));
					collectedSamples.push_back(cellSamples[baseIndex]);
				}
			}

			return collectedSamples;
		};

		vector<Point3d> samples = collectPlaneSamples(true, 8, 0.20);
		if (samples.size() < 30)
		{
			
			
			samples = collectPlaneSamples(false, 6, 0.20);
			if (samples.size() < 30)
			{
				return false;
			}
		}

		vector<Point3d> workingSamples = samples;
		for (int iteration = 0; iteration < 5; ++iteration)
		{
			BoardPlaneModel iterationPlane;
			if (!FitBoardPlaneLeastSquares(workingSamples, iterationPlane))
			{
				return false;
			}

			vector<double> residuals;
			residuals.reserve(workingSamples.size());
			for (const Point3d& sample : workingSamples)
			{
				residuals.push_back(abs(sample.z - EvaluateBoardPlane(iterationPlane, sample.x, sample.y)));
			}

			sort(residuals.begin(), residuals.end());
			const size_t thresholdIndex = static_cast<size_t>(0.60 * static_cast<double>(residuals.size() - 1));
			const double residualThreshold = max(0.25, residuals[thresholdIndex]);

			vector<Point3d> filteredSamples;
			filteredSamples.reserve(workingSamples.size());
			for (const Point3d& sample : workingSamples)
			{
				const double residual = abs(sample.z - EvaluateBoardPlane(iterationPlane, sample.x, sample.y));
				if (residual <= residualThreshold)
				{
					filteredSamples.push_back(sample);
				}
			}

			if (filteredSamples.size() < 30 || filteredSamples.size() == workingSamples.size())
			{
				plane = iterationPlane;
				return true;
			}

			workingSamples.swap(filteredSamples);
		}

		return FitBoardPlaneLeastSquares(workingSamples, plane);
	}

	bool BuildFlatDisparityPlaneFallback(const Mat& warpedDisparity32f, BoardPlaneModel& plane)
	{
		if (warpedDisparity32f.empty() || warpedDisparity32f.type() != CV_32FC1)
		{
			return false;
		}

		vector<float> validDisparities;
		validDisparities.reserve(static_cast<size_t>(warpedDisparity32f.rows) * static_cast<size_t>(warpedDisparity32f.cols) / 4);
		for (int y = 0; y < warpedDisparity32f.rows; ++y)
		{
			const float* row = warpedDisparity32f.ptr<float>(y);
			for (int x = 0; x < warpedDisparity32f.cols; ++x)
			{
				const float disparity = row[x];
				if (disparity > 0.0f && isfinite(disparity))
				{
					validDisparities.push_back(disparity);
				}
			}
		}

		if (validDisparities.empty())
		{
			return false;
		}

		sort(validDisparities.begin(), validDisparities.end());
		plane.a = 0.0;
		plane.b = 0.0;
		plane.c = static_cast<double>(validDisparities[validDisparities.size() / 2]);
		return plane.c > 0.0 && isfinite(plane.c);
	}

	bool CorrectBoardPlaneDisparity(const Mat& warpedDisparity32f, Mat& correctedDisparity32f)
	{
		BoardPlaneModel plane;
		if (!EstimateDisparityPlane(warpedDisparity32f, plane) &&
			!BuildFlatDisparityPlaneFallback(warpedDisparity32f, plane))
		{
			correctedDisparity32f = warpedDisparity32f.clone();
			return !correctedDisparity32f.empty();
		}

		correctedDisparity32f = Mat(warpedDisparity32f.size(), CV_32FC1, Scalar(-1.0f));
		const double referencePlaneDisparity = EvaluateBoardPlane(
			plane,
			static_cast<double>(warpedDisparity32f.cols - 1) * 0.5,
			static_cast<double>(warpedDisparity32f.rows - 1) * 0.5);
		
		for (int y = 0; y < warpedDisparity32f.rows; ++y)
		{
			const float* srcRow = warpedDisparity32f.ptr<float>(y);
			float* dstRow = correctedDisparity32f.ptr<float>(y);
			for (int x = 0; x < warpedDisparity32f.cols; ++x)
			{
				const float disparity = srcRow[x];
				if (disparity <= 0.0f || !isfinite(disparity))
				{
					continue;
				}

				const double planeDisparity = EvaluateBoardPlane(plane, static_cast<double>(x), static_cast<double>(y));
				const double planeOffset = planeDisparity - referencePlaneDisparity;
				dstRow[x] = static_cast<float>(disparity - planeOffset);
			}
		}

		return true;
	}

	void ConvertDisparityToDepth(
		const Mat& disparity32f,
		double focalLengthPixels,
		double baselineMillimeters,
		Mat& depth32f)
	{
		depth32f = Mat(disparity32f.size(), CV_32FC1, Scalar(0.0f));
		if (disparity32f.empty() || focalLengthPixels <= 0.0 || baselineMillimeters <= 0.0)
		{
			return;
		}

		const double numerator = focalLengthPixels * baselineMillimeters;
		for (int y = 0; y < disparity32f.rows; ++y)
		{
			const float* disparityRow = disparity32f.ptr<float>(y);
			float* depthRow = depth32f.ptr<float>(y);
			for (int x = 0; x < disparity32f.cols; ++x)
			{
				if (disparityRow[x] > 0.0f && isfinite(disparityRow[x]))
				{
					depthRow[x] = static_cast<float>(numerator / disparityRow[x]);
				}
			}
		}
	}

	StereoMatchingMetrics ComputeBoardViewMetrics(
		const Mat& warpedDepth32f,
		const StereoMatchingMetrics& originalMetrics)
	{
		StereoMatchingMetrics metrics = originalMetrics;
		const int totalPixels = warpedDepth32f.rows * warpedDepth32f.cols;
		if (warpedDepth32f.empty() || totalPixels <= 0)
		{
			return metrics;
		}

		int validPixels = 0;
		for (int y = 0; y < warpedDepth32f.rows; ++y)
		{
			const float* row = warpedDepth32f.ptr<float>(y);
			for (int x = 0; x < warpedDepth32f.cols; ++x)
			{
				if (row[x] > 0.0f && isfinite(row[x]))
				{
					++validPixels;
				}
			}
		}

		
		
		metrics.validPercent = static_cast<double>(validPixels) * 100.0 / static_cast<double>(totalPixels);
		metrics.holePercent = 100.0 - metrics.validPercent;
		return metrics;
	}

	double ComputeAverageCornerYError(
		const vector<Point2f>& leftQuad,
		const vector<Point2f>& rightQuad)
	{
		if (leftQuad.size() != 4 || rightQuad.size() != 4)
		{
			return DBL_MAX;
		}

		double totalError = 0.0;
		for (int i = 0; i < 4; ++i)
		{
			totalError += abs(static_cast<double>(leftQuad[i].y - rightQuad[i].y));
		}
		return totalError / 4.0;
	}

	double ComputeAverageCornerXDisparity(
		const vector<Point2f>& leftQuad,
		const vector<Point2f>& rightQuad)
	{
		if (leftQuad.size() != 4 || rightQuad.size() != 4)
		{
			return -1.0;
		}

		double totalDisparity = 0.0;
		for (int i = 0; i < 4; ++i)
		{
			totalDisparity += static_cast<double>(leftQuad[i].x - rightQuad[i].x);
		}
		return totalDisparity / 4.0;
	}

	DisparitySearchRange BuildDisparitySearchRange(double estimatedDisparity, int imageWidth)
	{
		DisparitySearchRange range;
		if (imageWidth <= 16 || estimatedDisparity <= 0.0)
		{
			return range;
		}

		
		
		const int lowerMargin = 32;
		const int upperMargin = 48;
		const int maxCandidateDisparity = imageWidth - 1;
		int desiredMin = max(0, static_cast<int>(floor(estimatedDisparity)) - lowerMargin);
		int desiredMax = min(maxCandidateDisparity, static_cast<int>(ceil(estimatedDisparity)) + upperMargin);
		if (desiredMax < desiredMin)
		{
			return range;
		}

		int requestedCount = desiredMax - desiredMin + 1;
		int alignedCount = ((max(16, requestedCount) + 15) / 16) * 16;
		const int maxAlignedCount = (maxCandidateDisparity / 16) * 16;
		if (maxAlignedCount < 16)
		{
			return range;
		}

		alignedCount = min(alignedCount, maxAlignedCount);
		if (desiredMin + alignedCount > imageWidth)
		{
			desiredMin = max(0, imageWidth - alignedCount);
		}

		range.minDisparity = desiredMin;
		range.numDisparities = alignedCount;
		return range;
	}

	Rect ClampRoiToImage(const Rect& roi, const Size& imageSize)
	{
		const Rect imageBounds(0, 0, imageSize.width, imageSize.height);
		return roi & imageBounds;
	}

	StereoMatchingMetrics ComputeInspectionRoiMetrics(const Mat& warpedDepth32f, const Rect& roi)
	{
		StereoMatchingMetrics metrics;
		const Rect clampedRoi = ClampRoiToImage(roi, warpedDepth32f.size());
		const int totalPixels = clampedRoi.width * clampedRoi.height;
		if (warpedDepth32f.empty() || totalPixels <= 0)
		{
			return metrics;
		}

		int validPixels = 0;
		for (int y = clampedRoi.y; y < clampedRoi.y + clampedRoi.height; ++y)
		{
			const float* row = warpedDepth32f.ptr<float>(y);
			for (int x = clampedRoi.x; x < clampedRoi.x + clampedRoi.width; ++x)
			{
				if (row[x] > 0.0f && isfinite(row[x]))
				{
					++validPixels;
				}
			}
		}

		metrics.validPercent = static_cast<double>(validPixels) * 100.0 / static_cast<double>(totalPixels);
		metrics.holePercent = 100.0 - metrics.validPercent;
		return metrics;
	}

	bool EstimateBoardReferenceDepth(const Mat& warpedDepth32f, double& referenceDepthMm)
	{
		if (warpedDepth32f.empty() || warpedDepth32f.type() != CV_32FC1)
		{
			return false;
		}

		vector<float> boardDepths;
		boardDepths.reserve(static_cast<size_t>(warpedDepth32f.rows * warpedDepth32f.cols / 4));
		const int borderMargin = 8;
		const int roiInflate = 12;
		for (int y = borderMargin; y < warpedDepth32f.rows - borderMargin; y += 2)
		{
			const float* depthRow = warpedDepth32f.ptr<float>(y);
			for (int x = borderMargin; x < warpedDepth32f.cols - borderMargin; x += 2)
			{
				if (IsInInspectionRoi(x, y, roiInflate))
				{
					continue;
				}

				const float depth = depthRow[x];
				if (depth > 0.0f && isfinite(depth))
				{
					boardDepths.push_back(depth);
				}
			}
		}

		if (boardDepths.size() < 100)
		{
			return false;
		}

		sort(boardDepths.begin(), boardDepths.end());

		
		const size_t referenceIndex = static_cast<size_t>(0.65 * static_cast<double>(boardDepths.size() - 1));
		referenceDepthMm = static_cast<double>(boardDepths[referenceIndex]);
		return referenceDepthMm > 0.0 && isfinite(referenceDepthMm);
	}

	RoiHeightStats ComputeRoiHeightStats(
		const Mat& warpedDepth32f,
		const Rect& roi,
		double referenceDepthMm)
	{
		RoiHeightStats stats;
		if (warpedDepth32f.empty() || warpedDepth32f.type() != CV_32FC1 ||
			referenceDepthMm <= 0.0 || !isfinite(referenceDepthMm))
		{
			return stats;
		}

		const Rect clampedRoi = ClampRoiToImage(roi, warpedDepth32f.size());
		if (clampedRoi.width <= 0 || clampedRoi.height <= 0)
		{
			return stats;
		}

		vector<float> roiDepths;
		roiDepths.reserve(static_cast<size_t>(clampedRoi.width * clampedRoi.height));
		double depthSum = 0.0;
		for (int y = clampedRoi.y; y < clampedRoi.y + clampedRoi.height; ++y)
		{
			const float* depthRow = warpedDepth32f.ptr<float>(y);
			for (int x = clampedRoi.x; x < clampedRoi.x + clampedRoi.width; ++x)
			{
				const float depth = depthRow[x];
				if (depth > 0.0f && isfinite(depth))
				{
					roiDepths.push_back(depth);
					depthSum += static_cast<double>(depth);
				}
			}
		}

		if (roiDepths.size() < 10)
		{
			return stats;
		}

		sort(roiDepths.begin(), roiDepths.end());
		const double averageDepth = depthSum / static_cast<double>(roiDepths.size());
		const double medianDepth = static_cast<double>(roiDepths[roiDepths.size() / 2]);

		
		const size_t nearIndex = static_cast<size_t>(0.10 * static_cast<double>(roiDepths.size() - 1));
		const double nearDepth = static_cast<double>(roiDepths[nearIndex]);

		stats.valid = true;
		stats.averageHeightMm = referenceDepthMm - averageDepth;
		stats.medianHeightMm = referenceDepthMm - medianDepth;
		stats.maxHeightMm = referenceDepthMm - nearDepth;
		return stats;
	}

	string FormatGraphValue(double value, int precision = 2)
	{
		ostringstream stream;
		stream << fixed << setprecision(precision) << value;
		return stream.str();
	}

	wstring FormatGraphValueW(double value, int precision = 2)
	{
		const string valueText = FormatGraphValue(value, precision);
		return wstring(valueText.begin(), valueText.end());
	}

	void DrawKoreanText(
		Mat& view,
		const wstring& text,
		const Point& origin,
		int fontHeight,
		const Scalar& color,
		int fontWeight = FW_NORMAL)
	{
		if (view.empty() || view.type() != CV_8UC3 || text.empty())
		{
			return;
		}

		BITMAPINFO bitmapInfo = {};
		bitmapInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		bitmapInfo.bmiHeader.biWidth = view.cols;
		bitmapInfo.bmiHeader.biHeight = -view.rows;
		bitmapInfo.bmiHeader.biPlanes = 1;
		bitmapInfo.bmiHeader.biBitCount = 32;
		bitmapInfo.bmiHeader.biCompression = BI_RGB;

		void* bits = nullptr;
		HDC screenDc = ::GetDC(nullptr);
		HBITMAP bitmap = ::CreateDIBSection(screenDc, &bitmapInfo, DIB_RGB_COLORS, &bits, nullptr, 0);
		HDC memoryDc = ::CreateCompatibleDC(screenDc);
		::ReleaseDC(nullptr, screenDc);
		if (bitmap == nullptr || memoryDc == nullptr || bits == nullptr)
		{
			if (memoryDc != nullptr)
			{
				::DeleteDC(memoryDc);
			}
			if (bitmap != nullptr)
			{
				::DeleteObject(bitmap);
			}
			return;
		}

		HGDIOBJ oldBitmap = ::SelectObject(memoryDc, bitmap);
		unsigned char* bgra = static_cast<unsigned char*>(bits);
		for (int y = 0; y < view.rows; ++y)
		{
			const Vec3b* sourceRow = view.ptr<Vec3b>(y);
			unsigned char* targetRow = bgra + static_cast<size_t>(y) * static_cast<size_t>(view.cols) * 4;
			for (int x = 0; x < view.cols; ++x)
			{
				targetRow[x * 4 + 0] = sourceRow[x][0];
				targetRow[x * 4 + 1] = sourceRow[x][1];
				targetRow[x * 4 + 2] = sourceRow[x][2];
				targetRow[x * 4 + 3] = 0;
			}
		}

		HFONT font = ::CreateFontW(
			-fontHeight,
			0,
			0,
			0,
			fontWeight,
			FALSE,
			FALSE,
			FALSE,
			DEFAULT_CHARSET,
			OUT_DEFAULT_PRECIS,
			CLIP_DEFAULT_PRECIS,
			CLEARTYPE_QUALITY,
			DEFAULT_PITCH | FF_SWISS,
			L"Malgun Gothic");
		HGDIOBJ oldFont = ::SelectObject(memoryDc, font);
		::SetBkMode(memoryDc, TRANSPARENT);
		::SetTextColor(memoryDc, RGB(
			static_cast<int>(color[2]),
			static_cast<int>(color[1]),
			static_cast<int>(color[0])));
		::TextOutW(memoryDc, origin.x, origin.y, text.c_str(), static_cast<int>(text.length()));

		for (int y = 0; y < view.rows; ++y)
		{
			Vec3b* targetRow = view.ptr<Vec3b>(y);
			const unsigned char* sourceRow = bgra + static_cast<size_t>(y) * static_cast<size_t>(view.cols) * 4;
			for (int x = 0; x < view.cols; ++x)
			{
				targetRow[x][0] = sourceRow[x * 4 + 0];
				targetRow[x][1] = sourceRow[x * 4 + 1];
				targetRow[x][2] = sourceRow[x * 4 + 2];
			}
		}

		::SelectObject(memoryDc, oldFont);
		::SelectObject(memoryDc, oldBitmap);
		::DeleteObject(font);
		::DeleteObject(bitmap);
		::DeleteDC(memoryDc);
	}

	Mat CreateBlankGraphView(const wstring& message)
	{
		Mat view(kGraphViewSize, CV_8UC3, Scalar(255, 255, 255));
		rectangle(view, Rect(0, 0, view.cols - 1, view.rows - 1), kGraphPanelBorder, 1);
		DrawKoreanText(view, message, Point(22, view.rows / 2 - 10), 18, kGraphBlack);
		return view;
	}

	Mat ConvertDetailSourceToBgr(const Mat& sourceView)
	{
		if (sourceView.empty())
		{
			return Mat();
		}

		Mat displaySource;
		if (sourceView.depth() == CV_8U)
		{
			displaySource = sourceView;
		}
		else
		{
			Mat numericSource;
			if (sourceView.depth() == CV_64F)
			{
				sourceView.convertTo(numericSource, CV_MAKETYPE(CV_32F, sourceView.channels()));
			}
			else
			{
				numericSource = sourceView;
			}

			if (numericSource.depth() == CV_32F)
			{
				numericSource = numericSource.clone();
				patchNaNs(numericSource, 0.0);
			}

			double minValue = 0.0;
			double maxValue = 0.0;
			minMaxLoc(numericSource.reshape(1), &minValue, &maxValue);
			if (isfinite(minValue) && isfinite(maxValue) && maxValue > minValue)
			{
				const double scale = 255.0 / (maxValue - minValue);
				numericSource.convertTo(displaySource, CV_MAKETYPE(CV_8U, numericSource.channels()), scale, -minValue * scale);
			}
			else
			{
				numericSource.convertTo(displaySource, CV_MAKETYPE(CV_8U, numericSource.channels()));
			}
		}

		Mat sourceBgr;
		if (displaySource.channels() == 1)
		{
			cvtColor(displaySource, sourceBgr, COLOR_GRAY2BGR);
		}
		else if (displaySource.channels() == 3)
		{
			sourceBgr = displaySource;
		}
		else if (displaySource.channels() == 4)
		{
			cvtColor(displaySource, sourceBgr, COLOR_BGRA2BGR);
		}
		return sourceBgr;
	}

	Rect ScaleRoiToDisplayRect(const Rect& roi, const Size& sourceSize, const Rect& displayRect)
	{
		if (sourceSize.width <= 0 || sourceSize.height <= 0 ||
			displayRect.width <= 0 || displayRect.height <= 0)
		{
			return Rect();
		}

		const int left = displayRect.x + static_cast<int>(round(static_cast<double>(roi.x) * displayRect.width / sourceSize.width));
		const int top = displayRect.y + static_cast<int>(round(static_cast<double>(roi.y) * displayRect.height / sourceSize.height));
		const int right = displayRect.x + static_cast<int>(round(static_cast<double>(roi.x + roi.width) * displayRect.width / sourceSize.width));
		const int bottom = displayRect.y + static_cast<int>(round(static_cast<double>(roi.y + roi.height) * displayRect.height / sourceSize.height));
		return Rect(left, top, max(1, right - left), max(1, bottom - top));
	}

	Mat CreateBoardRoiOverviewView(const Mat& sourceView, const vector<Rect>& rois, int selectedRoiIndex)
	{
		if (sourceView.empty())
		{
			return CreateBlankGraphView(L"보드 crop 원본 없음");
		}

		Mat sourceBgr = ConvertDetailSourceToBgr(sourceView);
		if (sourceBgr.empty())
		{
			return CreateBlankGraphView(L"보드 crop 형식 오류");
		}

		Mat view(kGraphViewSize, CV_8UC3, Scalar(255, 255, 255));
		rectangle(view, Rect(0, 0, view.cols - 1, view.rows - 1), kGraphPanelBorder, 1);

		const Rect contentRect(10, 10, view.cols - 20, view.rows - 20);
		const double scale = min(
			static_cast<double>(contentRect.width) / static_cast<double>(max(1, sourceBgr.cols)),
			static_cast<double>(contentRect.height) / static_cast<double>(max(1, sourceBgr.rows)));
		const Size scaledSize(
			max(1, static_cast<int>(round(static_cast<double>(sourceBgr.cols) * scale))),
			max(1, static_cast<int>(round(static_cast<double>(sourceBgr.rows) * scale))));
		const Rect dstRect(
			contentRect.x + (contentRect.width - scaledSize.width) / 2,
			contentRect.y + (contentRect.height - scaledSize.height) / 2,
			scaledSize.width,
			scaledSize.height);

		Mat resizedBoard;
		resize(sourceBgr, resizedBoard, scaledSize, 0.0, 0.0, INTER_AREA);
		resizedBoard.copyTo(view(dstRect));
		rectangle(view, dstRect, kGraphBlack, 1, LINE_AA);

		const Rect imageBounds(0, 0, sourceBgr.cols, sourceBgr.rows);
		for (int i = 0; i < static_cast<int>(rois.size()); ++i)
		{
			const Rect clampedRoi = rois[static_cast<size_t>(i)] & imageBounds;
			if (clampedRoi.width <= 0 || clampedRoi.height <= 0)
			{
				continue;
			}

			const Rect scaledRoi = ScaleRoiToDisplayRect(clampedRoi, sourceBgr.size(), dstRect);
			const bool selected = (i == selectedRoiIndex);
			const Scalar color = selected ? Scalar(0, 0, 255) : Scalar(120, 255, 120);
			Mat overlay = view.clone();
			rectangle(overlay, scaledRoi, color, FILLED, LINE_AA);
			addWeighted(overlay, selected ? 0.22 : 0.14, view, selected ? 0.78 : 0.86, 0.0, view);
			rectangle(view, scaledRoi, color, selected ? 4 : 3, LINE_AA);
		}

		return view;
	}

	Mat CreateRoiCropDetailView(const Mat& sourceView, const Rect& roi)
	{
		if (sourceView.empty())
		{
			return CreateBlankGraphView(L"ROI crop 원본 없음");
		}

		Mat sourceBgr = ConvertDetailSourceToBgr(sourceView);
		if (sourceBgr.empty())
		{
			return CreateBlankGraphView(L"ROI crop 형식 오류");
		}

		const Rect clampedRoi = ClampRoiToImage(roi, sourceBgr.size());
		if (clampedRoi.width <= 0 || clampedRoi.height <= 0)
		{
			return CreateBlankGraphView(L"ROI crop 범위 오류");
		}

		Mat crop = sourceBgr(clampedRoi).clone();
		Mat view(kGraphViewSize, CV_8UC3, Scalar(255, 255, 255));
		rectangle(view, Rect(0, 0, view.cols - 1, view.rows - 1), kGraphPanelBorder, 1);

		const Rect contentRect(12, 12, view.cols - 24, view.rows - 24);
		const double scale = min(
			static_cast<double>(contentRect.width) / static_cast<double>(max(1, crop.cols)),
			static_cast<double>(contentRect.height) / static_cast<double>(max(1, crop.rows)));
		const Size scaledSize(
			max(1, static_cast<int>(round(static_cast<double>(crop.cols) * scale))),
			max(1, static_cast<int>(round(static_cast<double>(crop.rows) * scale))));

		Mat resizedCrop;
		resize(crop, resizedCrop, scaledSize, 0.0, 0.0, INTER_NEAREST);
		const Rect dstRect(
			contentRect.x + (contentRect.width - scaledSize.width) / 2,
			contentRect.y + (contentRect.height - scaledSize.height) / 2,
			scaledSize.width,
			scaledSize.height);
		resizedCrop.copyTo(view(dstRect));
		rectangle(view, dstRect, kGraphBlack, 1, LINE_AA);
		return view;
	}

	double ClampDouble(double value, double lowValue, double highValue)
	{
		return max(lowValue, min(value, highValue));
	}

	float ComputeMedianValue(vector<float> samples)
	{
		if (samples.empty())
		{
			return numeric_limits<float>::quiet_NaN();
		}

		sort(samples.begin(), samples.end());
		return samples[samples.size() / 2];
	}

	float ComputeQuantileValueFromSorted(const vector<float>& sortedSamples, double quantile)
	{
		if (sortedSamples.empty())
		{
			return numeric_limits<float>::quiet_NaN();
		}

		const double clampedQuantile = ClampDouble(quantile, 0.0, 1.0);
		const size_t index = static_cast<size_t>(round(clampedQuantile * static_cast<double>(sortedSamples.size() - 1)));
		return sortedSamples[min(index, sortedSamples.size() - 1)];
	}

	double ComputeMedianValue(vector<double> samples)
	{
		vector<double> finiteSamples;
		finiteSamples.reserve(samples.size());
		for (double value : samples)
		{
			if (isfinite(value))
			{
				finiteSamples.push_back(value);
			}
		}

		if (finiteSamples.empty())
		{
			return numeric_limits<double>::quiet_NaN();
		}

		sort(finiteSamples.begin(), finiteSamples.end());
		return finiteSamples[finiteSamples.size() / 2];
	}

	double ComputeMedianAbsoluteDeviation(const vector<double>& samples, double medianValue)
	{
		if (!isfinite(medianValue))
		{
			return numeric_limits<double>::quiet_NaN();
		}

		vector<double> deviations;
		deviations.reserve(samples.size());
		for (double value : samples)
		{
			if (isfinite(value))
			{
				deviations.push_back(abs(value - medianValue));
			}
		}

		return ComputeMedianValue(deviations);
	}

	double ComputeRobustSigmaFromMad(double madValue)
	{
		if (!isfinite(madValue))
		{
			return numeric_limits<double>::quiet_NaN();
		}
		return madValue * 1.4826;
	}

	ComponentClass GetComponentClass(const CString& componentCode, const CString& componentName)
	{
		if (componentCode == _T("ROI_3") ||
			componentCode == _T("ROI_4") ||
			componentCode == _T("ROI_9") ||
			componentName.Find(_T("릴레이")) >= 0)
		{
			return ComponentClass::Relay;
		}
		if (componentCode == _T("ROI_10") ||
			componentName.Find(_T("다이오드 핀")) >= 0)
		{
			return ComponentClass::DiodePin;
		}
		if (componentCode == _T("ROI_8") ||
			componentCode == _T("ROI_11") ||
			componentCode == _T("ROI_12") ||
			componentName.Find(_T("핀")) >= 0)
		{
			return ComponentClass::Pin;
		}
		if (componentCode == _T("ROI_6") ||
			componentName.Find(_T("다이오드")) >= 0)
		{
			return ComponentClass::Diode;
		}
		if (componentCode == _T("ROI_2") ||
			componentCode == _T("ROI_5") ||
			componentName.Find(_T("터미널")) >= 0)
		{
			return ComponentClass::Terminal;
		}
		if (componentCode == _T("ROI_7") ||
			componentName.Find(_T("기울기")) >= 0)
		{
			return ComponentClass::TiltCheck;
		}
		return ComponentClass::General;
	}

	ComponentDecisionThresholds GetDecisionThresholds(ComponentClass componentClass)
	{
		ComponentDecisionThresholds thresholds;
		thresholds.minimumHeightThresholdMm = kMinimumHeightThresholdMm;
		thresholds.damageDropMm = kDefaultDamageDropMm;
		thresholds.damageAreaPercent = kDefaultDamageAreaPercent;
		thresholds.damageConnectedPercent = kDefaultDamageConnectedPercent;
		thresholds.damageRelativeDropRatio = kDefaultDamageRelativeDropRatio;
		thresholds.liftHeightMm = kDefaultLiftHeightMm;
		thresholds.liftAreaPercent = kDefaultLiftAreaPercent;
		thresholds.missingRelativeDropRatio = kDefaultMissingRelativeDropRatio;
		thresholds.missingAreaPercent = kDefaultMissingAreaPercent;
		thresholds.minimumTiltThresholdMm = kMinimumTiltThresholdMm;
		thresholds.minimumPlaneTiltThresholdMm = kMinimumPlaneTiltThresholdMm;
		thresholds.minimumPlaneAngleThresholdDeg = kMinimumPlaneAngleThresholdDeg;
		thresholds.tiltSensitive = true;

		switch (componentClass)
		{
		case ComponentClass::Relay:
			thresholds.damageConnectedPercent = 6.0;
			thresholds.minimumTiltThresholdMm = 0.35;
			thresholds.minimumPlaneTiltThresholdMm = 0.35;
			thresholds.minimumPlaneAngleThresholdDeg = 2.5;
			break;
		case ComponentClass::Pin:
			thresholds.minimumHeightThresholdMm = 0.30;
			thresholds.damageDropMm = 0.40;
			thresholds.damageAreaPercent = 12.0;
			thresholds.damageConnectedPercent = 3.0;
			thresholds.liftHeightMm = 0.35;
			thresholds.liftAreaPercent = 12.0;
			thresholds.missingAreaPercent = 35.0;
			thresholds.tiltSensitive = false;
			break;
		case ComponentClass::DiodePin:
			thresholds.minimumHeightThresholdMm = 0.30;
			thresholds.damageDropMm = 0.40;
			thresholds.damageAreaPercent = 12.0;
			thresholds.damageConnectedPercent = 3.0;
			thresholds.liftHeightMm = 0.35;
			thresholds.liftAreaPercent = 12.0;
			thresholds.missingAreaPercent = 35.0;
			thresholds.tiltSensitive = false;
			break;
		case ComponentClass::Diode:
			thresholds.damageDropMm = 0.40;
			thresholds.damageConnectedPercent = 4.0;
			thresholds.minimumTiltThresholdMm = 0.28;
			thresholds.minimumPlaneTiltThresholdMm = 0.28;
			break;
		case ComponentClass::Terminal:
			thresholds.damageConnectedPercent = 6.0;
			thresholds.minimumTiltThresholdMm = 0.35;
			break;
		case ComponentClass::TiltCheck:
			thresholds.damageConnectedPercent = 6.0;
			thresholds.minimumTiltThresholdMm = 0.30;
			thresholds.minimumPlaneTiltThresholdMm = 0.30;
			thresholds.minimumPlaneAngleThresholdDeg = 2.0;
			break;
		case ComponentClass::General:
		default:
			break;
		}

		return thresholds;
	}

	bool IsFailingDefectType(const CString& defectType)
	{
		return defectType == _T("MISSING") ||
			defectType == _T("LIFTED") ||
			defectType == _T("DAMAGED") ||
			defectType == _T("ERROR");
	}

	bool ComputeRobustRange(const vector<float>& inputSamples, double& lowValue, double& highValue)
	{
		if (inputSamples.size() < 2)
		{
			return false;
		}

		vector<float> samples = inputSamples;
		sort(samples.begin(), samples.end());
		const size_t lowIndex = static_cast<size_t>(0.02 * static_cast<double>(samples.size() - 1));
		const size_t highIndex = static_cast<size_t>(0.98 * static_cast<double>(samples.size() - 1));
		lowValue = static_cast<double>(samples[lowIndex]);
		highValue = static_cast<double>(samples[highIndex]);

		if (!isfinite(lowValue) || !isfinite(highValue))
		{
			return false;
		}

		if (highValue <= lowValue)
		{
			const double center = (highValue + lowValue) * 0.5;
			lowValue = center - 1.0;
			highValue = center + 1.0;
			return true;
		}

		const double padding = max(0.5, (highValue - lowValue) * 0.12);
		lowValue -= padding;
		highValue += padding;

		
		if (lowValue > 0.0)
		{
			lowValue = 0.0;
		}
		if (highValue < 0.0)
		{
			highValue = 0.0;
		}
		return highValue > lowValue;
	}

	Mat CreateHeightMapFromDepth(const Mat& depth32f, double referenceDepthMm)
	{
		if (depth32f.empty() || depth32f.type() != CV_32FC1 ||
			referenceDepthMm <= 0.0 || !isfinite(referenceDepthMm))
		{
			return Mat();
		}

		Mat height32f(depth32f.size(), CV_32FC1, Scalar(numeric_limits<float>::quiet_NaN()));
		for (int y = 0; y < depth32f.rows; ++y)
		{
			const float* depthRow = depth32f.ptr<float>(y);
			float* heightRow = height32f.ptr<float>(y);
			for (int x = 0; x < depth32f.cols; ++x)
			{
				const float depth = depthRow[x];
				if (depth > 0.0f && isfinite(depth))
				{
					heightRow[x] = static_cast<float>(referenceDepthMm - static_cast<double>(depth));
				}
			}
		}

		return height32f;
	}

	vector<float> CollectRoiHeightSamples(const Mat& height32f, const Rect& roi)
	{
		vector<float> samples;
		if (height32f.empty() || height32f.type() != CV_32FC1)
		{
			return samples;
		}

		const Rect clampedRoi = ClampRoiToImage(roi, height32f.size());
		if (clampedRoi.width <= 0 || clampedRoi.height <= 0)
		{
			return samples;
		}

		samples.reserve(static_cast<size_t>(clampedRoi.width * clampedRoi.height));
		for (int y = clampedRoi.y; y < clampedRoi.y + clampedRoi.height; ++y)
		{
			const float* heightRow = height32f.ptr<float>(y);
			for (int x = clampedRoi.x; x < clampedRoi.x + clampedRoi.width; ++x)
			{
				const float height = heightRow[x];
				if (isfinite(height))
				{
					samples.push_back(height);
				}
			}
		}

		return samples;
	}

	RoiThresholdAreaStats ComputeRoiThresholdAreaStats(
		const Mat& height32f,
		const Rect& roi,
		double thresholdMm,
		bool useLowerThanThreshold)
	{
		RoiThresholdAreaStats stats;
		if (height32f.empty() || height32f.type() != CV_32FC1 || !isfinite(thresholdMm))
		{
			return stats;
		}

		const Rect clampedRoi = ClampRoiToImage(roi, height32f.size());
		const int totalPixels = clampedRoi.width * clampedRoi.height;
		if (totalPixels <= 0)
		{
			return stats;
		}

		Mat mask(clampedRoi.size(), CV_8UC1, Scalar(0));
		int matchedPixels = 0;
		for (int y = 0; y < clampedRoi.height; ++y)
		{
			const float* heightRow = height32f.ptr<float>(clampedRoi.y + y);
			uchar* maskRow = mask.ptr<uchar>(y);
			for (int x = 0; x < clampedRoi.width; ++x)
			{
				const float height = heightRow[clampedRoi.x + x];
				if (!isfinite(height))
				{
					continue;
				}

				const bool matched = useLowerThanThreshold
					? static_cast<double>(height) <= thresholdMm
					: static_cast<double>(height) >= thresholdMm;
				if (matched)
				{
					maskRow[x] = 255;
					++matchedPixels;
				}
			}
		}

		stats.pixelPercent = static_cast<double>(matchedPixels) * 100.0 / static_cast<double>(totalPixels);
		if (matchedPixels <= 0)
		{
			return stats;
		}

		Mat labels;
		Mat componentStats;
		Mat centroids;
		const int componentCount = connectedComponentsWithStats(mask, labels, componentStats, centroids, 8, CV_32S);
		int largestArea = 0;
		for (int label = 1; label < componentCount; ++label)
		{
			largestArea = max(largestArea, componentStats.at<int>(label, CC_STAT_AREA));
		}
		stats.largestConnectedPercent = static_cast<double>(largestArea) * 100.0 / static_cast<double>(totalPixels);
		return stats;
	}

	RoiTiltStats ComputeRoiTiltStats(const Mat& height32f, const Rect& roi)
	{
		RoiTiltStats stats;
		if (height32f.empty() || height32f.type() != CV_32FC1)
		{
			return stats;
		}

		const Rect clampedRoi = ClampRoiToImage(roi, height32f.size());
		if (clampedRoi.width < 8 || clampedRoi.height < 8)
		{
			return stats;
		}

		const int stripWidth = max(3, clampedRoi.width / 5);
		const int stripHeight = max(3, clampedRoi.height / 5);
		const Rect leftStrip(clampedRoi.x, clampedRoi.y, stripWidth, clampedRoi.height);
		const Rect rightStrip(clampedRoi.x + clampedRoi.width - stripWidth, clampedRoi.y, stripWidth, clampedRoi.height);
		const Rect topStrip(clampedRoi.x, clampedRoi.y, clampedRoi.width, stripHeight);
		const Rect bottomStrip(clampedRoi.x, clampedRoi.y + clampedRoi.height - stripHeight, clampedRoi.width, stripHeight);

		vector<float> leftSamples = CollectRoiHeightSamples(height32f, leftStrip);
		vector<float> rightSamples = CollectRoiHeightSamples(height32f, rightStrip);
		vector<float> topSamples = CollectRoiHeightSamples(height32f, topStrip);
		vector<float> bottomSamples = CollectRoiHeightSamples(height32f, bottomStrip);
		if (leftSamples.size() < 3 || rightSamples.size() < 3 ||
			topSamples.size() < 3 || bottomSamples.size() < 3)
		{
			return stats;
		}

		const float leftMedian = ComputeMedianValue(leftSamples);
		const float rightMedian = ComputeMedianValue(rightSamples);
		const float topMedian = ComputeMedianValue(topSamples);
		const float bottomMedian = ComputeMedianValue(bottomSamples);
		if (!isfinite(leftMedian) || !isfinite(rightMedian) ||
			!isfinite(topMedian) || !isfinite(bottomMedian))
		{
			return stats;
		}

		stats.valid = true;
		stats.leftMedianMm = static_cast<double>(leftMedian);
		stats.rightMedianMm = static_cast<double>(rightMedian);
		stats.topMedianMm = static_cast<double>(topMedian);
		stats.bottomMedianMm = static_cast<double>(bottomMedian);
		stats.tiltXMm = stats.rightMedianMm - stats.leftMedianMm;
		stats.tiltYMm = stats.bottomMedianMm - stats.topMedianMm;
		stats.tiltMagnitudeMm = sqrt(stats.tiltXMm * stats.tiltXMm + stats.tiltYMm * stats.tiltYMm);
		return stats;
	}

	RoiPlaneStats ComputeRoiPlaneStats(const Mat& height32f, const Rect& roi)
	{
		RoiPlaneStats stats;
		if (height32f.empty() || height32f.type() != CV_32FC1)
		{
			return stats;
		}

		const Rect clampedRoi = ClampRoiToImage(roi, height32f.size());
		if (clampedRoi.width < 5 || clampedRoi.height < 5)
		{
			return stats;
		}

		vector<Point3d> samples;
		samples.reserve(static_cast<size_t>(clampedRoi.width * clampedRoi.height));
		const double invWidth = clampedRoi.width > 1 ? 1.0 / static_cast<double>(clampedRoi.width - 1) : 0.0;
		const double invHeight = clampedRoi.height > 1 ? 1.0 / static_cast<double>(clampedRoi.height - 1) : 0.0;
		for (int y = clampedRoi.y; y < clampedRoi.y + clampedRoi.height; ++y)
		{
			const float* heightRow = height32f.ptr<float>(y);
			for (int x = clampedRoi.x; x < clampedRoi.x + clampedRoi.width; ++x)
			{
				const float height = heightRow[x];
				if (!isfinite(height))
				{
					continue;
				}

				const double normalizedX = (static_cast<double>(x - clampedRoi.x) * invWidth) - 0.5;
				const double normalizedY = (static_cast<double>(y - clampedRoi.y) * invHeight) - 0.5;
				samples.emplace_back(normalizedX, normalizedY, static_cast<double>(height));
			}
		}

		if (samples.size() < 10)
		{
			return stats;
		}

		const auto fitPlane = [](const vector<Point3d>& workingSamples, Vec3d& plane)
		{
			if (workingSamples.size() < 3)
			{
				return false;
			}

			Mat a(static_cast<int>(workingSamples.size()), 3, CV_64F);
			Mat b(static_cast<int>(workingSamples.size()), 1, CV_64F);
			for (int i = 0; i < static_cast<int>(workingSamples.size()); ++i)
			{
				const Point3d& sample = workingSamples[static_cast<size_t>(i)];
				a.at<double>(i, 0) = sample.x;
				a.at<double>(i, 1) = sample.y;
				a.at<double>(i, 2) = 1.0;
				b.at<double>(i, 0) = sample.z;
			}

			Mat coefficients;
			if (!solve(a, b, coefficients, DECOMP_QR))
			{
				return false;
			}

			plane = Vec3d(
				coefficients.at<double>(0, 0),
				coefficients.at<double>(1, 0),
				coefficients.at<double>(2, 0));
			return isfinite(plane[0]) && isfinite(plane[1]) && isfinite(plane[2]);
		};

		vector<Point3d> workingSamples = samples;
		Vec3d plane(0.0, 0.0, 0.0);
		for (int iteration = 0; iteration < 3; ++iteration)
		{
			if (!fitPlane(workingSamples, plane))
			{
				return stats;
			}

			vector<double> residuals;
			residuals.reserve(workingSamples.size());
			for (const Point3d& sample : workingSamples)
			{
				const double fittedHeight = plane[0] * sample.x + plane[1] * sample.y + plane[2];
				residuals.push_back(abs(sample.z - fittedHeight));
			}

			const double medianResidual = ComputeMedianValue(residuals);
			const double madResidual = ComputeMedianAbsoluteDeviation(residuals, medianResidual);
			const double robustSigma = ComputeRobustSigmaFromMad(madResidual);
			const double residualLimit = max(0.12, medianResidual + max(0.18, robustSigma * 3.0));

			vector<Point3d> filteredSamples;
			filteredSamples.reserve(workingSamples.size());
			for (const Point3d& sample : workingSamples)
			{
				const double fittedHeight = plane[0] * sample.x + plane[1] * sample.y + plane[2];
				if (abs(sample.z - fittedHeight) <= residualLimit)
				{
					filteredSamples.push_back(sample);
				}
			}

			if (filteredSamples.size() < 10 || filteredSamples.size() == workingSamples.size())
			{
				break;
			}
			workingSamples.swap(filteredSamples);
		}

		if (!fitPlane(workingSamples, plane))
		{
			return stats;
		}

		stats.valid = true;
		stats.tiltXMm = plane[0];
		stats.tiltYMm = plane[1];
		stats.tiltMagnitudeMm = sqrt(stats.tiltXMm * stats.tiltXMm + stats.tiltYMm * stats.tiltYMm);
		stats.angleDeg = atan(stats.tiltMagnitudeMm) * 180.0 / CV_PI;
		return stats;
	}

	ManualRoiHeightStats ComputeManualRoiHeightStats(const Mat& height32f, const Rect& roi)
	{
		ManualRoiHeightStats stats;
		if (height32f.empty() || height32f.type() != CV_32FC1)
		{
			return stats;
		}

		const Rect clampedRoi = ClampRoiToImage(roi, height32f.size());
		stats.totalPixels = clampedRoi.width * clampedRoi.height;
		if (stats.totalPixels <= 0)
		{
			return stats;
		}

		vector<float> samples = CollectRoiHeightSamples(height32f, clampedRoi);
		stats.validPixels = static_cast<int>(samples.size());
		stats.validPercent = static_cast<double>(stats.validPixels) * 100.0 / static_cast<double>(stats.totalPixels);
		stats.holePercent = 100.0 - stats.validPercent;
		if (samples.size() < 3)
		{
			return stats;
		}

		sort(samples.begin(), samples.end());
		double sum = 0.0;
		for (const float value : samples)
		{
			sum += static_cast<double>(value);
		}

		stats.valid = true;
		stats.averageHeightMm = sum / static_cast<double>(samples.size());
		stats.minHeightMm = static_cast<double>(samples.front());
		stats.maxHeightMm = static_cast<double>(samples.back());
		stats.medianHeightMm = static_cast<double>(samples[samples.size() / 2]);
		stats.p05HeightMm = static_cast<double>(ComputeQuantileValueFromSorted(samples, 0.05));
		stats.p10HeightMm = static_cast<double>(ComputeQuantileValueFromSorted(samples, 0.10));
		stats.p90HeightMm = static_cast<double>(ComputeQuantileValueFromSorted(samples, 0.90));
		stats.p95HeightMm = static_cast<double>(ComputeQuantileValueFromSorted(samples, 0.95));
		stats.rangeHeightMm = stats.maxHeightMm - stats.minHeightMm;

		double varianceSum = 0.0;
		for (const float value : samples)
		{
			const double diff = static_cast<double>(value) - stats.averageHeightMm;
			varianceSum += diff * diff;
		}
		stats.stddevHeightMm = sqrt(varianceSum / static_cast<double>(samples.size()));
		return stats;
	}

	vector<float> CollectAllInspectionHeightSamples(const Mat& height32f)
	{
		vector<float> allSamples;
		if (!kUsePresetInspectionRois)
		{
			return allSamples;
		}

		for (const InspectionRoi& roi : kInspectionRois)
		{
			vector<float> roiSamples = CollectRoiHeightSamples(height32f, roi.rect);
			allSamples.insert(allSamples.end(), roiSamples.begin(), roiSamples.end());
		}
		return allSamples;
	}

	vector<int> BuildHistogramBins(const vector<float>& samples, int binCount, double lowValue, double highValue)
	{
		vector<int> bins(static_cast<size_t>(binCount), 0);
		if (samples.empty() || binCount <= 0 || highValue <= lowValue)
		{
			return bins;
		}

		const double scale = static_cast<double>(binCount) / (highValue - lowValue);
		for (const float sample : samples)
		{
			if (!isfinite(sample))
			{
				continue;
			}

			int index = static_cast<int>((static_cast<double>(sample) - lowValue) * scale);
			index = max(0, min(index, binCount - 1));
			++bins[static_cast<size_t>(index)];
		}

		return bins;
	}

	void DrawPlotFrame(Mat& view, const Rect& plotRect, double lowValue, double highValue)
	{
		rectangle(view, plotRect, Scalar(255, 255, 255), FILLED);
		rectangle(view, plotRect, kGraphBlack, 1, LINE_AA);

		for (int i = 1; i < 5; ++i)
		{
			const int x = plotRect.x + plotRect.width * i / 5;
			const int y = plotRect.y + plotRect.height * i / 5;
			line(view, Point(x, plotRect.y), Point(x, plotRect.y + plotRect.height), kGraphGrid, 1, LINE_AA);
			line(view, Point(plotRect.x, y), Point(plotRect.x + plotRect.width, y), kGraphGrid, 1, LINE_AA);
		}

		if (lowValue < 0.0 && highValue > 0.0)
		{
			const int zeroX = plotRect.x + static_cast<int>((0.0 - lowValue) * plotRect.width / (highValue - lowValue));
			line(view, Point(zeroX, plotRect.y), Point(zeroX, plotRect.y + plotRect.height), kGraphBlack, 1, LINE_AA);
		}
	}

	int GetHistogramBinCount(const Rect& plotRect)
	{
		return max(12, min(56, plotRect.width / 5));
	}

	int ComputeHistogramMaxCount(const vector<float>& samples, int binCount, double lowValue, double highValue)
	{
		vector<int> bins = BuildHistogramBins(samples, binCount, lowValue, highValue);
		return bins.empty() ? 0 : *max_element(bins.begin(), bins.end());
	}

	void DrawXAxisHeightTicks(Mat& view, const Rect& plotRect, double lowValue, double highValue)
	{
		if (highValue <= lowValue)
		{
			return;
		}

		for (int i = 0; i <= 5; ++i)
		{
			const double value = lowValue + (highValue - lowValue) * static_cast<double>(i) / 5.0;
			const int x = plotRect.x + plotRect.width * i / 5;
			line(view, Point(x, plotRect.y + plotRect.height), Point(x, plotRect.y + plotRect.height + 5), kGraphBlack, 1, LINE_AA);
			putText(view, FormatGraphValue(value, 1), Point(max(0, x - 14), plotRect.y + plotRect.height + 19),
				FONT_HERSHEY_SIMPLEX, 0.38, kGraphBlack, 1, LINE_AA);
		}
	}

	void DrawYAxisCountTicks(Mat& view, const Rect& plotRect, int maxCount)
	{
		if (maxCount <= 0)
		{
			return;
		}

		for (int i = 0; i <= 5; ++i)
		{
			const int count = static_cast<int>(round(static_cast<double>(maxCount) * static_cast<double>(i) / 5.0));
			const int y = plotRect.y + plotRect.height - plotRect.height * i / 5;
			line(view, Point(plotRect.x - 5, y), Point(plotRect.x, y), kGraphBlack, 1, LINE_AA);
			putText(view, to_string(count), Point(max(0, plotRect.x - 50), y + 4),
				FONT_HERSHEY_SIMPLEX, 0.38, kGraphBlack, 1, LINE_AA);
		}
	}

	void DrawYAxisValueTicks(Mat& view, const Rect& plotRect, double lowValue, double highValue)
	{
		if (highValue <= lowValue)
		{
			return;
		}

		for (int i = 0; i <= 5; ++i)
		{
			const double value = lowValue + (highValue - lowValue) * static_cast<double>(i) / 5.0;
			const int y = plotRect.y + plotRect.height - plotRect.height * i / 5;
			line(view, Point(plotRect.x - 5, y), Point(plotRect.x, y), kGraphBlack, 1, LINE_AA);
			putText(view, FormatGraphValue(value, 1), Point(max(0, plotRect.x - 54), y + 4),
				FONT_HERSHEY_SIMPLEX, 0.38, kGraphBlack, 1, LINE_AA);
		}
	}

	void DrawProfileXAxisTicks(Mat& view, const Rect& plotRect, int sampleCount)
	{
		if (sampleCount <= 1)
		{
			return;
		}

		for (int i = 0; i <= 5; ++i)
		{
			const int position = static_cast<int>(round(static_cast<double>(sampleCount - 1) * static_cast<double>(i) / 5.0));
			const int x = plotRect.x + plotRect.width * i / 5;
			line(view, Point(x, plotRect.y + plotRect.height), Point(x, plotRect.y + plotRect.height + 5), kGraphBlack, 1, LINE_AA);
			putText(view, to_string(position), Point(max(0, x - 10), plotRect.y + plotRect.height + 19),
				FONT_HERSHEY_SIMPLEX, 0.38, kGraphBlack, 1, LINE_AA);
		}
	}

	void DrawGraphAxisLabels(Mat& view, const Rect& plotRect, const wstring& xLabel, const wstring& yLabel)
	{
		
		DrawKoreanText(view, yLabel, Point(plotRect.x + 2, max(2, plotRect.y - 20)), 13, kGraphBlack, FW_SEMIBOLD);

		const int xLabelWidthHint = max(74, min(170, static_cast<int>(xLabel.length()) * 10));
		const int xLabelX = max(0, plotRect.x + plotRect.width - xLabelWidthHint);
		const int xLabelY = min(view.rows - 17, plotRect.y + plotRect.height + 36);
		DrawKoreanText(view, xLabel, Point(xLabelX, xLabelY), 13, kGraphBlack, FW_SEMIBOLD);
	}

	void DrawHistogramBars(
		Mat& view,
		const Rect& plotRect,
		const vector<float>& samples,
		double lowValue,
		double highValue,
		const Scalar& color,
		bool filled,
		int maxCountOverride = 0)
	{
		const int binCount = GetHistogramBinCount(plotRect);
		vector<int> bins = BuildHistogramBins(samples, binCount, lowValue, highValue);
		const int ownMaxCount = *max_element(bins.begin(), bins.end());
		const int maxCount = maxCountOverride > 0 ? maxCountOverride : ownMaxCount;
		if (maxCount <= 0)
		{
			return;
		}

		const double xScale = static_cast<double>(plotRect.width) / static_cast<double>(binCount);
		for (int i = 0; i < binCount; ++i)
		{
			const double ratio = static_cast<double>(bins[static_cast<size_t>(i)]) / static_cast<double>(maxCount);
			const int barHeight = static_cast<int>(ratio * static_cast<double>(plotRect.height - 3));
			const int x1 = plotRect.x + static_cast<int>(static_cast<double>(i) * xScale);
			const int x2 = plotRect.x + static_cast<int>(static_cast<double>(i + 1) * xScale);
			const int y1 = plotRect.y + plotRect.height - barHeight;
			const Rect barRect(x1, y1, max(1, x2 - x1 - 1), barHeight);
			rectangle(view, barRect, color, filled ? FILLED : 1, LINE_8);
		}
	}

	void DrawHistogramLine(
		Mat& view,
		const Rect& plotRect,
		const vector<float>& samples,
		double lowValue,
		double highValue,
		const Scalar& color,
		int thickness,
		int maxCountOverride = 0)
	{
		const int binCount = GetHistogramBinCount(plotRect);
		vector<int> bins = BuildHistogramBins(samples, binCount, lowValue, highValue);
		const int ownMaxCount = *max_element(bins.begin(), bins.end());
		const int maxCount = maxCountOverride > 0 ? maxCountOverride : ownMaxCount;
		if (maxCount <= 0)
		{
			return;
		}

		vector<Point> points;
		points.reserve(static_cast<size_t>(binCount));
		for (int i = 0; i < binCount; ++i)
		{
			const double xRatio = (static_cast<double>(i) + 0.5) / static_cast<double>(binCount);
			const double yRatio = static_cast<double>(bins[static_cast<size_t>(i)]) / static_cast<double>(maxCount);
			const int x = plotRect.x + static_cast<int>(xRatio * plotRect.width);
			const int y = plotRect.y + plotRect.height - static_cast<int>(yRatio * static_cast<double>(plotRect.height - 3));
			points.emplace_back(x, y);
		}

		if (points.size() >= 2)
		{
			polylines(view, points, false, color, thickness, LINE_AA);
		}
	}

	void DrawVerticalGraphValue(
		Mat& view,
		const Rect& plotRect,
		double value,
		double lowValue,
		double highValue,
		const Scalar& color,
		int thickness)
	{
		if (highValue <= lowValue || value < lowValue || value > highValue)
		{
			return;
		}

		const int x = plotRect.x + static_cast<int>((value - lowValue) * plotRect.width / (highValue - lowValue));
		line(view, Point(x, plotRect.y), Point(x, plotRect.y + plotRect.height), color, thickness, LINE_AA);
	}

	Mat CreateRoiHistogramSummaryView(const Mat& currentHeight32f)
	{
		if (!kUsePresetInspectionRois)
		{
			return CreateBlankGraphView(L"고정 ROI 검사는 현재 비활성화됨");
		}

		vector<float> allSamples = CollectAllInspectionHeightSamples(currentHeight32f);
		double lowValue = 0.0;
		double highValue = 0.0;
		if (!ComputeRobustRange(allSamples, lowValue, highValue))
		{
			return CreateBlankGraphView(L"ROI 높이 데이터가 부족합니다");
		}

		Mat view(kGraphViewSize, CV_8UC3, Scalar(255, 255, 255));
		rectangle(view, Rect(0, 0, view.cols - 1, view.rows - 1), kGraphPanelBorder, 1);

		const int top = 18;
		const int rowHeight = (view.rows - top - 18) / static_cast<int>(kInspectionRois.size());
		for (int i = 0; i < static_cast<int>(kInspectionRois.size()); ++i)
		{
			const vector<float> roiSamples = CollectRoiHeightSamples(currentHeight32f, kInspectionRois[static_cast<size_t>(i)].rect);
			const int y = top + i * rowHeight;
			const Rect plotRect(82, y + 5, view.cols - 106, max(20, rowHeight - 10));

			const wstring label = L"ROI " + to_wstring(i + 1);
			DrawKoreanText(view, label, Point(18, y + rowHeight / 2 - 7), 14, kGraphBlack);
			DrawPlotFrame(view, plotRect, lowValue, highValue);
			DrawHistogramLine(view, plotRect, roiSamples, lowValue, highValue, kGraphBlack, 1);
			const float medianValue = ComputeMedianValue(roiSamples);
			if (isfinite(medianValue))
			{
				DrawVerticalGraphValue(view, plotRect, static_cast<double>(medianValue), lowValue, highValue, kGraphBlue, 1);
			}
		}

		putText(view, FormatGraphValue(lowValue, 1), Point(82, view.rows - 6), FONT_HERSHEY_SIMPLEX, 0.40, kGraphBlack, 1, LINE_AA);
		putText(view, FormatGraphValue(highValue, 1), Point(view.cols - 70, view.rows - 6), FONT_HERSHEY_SIMPLEX, 0.40, kGraphBlack, 1, LINE_AA);
		return view;
	}

	int PickHistogramComparisonRoi(const Mat& referenceHeight32f, const Mat& currentHeight32f)
	{
		if (!kUsePresetInspectionRois)
		{
			return -1;
		}

		int selectedIndex = 0;
		double largestDifference = -1.0;

		for (int i = 0; i < static_cast<int>(kInspectionRois.size()); ++i)
		{
			const vector<float> referenceSamples = CollectRoiHeightSamples(referenceHeight32f, kInspectionRois[static_cast<size_t>(i)].rect);
			const vector<float> currentSamples = CollectRoiHeightSamples(currentHeight32f, kInspectionRois[static_cast<size_t>(i)].rect);
			if (referenceSamples.size() < 10 || currentSamples.size() < 10)
			{
				continue;
			}

			const float referenceMedian = ComputeMedianValue(referenceSamples);
			const float currentMedian = ComputeMedianValue(currentSamples);
			if (!isfinite(referenceMedian) || !isfinite(currentMedian))
			{
				continue;
			}

			const double difference = abs(static_cast<double>(currentMedian - referenceMedian));
			if (difference > largestDifference)
			{
				largestDifference = difference;
				selectedIndex = i;
			}
		}

		return selectedIndex;
	}

	Mat CreateReferenceCurrentHistogramView(
		const Mat& referenceHeight32f,
		const Mat& currentHeight32f,
		int& selectedRoiIndex)
	{
		if (referenceHeight32f.empty() || currentHeight32f.empty())
		{
			selectedRoiIndex = -1;
			return CreateBlankGraphView(L"기준 높이맵이 없습니다");
		}

		selectedRoiIndex = PickHistogramComparisonRoi(referenceHeight32f, currentHeight32f);
		if (selectedRoiIndex < 0 || selectedRoiIndex >= static_cast<int>(kInspectionRois.size()))
		{
			return CreateBlankGraphView(L"고정 ROI 검사는 현재 비활성화됨");
		}

		const InspectionRoi& roi = kInspectionRois[static_cast<size_t>(selectedRoiIndex)];
		vector<float> referenceSamples = CollectRoiHeightSamples(referenceHeight32f, roi.rect);
		vector<float> currentSamples = CollectRoiHeightSamples(currentHeight32f, roi.rect);
		const vector<float>& currentDisplaySamples = currentSamples;
		vector<float> mergedSamples = referenceSamples;
		mergedSamples.insert(mergedSamples.end(), currentDisplaySamples.begin(), currentDisplaySamples.end());

		double lowValue = 0.0;
		double highValue = 0.0;
		if (!ComputeRobustRange(mergedSamples, lowValue, highValue))
		{
			return CreateBlankGraphView(L"기준/현재 ROI 샘플이 부족합니다");
		}

		const double referenceMedian = static_cast<double>(ComputeMedianValue(referenceSamples));
		const double currentMedian = static_cast<double>(ComputeMedianValue(currentDisplaySamples));

		Mat view(kGraphViewSize, CV_8UC3, Scalar(255, 255, 255));
		const Rect plotRect(58, 30, view.cols - 96, view.rows - 86);
		rectangle(view, Rect(0, 0, view.cols - 1, view.rows - 1), kGraphPanelBorder, 1);

		const int binCount = GetHistogramBinCount(plotRect);
		const int referenceMaxCount = ComputeHistogramMaxCount(referenceSamples, binCount, lowValue, highValue);
		const int currentMaxCount = ComputeHistogramMaxCount(currentDisplaySamples, binCount, lowValue, highValue);
		const int maxCount = max(referenceMaxCount, currentMaxCount);
		DrawPlotFrame(view, plotRect, lowValue, highValue);
		DrawHistogramLine(view, plotRect, referenceSamples, lowValue, highValue, kGraphRed, 3, maxCount);
		DrawHistogramLine(view, plotRect, currentDisplaySamples, lowValue, highValue, kGraphBlack, 1, maxCount);
		DrawVerticalGraphValue(view, plotRect, referenceMedian - kHistogramToleranceMm, lowValue, highValue, kGraphBlue, 1);
		DrawVerticalGraphValue(view, plotRect, referenceMedian + kHistogramToleranceMm, lowValue, highValue, kGraphBlue, 1);
		DrawVerticalGraphValue(view, plotRect, referenceMedian, lowValue, highValue, kGraphRed, 3);
		DrawVerticalGraphValue(view, plotRect, currentMedian, lowValue, highValue, kGraphBlack, 1);
		DrawXAxisHeightTicks(view, plotRect, lowValue, highValue);
		DrawYAxisCountTicks(view, plotRect, maxCount);
		DrawGraphAxisLabels(view, plotRect, L"X축: 높이(mm)", L"Y축: 픽셀 수");
		return view;
	}

	vector<float> BuildHorizontalRoiProfile(const Mat& height32f, const Rect& roi)
	{
		vector<float> profile;
		if (height32f.empty() || height32f.type() != CV_32FC1)
		{
			return profile;
		}

		const Rect clampedRoi = ClampRoiToImage(roi, height32f.size());
		if (clampedRoi.width <= 0 || clampedRoi.height <= 0)
		{
			return profile;
		}

		profile.assign(static_cast<size_t>(clampedRoi.width), numeric_limits<float>::quiet_NaN());
		const int bandHeight = max(3, clampedRoi.height / 5);
		const int centerY = clampedRoi.y + clampedRoi.height / 2;
		const int startY = max(clampedRoi.y, centerY - bandHeight / 2);
		const int endY = min(clampedRoi.y + clampedRoi.height, startY + bandHeight);

		for (int xOffset = 0; xOffset < clampedRoi.width; ++xOffset)
		{
			double sum = 0.0;
			int count = 0;
			const int x = clampedRoi.x + xOffset;
			for (int y = startY; y < endY; ++y)
			{
				const float height = height32f.at<float>(y, x);
				if (isfinite(height))
				{
					sum += static_cast<double>(height);
					++count;
				}
			}

			if (count > 0)
			{
				profile[static_cast<size_t>(xOffset)] = static_cast<float>(sum / static_cast<double>(count));
			}
		}

		return profile;
	}

	vector<float> BuildVerticalRoiProfile(const Mat& height32f, const Rect& roi)
	{
		vector<float> profile;
		if (height32f.empty() || height32f.type() != CV_32FC1)
		{
			return profile;
		}

		const Rect clampedRoi = ClampRoiToImage(roi, height32f.size());
		if (clampedRoi.width <= 0 || clampedRoi.height <= 0)
		{
			return profile;
		}

		profile.assign(static_cast<size_t>(clampedRoi.height), numeric_limits<float>::quiet_NaN());
		const int bandWidth = max(3, clampedRoi.width / 5);
		const int centerX = clampedRoi.x + clampedRoi.width / 2;
		const int startX = max(clampedRoi.x, centerX - bandWidth / 2);
		const int endX = min(clampedRoi.x + clampedRoi.width, startX + bandWidth);

		for (int yOffset = 0; yOffset < clampedRoi.height; ++yOffset)
		{
			double sum = 0.0;
			int count = 0;
			const int y = clampedRoi.y + yOffset;
			for (int x = startX; x < endX; ++x)
			{
				const float height = height32f.at<float>(y, x);
				if (isfinite(height))
				{
					sum += static_cast<double>(height);
					++count;
				}
			}

			if (count > 0)
			{
				profile[static_cast<size_t>(yOffset)] = static_cast<float>(sum / static_cast<double>(count));
			}
		}

		return profile;
	}

	void DrawProfileLine(
		Mat& view,
		const Rect& plotRect,
		const vector<float>& profile,
		double lowValue,
		double highValue,
		const Scalar& color,
		int thickness)
	{
		if (profile.size() < 2 || highValue <= lowValue)
		{
			return;
		}

		vector<Point> segment;
		for (int i = 0; i < static_cast<int>(profile.size()); ++i)
		{
			const float value = profile[static_cast<size_t>(i)];
			if (!isfinite(value))
			{
				if (segment.size() >= 2)
				{
					polylines(view, segment, false, color, thickness, LINE_AA);
				}
				segment.clear();
				continue;
			}

			const double xRatio = profile.size() <= 1 ? 0.0 : static_cast<double>(i) / static_cast<double>(profile.size() - 1);
			const double yRatio = (static_cast<double>(value) - lowValue) / (highValue - lowValue);
			const int x = plotRect.x + static_cast<int>(xRatio * plotRect.width);
			const int y = plotRect.y + plotRect.height - static_cast<int>(ClampDouble(yRatio, 0.0, 1.0) * plotRect.height);
			segment.emplace_back(x, y);
		}

		if (segment.size() >= 2)
		{
			polylines(view, segment, false, color, thickness, LINE_AA);
		}
	}

	Mat CreateManualRoiHistogramView(const Mat& currentHeight32f, const Rect& manualRoi)
	{
		vector<float> currentSamples = CollectRoiHeightSamples(currentHeight32f, manualRoi);
		double lowValue = 0.0;
		double highValue = 0.0;
		if (!ComputeRobustRange(currentSamples, lowValue, highValue))
		{
			return CreateBlankGraphView(L"선택 ROI 높이 샘플이 부족합니다");
		}

		const ManualRoiHeightStats stats = ComputeManualRoiHeightStats(currentHeight32f, manualRoi);
		Mat view(kGraphViewSize, CV_8UC3, Scalar(255, 255, 255));
		const Rect plotRect(58, 30, view.cols - 96, view.rows - 86);
		rectangle(view, Rect(0, 0, view.cols - 1, view.rows - 1), kGraphPanelBorder, 1);

		const int binCount = GetHistogramBinCount(plotRect);
		const int maxCount = ComputeHistogramMaxCount(currentSamples, binCount, lowValue, highValue);
		DrawPlotFrame(view, plotRect, lowValue, highValue);
		DrawHistogramLine(view, plotRect, currentSamples, lowValue, highValue, kGraphBlack, 1, maxCount);
		DrawXAxisHeightTicks(view, plotRect, lowValue, highValue);
		DrawYAxisCountTicks(view, plotRect, maxCount);
		DrawVerticalGraphValue(view, plotRect, stats.medianHeightMm, lowValue, highValue, kGraphBlue, 1);
		DrawVerticalGraphValue(view, plotRect, stats.p95HeightMm, lowValue, highValue, kGraphBlue, 1);
		DrawGraphAxisLabels(view, plotRect, L"X축: 높이(mm)", L"Y축: 픽셀 수");
		return view;
	}

	Mat CreateManualRoiReferenceHistogramView(const Mat& referenceHeight32f, const Mat& currentHeight32f, const Rect& manualRoi)
	{
		if (referenceHeight32f.empty() || currentHeight32f.empty() ||
			referenceHeight32f.size() != currentHeight32f.size())
		{
			return CreateBlankGraphView(L"선택 ROI 기준 데이터가 없습니다");
		}

		vector<float> referenceSamples = CollectRoiHeightSamples(referenceHeight32f, manualRoi);
		vector<float> currentSamples = CollectRoiHeightSamples(currentHeight32f, manualRoi);
		const vector<float>& currentDisplaySamples = currentSamples;
		vector<float> mergedSamples = referenceSamples;
		mergedSamples.insert(mergedSamples.end(), currentDisplaySamples.begin(), currentDisplaySamples.end());

		double lowValue = 0.0;
		double highValue = 0.0;
		if (!ComputeRobustRange(mergedSamples, lowValue, highValue))
		{
			return CreateBlankGraphView(L"선택 ROI 기준/현재 샘플이 부족합니다");
		}

		const double referenceMedian = static_cast<double>(ComputeMedianValue(referenceSamples));
		const double currentMedian = static_cast<double>(ComputeMedianValue(currentDisplaySamples));
		Mat view(kGraphViewSize, CV_8UC3, Scalar(255, 255, 255));
		const Rect plotRect(58, 30, view.cols - 96, view.rows - 86);
		rectangle(view, Rect(0, 0, view.cols - 1, view.rows - 1), kGraphPanelBorder, 1);

		const int binCount = GetHistogramBinCount(plotRect);
		const int referenceMaxCount = ComputeHistogramMaxCount(referenceSamples, binCount, lowValue, highValue);
		const int currentMaxCount = ComputeHistogramMaxCount(currentDisplaySamples, binCount, lowValue, highValue);
		const int maxCount = max(referenceMaxCount, currentMaxCount);
		DrawPlotFrame(view, plotRect, lowValue, highValue);
		DrawHistogramLine(view, plotRect, referenceSamples, lowValue, highValue, kGraphRed, 3, maxCount);
		DrawHistogramLine(view, plotRect, currentDisplaySamples, lowValue, highValue, kGraphBlack, 1, maxCount);
		DrawXAxisHeightTicks(view, plotRect, lowValue, highValue);
		DrawYAxisCountTicks(view, plotRect, maxCount);
		DrawVerticalGraphValue(view, plotRect, referenceMedian - kHistogramToleranceMm, lowValue, highValue, kGraphBlue, 1);
		DrawVerticalGraphValue(view, plotRect, referenceMedian + kHistogramToleranceMm, lowValue, highValue, kGraphBlue, 1);
		DrawVerticalGraphValue(view, plotRect, referenceMedian, lowValue, highValue, kGraphRed, 3);
		DrawVerticalGraphValue(view, plotRect, currentMedian, lowValue, highValue, kGraphBlack, 1);
		DrawGraphAxisLabels(view, plotRect, L"X축: 높이(mm)", L"Y축: 픽셀 수");
		return view;
	}

	Mat CreateManualRoiProfileView(const Mat& referenceHeight32f, const Mat& currentHeight32f, const Rect& manualRoi, bool verticalProfile)
	{
		if (currentHeight32f.empty())
		{
			return CreateBlankGraphView(L"선택 ROI 프로파일 데이터가 없습니다");
		}

		vector<float> currentProfile = verticalProfile
			? BuildVerticalRoiProfile(currentHeight32f, manualRoi)
			: BuildHorizontalRoiProfile(currentHeight32f, manualRoi);
		vector<float> referenceProfile;
		if (!referenceHeight32f.empty() && referenceHeight32f.size() == currentHeight32f.size())
		{
			referenceProfile = verticalProfile
				? BuildVerticalRoiProfile(referenceHeight32f, manualRoi)
				: BuildHorizontalRoiProfile(referenceHeight32f, manualRoi);
		}
		const vector<float>& currentDisplayProfile = currentProfile;

		vector<float> mergedSamples;
		const auto appendFiniteProfile = [&](const vector<float>& profile)
		{
			for (float value : profile)
			{
				if (isfinite(value))
				{
					mergedSamples.push_back(value);
				}
			}
		};
		appendFiniteProfile(currentDisplayProfile);
		appendFiniteProfile(referenceProfile);

		double lowValue = 0.0;
		double highValue = 0.0;
		if (!ComputeRobustRange(mergedSamples, lowValue, highValue))
		{
			return CreateBlankGraphView(L"선택 ROI 프로파일 샘플이 부족합니다");
		}

		Mat view(kGraphViewSize, CV_8UC3, Scalar(255, 255, 255));
		const Rect plotRect(58, 30, view.cols - 96, view.rows - 86);
		rectangle(view, Rect(0, 0, view.cols - 1, view.rows - 1), kGraphPanelBorder, 1);

		DrawPlotFrame(view, plotRect, lowValue, highValue);
		DrawYAxisValueTicks(view, plotRect, lowValue, highValue);
		DrawProfileXAxisTicks(view, plotRect, static_cast<int>(currentDisplayProfile.size()));
		if (!referenceProfile.empty())
		{
			DrawProfileLine(view, plotRect, referenceProfile, lowValue, highValue, kGraphRed, 3);
		}
		DrawProfileLine(view, plotRect, currentDisplayProfile, lowValue, highValue, kGraphBlack, 1);
		DrawGraphAxisLabels(
			view,
			plotRect,
			verticalProfile ? L"Y 방향 위치(px)" : L"X 방향 위치(px)",
			verticalProfile ? L"Y 방향 높이(mm)" : L"X 방향 높이(mm)");
		return view;
	}

	Mat CreateRoiProfileView(const Mat& referenceHeight32f, const Mat& currentHeight32f, int selectedRoiIndex, bool verticalProfile)
	{
		if (!kUsePresetInspectionRois ||
			referenceHeight32f.empty() || currentHeight32f.empty() ||
			selectedRoiIndex < 0 || selectedRoiIndex >= static_cast<int>(kInspectionRois.size()))
		{
			return CreateBlankGraphView(L"ROI 프로파일 데이터가 없습니다");
		}

		const InspectionRoi& roi = kInspectionRois[static_cast<size_t>(selectedRoiIndex)];
		vector<float> referenceProfile = verticalProfile
			? BuildVerticalRoiProfile(referenceHeight32f, roi.rect)
			: BuildHorizontalRoiProfile(referenceHeight32f, roi.rect);
		vector<float> currentProfile = verticalProfile
			? BuildVerticalRoiProfile(currentHeight32f, roi.rect)
			: BuildHorizontalRoiProfile(currentHeight32f, roi.rect);
		const vector<float>& currentDisplayProfile = currentProfile;
		vector<float> mergedSamples;
		const auto appendFiniteProfile = [&](const vector<float>& profile)
		{
			for (float value : profile)
			{
				if (isfinite(value))
				{
					mergedSamples.push_back(value);
				}
			}
		};
		appendFiniteProfile(referenceProfile);
		appendFiniteProfile(currentDisplayProfile);

		double lowValue = 0.0;
		double highValue = 0.0;
		if (!ComputeRobustRange(mergedSamples, lowValue, highValue))
		{
			return CreateBlankGraphView(L"ROI 프로파일 샘플이 부족합니다");
		}

		Mat view(kGraphViewSize, CV_8UC3, Scalar(255, 255, 255));
		const Rect plotRect(58, 30, view.cols - 96, view.rows - 86);
		rectangle(view, Rect(0, 0, view.cols - 1, view.rows - 1), kGraphPanelBorder, 1);

		DrawPlotFrame(view, plotRect, lowValue, highValue);
		DrawYAxisValueTicks(view, plotRect, lowValue, highValue);
		DrawProfileXAxisTicks(view, plotRect, static_cast<int>(currentDisplayProfile.size()));
		DrawProfileLine(view, plotRect, referenceProfile, lowValue, highValue, kGraphRed, 3);
		DrawProfileLine(view, plotRect, currentDisplayProfile, lowValue, highValue, kGraphBlack, 1);
		DrawGraphAxisLabels(
			view,
			plotRect,
			verticalProfile ? L"Y 방향 위치(px)" : L"X 방향 위치(px)",
			verticalProfile ? L"Y 방향 높이(mm)" : L"X 방향 높이(mm)");
		return view;
	}

	Scalar MakeDivergingErrorColor(double value, double maxAbsValue)
	{
		if (maxAbsValue <= 0.0 || !isfinite(value))
		{
			return Scalar(0, 0, 0);
		}

		const double ratio = ClampDouble(abs(value) / maxAbsValue, 0.0, 1.0);
		const int fade = static_cast<int>((1.0 - ratio) * 235.0 + 15.0);
		if (value >= 0.0)
		{
			
			return Scalar(fade, fade, 235);
		}

		
		return Scalar(235, fade, fade);
	}

	Mat CreateHeightErrorHeatmapView(const Mat& referenceHeight32f, const Mat& currentHeight32f)
	{
		if (referenceHeight32f.empty() || currentHeight32f.empty() ||
			referenceHeight32f.size() != currentHeight32f.size())
		{
			return CreateBlankGraphView(L"오차 히트맵 기준 데이터가 없습니다");
		}

		vector<float> absErrors;
		absErrors.reserve(static_cast<size_t>(currentHeight32f.rows * currentHeight32f.cols / 4));
		for (int y = 0; y < currentHeight32f.rows; y += 2)
		{
			const float* referenceRow = referenceHeight32f.ptr<float>(y);
			const float* currentRow = currentHeight32f.ptr<float>(y);
			for (int x = 0; x < currentHeight32f.cols; x += 2)
			{
				const float referenceValue = referenceRow[x];
				const float currentValue = currentRow[x];
				if (isfinite(referenceValue) && isfinite(currentValue))
				{
					absErrors.push_back(static_cast<float>(abs(static_cast<double>(currentValue - referenceValue))));
				}
			}
		}

		if (absErrors.size() < 10)
		{
			return CreateBlankGraphView(L"오차 히트맵 유효 픽셀이 부족합니다");
		}

		sort(absErrors.begin(), absErrors.end());
		const size_t robustIndex = static_cast<size_t>(0.95 * static_cast<double>(absErrors.size() - 1));
		const double maxAbsValue = max(0.5, static_cast<double>(absErrors[robustIndex]));

		Mat view(currentHeight32f.size(), CV_8UC3, Scalar(0, 0, 0));
		for (int y = 0; y < currentHeight32f.rows; ++y)
		{
			const float* referenceRow = referenceHeight32f.ptr<float>(y);
			const float* currentRow = currentHeight32f.ptr<float>(y);
			Vec3b* viewRow = view.ptr<Vec3b>(y);
			for (int x = 0; x < currentHeight32f.cols; ++x)
			{
				const float referenceValue = referenceRow[x];
				const float currentValue = currentRow[x];
				if (!isfinite(referenceValue) || !isfinite(currentValue))
				{
					continue;
				}

				const double error = static_cast<double>(currentValue - referenceValue);
				const Scalar color = MakeDivergingErrorColor(error, maxAbsValue);
				viewRow[x] = Vec3b(
					static_cast<unsigned char>(color[0]),
					static_cast<unsigned char>(color[1]),
					static_cast<unsigned char>(color[2]));
			}
		}

		if (kUsePresetInspectionRois)
		{
			for (const InspectionRoi& roi : kInspectionRois)
			{
				const Rect clampedRoi = ClampRoiToImage(roi.rect, view.size());
				if (clampedRoi.width > 0 && clampedRoi.height > 0)
				{
					rectangle(view, clampedRoi, Scalar(255, 0, 255), 2, LINE_AA);
				}
			}
		}
		return view;
	}

	Mat CreateManualRoiErrorHeatmapView(const Mat& referenceHeight32f, const Mat& currentHeight32f, const Rect& manualRoi)
	{
		Mat view = CreateHeightErrorHeatmapView(referenceHeight32f, currentHeight32f);
		if (!view.empty() && !currentHeight32f.empty() && view.size() == currentHeight32f.size())
		{
			const Rect clampedRoi = ClampRoiToImage(manualRoi, view.size());
			if (clampedRoi.width > 0 && clampedRoi.height > 0)
			{
				rectangle(view, clampedRoi, Scalar(255, 0, 255), 2, LINE_AA);
			}
		}
		return view;
	}

	Mat CreateDepthDifferenceView(const Mat& referenceDepth32f, const Mat& comparisonDepth32f, const wchar_t* emptyMessage)
	{
		if (referenceDepth32f.empty() || comparisonDepth32f.empty() ||
			referenceDepth32f.type() != CV_32FC1 || comparisonDepth32f.type() != CV_32FC1 ||
			referenceDepth32f.size() != comparisonDepth32f.size())
		{
			return CreateBlankGraphView(emptyMessage);
		}

		vector<float> absDifferences;
		absDifferences.reserve(static_cast<size_t>(referenceDepth32f.rows * referenceDepth32f.cols / 4));
		for (int y = 0; y < referenceDepth32f.rows; y += 2)
		{
			const float* referenceRow = referenceDepth32f.ptr<float>(y);
			const float* comparisonRow = comparisonDepth32f.ptr<float>(y);
			for (int x = 0; x < referenceDepth32f.cols; x += 2)
			{
				const float referenceDepth = referenceRow[x];
				const float comparisonDepth = comparisonRow[x];
				if (referenceDepth > 0.0f && comparisonDepth > 0.0f && isfinite(referenceDepth) && isfinite(comparisonDepth))
				{
					
					absDifferences.push_back(static_cast<float>(abs(static_cast<double>(referenceDepth - comparisonDepth))));
				}
			}
		}

		if (absDifferences.size() < 10)
		{
			return CreateBlankGraphView(L"비교 유효 픽셀이 부족합니다");
		}

		sort(absDifferences.begin(), absDifferences.end());
		const size_t robustIndex = static_cast<size_t>(0.95 * static_cast<double>(absDifferences.size() - 1));
		const double maxAbsValue = max(0.5, static_cast<double>(absDifferences[robustIndex]));

		Mat view(referenceDepth32f.size(), CV_8UC3, Scalar(0, 0, 0));
		for (int y = 0; y < referenceDepth32f.rows; ++y)
		{
			const float* referenceRow = referenceDepth32f.ptr<float>(y);
			const float* comparisonRow = comparisonDepth32f.ptr<float>(y);
			Vec3b* viewRow = view.ptr<Vec3b>(y);
			for (int x = 0; x < referenceDepth32f.cols; ++x)
			{
				const float referenceDepth = referenceRow[x];
				const float comparisonDepth = comparisonRow[x];
				if (referenceDepth <= 0.0f || comparisonDepth <= 0.0f ||
					!isfinite(referenceDepth) || !isfinite(comparisonDepth))
				{
					continue;
				}

				const double heightDifference = static_cast<double>(referenceDepth - comparisonDepth);
				const Scalar color = MakeDivergingErrorColor(heightDifference, maxAbsValue);
				viewRow[x] = Vec3b(
					static_cast<unsigned char>(color[0]),
					static_cast<unsigned char>(color[1]),
					static_cast<unsigned char>(color[2]));
			}
		}

		return view;
	}

	void DrawInspectionRois(Mat& view)
	{
		if (!kUsePresetInspectionRois || view.empty())
		{
			return;
		}

		if (view.channels() == 1)
		{
			cvtColor(view, view, COLOR_GRAY2BGR);
		}

		for (const InspectionRoi& roi : kInspectionRois)
		{
			const Rect clampedRoi = ClampRoiToImage(roi.rect, view.size());
			if (clampedRoi.width <= 0 || clampedRoi.height <= 0)
			{
				continue;
			}

			
			
			rectangle(view, clampedRoi, Scalar(255, 0, 255), 2, LINE_AA);
		}
	}

	bool MakeSharedRectifiedBoardRoi(
		const vector<Point2f>& leftQuad,
		const vector<Point2f>& rightQuad,
		const Size& imageSize,
		Rect& sharedRoi)
	{
		if (leftQuad.size() != 4 || rightQuad.size() != 4 || imageSize.width <= 0 || imageSize.height <= 0)
		{
			return false;
		}

		const Rect leftBounds = boundingRect(leftQuad);
		const Rect rightBounds = boundingRect(rightQuad);

		
		
		const int horizontalMargin = max(12, min(imageSize.width / 80, 24));
		const int verticalMargin = max(8, min(imageSize.height / 80, 16));

		const int left = min(leftBounds.x, rightBounds.x) - horizontalMargin;
		const int right = max(leftBounds.x + leftBounds.width, rightBounds.x + rightBounds.width) + horizontalMargin;

		
		int top = max(leftBounds.y, rightBounds.y) - verticalMargin;
		int bottom = min(leftBounds.y + leftBounds.height, rightBounds.y + rightBounds.height) + verticalMargin;
		if (bottom - top < 64)
		{
			top = min(leftBounds.y, rightBounds.y) - verticalMargin;
			bottom = max(leftBounds.y + leftBounds.height, rightBounds.y + rightBounds.height) + verticalMargin;
		}

		sharedRoi = ClampRoiToImage(Rect(left, top, right - left, bottom - top), imageSize);
		return sharedRoi.width >= 64 && sharedRoi.height >= 64;
	}

	const UINT kPopupDepth3DGraphId = 50001;

	
	
	class CDepth3DPopupWnd : public CFrameWnd
	{
	public:
		CDepth3DPopupWnd(const Mat& depth32f, double referenceDepthMm)
			: m_depth32f(depth32f.clone())
			, m_referenceDepthMm(referenceDepthMm)
			, m_autoDelete(false)
		{
		}

		BOOL CreatePopup(CWnd* pOwner)
		{
			CRect popupRect(120, 80, 1120, 760);
			const BOOL created = Create(
				nullptr,
				_T("OpenGL 3D Depth Map"),
				WS_OVERLAPPEDWINDOW,
				popupRect,
				nullptr);

			if (created && pOwner != nullptr)
			{
				SetOwner(pOwner);
			}
			if (created)
			{
				m_autoDelete = true;
			}

			return created;
		}

	protected:
		afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct)
		{
			if (CFrameWnd::OnCreate(lpCreateStruct) == -1)
			{
				return -1;
			}

			CRect graphRect;
			GetClientRect(&graphRect);
			graphRect.DeflateRect(8, 8);

			if (!m_graph.Create(
				nullptr,
				_T("Popup 3D Depth Graph"),
				WS_CHILD | WS_VISIBLE | WS_BORDER,
				graphRect,
				this,
				kPopupDepth3DGraphId))
			{
				return -1;
			}

			
			m_graph.m_nGraphType = G3D_SURFACE;
			m_graph.SetDepthMap(m_depth32f, m_referenceDepthMm, 120, 68);
			return 0;
		}

		afx_msg void OnSize(UINT nType, int cx, int cy)
		{
			CFrameWnd::OnSize(nType, cx, cy);

			if (::IsWindow(m_graph.GetSafeHwnd()))
			{
				CRect graphRect;
				GetClientRect(&graphRect);
				graphRect.DeflateRect(8, 8);
				m_graph.MoveWindow(&graphRect);
				m_graph.Invalidate(FALSE);
			}
		}

		void PostNcDestroy() override
		{
			if (m_autoDelete)
			{
				delete this;
			}
		}

		DECLARE_MESSAGE_MAP()

	private:
		CDepthGraph3D m_graph;
		Mat m_depth32f;
		double m_referenceDepthMm;
		bool m_autoDelete;
	};

	BEGIN_MESSAGE_MAP(CDepth3DPopupWnd, CFrameWnd)
		ON_WM_CREATE()
		ON_WM_SIZE()
	END_MESSAGE_MAP()
}




class CAboutDlg : public CDialogEx
{
public:
	CAboutDlg();


#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_ABOUTBOX };
#endif

	protected:
	virtual void DoDataExchange(CDataExchange* pDX);    


protected:
	DECLARE_MESSAGE_MAP()
};

CAboutDlg::CAboutDlg() : CDialogEx(IDD_ABOUTBOX)
{
}

void CAboutDlg::DoDataExchange(CDataExchange* pDX)
{
	CDialogEx::DoDataExchange(pDX);
}

BEGIN_MESSAGE_MAP(CAboutDlg, CDialogEx)
END_MESSAGE_MAP()






CCameraCalibrationDlg::CCameraCalibrationDlg(CWnd* pParent )
	: CDialogEx(IDD_CAMERA_CALIBRATION_DIALOG, pParent)
	, m_boardYAlignmentError(0.0)
	, m_boardDisparityEstimate(0.0)
	, m_pendingUploadDisparityEstimate(0.0)
	, m_pendingUploadYAlignmentError(0.0)
	, m_lastDepth3DReferenceDepthMm(0.0)
	, m_pendingUploadSgbmElapsedMs(0)
	, m_activeBaselineId(0)
	, m_activeBaselineVersion(0)
	, m_pendingUploadBaselineId(0)
	, m_lastBaselineSampleRunIndex(0)
	, m_hasBoardRoi(false)
	, m_hasManualPartRoi(false)
	, m_isSelectingManualPartRoi(false)
	, m_hasPendingUpload(false)
	, m_pendingUploadPlaneCorrectionApplied(false)
	, m_runIndex(0)
	, m_pendingUploadRunIndex(0)
	, m_scrollPosY(0)
	, m_contentHeight(0)
	, m_activeChildViewIndex(0)
	, m_selectedComponentRoiIndex(-1)
	, m_selectedLogicalRoiIndex(-1)
	, m_inspectionAlgorithmMode(InspectionAlgorithmMode::Sgbm)
{
	m_hIcon = AfxGetApp()->LoadIcon(IDR_MAINFRAME);
	m_pendingUploadAlgorithmName = _T("SGBM");
	ResetComponentRoisToPresetLayout();
}

void CCameraCalibrationDlg::DoDataExchange(CDataExchange* pDX)
{
	CDialogEx::DoDataExchange(pDX);
}

void CCameraCalibrationDlg::InitializeResultTable()
{
	m_pipelineView.InitializeResultTable();
}

void CCameraCalibrationDlg::InitializeRoiResultTable()
{
	m_finalDepthView.InitializeSampleSummaryTable();
}

void CCameraCalibrationDlg::AppendMetricRow(const CString& methodName, const StereoMatchingMetrics& metrics)
{
	m_pipelineView.AppendMetricRow(m_runIndex, methodName, metrics);
}

void CCameraCalibrationDlg::AppendInspectionRoiRow(
	const CString& roiName,
	double averageHeightMm,
	double maxHeightMm)
{
	m_pipelineView.AppendInspectionRoiRow(roiName, averageHeightMm, maxHeightMm);
}

void CCameraCalibrationDlg::UpdateSampleSummaryTable(
	const vector<ComponentMeasurement>& measurements,
	const vector<ComponentDefect>& defects)
{
	const auto formatMm = [](double value)
	{
		if (!isfinite(value))
		{
			return CString(_T("-"));
		}

		CString text;
		text.Format(_T("%.2f mm"), value);
		return text;
	};
	const auto formatStd = [](double value)
	{
		if (!isfinite(value))
		{
			return CString(_T("-"));
		}

		CString text;
		text.Format(_T("%.2f"), value);
		return text;
	};
	const auto toDisplayStatus = [](const ComponentMeasurement& measurement, const ComponentDefect* defect)
	{
		const CString defectType = defect != nullptr ? defect->defectType : CString();
		if (!measurement.valid || defectType == _T("ERROR"))
		{
			return CString(_T("오류"));
		}
		if (measurement.roi.componentName == _T("기울기 검사") &&
			defect != nullptr &&
			defect->defectType == _T("DAMAGED") &&
			defect->note.Find(_T("기울어짐")) >= 0)
		{
			return CString(_T("기울어짐"));
		}
		if (defectType == _T("OK"))
		{
			return CString(_T("정상"));
		}
		if (defectType == _T("MISSING"))
		{
			return CString(_T("부품 없음"));
		}
		if (defectType == _T("LIFTED"))
		{
			return CString(_T("들뜸"));
		}
		if (defectType == _T("DAMAGED"))
		{
			return CString(_T("파손"));
		}
		if (defectType == _T("REVIEW"))
		{
			return CString(_T("검토"));
		}
		return defectType.IsEmpty() ? CString(_T("검토")) : defectType;
	};
	const auto findDefect = [&defects](const ComponentMeasurement& measurement)
	{
		for (const ComponentDefect& defect : defects)
		{
			if (defect.measurement.roi.componentCode == measurement.roi.componentCode)
			{
				return &defect;
			}
		}
		return static_cast<const ComponentDefect*>(nullptr);
	};
	const auto findValidBaseline = [this](const ComponentMeasurement& measurement)
	{
		for (const ComponentBaseline& baseline : m_activeBaselineRois)
		{
			if (baseline.roi.componentCode != measurement.roi.componentCode)
			{
				continue;
			}
			if (baseline.meanHeightMm > 0.0 && isfinite(baseline.meanHeightMm))
			{
				return &baseline;
			}
			break;
		}
		return static_cast<const ComponentBaseline*>(nullptr);
	};
	const auto buildReason = [](const ComponentMeasurement& measurement, const ComponentDefect* defect, double differenceMm)
	{
		if (!measurement.valid)
		{
			return CString(_T("실제 ROI에서 유효 높이 픽셀 부족"));
		}
		if (defect == nullptr)
		{
			return CString(_T("실제 측정값 있음 / 판정 결과 없음"));
		}
		if (defect->defectType == _T("REVIEW"))
		{
			return CString(_T("활성 정상 기준 없음 - 실제 높이만 표시"));
		}
		if (!isfinite(differenceMm))
		{
			return defect->note.IsEmpty() ? CString(_T("실제 측정값 기준 판정")) : defect->note;
		}

		CString reason;
		if (defect->defectType == _T("OK"))
		{
			reason.Format(_T("정상 기준 대비 %.2f mm"), differenceMm);
		}
		else if (defect->defectType == _T("LIFTED"))
		{
			reason.Format(_T("정상 기준보다 %.2f mm 높음"), max(0.0, differenceMm));
		}
		else if (defect->defectType == _T("MISSING"))
		{
			reason.Format(_T("정상 기준보다 %.2f mm 낮거나 유효 픽셀 부족"), max(0.0, -differenceMm));
		}
		else if (defect->defectType == _T("DAMAGED"))
		{
			reason.Format(_T("정상 기준 대비 %.2f mm / %s"), differenceMm, defect->note.GetString());
		}
		else if (defect->defectType == _T("ERROR"))
		{
			reason = defect->note;
		}
		else
		{
			reason = defect->note.IsEmpty() ? CString(_T("실제 측정값 기준 판정")) : defect->note;
		}
		return reason;
	};

	vector<vector<CString>> rows;
	m_lastSampleSummaryRows.clear();
	m_lastSampleSummaryRows.reserve(measurements.size());

	for (const ComponentMeasurement& measurement : measurements)
	{
		const ComponentDefect* defect = findDefect(measurement);
		const ComponentBaseline* baseline = findValidBaseline(measurement);

		SampleSummaryDisplayRow displayRow;
		displayRow.partName = measurement.roi.componentName;
		displayRow.defectStatus = toDisplayStatus(measurement, defect);
		displayRow.averageHeightMm = measurement.valid ? measurement.meanHeightMm : numeric_limits<double>::quiet_NaN();
		displayRow.maxHeightMm = measurement.valid ? measurement.maxHeightMm : numeric_limits<double>::quiet_NaN();
		displayRow.stddevMm = measurement.valid ? measurement.stdHeightMm : numeric_limits<double>::quiet_NaN();
		displayRow.inspectionValidPercent = measurement.validPercent;

		if (baseline != nullptr)
		{
			displayRow.baselineHeightMm = baseline->meanHeightMm;
			displayRow.baselineValidPercent = baseline->validPercentMean;
		}

		if (isfinite(displayRow.averageHeightMm) && isfinite(displayRow.baselineHeightMm))
		{
			displayRow.differenceMm = displayRow.averageHeightMm - displayRow.baselineHeightMm;
		}

		displayRow.decisionReason = buildReason(measurement, defect, displayRow.differenceMm);
		m_lastSampleSummaryRows.push_back(displayRow);

		rows.push_back(
			{
				displayRow.partName,
				displayRow.defectStatus,
				formatMm(displayRow.averageHeightMm),
				formatMm(displayRow.maxHeightMm),
				formatStd(displayRow.stddevMm),
				formatMm(displayRow.baselineHeightMm),
				formatMm(displayRow.differenceMm),
				displayRow.decisionReason
			});
	}

	m_finalDepthView.SetSampleSummaryRows(rows);
}

const CCameraCalibrationDlg::SampleSummaryDisplayRow* CCameraCalibrationDlg::GetSampleSummaryDisplayRow(int logicalRoiIndex) const
{
	if (logicalRoiIndex < 0 || logicalRoiIndex >= static_cast<int>(m_lastSampleSummaryRows.size()))
	{
		return nullptr;
	}

	return &m_lastSampleSummaryRows[static_cast<size_t>(logicalRoiIndex)];
}

void CCameraCalibrationDlg::ConfigureSgbmOnlyView()
{
	m_pipelineView.ConfigureSgbmOnlyView();

	CWnd* pRunButton = GetDlgItem(IDC_RUN_MATCHING);
	if (pRunButton == nullptr && ::IsWindow(m_finalDepthView.GetSafeHwnd()))
	{
		pRunButton = m_finalDepthView.GetDlgItem(IDC_RUN_MATCHING);
	}
	if (pRunButton != nullptr)
	{
		pRunButton->SetWindowText(_T("검사실행"));
	}
}

void CCameraCalibrationDlg::ConfigureGraphDescriptionLabels()
{
	m_pipelineView.RefreshViewRects();
}

CString CCameraCalibrationDlg::GetSelectedInspectionAlgorithmName() const
{
	if (m_inspectionAlgorithmMode == InspectionAlgorithmMode::SgmAdCensus)
	{
		return _T("SGM+AD-Census+CBCA");
	}

	return _T("SGBM");
}

void CCameraCalibrationDlg::SyncInspectionAlgorithmRadioButtons()
{
	if (!::IsWindow(m_finalDepthView.GetSafeHwnd()))
	{
		return;
	}

	const UINT checkedId = (m_inspectionAlgorithmMode == InspectionAlgorithmMode::SgmAdCensus)
		? IDC_ALGO_SGM_ADVANCED
		: IDC_ALGO_SGBM;
	m_finalDepthView.CheckRadioButton(IDC_ALGO_SGBM, IDC_ALGO_SGM_ADVANCED, checkedId);
}

Mat CCameraCalibrationDlg::CreateManualRoiOverlay(const Mat& baseFrame) const
{
	if (baseFrame.empty())
	{
		return Mat();
	}

	Mat overlay;
	if (baseFrame.channels() == 1)
	{
		cvtColor(baseFrame, overlay, COLOR_GRAY2BGR);
	}
	else
	{
		overlay = baseFrame.clone();
	}

	DrawRegisteredRoiOverlay(overlay);

	if (!m_hasManualPartRoi && !m_isSelectingManualPartRoi)
	{
		return overlay;
	}

	const Rect imageBounds(0, 0, overlay.cols, overlay.rows);
	const Rect roi = m_manualPartRoiRect & imageBounds;
	if (roi.width > 0 && roi.height > 0)
	{
		
		rectangle(overlay, roi, Scalar(255, 0, 255), 2, LINE_AA);
	}

	return overlay;
}

void CCameraCalibrationDlg::DrawRegisteredRoiOverlay(Mat& view) const
{
	if (view.empty())
	{
		return;
	}

	if (view.channels() == 1)
	{
		cvtColor(view, view, COLOR_GRAY2BGR);
	}

	const Rect imageBounds(0, 0, view.cols, view.rows);
	for (const ComponentRoiConfig& roi : m_componentRois)
	{
		const Rect clampedRoi = roi.rect & imageBounds;
		if (clampedRoi.width <= 0 || clampedRoi.height <= 0)
		{
			continue;
		}

		rectangle(view, clampedRoi, Scalar(255, 0, 255), 2, LINE_AA);
	}

	if (!m_componentRois.empty())
	{
		return;
	}

	if (kUsePresetInspectionRois)
	{
		for (const InspectionRoi& roi : kInspectionRois)
		{
			const Rect clampedRoi = roi.rect & imageBounds;
			if (clampedRoi.width > 0 && clampedRoi.height > 0)
			{
				rectangle(view, clampedRoi, Scalar(255, 0, 255), 2, LINE_AA);
			}
		}
	}
}

void CCameraCalibrationDlg::RefreshDisplayedRoiOverlays()
{
	if (!m_rawDisparityView.empty())
	{
		DisplayFrame(VIEW_RAW_DISPARITY, m_rawDisparityView);
	}
	if (!m_rawDepthView.empty())
	{
		DisplayFrame(VIEW_RAW_DEPTH, m_rawDepthView);
	}
	if (!m_gaussianDepthView.empty())
	{
		DisplayFrame(VIEW_FILTERED_DEPTH, m_gaussianDepthView);
	}
	if (!m_bilateralDepthView.empty())
	{
		DisplayFinalDepthWithManualRoi();
	}
	RefreshRoiOverviewDisplay();
	if (!m_claheDepthView.empty())
	{
		DisplayFrame(VIEW_CLAHE_DEPTH, m_claheDepthView);
	}
	if (!m_wlsDepthView.empty())
	{
		DisplayFrame(VIEW_WLS_DEPTH, m_wlsDepthView);
	}
	if (!m_claheWlsDepthView.empty())
	{
		DisplayFrame(VIEW_CLAHE_WLS_DEPTH, m_claheWlsDepthView);
	}
}

void CCameraCalibrationDlg::RedisplayCurrentInspectionViews()
{
	if (!m_matchingLeftView.empty())
	{
		DisplayFrame(VIEW_MATCH_LEFT, m_matchingLeftView);
	}
	if (!m_matchingRightView.empty())
	{
		DisplayFrame(VIEW_MATCH_RIGHT, m_matchingRightView);
	}
	if (!m_selectedRoiView.empty())
	{
		DisplayFrame(VIEW_SELECTED_ROI, m_selectedRoiView);
	}
	if (!m_binaryMaskView.empty())
	{
		DisplayFrame(VIEW_BINARY_MASK, m_binaryMaskView);
	}
	if (!m_contourResultView.empty())
	{
		DisplayFrame(VIEW_CONTOUR_RESULT, m_contourResultView);
	}
	if (!m_boardLeftView.empty())
	{
		DisplayFrame(VIEW_WARPED_BOARD, m_boardLeftView);
	}
	if (!m_rawDisparityView.empty())
	{
		DisplayFrame(VIEW_RAW_DISPARITY, m_rawDisparityView);
	}
	if (!m_rawDepthView.empty())
	{
		DisplayFrame(VIEW_RAW_DEPTH, m_rawDepthView);
	}
	if (!m_gaussianDepthView.empty())
	{
		DisplayFrame(VIEW_FILTERED_DEPTH, m_gaussianDepthView);
	}
	if (!m_bilateralDepthView.empty())
	{
		DisplayFinalDepthWithManualRoi();
	}
	if (!m_roiHistogramView.empty())
	{
		DisplayFrame(VIEW_ROI_HISTOGRAM, m_roiHistogramView);
	}
	if (!m_referenceHistogramView.empty())
	{
		DisplayFrame(VIEW_REFERENCE_HISTOGRAM, m_referenceHistogramView);
	}
	if (!m_roiProfileView.empty())
	{
		DisplayFrame(VIEW_ROI_PROFILE, m_roiProfileView);
	}
	if (!m_heightErrorHeatmapView.empty())
	{
		DisplayFrame(VIEW_ERROR_HEATMAP, m_heightErrorHeatmapView);
	}
	if (!m_claheDepthView.empty())
	{
		DisplayFrame(VIEW_CLAHE_DEPTH, m_claheDepthView);
	}
	if (!m_claheDifferenceView.empty())
	{
		DisplayFrame(VIEW_CLAHE_DIFF, m_claheDifferenceView);
	}
	if (!m_wlsDepthView.empty())
	{
		DisplayFrame(VIEW_WLS_DEPTH, m_wlsDepthView);
	}
	if (!m_claheWlsDepthView.empty())
	{
		DisplayFrame(VIEW_CLAHE_WLS_DEPTH, m_claheWlsDepthView);
	}
	if (!m_lastDepth3DMap32f.empty() && m_lastDepth3DReferenceDepthMm > 0.0)
	{
		m_pipelineView.UpdateDepth3DGraph(m_lastDepth3DMap32f, m_lastDepth3DReferenceDepthMm);
	}
	RefreshRoiOverviewDisplay();
}

void CCameraCalibrationDlg::DisplayFinalDepthWithManualRoi()
{
	if (m_bilateralDepthView.empty())
	{
		return;
	}

	m_pipelineView.DisplayFrame(VIEW_FINAL_DEPTH, m_bilateralDepthView);
	m_finalDepthView.DisplayFinalDepth(CreateManualRoiOverlay(m_bilateralDepthView));
}

bool CCameraCalibrationDlg::TryConvertFinalDepthPointToImagePoint(const CPoint& screenPoint, Point& imagePoint) const
{
	if (m_bilateralDepthView.empty())
	{
		return false;
	}

	if (m_finalDepthView.TryConvertPointToImagePoint(screenPoint, m_bilateralDepthView, imagePoint))
	{
		return true;
	}

	return m_pipelineView.TryConvertFinalDepthPointToImagePoint(screenPoint, m_bilateralDepthView, imagePoint);
}

void CCameraCalibrationDlg::UpdateManualRoiCoordinateText()
{
	const auto setManualRoiText = [this](const CString& text)
	{
		m_finalDepthView.SetManualRoiText(text);
		m_pipelineView.SetManualRoiText(text);
	};

	CString targetText = _T("대상: 새 ROI");
	const vector<ComponentRoiConfig> currentRois = GetInspectionRoisForCurrentRun();
	if (m_selectedComponentRoiIndex >= 0 &&
		m_selectedComponentRoiIndex < static_cast<int>(currentRois.size()))
	{
		const int logicalIndex = m_selectedLogicalRoiIndex >= 0
			? m_selectedLogicalRoiIndex + 1
			: m_selectedComponentRoiIndex + 1;
		targetText.Format(
			_T("수정 대상: ROI%d / %s"),
			logicalIndex,
			currentRois[static_cast<size_t>(m_selectedComponentRoiIndex)].componentName.GetString());
	}

	if (!m_hasManualPartRoi && !m_isSelectingManualPartRoi)
	{
		CString text;
		text.Format(
			_T("부품 ROI 좌표\r\n%s\r\n\r\nFinal Depth Map에서\r\n마우스로 드래그\r\n\r\nREGISTER ROI:\r\n선택 ROI 수정\r\n또는 새 ROI 추가"),
			targetText.GetString());
		setManualRoiText(text);
		return;
	}

	const Rect roiRect = m_manualPartRoiRect;
	const int right = roiRect.x + max(0, roiRect.width - 1);
	const int bottom = roiRect.y + max(0, roiRect.height - 1);
	const int centerX = roiRect.x + roiRect.width / 2;
	const int centerY = roiRect.y + roiRect.height / 2;

	CString roiText;
	roiText.Format(
		_T("부품 ROI 좌표\r\n%s\r\nRect(%d,%d,%d,%d)\r\n좌상(%d,%d)\r\n우하(%d,%d)\r\n중심(%d,%d)"),
		targetText.GetString(),
		roiRect.x,
		roiRect.y,
		roiRect.width,
		roiRect.height,
		roiRect.x,
		roiRect.y,
		right,
		bottom,
		centerX,
		centerY);

	CString text;
	const SampleSummaryDisplayRow* selectedSummary = GetSampleSummaryDisplayRow(m_selectedLogicalRoiIndex);
	if (selectedSummary != nullptr)
	{
		const auto formatTextMm = [](double value)
		{
			if (!isfinite(value))
			{
				return CString(_T("-"));
			}

			CString formatted;
			formatted.Format(_T("%.2f mm"), value);
			return formatted;
		};
		const auto formatTextNumber = [](double value)
		{
			if (!isfinite(value))
			{
				return CString(_T("-"));
			}

			CString formatted;
			formatted.Format(_T("%.2f"), value);
			return formatted;
		};
		text.Format(
			_T("%s\r\n결함 유무: %s\r\n평균/기준: %s / %s\r\n차이: %s\r\n최대/표준편차: %s / %s\r\n근거: %s"),
			roiText.GetString(),
			selectedSummary->defectStatus.GetString(),
			formatTextMm(selectedSummary->averageHeightMm).GetString(),
			formatTextMm(selectedSummary->baselineHeightMm).GetString(),
			formatTextMm(selectedSummary->differenceMm).GetString(),
			formatTextMm(selectedSummary->maxHeightMm).GetString(),
			formatTextNumber(selectedSummary->stddevMm).GetString(),
			selectedSummary->decisionReason.GetString());
		setManualRoiText(text);
		return;
	}

	if (m_currentHeightMap32f.empty())
	{
		text.Format(
			_T("%s\r\n\r\n검사 실행 후\r\n높이값 표시"),
			roiText.GetString());
		setManualRoiText(text);
		return;
	}

	const ManualRoiHeightStats stats = ComputeManualRoiHeightStats(m_currentHeightMap32f, m_manualPartRoiRect);
	if (!stats.valid)
	{
		text.Format(
			_T("%s\r\n\r\n유효 높이 픽셀이\r\n부족합니다.\r\nValid %.1f%%\r\nHole %.1f%%"),
			roiText.GetString(),
			stats.validPercent,
			stats.holePercent);
		setManualRoiText(text);
		return;
	}

	text.Format(
		_T("%s\r\n\r\n평균 %.2f mm\r\n중앙 %.2f mm\r\n최대 %.2f mm\r\nP95 %.2f mm\r\n표준편차 %.2f\r\n범위 %.2f mm\r\nValid %.1f%%\r\nHole %.1f%%"),
		roiText.GetString(),
		stats.averageHeightMm,
		stats.medianHeightMm,
		stats.maxHeightMm,
		stats.p95HeightMm,
		stats.stddevHeightMm,
		stats.rangeHeightMm,
		stats.validPercent,
		stats.holePercent);
	setManualRoiText(text);
}

void CCameraCalibrationDlg::UpdateManualRoiInspectionViews()
{
	UpdateManualRoiCoordinateText();
	DisplayFinalDepthWithManualRoi();
	RefreshRoiOverviewDisplay();

	if (!m_hasManualPartRoi || m_currentHeightMap32f.empty())
	{
		return;
	}

	const bool hasReferenceHeight = !m_referenceHeightMap32f.empty() &&
		m_referenceHeightMap32f.size() == m_currentHeightMap32f.size();
	m_referenceHistogramView = hasReferenceHeight
		? CreateManualRoiReferenceHistogramView(m_referenceHeightMap32f, m_currentHeightMap32f, m_manualPartRoiRect)
		: Mat();
	m_roiHistogramView = hasReferenceHeight
		? m_referenceHistogramView.clone()
		: CreateManualRoiHistogramView(m_currentHeightMap32f, m_manualPartRoiRect);
	m_roiProfileView = CreateManualRoiProfileView(m_referenceHeightMap32f, m_currentHeightMap32f, m_manualPartRoiRect, false);
	m_roiProfileYView = CreateManualRoiProfileView(m_referenceHeightMap32f, m_currentHeightMap32f, m_manualPartRoiRect, true);
	m_heightErrorHeatmapView = CreateManualRoiErrorHeatmapView(m_referenceHeightMap32f, m_currentHeightMap32f, m_manualPartRoiRect);

	DisplayFrame(VIEW_ROI_HISTOGRAM, m_roiHistogramView);
	DisplayFrame(VIEW_REFERENCE_HISTOGRAM, m_referenceHistogramView);
	DisplayFrame(VIEW_ROI_PROFILE, m_roiProfileView);
	DisplayFrame(VIEW_ERROR_HEATMAP, m_heightErrorHeatmapView);
	DisplayFrame(VIEW_CLAHE_DEPTH, m_claheDepthView);
	DisplayFrame(VIEW_CLAHE_DIFF, m_claheDifferenceView);
	DisplayFrame(VIEW_WLS_DEPTH, m_wlsDepthView);
	DisplayFrame(VIEW_CLAHE_WLS_DEPTH, m_claheWlsDepthView);
}

void CCameraCalibrationDlg::RefreshRoiOverviewDisplay()
{
	vector<Rect> roiRects;
	const vector<ComponentRoiConfig> rois = GetInspectionRoisForCurrentRun();
	roiRects.reserve(rois.size());
	for (const ComponentRoiConfig& roi : rois)
	{
		roiRects.push_back(roi.rect);
	}

	Mat overviewSource;
	if (!m_boardLeftView.empty())
	{
		overviewSource = m_boardLeftView;
	}
	else if (!m_selectedRoiView.empty())
	{
		overviewSource = m_selectedRoiView;
	}
	else if (!m_bilateralDepthView.empty())
	{
		overviewSource = m_bilateralDepthView;
	}

	m_pipelineView.DisplayRoiBoardOverviewFrame(
		CreateBoardRoiOverviewView(overviewSource, roiRects, m_selectedComponentRoiIndex));
}

void CCameraCalibrationDlg::UpdateRoiDetailViews(const ComponentRoiConfig& roi)
{
	Size roiSpace;
	if (!m_currentHeightMap32f.empty())
	{
		roiSpace = m_currentHeightMap32f.size();
	}
	else if (!m_bilateralDepthView.empty())
	{
		roiSpace = m_bilateralDepthView.size();
	}
	else if (!m_boardLeftView.empty())
	{
		roiSpace = m_boardLeftView.size();
	}

	Rect selectedRoi = roi.rect;
	if (roiSpace.width > 0 && roiSpace.height > 0)
	{
		selectedRoi = ClampRoiToImage(roi.rect, roiSpace);
	}

	m_manualPartRoiRect = selectedRoi;
	m_hasManualPartRoi = selectedRoi.width > 0 && selectedRoi.height > 0;
	m_isSelectingManualPartRoi = false;

	UpdateManualRoiCoordinateText();
	DisplayFinalDepthWithManualRoi();
	RefreshRoiOverviewDisplay();

	if (!m_hasManualPartRoi)
	{
		UpdateRoiDecisionDetailTable(m_selectedLogicalRoiIndex);
		m_pipelineView.DisplayRoiBaselineCropFrame(CreateBlankGraphView(L"ROI 범위 오류"));
		m_pipelineView.DisplayRoiDetailFrames(
			CreateBlankGraphView(L"ROI 범위 오류"),
			CreateBlankGraphView(L"ROI 범위 오류"),
			CreateBlankGraphView(L"ROI 범위 오류"),
			CreateBlankGraphView(L"ROI 범위 오류"));
		return;
	}

	if (!m_currentHeightMap32f.empty())
	{
		const bool hasReferenceHeight = !m_referenceHeightMap32f.empty() &&
			m_referenceHeightMap32f.size() == m_currentHeightMap32f.size();
		m_referenceHistogramView = hasReferenceHeight
			? CreateManualRoiReferenceHistogramView(m_referenceHeightMap32f, m_currentHeightMap32f, m_manualPartRoiRect)
			: Mat();
		m_roiHistogramView = hasReferenceHeight
			? m_referenceHistogramView.clone()
			: CreateManualRoiHistogramView(m_currentHeightMap32f, m_manualPartRoiRect);
		m_roiProfileView = CreateManualRoiProfileView(m_referenceHeightMap32f, m_currentHeightMap32f, m_manualPartRoiRect, false);
		m_roiProfileYView = CreateManualRoiProfileView(m_referenceHeightMap32f, m_currentHeightMap32f, m_manualPartRoiRect, true);
		m_heightErrorHeatmapView = CreateManualRoiErrorHeatmapView(m_referenceHeightMap32f, m_currentHeightMap32f, m_manualPartRoiRect);

		DisplayFrame(VIEW_ROI_HISTOGRAM, m_roiHistogramView);
		DisplayFrame(VIEW_REFERENCE_HISTOGRAM, m_referenceHistogramView);
		DisplayFrame(VIEW_ROI_PROFILE, m_roiProfileView);
		DisplayFrame(VIEW_ERROR_HEATMAP, m_heightErrorHeatmapView);
	}
	else
	{
		m_roiHistogramView = CreateBlankGraphView(L"검사 실행 후 표시");
		m_roiProfileView = CreateBlankGraphView(L"검사 실행 후 표시");
		m_roiProfileYView = CreateBlankGraphView(L"검사 실행 후 표시");
	}

	Mat cropSource;
	if (!m_boardLeftView.empty() &&
		(roiSpace.width <= 0 || roiSpace.height <= 0 || m_boardLeftView.size() == roiSpace))
	{
		cropSource = m_boardLeftView;
	}
	else if (!m_bilateralDepthView.empty())
	{
		cropSource = m_bilateralDepthView;
	}
	else
	{
		cropSource = m_boardLeftView;
	}

	const Mat roiCropView = CreateRoiCropDetailView(cropSource, m_manualPartRoiRect);
	const Mat baselineCropView = m_referenceBoardView.empty()
		? CreateBlankGraphView(L"정상 기준 ROI 없음")
		: CreateRoiCropDetailView(m_referenceBoardView, m_manualPartRoiRect);
	m_pipelineView.DisplayRoiBaselineCropFrame(baselineCropView);
	m_pipelineView.DisplayRoiDetailFrames(roiCropView, m_roiHistogramView, m_roiProfileView, m_roiProfileYView);
	UpdateRoiDecisionDetailTable(m_selectedLogicalRoiIndex);
}

vector<vector<CString>> CCameraCalibrationDlg::BuildRoiDecisionDetailRows(int roiIndex) const
{
	const auto formatMm = [](double value)
	{
		if (!isfinite(value))
		{
			return CString(_T("-"));
		}

		CString text;
		text.Format(_T("%.2f mm"), value);
		return text;
	};
	const auto formatPercent = [](double value)
	{
		if (!isfinite(value))
		{
			return CString(_T("-"));
		}

		CString text;
		text.Format(_T("%.0f%%"), value);
		return text;
	};

	const SampleSummaryDisplayRow* summaryRow = GetSampleSummaryDisplayRow(roiIndex);
	if (summaryRow == nullptr)
	{
		return
		{
			{ _T("ROI"), _T("-"), _T("-"), _T("-"), _T("검사 실행 후 탭1 Summary 값과 동일하게 표시") }
		};
	}

	const CString defectStatus = summaryRow->defectStatus;
	CString detailReason;
	detailReason.Format(
		_T("차이 %s / %s"),
		formatMm(summaryRow->differenceMm).GetString(),
		summaryRow->decisionReason.GetString());

	vector<vector<CString>> rows;
	rows.push_back({
		summaryRow->partName,
		summaryRow->defectStatus,
		formatMm(summaryRow->baselineHeightMm),
		formatMm(summaryRow->averageHeightMm),
		detailReason
	});

	CString validReason;
	if (isfinite(summaryRow->baselineValidPercent))
	{
		validReason.Format(
			_T("유효 픽셀 %s -> %s"),
			formatPercent(summaryRow->baselineValidPercent).GetString(),
			formatPercent(summaryRow->inspectionValidPercent).GetString());
	}
	else
	{
		validReason.Format(
			_T("검사 유효 픽셀 %s / 정상 기준 없음"),
			formatPercent(summaryRow->inspectionValidPercent).GetString());
	}

	if (defectStatus == _T("정상"))
	{
		rows.push_back({ _T("부품 유무"), _T("정상"), formatMm(summaryRow->baselineHeightMm), formatMm(summaryRow->averageHeightMm), _T("실제 정상 기준 범위") });
		rows.push_back({ _T("부품 들뜸"), _T("정상"), formatMm(summaryRow->baselineHeightMm), formatMm(summaryRow->averageHeightMm), _T("실제 기준 높이 허용범위") });
		rows.push_back({ _T("부품 파손"), _T("정상"), formatMm(summaryRow->baselineHeightMm), formatMm(summaryRow->averageHeightMm), validReason });
	}
	else if (defectStatus == _T("부품 없음"))
	{
		rows.push_back({ _T("부품 유무"), _T("부품 없음"), formatMm(summaryRow->baselineHeightMm), formatMm(summaryRow->averageHeightMm), _T("실제 높이/유효 픽셀 기준 유무 불량 의심") });
		rows.push_back({ _T("부품 들뜸"), _T("해당 없음"), formatMm(summaryRow->baselineHeightMm), formatMm(summaryRow->averageHeightMm), _T("부품 없음 판정 우선") });
		rows.push_back({ _T("부품 파손"), _T("해당 없음"), formatMm(summaryRow->baselineHeightMm), formatMm(summaryRow->averageHeightMm), validReason });
	}
	else if (defectStatus == _T("들뜸"))
	{
		const double liftMm = max(0.0, summaryRow->averageHeightMm - summaryRow->baselineHeightMm);
		CString liftReason;
		liftReason.Format(_T("기준 높이보다 %.2f mm 증가"), liftMm);
		rows.push_back({ _T("부품 유무"), _T("있음"), formatMm(summaryRow->baselineHeightMm), formatMm(summaryRow->averageHeightMm), _T("보드 평면보다 높이 감지") });
		rows.push_back({ _T("부품 들뜸"), _T("들뜸"), formatMm(summaryRow->baselineHeightMm), formatMm(summaryRow->averageHeightMm), liftReason });
		rows.push_back({ _T("부품 파손"), _T("없음"), formatMm(summaryRow->baselineHeightMm), formatMm(summaryRow->averageHeightMm), validReason });
	}
	else if (defectStatus == _T("파손"))
	{
		const double dropMm = max(0.0, summaryRow->baselineHeightMm - summaryRow->averageHeightMm);
		CString damageReason;
		damageReason.Format(_T("기준 높이보다 %.2f mm 감소"), dropMm);
		rows.push_back({ _T("부품 유무"), _T("있음"), formatMm(summaryRow->baselineHeightMm), formatMm(summaryRow->averageHeightMm), _T("보드 평면보다 높이 감지") });
		rows.push_back({ _T("부품 들뜸"), _T("없음"), formatMm(summaryRow->baselineHeightMm), formatMm(summaryRow->averageHeightMm), _T("기준보다 높이 증가 없음") });
		rows.push_back({ _T("부품 파손"), _T("파손"), formatMm(summaryRow->baselineHeightMm), formatMm(summaryRow->averageHeightMm), damageReason });
	}
	else if (defectStatus == _T("기울어짐"))
	{
		rows.push_back({ _T("부품 유무"), _T("있음"), formatMm(summaryRow->baselineHeightMm), formatMm(summaryRow->averageHeightMm), _T("높이맵 유효") });
		rows.push_back({ _T("기울기"), _T("기울어짐"), formatMm(summaryRow->baselineHeightMm), formatMm(summaryRow->averageHeightMm), summaryRow->decisionReason });
		rows.push_back({ _T("ROI 품질"), _T("확인"), formatPercent(summaryRow->baselineValidPercent), formatPercent(summaryRow->inspectionValidPercent), validReason });
	}
	else if (defectStatus == _T("오류"))
	{
		rows.push_back({ _T("ROI 높이"), _T("오류"), formatMm(summaryRow->baselineHeightMm), formatMm(summaryRow->averageHeightMm), summaryRow->decisionReason });
		rows.push_back({ _T("유효 픽셀"), _T("부족"), formatPercent(summaryRow->baselineValidPercent), formatPercent(summaryRow->inspectionValidPercent), validReason });
	}
	else
	{
		rows.push_back({ _T("정상 기준"), _T("검토"), formatMm(summaryRow->baselineHeightMm), formatMm(summaryRow->averageHeightMm), _T("정상 baseline 저장/불러오기 후 판정 가능") });
		rows.push_back({ _T("실제 높이"), _T("측정"), _T("-"), formatMm(summaryRow->averageHeightMm), validReason });
	}

	return rows;
}

void CCameraCalibrationDlg::UpdateRoiDecisionDetailTable(int roiIndex)
{
	m_pipelineView.SetRoiDecisionDetailRows(BuildRoiDecisionDetailRows(roiIndex));
}

void CCameraCalibrationDlg::ResetComponentRoisToPresetLayout()
{
	m_componentRois.clear();
	m_componentRois.reserve(kInspectionRois.size());

	for (size_t i = 0; i < kInspectionRois.size(); ++i)
	{
		ComponentRoiConfig roi;
		CString code;
		code.Format(_T("ROI_%d"), static_cast<int>(i + 1));
		roi.componentCode = code;
		roi.componentName = CString(kInspectionRois[i].tableName);
		roi.rect = kInspectionRois[i].rect;
		m_componentRois.push_back(roi);
	}
}

void CCameraCalibrationDlg::ApplyPresetLayoutToActiveBaselines()
{
	if (m_activeBaselineRois.empty())
	{
		return;
	}

	if (m_activeBaselineRois.size() > kInspectionRois.size())
	{
		m_activeBaselineRois.resize(kInspectionRois.size());
	}
	while (m_activeBaselineRois.size() < kInspectionRois.size())
	{
		m_activeBaselineRois.push_back(ComponentBaseline());
	}

	for (size_t i = 0; i < m_activeBaselineRois.size() && i < kInspectionRois.size(); ++i)
	{
		CString code;
		code.Format(_T("ROI_%d"), static_cast<int>(i + 1));
		m_activeBaselineRois[i].roi.componentCode = code;
		m_activeBaselineRois[i].roi.componentName = CString(kInspectionRois[i].tableName);
		m_activeBaselineRois[i].roi.rect = kInspectionRois[i].rect;
	}
}

vector<CCameraCalibrationDlg::ComponentRoiConfig> CCameraCalibrationDlg::GetInspectionRoisForCurrentRun() const
{
	if (!m_componentRois.empty())
	{
		return m_componentRois;
	}

	vector<ComponentRoiConfig> rois;
	if (m_hasManualPartRoi)
	{
		ComponentRoiConfig roi;
		roi.componentCode = _T("ROI_1");
		roi.componentName = _T("Manual ROI");
		roi.rect = m_manualPartRoiRect;
		rois.push_back(roi);
		return rois;
	}

	if (kUsePresetInspectionRois)
	{
		for (size_t i = 0; i < kInspectionRois.size(); ++i)
		{
			ComponentRoiConfig roi;
			CString code;
			code.Format(_T("ROI_%d"), static_cast<int>(i + 1));
			roi.componentCode = code;
			roi.componentName = CString(kInspectionRois[i].tableName);
			roi.rect = kInspectionRois[i].rect;
			rois.push_back(roi);
		}
	}

	return rois;
}

vector<CCameraCalibrationDlg::ComponentMeasurement> CCameraCalibrationDlg::MeasureComponentRois(
	const Mat& height32f,
	const Mat& depth32f) const
{
	vector<ComponentMeasurement> measurements;
	const vector<ComponentRoiConfig> rois = GetInspectionRoisForCurrentRun();
	measurements.reserve(rois.size());

	for (const ComponentRoiConfig& roi : rois)
	{
		ComponentMeasurement measurement;
		measurement.roi = roi;

		const ManualRoiHeightStats stats = ComputeManualRoiHeightStats(height32f, roi.rect);
		const RoiTiltStats tiltStats = ComputeRoiTiltStats(height32f, roi.rect);
		const RoiPlaneStats planeStats = ComputeRoiPlaneStats(height32f, roi.rect);
		const StereoMatchingMetrics metrics = ComputeInspectionRoiMetrics(depth32f, roi.rect);
		measurement.validPercent = stats.totalPixels > 0 ? stats.validPercent : metrics.validPercent;
		measurement.holePercent = stats.totalPixels > 0 ? stats.holePercent : metrics.holePercent;

		if (stats.valid)
		{
			measurement.valid = true;
			measurement.meanHeightMm = stats.averageHeightMm;
			measurement.medianHeightMm = stats.medianHeightMm;
			measurement.stdHeightMm = stats.stddevHeightMm;
			measurement.minHeightMm = stats.minHeightMm;
			measurement.p05HeightMm = stats.p05HeightMm;
			measurement.p10HeightMm = stats.p10HeightMm;
			measurement.p90HeightMm = stats.p90HeightMm;
			measurement.p95HeightMm = stats.p95HeightMm;
			measurement.maxHeightMm = stats.maxHeightMm;
			measurement.rangeHeightMm = stats.rangeHeightMm;
		}
		if (tiltStats.valid)
		{
			measurement.tiltValid = true;
			measurement.tiltXMm = tiltStats.tiltXMm;
			measurement.tiltYMm = tiltStats.tiltYMm;
			measurement.tiltMagnitudeMm = tiltStats.tiltMagnitudeMm;
		}
		if (planeStats.valid)
		{
			measurement.planeValid = true;
			measurement.planeTiltXMm = planeStats.tiltXMm;
			measurement.planeTiltYMm = planeStats.tiltYMm;
			measurement.planeTiltMagnitudeMm = planeStats.tiltMagnitudeMm;
			measurement.planeAngleDeg = planeStats.angleDeg;
		}

		measurements.push_back(measurement);
	}

	return measurements;
}

bool CCameraCalibrationDlg::UploadRegisteredComponentRois(CString& responseText, CString& errorMessage) const
{
	if (m_componentRois.empty())
	{
		errorMessage = _T("등록된 부품 ROI가 없습니다.");
		return false;
	}

	ostringstream json;
	json << "[";
	for (size_t i = 0; i < m_componentRois.size(); ++i)
	{
		if (i > 0)
		{
			json << ",";
		}

		const ComponentRoiConfig& roi = m_componentRois[i];
		json << "{";
		json << "\"component_code\":\"" << EscapeJsonString(CStringToUtf8(roi.componentCode)) << "\",";
		json << "\"component_name\":\"" << EscapeJsonString(CStringToUtf8(roi.componentName)) << "\",";
		json << "\"roi_x\":" << roi.rect.x << ",";
		json << "\"roi_y\":" << roi.rect.y << ",";
		json << "\"roi_w\":" << roi.rect.width << ",";
		json << "\"roi_h\":" << roi.rect.height << ",";
		json << "\"coordinate_space\":\"warped_board_640x360\"";
		json << "}";
	}
	json << "]";

	vector<MultipartField> fields;
	fields.push_back({ "board_name", CStringToUtf8(CString(kDefaultBoardName)) });
	fields.push_back({ "rois_json", json.str() });

	const vector<MultipartFile> files;
	return PostMultipartToFlaskApi(CString(kComponentRoiApiUrl), fields, files, responseText, errorMessage);
}

void CCameraCalibrationDlg::SetActiveBaselineFromSamples(const vector<vector<ComponentMeasurement>>& samples)
{
	m_activeBaselineRois.clear();
	if (samples.empty())
	{
		return;
	}

	const size_t roiCount = samples.front().size();
	for (size_t roiIndex = 0; roiIndex < roiCount; ++roiIndex)
	{
		ComponentBaseline baseline;
		baseline.roi = samples.front()[roiIndex].roi;

		vector<double> meanHeights;
		vector<double> medianHeights;
		vector<double> stdHeights;
		vector<double> maxHeights;
		vector<double> validPercents;
		vector<double> holePercents;
		vector<double> tiltXs;
		vector<double> tiltYs;
		vector<double> tiltMagnitudes;
		vector<double> planeTiltXs;
		vector<double> planeTiltYs;
		vector<double> planeTiltMagnitudes;
		vector<double> planeAngles;
		for (const vector<ComponentMeasurement>& sample : samples)
		{
			if (roiIndex >= sample.size() || !sample[roiIndex].valid)
			{
				continue;
			}

			const ComponentMeasurement& measurement = sample[roiIndex];
			meanHeights.push_back(measurement.meanHeightMm);
			medianHeights.push_back(measurement.medianHeightMm);
			stdHeights.push_back(measurement.stdHeightMm);
			maxHeights.push_back(measurement.maxHeightMm);
			validPercents.push_back(measurement.validPercent);
			holePercents.push_back(measurement.holePercent);
			if (measurement.tiltValid)
			{
				tiltXs.push_back(measurement.tiltXMm);
				tiltYs.push_back(measurement.tiltYMm);
				tiltMagnitudes.push_back(measurement.tiltMagnitudeMm);
			}
			if (measurement.planeValid)
			{
				planeTiltXs.push_back(measurement.planeTiltXMm);
				planeTiltYs.push_back(measurement.planeTiltYMm);
				planeTiltMagnitudes.push_back(measurement.planeTiltMagnitudeMm);
				planeAngles.push_back(measurement.planeAngleDeg);
			}
		}

		if (medianHeights.empty())
		{
			continue;
		}

		baseline.meanHeightMm = ComputeMedianValue(meanHeights);
		baseline.medianHeightMm = ComputeMedianValue(medianHeights);
		baseline.stdHeightMm = max(ComputeMedianValue(stdHeights), 0.0);
		baseline.madHeightMm = max(ComputeMedianAbsoluteDeviation(medianHeights, baseline.medianHeightMm), 0.0);
		baseline.robustSigmaMm = max(ComputeRobustSigmaFromMad(baseline.madHeightMm), 0.0);
		baseline.maxHeightMm = ComputeMedianValue(maxHeights);
		baseline.validPercentMean = ClampDouble(ComputeMedianValue(validPercents), 0.0, 100.0);
		baseline.validPercentMad = max(ComputeMedianAbsoluteDeviation(validPercents, baseline.validPercentMean), 0.0);
		baseline.holePercentMean = ClampDouble(ComputeMedianValue(holePercents), 0.0, 100.0);
		baseline.holePercentMad = max(ComputeMedianAbsoluteDeviation(holePercents, baseline.holePercentMean), 0.0);
		if (!tiltXs.empty())
		{
			baseline.tiltXMedianMm = ComputeMedianValue(tiltXs);
			baseline.tiltXMADMm = max(ComputeMedianAbsoluteDeviation(tiltXs, baseline.tiltXMedianMm), 0.0);
			baseline.tiltXRobustSigmaMm = max(ComputeRobustSigmaFromMad(baseline.tiltXMADMm), 0.0);
		}
		if (!tiltYs.empty())
		{
			baseline.tiltYMedianMm = ComputeMedianValue(tiltYs);
			baseline.tiltYMADMm = max(ComputeMedianAbsoluteDeviation(tiltYs, baseline.tiltYMedianMm), 0.0);
			baseline.tiltYRobustSigmaMm = max(ComputeRobustSigmaFromMad(baseline.tiltYMADMm), 0.0);
		}
		if (!tiltMagnitudes.empty())
		{
			baseline.tiltMagnitudeMedianMm = ComputeMedianValue(tiltMagnitudes);
			baseline.tiltMagnitudeMADMm = max(ComputeMedianAbsoluteDeviation(tiltMagnitudes, baseline.tiltMagnitudeMedianMm), 0.0);
			baseline.tiltMagnitudeRobustSigmaMm = max(ComputeRobustSigmaFromMad(baseline.tiltMagnitudeMADMm), 0.0);
		}
		if (!planeTiltXs.empty())
		{
			baseline.planeTiltXMedianMm = ComputeMedianValue(planeTiltXs);
			baseline.planeTiltXMADMm = max(ComputeMedianAbsoluteDeviation(planeTiltXs, baseline.planeTiltXMedianMm), 0.0);
			baseline.planeTiltXRobustSigmaMm = max(ComputeRobustSigmaFromMad(baseline.planeTiltXMADMm), 0.0);
		}
		if (!planeTiltYs.empty())
		{
			baseline.planeTiltYMedianMm = ComputeMedianValue(planeTiltYs);
			baseline.planeTiltYMADMm = max(ComputeMedianAbsoluteDeviation(planeTiltYs, baseline.planeTiltYMedianMm), 0.0);
			baseline.planeTiltYRobustSigmaMm = max(ComputeRobustSigmaFromMad(baseline.planeTiltYMADMm), 0.0);
		}
		if (!planeTiltMagnitudes.empty())
		{
			baseline.planeTiltMagnitudeMedianMm = ComputeMedianValue(planeTiltMagnitudes);
			baseline.planeTiltMagnitudeMADMm = max(ComputeMedianAbsoluteDeviation(planeTiltMagnitudes, baseline.planeTiltMagnitudeMedianMm), 0.0);
			baseline.planeTiltMagnitudeRobustSigmaMm = max(ComputeRobustSigmaFromMad(baseline.planeTiltMagnitudeMADMm), 0.0);
		}
		if (!planeAngles.empty())
		{
			baseline.planeAngleMedianDeg = ComputeMedianValue(planeAngles);
			baseline.planeAngleMADDeg = max(ComputeMedianAbsoluteDeviation(planeAngles, baseline.planeAngleMedianDeg), 0.0);
			baseline.planeAngleRobustSigmaDeg = max(ComputeRobustSigmaFromMad(baseline.planeAngleMADDeg), 0.0);
		}
		m_activeBaselineRois.push_back(baseline);
	}
}

bool CCameraCalibrationDlg::UploadNormalBaseline(CString& responseText, CString& errorMessage)
{
	if (static_cast<int>(m_normalBaselineSamples.size()) < kRequiredNormalBaselineSamples)
	{
		errorMessage.Format(
			_T("정상 기준 샘플이 부족합니다. 현재 %d/%d개입니다."),
			static_cast<int>(m_normalBaselineSamples.size()),
			kRequiredNormalBaselineSamples);
		return false;
	}

	SetActiveBaselineFromSamples(m_normalBaselineSamples);
	if (m_activeBaselineRois.empty())
	{
		errorMessage = _T("정상 기준으로 저장할 유효 ROI 측정값이 없습니다.");
		return false;
	}

	ostringstream roiJson;
	roiJson << "[";
	for (size_t i = 0; i < m_activeBaselineRois.size(); ++i)
	{
		if (i > 0)
		{
			roiJson << ",";
		}

		const ComponentBaseline& baseline = m_activeBaselineRois[i];
		roiJson << "{";
		roiJson << "\"component_code\":\"" << EscapeJsonString(CStringToUtf8(baseline.roi.componentCode)) << "\",";
		roiJson << "\"component_name\":\"" << EscapeJsonString(CStringToUtf8(baseline.roi.componentName)) << "\",";
		roiJson << "\"roi_x\":" << baseline.roi.rect.x << ",";
		roiJson << "\"roi_y\":" << baseline.roi.rect.y << ",";
		roiJson << "\"roi_w\":" << baseline.roi.rect.width << ",";
		roiJson << "\"roi_h\":" << baseline.roi.rect.height << ",";
		roiJson << "\"mean_height_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.meanHeightMm, 4);
		roiJson << ",\"median_height_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.medianHeightMm, 4);
		roiJson << ",\"std_height_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.stdHeightMm, 4);
		roiJson << ",\"mad_height_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.madHeightMm, 4);
		roiJson << ",\"robust_sigma_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.robustSigmaMm, 4);
		roiJson << ",\"max_height_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.maxHeightMm, 4);
		roiJson << ",\"valid_percent_mean\":";
		AppendJsonNumberOrNull(roiJson, baseline.validPercentMean, 2);
		roiJson << ",\"valid_percent_mad\":";
		AppendJsonNumberOrNull(roiJson, baseline.validPercentMad, 2);
		roiJson << ",\"hole_percent_mean\":";
		AppendJsonNumberOrNull(roiJson, baseline.holePercentMean, 2);
		roiJson << ",\"hole_percent_mad\":";
		AppendJsonNumberOrNull(roiJson, baseline.holePercentMad, 2);
		roiJson << ",\"tilt_x_median_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.tiltXMedianMm, 4);
		roiJson << ",\"tilt_x_mad_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.tiltXMADMm, 4);
		roiJson << ",\"tilt_x_robust_sigma_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.tiltXRobustSigmaMm, 4);
		roiJson << ",\"tilt_y_median_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.tiltYMedianMm, 4);
		roiJson << ",\"tilt_y_mad_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.tiltYMADMm, 4);
		roiJson << ",\"tilt_y_robust_sigma_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.tiltYRobustSigmaMm, 4);
		roiJson << ",\"tilt_magnitude_median_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.tiltMagnitudeMedianMm, 4);
		roiJson << ",\"tilt_magnitude_mad_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.tiltMagnitudeMADMm, 4);
		roiJson << ",\"tilt_magnitude_robust_sigma_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.tiltMagnitudeRobustSigmaMm, 4);
		roiJson << ",\"plane_tilt_x_median_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.planeTiltXMedianMm, 4);
		roiJson << ",\"plane_tilt_x_mad_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.planeTiltXMADMm, 4);
		roiJson << ",\"plane_tilt_x_robust_sigma_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.planeTiltXRobustSigmaMm, 4);
		roiJson << ",\"plane_tilt_y_median_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.planeTiltYMedianMm, 4);
		roiJson << ",\"plane_tilt_y_mad_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.planeTiltYMADMm, 4);
		roiJson << ",\"plane_tilt_y_robust_sigma_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.planeTiltYRobustSigmaMm, 4);
		roiJson << ",\"plane_tilt_magnitude_median_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.planeTiltMagnitudeMedianMm, 4);
		roiJson << ",\"plane_tilt_magnitude_mad_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.planeTiltMagnitudeMADMm, 4);
		roiJson << ",\"plane_tilt_magnitude_robust_sigma_mm\":";
		AppendJsonNumberOrNull(roiJson, baseline.planeTiltMagnitudeRobustSigmaMm, 4);
		roiJson << ",\"plane_angle_median_deg\":";
		AppendJsonNumberOrNull(roiJson, baseline.planeAngleMedianDeg, 4);
		roiJson << ",\"plane_angle_mad_deg\":";
		AppendJsonNumberOrNull(roiJson, baseline.planeAngleMADDeg, 4);
		roiJson << ",\"plane_angle_robust_sigma_deg\":";
		AppendJsonNumberOrNull(roiJson, baseline.planeAngleRobustSigmaDeg, 4);
		roiJson << ",\"histogram\":[],\"profile\":[]";
		roiJson << "}";
	}
	roiJson << "]";

	ostringstream boardRoiJson;
	boardRoiJson << "{";
	boardRoiJson << "\"x\":" << m_boardRoiRect.x << ",";
	boardRoiJson << "\"y\":" << m_boardRoiRect.y << ",";
	boardRoiJson << "\"w\":" << m_boardRoiRect.width << ",";
	boardRoiJson << "\"h\":" << m_boardRoiRect.height;
	boardRoiJson << "}";

	ostringstream roiSignature;
	for (size_t i = 0; i < m_activeBaselineRois.size(); ++i)
	{
		if (i > 0)
		{
			roiSignature << ";";
		}
		const ComponentBaseline& baseline = m_activeBaselineRois[i];
		roiSignature << CStringToUtf8(baseline.roi.componentCode)
			<< ":" << baseline.roi.rect.x
			<< "," << baseline.roi.rect.y
			<< "," << baseline.roi.rect.width
			<< "," << baseline.roi.rect.height;
	}

	vector<MultipartField> fields;
	fields.push_back({ "board_name", CStringToUtf8(CString(kDefaultBoardName)) });
	fields.push_back({ "sample_count", to_string(static_cast<int>(m_normalBaselineSamples.size())) });
	fields.push_back({ "calibration_file", "basler_stereo_calibration.yml" });
	fields.push_back({ "image_width", to_string(kWarpedBoardSize.width) });
	fields.push_back({ "image_height", to_string(kWarpedBoardSize.height) });
	fields.push_back({ "board_roi_json", boardRoiJson.str() });
	fields.push_back({ "roi_signature", roiSignature.str() });
	fields.push_back({ "roi_baselines_json", roiJson.str() });

	vector<MultipartFile> files;
	if (!AddPngUploadFile(files, "baseline_warped_board", "baseline_warped_board.png", m_pendingWarpedBoardLeftView, errorMessage) ||
		!AddPngUploadFile(files, "baseline_depth_bilateral", "baseline_depth_bilateral.png", m_pendingBilateralDepthView, errorMessage))
	{
		return false;
	}

	if (!PostMultipartToFlaskApi(CString(kBaselineApiUrl), fields, files, responseText, errorMessage))
	{
		return false;
	}

	const string responseUtf8 = CStringToUtf8(responseText);
	m_activeBaselineId = ExtractJsonInt(responseUtf8, "baseline_id");
	m_activeBaselineVersion = ExtractJsonInt(responseUtf8, "baseline_version");
	return true;
}

bool CCameraCalibrationDlg::LoadActiveBaselineFromFlask(CString& responseText, CString& errorMessage)
{
	if (!GetTextFromFlaskApi(CString(kActiveBaselineApiUrl), responseText, errorMessage))
	{
		return false;
	}

	const string responseUtf8 = CStringToUtf8(responseText);
	const int baselineId = ExtractJsonInt(responseUtf8, "baseline_id");
	if (baselineId <= 0)
	{
		errorMessage = _T("활성 정상 기준이 없습니다. 정상 보드 5회 캡처 후 기준을 먼저 저장해 주세요.");
		return false;
	}

	vector<ComponentBaseline> baselines;
	const vector<string> roiRows = ExtractJsonObjects(responseUtf8, "roi_baselines");
	for (const string& roiJson : roiRows)
	{
		ComponentBaseline baseline;
		baseline.roi.componentCode = Utf8ToCString(ExtractJsonValue(roiJson, "component_code"));
		baseline.roi.componentName = Utf8ToCString(ExtractJsonValue(roiJson, "component_name"));
		baseline.roi.rect = Rect(
			ExtractJsonInt(roiJson, "roi_x"),
			ExtractJsonInt(roiJson, "roi_y"),
			ExtractJsonInt(roiJson, "roi_w"),
			ExtractJsonInt(roiJson, "roi_h"));
		baseline.meanHeightMm = ExtractJsonDouble(roiJson, "mean_height_mm");
		baseline.medianHeightMm = ExtractJsonDouble(roiJson, "median_height_mm");
		baseline.stdHeightMm = ExtractJsonDouble(roiJson, "std_height_mm");
		baseline.madHeightMm = ExtractJsonDouble(roiJson, "mad_height_mm");
		baseline.robustSigmaMm = ExtractJsonDouble(roiJson, "robust_sigma_mm");
		baseline.maxHeightMm = ExtractJsonDouble(roiJson, "max_height_mm");
		baseline.validPercentMean = ExtractJsonDouble(roiJson, "valid_percent_mean");
		baseline.validPercentMad = ExtractJsonDouble(roiJson, "valid_percent_mad");
		baseline.holePercentMean = ExtractJsonDouble(roiJson, "hole_percent_mean");
		baseline.holePercentMad = ExtractJsonDouble(roiJson, "hole_percent_mad");
		baseline.tiltXMedianMm = ExtractJsonDouble(roiJson, "tilt_x_median_mm");
		baseline.tiltXMADMm = ExtractJsonDouble(roiJson, "tilt_x_mad_mm");
		baseline.tiltXRobustSigmaMm = ExtractJsonDouble(roiJson, "tilt_x_robust_sigma_mm");
		baseline.tiltYMedianMm = ExtractJsonDouble(roiJson, "tilt_y_median_mm");
		baseline.tiltYMADMm = ExtractJsonDouble(roiJson, "tilt_y_mad_mm");
		baseline.tiltYRobustSigmaMm = ExtractJsonDouble(roiJson, "tilt_y_robust_sigma_mm");
		baseline.tiltMagnitudeMedianMm = ExtractJsonDouble(roiJson, "tilt_magnitude_median_mm");
		baseline.tiltMagnitudeMADMm = ExtractJsonDouble(roiJson, "tilt_magnitude_mad_mm");
		baseline.tiltMagnitudeRobustSigmaMm = ExtractJsonDouble(roiJson, "tilt_magnitude_robust_sigma_mm");
		baseline.planeTiltXMedianMm = ExtractJsonDouble(roiJson, "plane_tilt_x_median_mm");
		baseline.planeTiltXMADMm = ExtractJsonDouble(roiJson, "plane_tilt_x_mad_mm");
		baseline.planeTiltXRobustSigmaMm = ExtractJsonDouble(roiJson, "plane_tilt_x_robust_sigma_mm");
		baseline.planeTiltYMedianMm = ExtractJsonDouble(roiJson, "plane_tilt_y_median_mm");
		baseline.planeTiltYMADMm = ExtractJsonDouble(roiJson, "plane_tilt_y_mad_mm");
		baseline.planeTiltYRobustSigmaMm = ExtractJsonDouble(roiJson, "plane_tilt_y_robust_sigma_mm");
		baseline.planeTiltMagnitudeMedianMm = ExtractJsonDouble(roiJson, "plane_tilt_magnitude_median_mm");
		baseline.planeTiltMagnitudeMADMm = ExtractJsonDouble(roiJson, "plane_tilt_magnitude_mad_mm");
		baseline.planeTiltMagnitudeRobustSigmaMm = ExtractJsonDouble(roiJson, "plane_tilt_magnitude_robust_sigma_mm");
		baseline.planeAngleMedianDeg = ExtractJsonDouble(roiJson, "plane_angle_median_deg");
		baseline.planeAngleMADDeg = ExtractJsonDouble(roiJson, "plane_angle_mad_deg");
		baseline.planeAngleRobustSigmaDeg = ExtractJsonDouble(roiJson, "plane_angle_robust_sigma_deg");
		if (!isfinite(baseline.robustSigmaMm))
		{
			baseline.robustSigmaMm = isfinite(baseline.stdHeightMm) ? baseline.stdHeightMm : 0.0;
		}
		if (!isfinite(baseline.madHeightMm))
		{
			baseline.madHeightMm = baseline.robustSigmaMm / 1.4826;
		}
		if (!isfinite(baseline.validPercentMad))
		{
			baseline.validPercentMad = 0.0;
		}
		if (!isfinite(baseline.holePercentMad))
		{
			baseline.holePercentMad = 0.0;
		}
		if (!isfinite(baseline.tiltXMedianMm)) baseline.tiltXMedianMm = 0.0;
		if (!isfinite(baseline.tiltXMADMm)) baseline.tiltXMADMm = 0.0;
		if (!isfinite(baseline.tiltXRobustSigmaMm)) baseline.tiltXRobustSigmaMm = ComputeRobustSigmaFromMad(baseline.tiltXMADMm);
		if (!isfinite(baseline.tiltYMedianMm)) baseline.tiltYMedianMm = 0.0;
		if (!isfinite(baseline.tiltYMADMm)) baseline.tiltYMADMm = 0.0;
		if (!isfinite(baseline.tiltYRobustSigmaMm)) baseline.tiltYRobustSigmaMm = ComputeRobustSigmaFromMad(baseline.tiltYMADMm);
		if (!isfinite(baseline.tiltMagnitudeMedianMm)) baseline.tiltMagnitudeMedianMm = 0.0;
		if (!isfinite(baseline.tiltMagnitudeMADMm)) baseline.tiltMagnitudeMADMm = 0.0;
		if (!isfinite(baseline.tiltMagnitudeRobustSigmaMm)) baseline.tiltMagnitudeRobustSigmaMm = ComputeRobustSigmaFromMad(baseline.tiltMagnitudeMADMm);
		if (!isfinite(baseline.planeTiltXMedianMm)) baseline.planeTiltXMedianMm = 0.0;
		if (!isfinite(baseline.planeTiltXMADMm)) baseline.planeTiltXMADMm = 0.0;
		if (!isfinite(baseline.planeTiltXRobustSigmaMm)) baseline.planeTiltXRobustSigmaMm = ComputeRobustSigmaFromMad(baseline.planeTiltXMADMm);
		if (!isfinite(baseline.planeTiltYMedianMm)) baseline.planeTiltYMedianMm = 0.0;
		if (!isfinite(baseline.planeTiltYMADMm)) baseline.planeTiltYMADMm = 0.0;
		if (!isfinite(baseline.planeTiltYRobustSigmaMm)) baseline.planeTiltYRobustSigmaMm = ComputeRobustSigmaFromMad(baseline.planeTiltYMADMm);
		if (!isfinite(baseline.planeTiltMagnitudeMedianMm)) baseline.planeTiltMagnitudeMedianMm = 0.0;
		if (!isfinite(baseline.planeTiltMagnitudeMADMm)) baseline.planeTiltMagnitudeMADMm = 0.0;
		if (!isfinite(baseline.planeTiltMagnitudeRobustSigmaMm)) baseline.planeTiltMagnitudeRobustSigmaMm = ComputeRobustSigmaFromMad(baseline.planeTiltMagnitudeMADMm);
		if (!isfinite(baseline.planeAngleMedianDeg)) baseline.planeAngleMedianDeg = 0.0;
		if (!isfinite(baseline.planeAngleMADDeg)) baseline.planeAngleMADDeg = 0.0;
		if (!isfinite(baseline.planeAngleRobustSigmaDeg)) baseline.planeAngleRobustSigmaDeg = ComputeRobustSigmaFromMad(baseline.planeAngleMADDeg);
		if (baseline.roi.rect.width > 0 && baseline.roi.rect.height > 0)
		{
			baselines.push_back(baseline);
		}
	}

	if (baselines.empty())
	{
		errorMessage = _T("활성 정상 기준에 ROI 통계가 없습니다.");
		return false;
	}
	if (baselines.size() != kInspectionRois.size())
	{
		errorMessage.Format(
			_T("활성 정상 기준 ROI 개수(%d)가 현재 검사 ROI 개수(%d)와 다릅니다.\n새 ROI 기준으로 정상 보드를 다시 CAPTURE NORMAL 해 주세요."),
			static_cast<int>(baselines.size()),
			static_cast<int>(kInspectionRois.size()));
		return false;
	}
	for (size_t i = 0; i < baselines.size(); ++i)
	{
		const Rect& actual = baselines[i].roi.rect;
		const Rect& expected = kInspectionRois[i].rect;
		if (actual.x != expected.x ||
			actual.y != expected.y ||
			actual.width != expected.width ||
			actual.height != expected.height)
		{
			errorMessage.Format(
				_T("활성 정상 기준 ROI%d 좌표가 현재 검사 ROI와 다릅니다.\n새 ROI 기준으로 정상 보드를 다시 CAPTURE NORMAL 해 주세요."),
				static_cast<int>(i + 1));
			return false;
		}
	}

	m_activeBaselineId = baselineId;
	m_activeBaselineVersion = ExtractJsonInt(responseUtf8, "baseline_version");
	m_activeBaselineRois = baselines;
	ResetComponentRoisToPresetLayout();
	ApplyPresetLayoutToActiveBaselines();
	RefreshDisplayedRoiOverlays();
	return true;
}

vector<CCameraCalibrationDlg::ComponentDefect> CCameraCalibrationDlg::ClassifyComponentDefects(
	const vector<ComponentMeasurement>& measurements,
	const Mat& height32f) const
{
	vector<ComponentDefect> defects;
	defects.reserve(measurements.size());

	for (const ComponentMeasurement& measurement : measurements)
	{
		ComponentDefect defect;
		defect.measurement = measurement;
		defect.defectType = _T("REVIEW");
		defect.note = _T("활성 정상 기준 없음");
		defect.thresholdMm = kMinimumHeightThresholdMm;

		if (!measurement.valid)
		{
			defect.defectType = _T("ERROR");
			defect.defectScore = 1.0;
			defect.note = _T("ROI 유효 높이 픽셀 부족");
			defects.push_back(defect);
			continue;
		}

		const ComponentClass componentClass = GetComponentClass(measurement.roi.componentCode, measurement.roi.componentName);
		const ComponentDecisionThresholds thresholds = GetDecisionThresholds(componentClass);

		const ComponentBaseline* baseline = nullptr;
		for (const ComponentBaseline& candidate : m_activeBaselineRois)
		{
			if (candidate.roi.componentCode == measurement.roi.componentCode)
			{
				if (candidate.meanHeightMm > 0.0 && isfinite(candidate.meanHeightMm) &&
					candidate.medianHeightMm > 0.0 && isfinite(candidate.medianHeightMm))
				{
					baseline = &candidate;
				}
				break;
			}
		}

		if (m_activeBaselineId <= 0 || baseline == nullptr)
		{
			defects.push_back(defect);
			continue;
		}

		const double robustSigma = baseline->robustSigmaMm > 0.0 && isfinite(baseline->robustSigmaMm)
			? baseline->robustSigmaMm
			: (baseline->stdHeightMm > 0.0 && isfinite(baseline->stdHeightMm) ? baseline->stdHeightMm : 0.0);
		const double threshold = max(thresholds.minimumHeightThresholdMm, robustSigma * 3.0);
		const double damageDropThreshold = max(thresholds.damageDropMm, threshold);
		const double liftThreshold = max(thresholds.liftHeightMm, threshold);
		const double medianDelta = measurement.medianHeightMm - baseline->medianHeightMm;
		const double meanDelta = measurement.meanHeightMm - baseline->meanHeightMm;
		const double maxDelta = measurement.maxHeightMm - baseline->maxHeightMm;
		const double medianDrop = max(0.0, -medianDelta);
		const double meanDrop = max(0.0, -meanDelta);
		const double medianLift = max(0.0, medianDelta);
		const double baselineMedian = max(0.001, baseline->medianHeightMm);
		const double relativeMedianDrop = medianDrop / baselineMedian;
		const double validCoverageTolerance = max(8.0, baseline->validPercentMad * 3.0);
		const double holeCoverageTolerance = max(8.0, baseline->holePercentMad * 3.0);
		const double missingValidLimit = ClampDouble(baseline->validPercentMean - validCoverageTolerance, 0.0, 100.0);
		const double holeUpperLimit = ClampDouble(baseline->holePercentMean + holeCoverageTolerance, 0.0, 100.0);
		const double severeValidLimit = ClampDouble(max(5.0, baseline->validPercentMean * 0.45), 0.0, 100.0);
		const double severeHoleLimit = ClampDouble(max(holeUpperLimit + 20.0, baseline->holePercentMean + 35.0), 0.0, 100.0);
		const double missingDropLimit = max(kMissingHeightDropMm, max(threshold * 2.0, baselineMedian * thresholds.missingRelativeDropRatio));
		const bool moderateCoverageOutlier =
			measurement.validPercent < missingValidLimit ||
			measurement.holePercent > holeUpperLimit;
		const bool severeCoverageOutlier =
			measurement.validPercent < severeValidLimit ||
			measurement.holePercent > severeHoleLimit;

		const RoiThresholdAreaStats lowArea = ComputeRoiThresholdAreaStats(
			height32f,
			measurement.roi.rect,
			baseline->medianHeightMm - damageDropThreshold,
			true);
		const RoiThresholdAreaStats severeLowArea = ComputeRoiThresholdAreaStats(
			height32f,
			measurement.roi.rect,
			baseline->medianHeightMm - missingDropLimit,
			true);
		const RoiThresholdAreaStats raisedArea = ComputeRoiThresholdAreaStats(
			height32f,
			measurement.roi.rect,
			baseline->medianHeightMm + liftThreshold,
			false);

		const double tiltXDelta = measurement.tiltXMm - baseline->tiltXMedianMm;
		const double tiltYDelta = measurement.tiltYMm - baseline->tiltYMedianMm;
		const double tiltMagnitudeDelta = measurement.tiltMagnitudeMm - baseline->tiltMagnitudeMedianMm;
		const double tiltXThreshold = max(thresholds.minimumTiltThresholdMm, baseline->tiltXRobustSigmaMm * 3.0);
		const double tiltYThreshold = max(thresholds.minimumTiltThresholdMm, baseline->tiltYRobustSigmaMm * 3.0);
		const double tiltMagnitudeThreshold = max(thresholds.minimumTiltThresholdMm, baseline->tiltMagnitudeRobustSigmaMm * 3.0);
		const bool edgeTiltOutlier =
			thresholds.tiltSensitive &&
			measurement.tiltValid &&
			(abs(tiltXDelta) > tiltXThreshold ||
				abs(tiltYDelta) > tiltYThreshold ||
				abs(tiltMagnitudeDelta) > tiltMagnitudeThreshold);

		const double planeTiltXDelta = measurement.planeTiltXMm - baseline->planeTiltXMedianMm;
		const double planeTiltYDelta = measurement.planeTiltYMm - baseline->planeTiltYMedianMm;
		const double planeTiltMagnitudeDelta = measurement.planeTiltMagnitudeMm - baseline->planeTiltMagnitudeMedianMm;
		const double planeAngleDelta = measurement.planeAngleDeg - baseline->planeAngleMedianDeg;
		const double planeTiltXThreshold = max(thresholds.minimumPlaneTiltThresholdMm, baseline->planeTiltXRobustSigmaMm * 3.0);
		const double planeTiltYThreshold = max(thresholds.minimumPlaneTiltThresholdMm, baseline->planeTiltYRobustSigmaMm * 3.0);
		const double planeTiltMagnitudeThreshold = max(thresholds.minimumPlaneTiltThresholdMm, baseline->planeTiltMagnitudeRobustSigmaMm * 3.0);
		const double planeAngleThreshold = max(thresholds.minimumPlaneAngleThresholdDeg, baseline->planeAngleRobustSigmaDeg * 3.0);
		const bool planeTiltOutlier =
			thresholds.tiltSensitive &&
			measurement.planeValid &&
			(abs(planeTiltXDelta) > planeTiltXThreshold ||
				abs(planeTiltYDelta) > planeTiltYThreshold ||
				abs(planeTiltMagnitudeDelta) > planeTiltMagnitudeThreshold ||
				abs(planeAngleDelta) > planeAngleThreshold);

		const bool missingByCoverage =
			severeCoverageOutlier &&
			(medianDrop >= damageDropThreshold * 0.5 ||
				severeLowArea.pixelPercent >= thresholds.damageAreaPercent);
		const bool missingByHeight =
			medianDrop >= missingDropLimit &&
			(severeLowArea.pixelPercent >= thresholds.missingAreaPercent ||
				relativeMedianDrop >= thresholds.missingRelativeDropRatio);
		const bool missingByArea =
			severeLowArea.pixelPercent >= thresholds.missingAreaPercent &&
			severeLowArea.largestConnectedPercent >= thresholds.damageConnectedPercent * 2.0;
		const bool liftedByHeight =
			medianLift >= liftThreshold &&
			meanDelta >= liftThreshold * 0.45 &&
			raisedArea.pixelPercent >= thresholds.liftAreaPercent * 0.5;
		const bool liftedByArea =
			medianLift >= threshold &&
			raisedArea.pixelPercent >= thresholds.liftAreaPercent &&
			raisedArea.largestConnectedPercent >= thresholds.damageConnectedPercent;
		const bool damagedByArea =
			lowArea.pixelPercent >= thresholds.damageAreaPercent &&
			lowArea.largestConnectedPercent >= thresholds.damageConnectedPercent;
		const bool damagedByHeight =
			medianDrop >= damageDropThreshold &&
			meanDrop >= damageDropThreshold * 0.45 &&
			lowArea.pixelPercent >= thresholds.damageAreaPercent * 0.75;
		const bool damagedByRelativeDrop =
			relativeMedianDrop >= thresholds.damageRelativeDropRatio &&
			medianDrop >= damageDropThreshold * 0.5 &&
			lowArea.pixelPercent >= thresholds.damageAreaPercent * 0.75;
		const bool damagedByShapeSpread =
			measurement.stdHeightMm > baseline->stdHeightMm * 2.5 + threshold &&
			(lowArea.pixelPercent >= thresholds.damageAreaPercent * 0.5 ||
				measurement.rangeHeightMm > baseline->stdHeightMm * 4.0 + damageDropThreshold);

		defect.thresholdMm = damageDropThreshold;
		defect.defectScore = max(
			abs(medianDelta) / max(threshold, 0.001),
			lowArea.pixelPercent / max(thresholds.damageAreaPercent, 0.001));
		defect.defectType = _T("OK");
		defect.note = _T("정상 기준 median/MAD, 면적, 기울기 범위");

		if (missingByCoverage || missingByHeight || missingByArea)
		{
			defect.defectType = _T("MISSING");
			defect.defectScore = max(defect.defectScore, 1.0);
			CString note;
			note.Format(
				_T("부품 유무 불량: 기준보다 %.2f mm 낮음, 낮은 픽셀 %.1f%%, 연결 %.1f%%, 유효 %.1f%%"),
				medianDrop,
				severeLowArea.pixelPercent,
				severeLowArea.largestConnectedPercent,
				measurement.validPercent);
			defect.note = note;
		}
		else if (thresholds.tiltSensitive && !measurement.tiltValid && !measurement.planeValid)
		{
			defect.defectType = _T("REVIEW");
			defect.defectScore = max(defect.defectScore, 1.0);
			defect.note = _T("기울기 계산 유효 픽셀 부족");
		}
		else if (edgeTiltOutlier || planeTiltOutlier)
		{
			defect.defectType = _T("DAMAGED");
			defect.defectScore = max(
				defect.defectScore,
				max(
					max(abs(tiltXDelta) / max(tiltXThreshold, 0.001), abs(tiltYDelta) / max(tiltYThreshold, 0.001)),
					max(abs(planeTiltMagnitudeDelta) / max(planeTiltMagnitudeThreshold, 0.001), abs(planeAngleDelta) / max(planeAngleThreshold, 0.001))));
			CString note;
			note.Format(
				_T("기울어짐 의심: 좌우 %.2f mm, 상하 %.2f mm, 평면 %.2f mm, 각도 %.2f deg"),
				tiltXDelta,
				tiltYDelta,
				planeTiltMagnitudeDelta,
				planeAngleDelta);
			defect.note = note;
		}
		else if (liftedByHeight || liftedByArea)
		{
			defect.defectType = _T("LIFTED");
			defect.defectScore = max(defect.defectScore, 1.0);
			CString note;
			note.Format(
				_T("들뜸 의심: 기준보다 %.2f mm 높음, 높은 픽셀 %.1f%%, 연결 %.1f%%"),
				medianLift,
				raisedArea.pixelPercent,
				raisedArea.largestConnectedPercent);
			defect.note = note;
		}
		else if (damagedByArea || damagedByHeight || damagedByRelativeDrop || damagedByShapeSpread ||
			abs(maxDelta) > threshold * 2.5)
		{
			defect.defectType = _T("DAMAGED");
			defect.defectScore = max(defect.defectScore, 1.0);
			CString note;
			note.Format(
				_T("파손/형상 이상: 기준보다 %.2f mm 낮음, 낮은 픽셀 %.1f%%, 연결 %.1f%%, 감소율 %.0f%%"),
				medianDrop,
				lowArea.pixelPercent,
				lowArea.largestConnectedPercent,
				relativeMedianDrop * 100.0);
			defect.note = note;
		}
		else if (moderateCoverageOutlier)
		{
			defect.defectType = _T("REVIEW");
			defect.defectScore = max(defect.defectScore, 1.0);
			CString note;
			note.Format(
				_T("ROI 품질 검토: 유효 %.1f%%(기준 %.1f%%), hole %.1f%%(허용 %.1f%%)"),
				measurement.validPercent,
				baseline->validPercentMean,
				measurement.holePercent,
				holeUpperLimit);
			defect.note = note;
		}

		defects.push_back(defect);
	}

	return defects;
}

CString CCameraCalibrationDlg::DetermineInspectionStatusWithDefects(
	const StereoMatchingMetrics& metrics,
	const vector<ComponentDefect>& defects) const
{
	if (defects.empty() && m_componentRois.empty() && !m_hasManualPartRoi)
	{
		return _T("REVIEW");
	}

	bool hasReview = false;
	for (const ComponentDefect& defect : defects)
	{
		if (IsFailingDefectType(defect.defectType))
		{
			return _T("FAIL");
		}
		if (defect.defectType == _T("REVIEW"))
		{
			hasReview = true;
		}
	}

	if (hasReview)
	{
		return _T("REVIEW");
	}

	return DetermineInspectionStatus(metrics);
}

CString CCameraCalibrationDlg::BuildInspectionResultDialogMessage(
	const CString& resultStatus,
	const vector<ComponentDefect>& defects) const
{
	int failCount = 0;
	int reviewCount = 0;
	for (const ComponentDefect& defect : defects)
	{
		if (IsFailingDefectType(defect.defectType))
		{
			++failCount;
		}
		else if (defect.defectType == _T("REVIEW"))
		{
			++reviewCount;
		}
	}

	CString message;
	if (resultStatus == _T("PASS") && failCount == 0 && reviewCount == 0)
	{
		message = _T("검사 성공(PASS)\n\n모든 등록 ROI가 정상 기준 범위입니다.");
	}
	else if (resultStatus == _T("FAIL"))
	{
		message.Format(_T("검사 실패(FAIL)\n\n결함 ROI: %d개"), failCount);
		if (failCount == 0)
		{
			message += _T("\n최종 depth 품질 기준(valid/hole/LR consistency) 미달입니다.");
		}
	}
	else
	{
		message.Format(_T("검토 필요(REVIEW)\n\n검토 ROI: %d개"), reviewCount);
	}

	int displayedCount = 0;
	for (const ComponentDefect& defect : defects)
	{
		const bool shouldDisplay =
			(resultStatus == _T("FAIL") && IsFailingDefectType(defect.defectType)) ||
			(resultStatus != _T("FAIL") && defect.defectType == _T("REVIEW"));
		if (!shouldDisplay)
		{
			continue;
		}

		if (displayedCount == 0)
		{
			message += _T("\n\n상세:");
		}
		if (displayedCount >= kInspectionDialogMaxRows)
		{
			const int remainingCount = (resultStatus == _T("FAIL") ? failCount : reviewCount) - displayedCount;
			if (remainingCount > 0)
			{
				CString moreText;
				moreText.Format(_T("\n- 외 %d개 ROI"), remainingCount);
				message += moreText;
			}
			break;
		}

		CString line;
		line.Format(
			_T("\n- %s: %s / %s"),
			defect.measurement.roi.componentName.GetString(),
			defect.defectType.GetString(),
			defect.note.GetString());
		message += line;
		++displayedCount;
	}

	message += _T("\n\n판정 기준: 정상 baseline 대비 median/MAD, 0.4~0.5 mm 높이 변화, ROI 15% 이상 낮은/높은 픽셀, 내부 연결 영역, 좌우/상하 및 평면 기울기.");
	return message;
}

string CCameraCalibrationDlg::BuildDefectResultsJson(const vector<ComponentDefect>& defects) const
{
	ostringstream json;
	json << "[";
	for (size_t i = 0; i < defects.size(); ++i)
	{
		if (i > 0)
		{
			json << ",";
		}

		const ComponentDefect& defect = defects[i];
		const ComponentMeasurement& measurement = defect.measurement;
		json << "{";
		json << "\"component_code\":\"" << EscapeJsonString(CStringToUtf8(measurement.roi.componentCode)) << "\",";
		json << "\"component_name\":\"" << EscapeJsonString(CStringToUtf8(measurement.roi.componentName)) << "\",";
		json << "\"part_name\":\"" << EscapeJsonString(CStringToUtf8(measurement.roi.componentName)) << "\",";
		json << "\"defect_type\":\"" << EscapeJsonString(CStringToUtf8(defect.defectType)) << "\",";
		json << "\"defect_score\":";
		AppendJsonNumberOrNull(json, defect.defectScore, 4);
		json << ",\"mean_height_mm\":";
		AppendJsonNumberOrNull(json, measurement.valid ? measurement.meanHeightMm : numeric_limits<double>::quiet_NaN(), 4);
		json << ",\"median_height_mm\":";
		AppendJsonNumberOrNull(json, measurement.valid ? measurement.medianHeightMm : numeric_limits<double>::quiet_NaN(), 4);
		json << ",\"std_height_mm\":";
		AppendJsonNumberOrNull(json, measurement.valid ? measurement.stdHeightMm : numeric_limits<double>::quiet_NaN(), 4);
		json << ",\"p05_height_mm\":";
		AppendJsonNumberOrNull(json, measurement.valid ? measurement.p05HeightMm : numeric_limits<double>::quiet_NaN(), 4);
		json << ",\"p10_height_mm\":";
		AppendJsonNumberOrNull(json, measurement.valid ? measurement.p10HeightMm : numeric_limits<double>::quiet_NaN(), 4);
		json << ",\"p90_height_mm\":";
		AppendJsonNumberOrNull(json, measurement.valid ? measurement.p90HeightMm : numeric_limits<double>::quiet_NaN(), 4);
		json << ",\"p95_height_mm\":";
		AppendJsonNumberOrNull(json, measurement.valid ? measurement.p95HeightMm : numeric_limits<double>::quiet_NaN(), 4);
		json << ",\"max_height_mm\":";
		AppendJsonNumberOrNull(json, measurement.valid ? measurement.maxHeightMm : numeric_limits<double>::quiet_NaN(), 4);
		json << ",\"tilt_x_mm\":";
		AppendJsonNumberOrNull(json, measurement.tiltValid ? measurement.tiltXMm : numeric_limits<double>::quiet_NaN(), 4);
		json << ",\"tilt_y_mm\":";
		AppendJsonNumberOrNull(json, measurement.tiltValid ? measurement.tiltYMm : numeric_limits<double>::quiet_NaN(), 4);
		json << ",\"tilt_magnitude_mm\":";
		AppendJsonNumberOrNull(json, measurement.tiltValid ? measurement.tiltMagnitudeMm : numeric_limits<double>::quiet_NaN(), 4);
		json << ",\"plane_tilt_x_mm\":";
		AppendJsonNumberOrNull(json, measurement.planeValid ? measurement.planeTiltXMm : numeric_limits<double>::quiet_NaN(), 4);
		json << ",\"plane_tilt_y_mm\":";
		AppendJsonNumberOrNull(json, measurement.planeValid ? measurement.planeTiltYMm : numeric_limits<double>::quiet_NaN(), 4);
		json << ",\"plane_tilt_magnitude_mm\":";
		AppendJsonNumberOrNull(json, measurement.planeValid ? measurement.planeTiltMagnitudeMm : numeric_limits<double>::quiet_NaN(), 4);
		json << ",\"plane_angle_deg\":";
		AppendJsonNumberOrNull(json, measurement.planeValid ? measurement.planeAngleDeg : numeric_limits<double>::quiet_NaN(), 4);
		json << ",\"valid_percent\":";
		AppendJsonNumberOrNull(json, measurement.validPercent, 2);
		json << ",\"hole_percent\":";
		AppendJsonNumberOrNull(json, measurement.holePercent, 2);
		json << ",\"threshold_mm\":";
		AppendJsonNumberOrNull(json, defect.thresholdMm, 4);
		json << ",\"note\":\"" << EscapeJsonString(CStringToUtf8(defect.note)) << "\"";
		json << "}";
	}
	json << "]";
	return json.str();
}

string CCameraCalibrationDlg::BuildSampleSummaryResultsJson() const
{
	ostringstream json;
	json << "[";
	for (size_t i = 0; i < m_lastSampleSummaryRows.size(); ++i)
	{
		if (i > 0)
		{
			json << ",";
		}

		const SampleSummaryDisplayRow& row = m_lastSampleSummaryRows[i];
		json << "{";
		json << "\"logical_roi_index\":" << (i + 1) << ",";
		json << "\"part_name\":\"" << EscapeJsonString(CStringToUtf8(row.partName)) << "\",";
		json << "\"defect_status\":\"" << EscapeJsonString(CStringToUtf8(row.defectStatus)) << "\",";
		json << "\"avg_height_mm\":";
		AppendJsonNumberOrNull(json, row.averageHeightMm, 4);
		json << ",\"max_height_mm\":";
		AppendJsonNumberOrNull(json, row.maxHeightMm, 4);
		json << ",\"std_height_mm\":";
		AppendJsonNumberOrNull(json, row.stddevMm, 4);
		json << ",\"baseline_height_mm\":";
		AppendJsonNumberOrNull(json, row.baselineHeightMm, 4);
		json << ",\"difference_mm\":";
		AppendJsonNumberOrNull(json, row.differenceMm, 4);
		json << ",\"baseline_valid_percent\":";
		AppendJsonNumberOrNull(json, row.baselineValidPercent, 2);
		json << ",\"inspection_valid_percent\":";
		AppendJsonNumberOrNull(json, row.inspectionValidPercent, 2);
		json << ",\"decision_reason\":\"" << EscapeJsonString(CStringToUtf8(row.decisionReason)) << "\"";
		json << "}";
	}
	json << "]";
	return json.str();
}

string CCameraCalibrationDlg::BuildRoiDecisionDetailsJson() const
{
	ostringstream json;
	json << "[";
	bool first = true;
	for (size_t i = 0; i < m_lastSampleSummaryRows.size(); ++i)
	{
		const SampleSummaryDisplayRow& summary = m_lastSampleSummaryRows[i];
		const vector<vector<CString>> rows = BuildRoiDecisionDetailRows(static_cast<int>(i));
		for (size_t rowIndex = 0; rowIndex < rows.size(); ++rowIndex)
		{
			if (rows[rowIndex].size() < 5)
			{
				continue;
			}
			if (!first)
			{
				json << ",";
			}
			first = false;

			json << "{";
			json << "\"logical_roi_index\":" << (i + 1) << ",";
			json << "\"detail_order\":" << rowIndex << ",";
			json << "\"component_name\":\"" << EscapeJsonString(CStringToUtf8(summary.partName)) << "\",";
			json << "\"item_name\":\"" << EscapeJsonString(CStringToUtf8(rows[rowIndex][0])) << "\",";
			json << "\"decision\":\"" << EscapeJsonString(CStringToUtf8(rows[rowIndex][1])) << "\",";
			json << "\"baseline_height_mm\":";
			AppendJsonNumberOrNull(json, summary.baselineHeightMm, 4);
			json << ",\"inspection_height_mm\":";
			AppendJsonNumberOrNull(json, summary.averageHeightMm, 4);
			json << ",\"difference_mm\":";
			AppendJsonNumberOrNull(json, summary.differenceMm, 4);
			json << ",\"reason\":\"" << EscapeJsonString(CStringToUtf8(rows[rowIndex][4])) << "\"";
			json << "}";
		}
	}
	json << "]";
	return json.str();
}

void CCameraCalibrationDlg::PreparePendingUploadDetailImages()
{
	m_pendingFinalDepthMapView = m_bilateralDepthView.empty()
		? Mat()
		: CreateManualRoiOverlay(m_bilateralDepthView);
	m_pendingRoiBoardOverviewViews.clear();
	m_pendingRoiCropViews.clear();
	m_pendingRoiBaselineCropViews.clear();
	m_pendingRoiHistogramViews.clear();
	m_pendingRoiProfileXViews.clear();
	m_pendingRoiProfileYViews.clear();

	const vector<ComponentRoiConfig> rois = GetInspectionRoisForCurrentRun();
	vector<Rect> roiRects;
	roiRects.reserve(rois.size());
	for (const ComponentRoiConfig& roi : rois)
	{
		roiRects.push_back(roi.rect);
	}

	Mat overviewSource;
	if (!m_boardLeftView.empty())
	{
		overviewSource = m_boardLeftView;
	}
	else if (!m_bilateralDepthView.empty())
	{
		overviewSource = m_bilateralDepthView;
	}

	Mat cropSource;
	if (!m_boardLeftView.empty())
	{
		cropSource = m_boardLeftView;
	}
	else
	{
		cropSource = m_bilateralDepthView;
	}

	Size roiSpace;
	if (!m_currentHeightMap32f.empty())
	{
		roiSpace = m_currentHeightMap32f.size();
	}
	else if (!cropSource.empty())
	{
		roiSpace = cropSource.size();
	}

	for (int logicalIndex = 0; logicalIndex < kLogicalRoiCount; ++logicalIndex)
	{
		const int storedIndex = kLogicalRoiToStoredIndex[logicalIndex];
		if (storedIndex < 0 || storedIndex >= static_cast<int>(rois.size()))
		{
			m_pendingRoiBoardOverviewViews.push_back(CreateBlankGraphView(L"ROI 없음"));
			m_pendingRoiCropViews.push_back(CreateBlankGraphView(L"ROI 없음"));
			m_pendingRoiBaselineCropViews.push_back(CreateBlankGraphView(L"정상 기준 ROI 없음"));
			m_pendingRoiHistogramViews.push_back(CreateBlankGraphView(L"검사 결과 없음"));
			m_pendingRoiProfileXViews.push_back(CreateBlankGraphView(L"X Profile 없음"));
			m_pendingRoiProfileYViews.push_back(CreateBlankGraphView(L"Y Profile 없음"));
			continue;
		}

		Rect roi = rois[static_cast<size_t>(storedIndex)].rect;
		if (roiSpace.width > 0 && roiSpace.height > 0)
		{
			roi = ClampRoiToImage(roi, roiSpace);
		}

		m_pendingRoiBoardOverviewViews.push_back(CreateBoardRoiOverviewView(overviewSource, roiRects, storedIndex));
		if (roi.width <= 0 || roi.height <= 0)
		{
			m_pendingRoiCropViews.push_back(CreateBlankGraphView(L"ROI 범위 오류"));
			m_pendingRoiBaselineCropViews.push_back(CreateBlankGraphView(L"ROI 범위 오류"));
			m_pendingRoiHistogramViews.push_back(CreateBlankGraphView(L"ROI 범위 오류"));
			m_pendingRoiProfileXViews.push_back(CreateBlankGraphView(L"ROI 범위 오류"));
			m_pendingRoiProfileYViews.push_back(CreateBlankGraphView(L"ROI 범위 오류"));
			continue;
		}

		m_pendingRoiCropViews.push_back(CreateRoiCropDetailView(cropSource, roi));
		m_pendingRoiBaselineCropViews.push_back(m_referenceBoardView.empty()
			? CreateBlankGraphView(L"정상 기준 ROI 없음")
			: CreateRoiCropDetailView(m_referenceBoardView, roi));

		if (!m_currentHeightMap32f.empty())
		{
			const bool hasReferenceHeight = !m_referenceHeightMap32f.empty() &&
				m_referenceHeightMap32f.size() == m_currentHeightMap32f.size();
			m_pendingRoiHistogramViews.push_back(hasReferenceHeight
				? CreateManualRoiReferenceHistogramView(m_referenceHeightMap32f, m_currentHeightMap32f, roi)
				: CreateManualRoiHistogramView(m_currentHeightMap32f, roi));
			m_pendingRoiProfileXViews.push_back(
				CreateManualRoiProfileView(m_referenceHeightMap32f, m_currentHeightMap32f, roi, false));
			m_pendingRoiProfileYViews.push_back(
				CreateManualRoiProfileView(m_referenceHeightMap32f, m_currentHeightMap32f, roi, true));
		}
		else
		{
			m_pendingRoiHistogramViews.push_back(CreateBlankGraphView(L"검사 실행 후 표시"));
			m_pendingRoiProfileXViews.push_back(CreateBlankGraphView(L"검사 실행 후 표시"));
			m_pendingRoiProfileYViews.push_back(CreateBlankGraphView(L"검사 실행 후 표시"));
		}
	}
}

void CCameraCalibrationDlg::ClearPendingUploadPayload()
{
	m_pendingMetricResultsJson.clear();
	m_pendingRoiResultsJson.clear();
	m_pendingDefectResultsJson.clear();
	m_pendingSampleSummaryJson.clear();
	m_pendingRoiDecisionDetailsJson.clear();
	m_pendingRectifiedLeftView.release();
	m_pendingRectifiedRightView.release();
	m_pendingWarpedBoardLeftView.release();
	m_pendingWarpedBoardRightView.release();
	m_pendingBasicDepthView.release();
	m_pendingPlaneDepthView.release();
	m_pendingGaussianDepthView.release();
	m_pendingBilateralDepthView.release();
	m_pendingFinalDepthMapView.release();
	m_pendingRoiBoardOverviewViews.clear();
	m_pendingRoiCropViews.clear();
	m_pendingRoiBaselineCropViews.clear();
	m_pendingRoiHistogramViews.clear();
	m_pendingRoiProfileXViews.clear();
	m_pendingRoiProfileYViews.clear();
	m_pendingUploadRunIndex = 0;
	m_pendingUploadMatchingRoi = Rect();
	m_pendingUploadDisparityEstimate = 0.0;
	m_pendingUploadYAlignmentError = 0.0;
	m_pendingUploadSgbmElapsedMs = 0;
	m_pendingUploadPlaneCorrectionApplied = false;
	m_pendingUploadBaselineId = 0;
	m_pendingUploadResultStatus.Empty();
	m_pendingUploadAlgorithmName.Empty();
}

void CCameraCalibrationDlg::UpdateUploadButtonState()
{
	CWnd* pUploadButton = GetDlgItem(IDC_UPLOAD_RESULT);
	if (pUploadButton == nullptr && ::IsWindow(m_finalDepthView.GetSafeHwnd()))
	{
		pUploadButton = m_finalDepthView.GetDlgItem(IDC_UPLOAD_RESULT);
	}
	if (pUploadButton != nullptr)
	{
		
		pUploadButton->EnableWindow(m_hasPendingUpload ? TRUE : FALSE);
	}
}

void CCameraCalibrationDlg::SendArduinoCommand(const char* commandText)
{
	m_arduinoSerial.SendMotorCommand(commandText);
}

void CCameraCalibrationDlg::SendLedBrightness(int pwmValue)
{
	const int clampedValue = CArduinoSerialController::ClampPwm(pwmValue);
	UpdateLedBrightnessText(clampedValue);
	m_arduinoSerial.SendLedBrightness(clampedValue);
}

void CCameraCalibrationDlg::UpdateLedBrightnessText(int pwmValue)
{
	CWnd* pValueText = GetDlgItem(IDC_LED_BRIGHTNESS_VALUE);
	if (pValueText == nullptr && ::IsWindow(m_finalDepthView.GetSafeHwnd()))
	{
		pValueText = m_finalDepthView.GetDlgItem(IDC_LED_BRIGHTNESS_VALUE);
	}
	if (pValueText == nullptr)
	{
		return;
	}

	CString valueText;
	valueText.Format(_T("%d"), CArduinoSerialController::ClampPwm(pwmValue));
	pValueText->SetWindowText(valueText);
}

void CCameraCalibrationDlg::UpdateDepth3DGraph(const Mat& depth32f, double referenceDepthMm)
{
	if (depth32f.empty() || depth32f.type() != CV_32FC1 ||
		referenceDepthMm <= 0.0 || !isfinite(referenceDepthMm))
	{
		m_lastDepth3DMap32f.release();
		m_lastDepth3DReferenceDepthMm = 0.0;
		m_pipelineView.UpdateDepth3DGraph(Mat(), 0.0);
		return;
	}

	
	m_lastDepth3DMap32f = depth32f.clone();
	m_lastDepth3DReferenceDepthMm = referenceDepthMm;

	m_pipelineView.UpdateDepth3DGraph(depth32f, referenceDepthMm);
}

int CCameraCalibrationDlg::CalculateContentHeight() const
{
	int maxBottom = 0;

	for (CWnd* pChild = GetWindow(GW_CHILD); pChild != nullptr; pChild = pChild->GetNextWindow())
	{
		if ((pChild->GetStyle() & WS_VISIBLE) == 0)
		{
			continue;
		}

		CRect childRect;
		pChild->GetWindowRect(&childRect);
		const_cast<CCameraCalibrationDlg*>(this)->ScreenToClient(&childRect);
		maxBottom = max(maxBottom, static_cast<int>(childRect.bottom));
	}

	
	return maxBottom + 16;
}

void CCameraCalibrationDlg::ScrollDialogTo(int newScrollPos)
{
	CRect clientRect;
	GetClientRect(&clientRect);

	const int maxScrollPos = max(0, m_contentHeight - clientRect.Height());
	const int clampedScrollPos = max(0, min(newScrollPos, maxScrollPos));
	if (clampedScrollPos == m_scrollPosY)
	{
		return;
	}

	
	const int deltaY = m_scrollPosY - clampedScrollPos;
	ScrollWindowEx(0, deltaY, nullptr, nullptr, nullptr, nullptr, SW_ERASE | SW_INVALIDATE | SW_SCROLLCHILDREN);
	m_scrollPosY = clampedScrollPos;

	SCROLLINFO scrollInfo = {};
	scrollInfo.cbSize = sizeof(scrollInfo);
	scrollInfo.fMask = SIF_POS;
	scrollInfo.nPos = m_scrollPosY;
	SetScrollInfo(SB_VERT, &scrollInfo, TRUE);
}

void CCameraCalibrationDlg::UpdateVerticalScrollBar()
{
	CRect clientRect;
	GetClientRect(&clientRect);

	SCROLLINFO scrollInfo = {};
	scrollInfo.cbSize = sizeof(scrollInfo);
	scrollInfo.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
	scrollInfo.nMin = 0;
	scrollInfo.nMax = max(0, m_contentHeight - 1);
	scrollInfo.nPage = max(1, clientRect.Height());

	const int maxScrollPos = max(0, m_contentHeight - clientRect.Height());
	if (m_scrollPosY > maxScrollPos)
	{
		ScrollDialogTo(maxScrollPos);
	}

	scrollInfo.nPos = m_scrollPosY;
	SetScrollInfo(SB_VERT, &scrollInfo, TRUE);
	ShowScrollBar(SB_VERT, maxScrollPos > 0);
}

BEGIN_MESSAGE_MAP(CCameraCalibrationDlg, CDialogEx)
	ON_WM_SYSCOMMAND()
	ON_WM_PAINT()
	ON_WM_QUERYDRAGICON()
	ON_WM_TIMER()
	ON_BN_CLICKED(IDC_CAM_START, &CCameraCalibrationDlg::OnBnClickedCamStart)
	ON_BN_CLICKED(IDC_SELECT_BOARD_ROI, &CCameraCalibrationDlg::OnBnClickedSelectBoardRoi)
	ON_BN_CLICKED(IDC_RUN_MATCHING, &CCameraCalibrationDlg::OnBnClickedRunMatching)
	ON_BN_CLICKED(IDC_UPLOAD_RESULT, &CCameraCalibrationDlg::OnBnClickedUploadResult)
	ON_BN_CLICKED(IDC_REGISTER_ROI, &CCameraCalibrationDlg::OnBnClickedRegisterRoi)
	ON_BN_CLICKED(IDC_CAPTURE_BASELINE, &CCameraCalibrationDlg::OnBnClickedCaptureBaseline)
	ON_BN_CLICKED(IDC_LOAD_BASELINE, &CCameraCalibrationDlg::OnBnClickedLoadBaseline)
	ON_BN_CLICKED(IDC_ALGO_SGBM, &CCameraCalibrationDlg::OnBnClickedAlgorithmSgbm)
	ON_BN_CLICKED(IDC_ALGO_SGM_ADVANCED, &CCameraCalibrationDlg::OnBnClickedAlgorithmSgmAdvanced)
	ON_BN_CLICKED(IDC_AUTO_SEQUENCE, &CCameraCalibrationDlg::OnBnClickedAutoSequence)
	ON_BN_CLICKED(IDC_HOME_SEQUENCE, &CCameraCalibrationDlg::OnBnClickedHomeSequence)
	ON_CONTROL_RANGE(BN_CLICKED, IDC_ROI_SELECT_1, IDC_ROI_SELECT_7, &CCameraCalibrationDlg::OnBnClickedRoiSelect)
	ON_CONTROL_RANGE(BN_CLICKED, IDC_ROI_SELECT_8, IDC_ROI_SELECT_12, &CCameraCalibrationDlg::OnBnClickedRoiSelect)
	ON_BN_CLICKED(IDC_SHOW_3D_WINDOW, &CCameraCalibrationDlg::OnBnClickedShow3dWindow)
	ON_BN_CLICKED(IDC_AUTO_RECTIFY, &CCameraCalibrationDlg::OnBnClickedAutoRectify)
	ON_BN_CLICKED(IDC_ACT_FORWARD, &CCameraCalibrationDlg::OnBnClickedActForward)
	ON_BN_CLICKED(IDC_ACT_BACKWARD, &CCameraCalibrationDlg::OnBnClickedActBackward)
	ON_BN_CLICKED(IDC_STEP1_FORWARD, &CCameraCalibrationDlg::OnBnClickedStep1Forward)
	ON_BN_CLICKED(IDC_STEP1_BACKWARD, &CCameraCalibrationDlg::OnBnClickedStep1Backward)
	ON_BN_CLICKED(IDC_STEP2_FORWARD, &CCameraCalibrationDlg::OnBnClickedStep2Forward)
	ON_BN_CLICKED(IDC_STEP2_BACKWARD, &CCameraCalibrationDlg::OnBnClickedStep2Backward)
	ON_MESSAGE(WM_FINAL_DEPTH_ROI_MOUSE, &CCameraCalibrationDlg::OnFinalDepthRoiMouse)
	ON_MESSAGE(WM_REDISPLAY_INSPECTION_VIEWS, &CCameraCalibrationDlg::OnRedisplayInspectionViews)
	ON_NOTIFY(TCN_SELCHANGE, IDC_MAIN_TAB, &CCameraCalibrationDlg::OnTcnSelchangeMainTab)
	ON_WM_VSCROLL()
	ON_WM_HSCROLL()
	ON_WM_MOUSEWHEEL()
	ON_WM_SIZE()
	ON_WM_DESTROY()
END_MESSAGE_MAP()




bool CCameraCalibrationDlg::InitializeChildViews()
{
	if (!m_mainTab.SubclassDlgItem(IDC_MAIN_TAB, this))
	{
		return false;
	}

	m_mainTab.InsertItem(0, _T("Final Depth"));
	m_mainTab.InsertItem(1, _T("Pipeline"));
	m_mainTab.InsertItem(2, _T("DB History"));

	if (!m_finalDepthView.Create(this) ||
		!m_pipelineView.Create(this) ||
		!m_historyView.Create(this))
	{
		return false;
	}

	m_mainTab.SetCurSel(0);
	m_activeChildViewIndex = 0;
	SyncInspectionAlgorithmRadioButtons();
	LayoutChildViews();
	ShowActiveChildView();
	return true;
}

void CCameraCalibrationDlg::LayoutChildViews()
{
	if (!::IsWindow(m_mainTab.GetSafeHwnd()))
	{
		return;
	}

	CRect tabRect;
	m_mainTab.GetWindowRect(&tabRect);
	ScreenToClient(&tabRect);

	CRect pageRect = tabRect;
	m_mainTab.AdjustRect(FALSE, &pageRect);
	pageRect.DeflateRect(2, 2);

	if (::IsWindow(m_finalDepthView.GetSafeHwnd()))
	{
		m_finalDepthView.MoveWindow(pageRect);
	}
	if (::IsWindow(m_pipelineView.GetSafeHwnd()))
	{
		m_pipelineView.MoveWindow(pageRect);
	}
	if (::IsWindow(m_historyView.GetSafeHwnd()))
	{
		CRect historyRect;
		m_historyView.GetWindowRect(&historyRect);
		const int historyWidth = max(1, historyRect.Width());
		const int historyHeight = max(1, historyRect.Height());
		m_historyView.SetWindowPos(
			nullptr,
			pageRect.left,
			pageRect.top,
			historyWidth,
			historyHeight,
			SWP_NOZORDER | SWP_NOACTIVATE);
	}
}

void CCameraCalibrationDlg::ShowActiveChildView()
{
	if (!::IsWindow(m_mainTab.GetSafeHwnd()))
	{
		return;
	}

	const int selectedIndex = max(0, m_mainTab.GetCurSel());
	m_activeChildViewIndex = selectedIndex;

	m_finalDepthView.ShowWindow(selectedIndex == 0 ? SW_SHOW : SW_HIDE);
	m_pipelineView.ShowWindow(selectedIndex == 1 ? SW_SHOW : SW_HIDE);
	m_historyView.ShowWindow(selectedIndex == 2 ? SW_SHOW : SW_HIDE);

	if (selectedIndex == 0 || selectedIndex == 1)
	{
		RedisplayCurrentInspectionViews();
		PostMessage(WM_REDISPLAY_INSPECTION_VIEWS, 0, 0);
	}

	if (selectedIndex == 2)
	{
		m_historyView.RefreshHistory();
	}
}

BOOL CCameraCalibrationDlg::OnInitDialog()
{
	CDialogEx::OnInitDialog();

	

	
	ASSERT((IDM_ABOUTBOX & 0xFFF0) == IDM_ABOUTBOX);
	ASSERT(IDM_ABOUTBOX < 0xF000);

	CMenu* pSysMenu = GetSystemMenu(FALSE);
	if (pSysMenu != nullptr)
	{
		BOOL bNameValid;
		CString strAboutMenu;
		bNameValid = strAboutMenu.LoadString(IDS_ABOUTBOX);
		ASSERT(bNameValid);
		if (!strAboutMenu.IsEmpty())
		{
			pSysMenu->AppendMenu(MF_SEPARATOR);
			pSysMenu->AppendMenu(MF_STRING, IDM_ABOUTBOX, strAboutMenu);
		}
	}

	
	
	SetIcon(m_hIcon, TRUE);			
	SetIcon(m_hIcon, FALSE);		

	if (!InitializeChildViews())
	{
		AfxMessageBox(_T("Child view를 초기화하지 못했습니다."));
		return TRUE;
	}

	ConfigureSgbmOnlyView();
	ConfigureGraphDescriptionLabels();
	UpdateManualRoiCoordinateText();
	UpdateUploadButtonState();
	if (m_ledBrightnessSlider.SubclassDlgItem(IDC_LED_BRIGHTNESS_SLIDER, this))
	{
		m_ledBrightnessSlider.SetRange(0, 255);
		m_ledBrightnessSlider.SetTicFreq(32);
		m_ledBrightnessSlider.SetPos(0);
	}
	UpdateLedBrightnessText(0);

	return TRUE;  
}

bool CCameraCalibrationDlg::HandleManualRoiMouseAction(UINT action, const CPoint& screenPoint, bool manageCapture)
{
	const auto updateManualRoiRect = [this](const Point& imagePoint)
	{
		m_manualPartRoiEnd = imagePoint;
		const int left = min(m_manualPartRoiStart.x, m_manualPartRoiEnd.x);
		const int top = min(m_manualPartRoiStart.y, m_manualPartRoiEnd.y);
		const int right = max(m_manualPartRoiStart.x, m_manualPartRoiEnd.x);
		const int bottom = max(m_manualPartRoiStart.y, m_manualPartRoiEnd.y);
		m_manualPartRoiRect = Rect(left, top, right - left + 1, bottom - top + 1);
	};

	if (action == FINAL_DEPTH_ROI_BEGIN)
	{
		Point imagePoint;
		if (TryConvertFinalDepthPointToImagePoint(screenPoint, imagePoint))
		{
			m_isSelectingManualPartRoi = true;
			m_hasManualPartRoi = false;
			m_manualPartRoiStart = imagePoint;
			updateManualRoiRect(imagePoint);
			if (manageCapture)
			{
				SetCapture();
			}
			UpdateManualRoiInspectionViews();
			return true;
		}
		return false;
	}

	if (action == FINAL_DEPTH_ROI_MOVE && m_isSelectingManualPartRoi)
	{
		Point imagePoint;
		if (TryConvertFinalDepthPointToImagePoint(screenPoint, imagePoint))
		{
			updateManualRoiRect(imagePoint);
			UpdateManualRoiInspectionViews();
		}
		return true;
	}

	if (action == FINAL_DEPTH_ROI_END && m_isSelectingManualPartRoi)
	{
		Point imagePoint;
		if (TryConvertFinalDepthPointToImagePoint(screenPoint, imagePoint))
		{
			updateManualRoiRect(imagePoint);
		}

		m_isSelectingManualPartRoi = false;
		m_hasManualPartRoi = (m_manualPartRoiRect.width >= 3 && m_manualPartRoiRect.height >= 3);
		if (manageCapture && ::GetCapture() == GetSafeHwnd())
		{
			::ReleaseCapture();
		}
		UpdateManualRoiInspectionViews();
		return true;
	}

	return false;
}

LRESULT CCameraCalibrationDlg::OnFinalDepthRoiMouse(WPARAM wParam, LPARAM lParam)
{
	const CPoint screenPoint(
		static_cast<int>(static_cast<SHORT>(LOWORD(lParam))),
		static_cast<int>(static_cast<SHORT>(HIWORD(lParam))));
	HandleManualRoiMouseAction(static_cast<UINT>(wParam), screenPoint, false);
	return 0;
}

LRESULT CCameraCalibrationDlg::OnRedisplayInspectionViews(WPARAM wParam, LPARAM lParam)
{
	if (!::IsWindow(m_mainTab.GetSafeHwnd()))
	{
		return 0;
	}

	const int selectedIndex = max(0, m_mainTab.GetCurSel());
	if (selectedIndex == 0 || selectedIndex == 1)
	{
		RedisplayCurrentInspectionViews();
	}
	return 0;
}

BOOL CCameraCalibrationDlg::PreTranslateMessage(MSG* pMsg)
{
	if (pMsg != nullptr)
	{
		if (pMsg->message == WM_MOUSEWHEEL)
		{
			const short zDelta = static_cast<short>(HIWORD(pMsg->wParam));
			const UINT flags = LOWORD(pMsg->wParam);
			const CPoint screenPoint(
				static_cast<int>(static_cast<SHORT>(LOWORD(pMsg->lParam))),
				static_cast<int>(static_cast<SHORT>(HIWORD(pMsg->lParam))));
			bool handledWheel = false;
			if (m_activeChildViewIndex == 0)
			{
				handledWheel = m_finalDepthView.HandleMouseWheel(flags, zDelta, screenPoint);
			}
			else if (m_activeChildViewIndex == 1)
			{
				handledWheel = m_pipelineView.HandleMouseWheel(flags, zDelta, screenPoint);
			}
			else if (m_activeChildViewIndex == 2)
			{
				handledWheel = m_historyView.HandleMouseWheel(flags, zDelta, screenPoint);
			}
			if (handledWheel)
			{
				return TRUE;
			}
		}

		if (pMsg->message == WM_LBUTTONDOWN)
		{
			if (HandleManualRoiMouseAction(FINAL_DEPTH_ROI_BEGIN, pMsg->pt, true))
			{
				return TRUE;
			}
		}
		else if (pMsg->message == WM_MOUSEMOVE && m_isSelectingManualPartRoi)
		{
			HandleManualRoiMouseAction(FINAL_DEPTH_ROI_MOVE, pMsg->pt, true);
			return TRUE;
		}
		else if (pMsg->message == WM_LBUTTONUP && m_isSelectingManualPartRoi)
		{
			HandleManualRoiMouseAction(FINAL_DEPTH_ROI_END, pMsg->pt, true);
			return TRUE;
		}
	}

	return CDialogEx::PreTranslateMessage(pMsg);
}

void CCameraCalibrationDlg::OnSysCommand(UINT nID, LPARAM lParam)
{
	if ((nID & 0xFFF0) == IDM_ABOUTBOX)
	{
		CAboutDlg dlgAbout;
		dlgAbout.DoModal();
	}
	else
	{
		CDialogEx::OnSysCommand(nID, lParam);
	}
}





void CCameraCalibrationDlg::OnPaint()
{
	if (IsIconic())
	{
		CPaintDC dc(this); 

		SendMessage(WM_ICONERASEBKGND, reinterpret_cast<WPARAM>(dc.GetSafeHdc()), 0);

		
		int cxIcon = GetSystemMetrics(SM_CXICON);
		int cyIcon = GetSystemMetrics(SM_CYICON);
		CRect rect;
		GetClientRect(&rect);
		int x = (rect.Width() - cxIcon + 1) / 2;
		int y = (rect.Height() - cyIcon + 1) / 2;

		
		dc.DrawIcon(x, y, m_hIcon);
	}
	else
	{
		CDialogEx::OnPaint();
	}
}



HCURSOR CCameraCalibrationDlg::OnQueryDragIcon()
{
	return static_cast<HCURSOR>(m_hIcon);
}

void CCameraCalibrationDlg::OnTimer(UINT_PTR nIDEvent)
{
	if (nIDEvent == TIMER_CAM)
	{
		if (m_stereo.GrabFrame())
		{
			m_finalDepthView.DisplayCameraFrame(VIEW_LEFT, m_stereo.Left());
			m_finalDepthView.DisplayCameraFrame(VIEW_RIGHT, m_stereo.Right());
			if (!m_selectedRoiView.empty())
			{
				DisplayFrame(VIEW_SELECTED_ROI, m_selectedRoiView);
			}
			if (!m_binaryMaskView.empty())
			{
				DisplayFrame(VIEW_BINARY_MASK, m_binaryMaskView);
			}
			if (!m_contourResultView.empty())
			{
				DisplayFrame(VIEW_CONTOUR_RESULT, m_contourResultView);
			}
			if (!m_boardLeftView.empty())
			{
				DisplayFrame(VIEW_WARPED_BOARD, m_boardLeftView);
			}
			if (!m_matchingLeftView.empty())
			{
				DisplayFrame(VIEW_MATCH_LEFT, m_matchingLeftView);
			}
			if (!m_matchingRightView.empty())
			{
				DisplayFrame(VIEW_MATCH_RIGHT, m_matchingRightView);
			}
			if (!m_rawDisparityView.empty())
			{
				DisplayFrame(VIEW_RAW_DISPARITY, m_rawDisparityView);
			}
			if (!m_rawDepthView.empty())
			{
				DisplayFrame(VIEW_RAW_DEPTH, m_rawDepthView);
			}
			if (!m_gaussianDepthView.empty())
			{
				DisplayFrame(VIEW_FILTERED_DEPTH, m_gaussianDepthView);
			}
			if (!m_bilateralDepthView.empty())
			{
				DisplayFinalDepthWithManualRoi();
			}
			if (!m_roiHistogramView.empty())
			{
				DisplayFrame(VIEW_ROI_HISTOGRAM, m_roiHistogramView);
			}
			if (!m_referenceHistogramView.empty())
			{
				DisplayFrame(VIEW_REFERENCE_HISTOGRAM, m_referenceHistogramView);
			}
			if (!m_roiProfileView.empty())
			{
				DisplayFrame(VIEW_ROI_PROFILE, m_roiProfileView);
			}
			if (!m_heightErrorHeatmapView.empty())
			{
				DisplayFrame(VIEW_ERROR_HEATMAP, m_heightErrorHeatmapView);
			}
			if (!m_claheDepthView.empty())
			{
				DisplayFrame(VIEW_CLAHE_DEPTH, m_claheDepthView);
			}
			if (!m_claheDifferenceView.empty())
			{
				DisplayFrame(VIEW_CLAHE_DIFF, m_claheDifferenceView);
			}
			if (!m_wlsDepthView.empty())
			{
				DisplayFrame(VIEW_WLS_DEPTH, m_wlsDepthView);
			}
			if (!m_claheWlsDepthView.empty())
			{
				DisplayFrame(VIEW_CLAHE_WLS_DEPTH, m_claheWlsDepthView);
			}
		}
	}
	CDialogEx::OnTimer(nIDEvent);
}

void CCameraCalibrationDlg::OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar)
{
	if (pScrollBar != nullptr)
	{
		CDialogEx::OnVScroll(nSBCode, nPos, pScrollBar);
		return;
	}

	CRect clientRect;
	GetClientRect(&clientRect);
	const int lineStep = 28;
	const int pageStep = max(lineStep, clientRect.Height() - 60);

	int newScrollPos = m_scrollPosY;
	switch (nSBCode)
	{
	case SB_TOP:
		newScrollPos = 0;
		break;
	case SB_BOTTOM:
		newScrollPos = m_contentHeight;
		break;
	case SB_LINEUP:
		newScrollPos -= lineStep;
		break;
	case SB_LINEDOWN:
		newScrollPos += lineStep;
		break;
	case SB_PAGEUP:
		newScrollPos -= pageStep;
		break;
	case SB_PAGEDOWN:
		newScrollPos += pageStep;
		break;
	case SB_THUMBPOSITION:
	case SB_THUMBTRACK:
	{
		SCROLLINFO scrollInfo = {};
		scrollInfo.cbSize = sizeof(scrollInfo);
		scrollInfo.fMask = SIF_TRACKPOS;
		GetScrollInfo(SB_VERT, &scrollInfo);
		newScrollPos = scrollInfo.nTrackPos;
		break;
	}
	default:
		break;
	}

	ScrollDialogTo(newScrollPos);
	CDialogEx::OnVScroll(nSBCode, nPos, pScrollBar);
}

void CCameraCalibrationDlg::OnHScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar)
{
	const HWND scrollHwnd = pScrollBar != nullptr ? pScrollBar->GetSafeHwnd() : nullptr;
	if (scrollHwnd != nullptr &&
		(scrollHwnd == m_ledBrightnessSlider.GetSafeHwnd() ||
			::GetDlgCtrlID(scrollHwnd) == IDC_LED_BRIGHTNESS_SLIDER))
	{
		int pwmValue = 0;
		if (scrollHwnd == m_ledBrightnessSlider.GetSafeHwnd())
		{
			pwmValue = m_ledBrightnessSlider.GetPos();
		}
		else
		{
			pwmValue = static_cast<int>(::SendMessage(scrollHwnd, TBM_GETPOS, 0, 0));
		}
		UpdateLedBrightnessText(pwmValue);
		SendLedBrightness(pwmValue);
		return;
	}

	CDialogEx::OnHScroll(nSBCode, nPos, pScrollBar);
}

BOOL CCameraCalibrationDlg::OnMouseWheel(UINT nFlags, short zDelta, CPoint pt)
{
	bool handledWheel = false;
	if (m_activeChildViewIndex == 0)
	{
		handledWheel = m_finalDepthView.HandleMouseWheel(nFlags, zDelta, pt);
	}
	else if (m_activeChildViewIndex == 1)
	{
		handledWheel = m_pipelineView.HandleMouseWheel(nFlags, zDelta, pt);
	}
	else if (m_activeChildViewIndex == 2)
	{
		handledWheel = m_historyView.HandleMouseWheel(nFlags, zDelta, pt);
	}
	if (handledWheel)
	{
		return TRUE;
	}

	return CDialogEx::OnMouseWheel(nFlags, zDelta, pt);
}

void CCameraCalibrationDlg::OnSize(UINT nType, int cx, int cy)
{
	CDialogEx::OnSize(nType, cx, cy);

	if (GetSafeHwnd() == nullptr)
	{
		return;
	}

	if (::IsWindow(m_mainTab.GetSafeHwnd()))
	{
		m_mainTab.MoveWindow(6, 6, max(1, cx - 12), max(1, cy - 12));
		LayoutChildViews();
	}
}

void CCameraCalibrationDlg::OnTcnSelchangeMainTab(NMHDR* pNMHDR, LRESULT* pResult)
{
	ShowActiveChildView();
	if (pResult != nullptr)
	{
		*pResult = 0;
	}
}

void CCameraCalibrationDlg::DisplayFrame(int idx, const Mat& frame)
{
	if (idx < 0 || idx >= kPipelineViewCount || frame.empty())
	{
		return;
	}

	m_pipelineView.DisplayFrame(idx, frame);
	if (idx == VIEW_LEFT || idx == VIEW_RIGHT)
	{
		m_finalDepthView.DisplayCameraFrame(idx, frame);
	}
	if (idx == VIEW_FINAL_DEPTH)
	{
		m_finalDepthView.DisplayFinalDepth(frame);
	}
	if (idx == VIEW_ERROR_HEATMAP)
	{
		m_finalDepthView.DisplayErrorHeatmap(frame);
	}
}

bool CCameraCalibrationDlg::CaptureLiveFrameForInspection(bool showMessage)
{
	if (!m_stereo.IsOpened())
	{
		if (showMessage)
		{
			AfxMessageBox(_T("실시간 검사는 START CAMERA로 Basler 카메라를 시작한 뒤 실행해 주세요."));
		}
		return false;
	}

	if (!m_stereo.GrabFrame())
	{
		if (showMessage)
		{
			AfxMessageBox(_T("현재 카메라 프레임을 가져오지 못했습니다.\n카메라 연결, 조명, Pylon 상태를 확인해 주세요."));
		}
		return false;
	}

	m_pipelineView.DisplayFrame(VIEW_LEFT, m_stereo.Left());
	m_pipelineView.DisplayFrame(VIEW_RIGHT, m_stereo.Right());
	m_finalDepthView.DisplayCameraFrame(VIEW_LEFT, m_stereo.Left());
	m_finalDepthView.DisplayCameraFrame(VIEW_RIGHT, m_stereo.Right());
	return true;
}

bool CCameraCalibrationDlg::PrepareBoardWarpPair(const Mat& leftFrame, const Mat& rightFrame, Mat& warpedLeft, Mat& warpedRight) const
{
	vector<Point2f> leftQuad;
	vector<Point2f> rightQuad;
	if (!FindBoardQuad(leftFrame, leftQuad) || !FindBoardQuad(rightFrame, rightQuad))
	{
		return false;
	}

	return WarpBoardFromQuad(leftFrame, leftQuad, warpedLeft) &&
		WarpBoardFromQuad(rightFrame, rightQuad, warpedRight);
}

bool CCameraCalibrationDlg::UpdateBoardWarpViews(bool showMessage)
{
	if (m_stereo.Left().empty() || m_stereo.Right().empty())
	{
		if (m_stereo.IsOpened() && m_stereo.GrabFrame())
		{
			m_finalDepthView.DisplayCameraFrame(VIEW_LEFT, m_stereo.Left());
			m_finalDepthView.DisplayCameraFrame(VIEW_RIGHT, m_stereo.Right());
		}
		else
		{
			if (showMessage)
			{
				AfxMessageBox(_T("보드 ROI를 잡을 좌/우 영상이 없습니다.\n카메라를 시작해 주세요."));
			}
			return false;
		}
	}

	vector<Point2f> leftQuad;
	vector<Point2f> rightQuad;
	BoardDetectionDebugViews leftDebugViews;
	BoardDetectionDebugViews rightDebugViews;
	const bool foundLeftQuad = FindBoardQuad(m_stereo.Left(), leftQuad, &leftDebugViews);
	const bool foundRightQuad = FindBoardQuad(m_stereo.Right(), rightQuad, &rightDebugViews);

	m_leftBlurView = leftDebugViews.blurredView.clone();
	m_rightBlurView = rightDebugViews.blurredView.clone();
	m_leftBinaryView = leftDebugViews.binaryView.clone();
	m_rightBinaryView = rightDebugViews.binaryView.clone();
	m_leftContourView = leftDebugViews.contourView.clone();
	m_rightContourView = rightDebugViews.contourView.clone();
	m_binaryMaskView = m_leftBinaryView.clone();
	m_contourResultView = m_leftContourView.clone();

	if (!foundLeftQuad || !foundRightQuad)
	{
		if (!m_binaryMaskView.empty())
		{
			DisplayFrame(VIEW_BINARY_MASK, m_binaryMaskView);
		}
		if (!m_contourResultView.empty())
		{
			DisplayFrame(VIEW_CONTOUR_RESULT, m_contourResultView);
		}

		if (showMessage)
		{
			AfxMessageBox(_T("보드 영역 컨투어를 찾지 못했습니다.\n흰 보드 외곽이 화면 안에 충분히 보이도록 위치를 조정해 주세요."));
		}
		return false;
	}

	const double averageYError = ComputeAverageCornerYError(leftQuad, rightQuad);
	if (averageYError > 8.0)
	{
		m_hasBoardRoi = false;
		if (showMessage)
		{
			CString message;
			message.Format(
				_T("좌우 보드의 rectification y 오차가 %.1f px 입니다.\n")
				_T("검사장비용 깊이맵을 만들기에는 큽니다.\n")
				_T("Basler 스테레오 캘리브레이션을 다시 확인해 주세요."),
				averageYError);
			AfxMessageBox(message);
		}
		return false;
	}

	const double averageXDisparity = ComputeAverageCornerXDisparity(leftQuad, rightQuad);
	if (averageXDisparity <= 0.0)
	{
		m_hasBoardRoi = false;
		if (showMessage)
		{
			AfxMessageBox(_T("좌우 보드 위치로 계산한 disparity가 0 이하입니다.\n"
				"좌/우 카메라 순서 또는 stereo calibration 방향을 확인해 주세요."));
		}
		return false;
	}

	Mat warpedLeft;
	Mat warpedRight;
	if (!WarpBoardFromQuad(m_stereo.Left(), leftQuad, warpedLeft) ||
		!WarpBoardFromQuad(m_stereo.Right(), rightQuad, warpedRight))
	{
		if (showMessage)
		{
			AfxMessageBox(_T("보드 영역 워핑에 실패했습니다."));
		}
		return false;
	}

	Rect sharedRoi;
	if (!MakeSharedRectifiedBoardRoi(leftQuad, rightQuad, m_stereo.Left().size(), sharedRoi))
	{
		m_hasBoardRoi = false;
		if (showMessage)
		{
			AfxMessageBox(_T("보드 ROI가 너무 작거나 영상 범위를 벗어났습니다.\n보드 전체가 좌우 화면 안에 보이도록 조정해 주세요."));
		}
		return false;
	}

	Mat leftContourView = leftDebugViews.contourView.empty() ? m_stereo.Left().clone() : leftDebugViews.contourView.clone();
	Mat rightContourView = rightDebugViews.contourView.empty() ? m_stereo.Right().clone() : rightDebugViews.contourView.clone();
	if (leftContourView.channels() == 1)
	{
		cvtColor(leftContourView, leftContourView, COLOR_GRAY2BGR);
	}
	if (rightContourView.channels() == 1)
	{
		cvtColor(rightContourView, rightContourView, COLOR_GRAY2BGR);
	}

	vector<Point> leftContour;
	vector<Point> rightContour;
	for (const Point2f& point : leftQuad)
	{
		leftContour.emplace_back(cvRound(point.x), cvRound(point.y));
	}
	for (const Point2f& point : rightQuad)
	{
		rightContour.emplace_back(cvRound(point.x), cvRound(point.y));
	}

	const Rect leftBoardBounds = ClampRoiToImage(boundingRect(leftQuad), m_stereo.Left().size());
	const Rect rightBoardBounds = ClampRoiToImage(boundingRect(rightQuad), m_stereo.Right().size());

	
	
	polylines(leftContourView, vector<vector<Point>>{ leftContour }, true, Scalar(0, 255, 255), 4, LINE_AA);
	polylines(rightContourView, vector<vector<Point>>{ rightContour }, true, Scalar(0, 255, 255), 4, LINE_AA);
	rectangle(leftContourView, leftBoardBounds, Scalar(0, 255, 0), 3, LINE_AA);
	rectangle(rightContourView, rightBoardBounds, Scalar(0, 255, 0), 3, LINE_AA);

	m_boardLeftView = warpedLeft.clone();
	m_boardRightView = warpedRight.clone();
	m_boardRoiRect = sharedRoi;
	m_boardLeftQuad = leftQuad;
	m_boardYAlignmentError = averageYError;
	m_boardDisparityEstimate = averageXDisparity;
	m_hasBoardRoi = true;

	m_leftContourView = leftContourView.clone();
	m_rightContourView = rightContourView.clone();
	m_selectedRoiView = leftContourView.clone();
	m_contourResultView = leftDebugViews.contourView.empty() ? leftContourView.clone() : leftDebugViews.contourView.clone();
	m_binaryMaskView = leftDebugViews.binaryView.clone();

	DisplayFrame(VIEW_SELECTED_ROI, m_selectedRoiView);
	DisplayFrame(VIEW_BINARY_MASK, m_binaryMaskView);
	DisplayFrame(VIEW_CONTOUR_RESULT, m_contourResultView);
	DisplayFrame(VIEW_WARPED_BOARD, m_boardLeftView);
	RefreshRoiOverviewDisplay();
	return true;
}

void CCameraCalibrationDlg::OnBnClickedCamStart()
{
	if (m_stereo.IsOpened())
	{
		return;
	}

	
	if (!m_stereo.OpenDual(1, 0, 1920, 1080, 30))
	{
		AfxMessageBox(_T("Basler 스테레오 카메라를 열지 못했습니다.\nPylon SDK 설치, 카메라 2대 연결, basler_stereo_calibration.yml 위치를 확인해 주세요."));
		return;
	}

	m_selectedRoiView.release();
	m_binaryMaskView.release();
	m_contourResultView.release();
	m_matchingLeftView.release();
	m_matchingRightView.release();
	m_leftBlurView.release();
	m_rightBlurView.release();
	m_leftBinaryView.release();
	m_rightBinaryView.release();
	m_leftContourView.release();
	m_rightContourView.release();
	m_boardLeftView.release();
	m_boardRightView.release();
	m_rawDisparityView.release();
	m_rawDepthView.release();
	m_planeDisparityView.release();
	m_planeDepthView.release();
	m_gaussianDepthView.release();
	m_bilateralDepthView.release();
	m_claheDepthView.release();
	m_claheDifferenceView.release();
	m_wlsDepthView.release();
	m_claheWlsDepthView.release();
	m_currentHeightMap32f.release();
	m_referenceHeightMap32f.release();
	m_referenceBoardView.release();
	m_manualPartRoiRect = Rect();
	m_hasManualPartRoi = false;
	m_isSelectingManualPartRoi = false;
	m_hasBoardRoi = false;
	m_hasPendingUpload = false;
	ClearPendingUploadPayload();
	m_normalBaselineSamples.clear();
	m_activeBaselineRois.clear();
	m_activeBaselineId = 0;
	m_activeBaselineVersion = 0;
	m_lastBaselineSampleRunIndex = 0;
	m_pendingUploadBaselineId = 0;
	m_lastBaselineSampleRunIndex = 0;
	m_selectedComponentRoiIndex = -1;
	m_selectedLogicalRoiIndex = -1;
	m_boardYAlignmentError = 0.0;
	m_boardDisparityEstimate = 0.0;
	m_boardRoiRect = Rect();
	m_boardLeftQuad.clear();
	UpdateManualRoiCoordinateText();
	UpdateUploadButtonState();

	SetTimer(TIMER_CAM, 33, NULL);
}

void CCameraCalibrationDlg::OnBnClickedSelectBoardRoi()
{
	if (UpdateBoardWarpViews(true))
	{
		
		m_referenceHeightMap32f.release();
		m_currentHeightMap32f.release();
		m_claheDepthView.release();
		m_claheDifferenceView.release();
		m_wlsDepthView.release();
		m_claheWlsDepthView.release();
		m_manualPartRoiRect = Rect();
		m_hasManualPartRoi = false;
		m_isSelectingManualPartRoi = false;
		m_normalBaselineSamples.clear();
		m_activeBaselineRois.clear();
		m_activeBaselineId = 0;
		m_activeBaselineVersion = 0;
		m_pendingUploadBaselineId = 0;
		m_lastBaselineSampleRunIndex = 0;
		UpdateManualRoiCoordinateText();
		m_hasPendingUpload = false;
		ClearPendingUploadPayload();
		UpdateUploadButtonState();
	}
}

void CCameraCalibrationDlg::OnBnClickedRunMatching()
{
	const bool useLiveCameraFrame = m_stereo.IsOpened();
	if (useLiveCameraFrame)
	{
		if (!CaptureLiveFrameForInspection(true))
		{
			return;
		}

		m_hasBoardRoi = false;
		m_boardRoiRect = Rect();
		m_boardLeftQuad.clear();
	}
	else if (m_stereo.Left().empty() || m_stereo.Right().empty())
	{
		if (m_stereo.IsOpened() && m_stereo.GrabFrame())
		{
			m_finalDepthView.DisplayCameraFrame(VIEW_LEFT, m_stereo.Left());
			m_finalDepthView.DisplayCameraFrame(VIEW_RIGHT, m_stereo.Right());
		}
		else
		{
			AfxMessageBox(_T("검사할 좌/우 영상이 없습니다.\n카메라를 시작해 주세요."));
			return;
		}
	}

	if (!m_stereo.IsRectificationReady())
	{
		AfxMessageBox(_T("현재 Basler stereo rectification이 유효하지 않습니다.\n"
			"raw 영상으로는 검사장비용 깊이맵을 신뢰할 수 없습니다.\n"
			"basler_stereo_calibration.yml과 캘리브레이션 촬영 조건을 먼저 확인해 주세요."));
		return;
	}

	m_pipelineView.DisplayFrame(VIEW_LEFT, m_stereo.Left());
	m_pipelineView.DisplayFrame(VIEW_RIGHT, m_stereo.Right());

	if ((m_activeBaselineId <= 0 || m_componentRois.empty()) && !m_hasManualPartRoi)
	{
		CString baselineResponse;
		CString baselineError;
		LoadActiveBaselineFromFlask(baselineResponse, baselineError);
	}

	if (!m_hasBoardRoi)
	{
		if (!UpdateBoardWarpViews(false))
		{
			AfxMessageBox(_T("보드 ROI 자동 검출에 실패했습니다.\n"
				"보드 외곽이 좌/우 카메라 화면 안에 충분히 보이도록 위치를 조정한 뒤 다시 검사실행을 눌러 주세요."));
			return;
		}
	}

	Rect matchingRoi = ClampRoiToImage(m_boardRoiRect, m_stereo.Left().size());
	if (matchingRoi.width <= 0 || matchingRoi.height <= 0 ||
		matchingRoi.x + matchingRoi.width > m_stereo.Right().cols ||
		matchingRoi.y + matchingRoi.height > m_stereo.Right().rows)
	{
		m_hasBoardRoi = false;
		if (!UpdateBoardWarpViews(false))
		{
			AfxMessageBox(_T("현재 보드 위치가 이전 검사 위치와 달라 자동 ROI를 다시 잡지 못했습니다.\n"
				"보드 전체가 좌/우 화면 안에 들어오도록 조정한 뒤 다시 검사실행을 눌러 주세요."));
			return;
		}

		matchingRoi = ClampRoiToImage(m_boardRoiRect, m_stereo.Left().size());
		if (matchingRoi.width <= 0 || matchingRoi.height <= 0 ||
			matchingRoi.x + matchingRoi.width > m_stereo.Right().cols ||
			matchingRoi.y + matchingRoi.height > m_stereo.Right().rows)
		{
			AfxMessageBox(_T("자동으로 잡은 보드 ROI가 현재 영상 범위를 벗어났습니다."));
			return;
		}
	}

	
	Mat matchingLeft = m_stereo.Left()(matchingRoi).clone();
	Mat matchingRight = m_stereo.Right()(matchingRoi).clone();
	m_matchingLeftView = matchingLeft.clone();
	m_matchingRightView = matchingRight.clone();

	const DisparitySearchRange searchRange = BuildDisparitySearchRange(m_boardDisparityEstimate, matchingLeft.cols);
	if (searchRange.numDisparities <= 0)
	{
		AfxMessageBox(_T("보드 ROI 폭이 너무 작아서 disparity 범위를 설정할 수 없습니다.\nSELECT BOARD ROI를 다시 지정해 주세요."));
		return;
	}

	
	const bool useAdvancedSgm = (m_inspectionAlgorithmMode == InspectionAlgorithmMode::SgmAdCensus);
	const CString selectedAlgorithmName = GetSelectedInspectionAlgorithmName();
	m_matcher.Params().minDisparity = searchRange.minDisparity;
	m_matcher.Params().numDisparities = searchRange.numDisparities;
	m_matcher.SgbmParams().minDisparity = searchRange.minDisparity;
	m_matcher.SgbmParams().numDisparities = searchRange.numDisparities;

	double focalLengthPixels = 0.0;
	double baselineMillimeters = 0.0;
	if (!m_stereo.GetDepthParameters(focalLengthPixels, baselineMillimeters))
	{
		AfxMessageBox(_T("깊이맵 계산에 필요한 보정 정보를 읽지 못했습니다."));
		return;
	}

	CWaitCursor waitCursor;

	const ULONGLONG selectedStartTick = ::GetTickCount64();
	StereoMatchingResult selectedResult;
	String selectedErrorMessage;
	const bool selectedOk = useAdvancedSgm
		? m_matcher.Run(
			matchingLeft,
			matchingRight,
			focalLengthPixels,
			baselineMillimeters,
			selectedResult,
			selectedErrorMessage)
		: m_matcher.RunStereoSgbm(
			matchingLeft,
			matchingRight,
			focalLengthPixels,
			baselineMillimeters,
			selectedResult,
			selectedErrorMessage);
	if (!selectedOk)
	{
		CString errorText(selectedErrorMessage.c_str());
		AfxMessageBox(errorText);
		return;
	}
	const ULONGLONG selectedElapsedMs = ::GetTickCount64() - selectedStartTick;

	StereoMatchingResult claheResult;
	String claheErrorMessage;
	Mat claheLeft;
	Mat claheRight;
	bool claheSgbmOk = false;
	ULONGLONG claheElapsedMs = 0;
	if (!useAdvancedSgm)
	{
		const ULONGLONG claheStartTick = ::GetTickCount64();
		claheLeft = ApplyClaheForStereoMatching(matchingLeft);
		claheRight = ApplyClaheForStereoMatching(matchingRight);
		if (!claheLeft.empty() && !claheRight.empty())
		{
			
			claheSgbmOk = m_matcher.RunStereoSgbm(
				claheLeft,
				claheRight,
				focalLengthPixels,
				baselineMillimeters,
				claheResult,
				claheErrorMessage);
		}
		claheElapsedMs = ::GetTickCount64() - claheStartTick;
	}

	
	
	
	Mat warpedDepth32f;
	if (!WarpRoiResultToBoardView(selectedResult.depth32f, m_boardLeftQuad, matchingRoi, warpedDepth32f, INTER_NEAREST))
	{
		warpedDepth32f = selectedResult.depth32f.clone();
	}

	Mat warpedDisparity32f;
	if (!WarpRoiResultToBoardView(selectedResult.disparity32f, m_boardLeftQuad, matchingRoi, warpedDisparity32f, INTER_NEAREST))
	{
		warpedDisparity32f = selectedResult.disparity32f.clone();
	}

	
	
	Mat displayDepth32f;
	Mat correctedDisparity32f;
	const bool planeCorrectionApplied = CorrectBoardPlaneDisparity(warpedDisparity32f, correctedDisparity32f);
	if (planeCorrectionApplied)
	{
		ConvertDisparityToDepth(correctedDisparity32f, focalLengthPixels, baselineMillimeters, displayDepth32f);
	}
	else
	{
		correctedDisparity32f = warpedDisparity32f.clone();
		displayDepth32f = warpedDepth32f.clone();
	}

	
	Mat basicDepth32f = warpedDepth32f.clone();
	Mat planeDepth32f = displayDepth32f.clone();
	Mat gaussianDepth32f = GaussianSmoothDepthKeepingHoles(planeDepth32f);
	if (gaussianDepth32f.empty())
	{
		gaussianDepth32f = planeDepth32f.clone();
	}

	Mat bilateralDepth32f = BilateralSmoothDepthKeepingHoles(planeDepth32f);
	if (bilateralDepth32f.empty())
	{
		bilateralDepth32f = planeDepth32f.clone();
	}

	auto createDepthVariantView = [](const Mat& depth32f)
	{
		return CreateDepthVisualizationForDisplay(depth32f);
	};

	auto createDisparityVariantView = [](const Mat& disparity32f)
	{
		return CreateDisparityVisualizationForDisplay(disparity32f);
	};

	m_rawDisparityView = createDisparityVariantView(warpedDisparity32f);
	m_rawDepthView = createDepthVariantView(basicDepth32f);
	m_planeDisparityView = createDisparityVariantView(correctedDisparity32f);
	m_planeDepthView = createDepthVariantView(planeDepth32f);
	m_gaussianDepthView = createDepthVariantView(gaussianDepth32f);
	m_bilateralDepthView = createDepthVariantView(bilateralDepth32f);

	Mat claheBasicDepth32f;
	Mat claheBilateralDepth32f;
	m_claheDepthView.release();
	m_claheDifferenceView.release();
	if (claheSgbmOk)
	{
		Mat claheWarpedDepth32f;
		if (!WarpRoiResultToBoardView(claheResult.depth32f, m_boardLeftQuad, matchingRoi, claheWarpedDepth32f, INTER_NEAREST))
		{
			claheWarpedDepth32f = claheResult.depth32f.clone();
		}

		Mat claheWarpedDisparity32f;
		if (!WarpRoiResultToBoardView(claheResult.disparity32f, m_boardLeftQuad, matchingRoi, claheWarpedDisparity32f, INTER_NEAREST))
		{
			claheWarpedDisparity32f = claheResult.disparity32f.clone();
		}

		Mat claheDisplayDepth32f;
		Mat claheCorrectedDisparity32f;
		if (CorrectBoardPlaneDisparity(claheWarpedDisparity32f, claheCorrectedDisparity32f))
		{
			ConvertDisparityToDepth(claheCorrectedDisparity32f, focalLengthPixels, baselineMillimeters, claheDisplayDepth32f);
		}
		else
		{
			claheDisplayDepth32f = claheWarpedDepth32f.clone();
		}

		claheBasicDepth32f = claheWarpedDepth32f.clone();
		claheBilateralDepth32f = BilateralSmoothDepthKeepingHoles(claheDisplayDepth32f);
		if (claheBilateralDepth32f.empty())
		{
			claheBilateralDepth32f = claheDisplayDepth32f.clone();
		}

		m_claheDepthView = createDepthVariantView(claheBilateralDepth32f);
		m_claheDifferenceView = CreateDepthDifferenceView(
			bilateralDepth32f,
			claheBilateralDepth32f,
			L"CLAHE 비교 깊이맵이 없습니다");
	}
	else if (useAdvancedSgm)
	{
		m_claheDepthView = CreateBlankGraphView(L"SGBM mode only");
		m_claheDifferenceView = CreateBlankGraphView(L"SGBM mode only");
	}
	else
	{
		m_claheDepthView = CreateBlankGraphView(L"CLAHE SGBM 계산 실패");
		m_claheDifferenceView = CreateBlankGraphView(L"CLAHE 비교 결과 없음");
	}

	Mat wlsDetailBilateralDepth32f;
	Mat claheWlsBilateralDepth32f;
	StereoMatchingResult wlsDetailResult;
	StereoMatchingResult claheWlsResult;
	m_wlsDepthView.release();
	m_claheWlsDepthView.release();

	auto runWlsExperiment = [&](
		const Mat& inputLeft,
		const Mat& inputRight,
		double lambda,
		double sigmaColor,
		StereoMatchingResult& wlsResult,
		Mat& outputDepth32f,
		Mat& outputView)
	{
		if (inputLeft.empty() || inputRight.empty())
		{
			return false;
		}

		String wlsErrorMessage;
		if (!m_matcher.RunStereoSgbmWls(
			inputLeft,
			inputRight,
			focalLengthPixels,
			baselineMillimeters,
			lambda,
			sigmaColor,
			wlsResult,
			wlsErrorMessage))
		{
			return false;
		}

		Mat wlsWarpedDisparity32f;
		if (!WarpRoiResultToBoardView(wlsResult.disparity32f, m_boardLeftQuad, matchingRoi, wlsWarpedDisparity32f, INTER_NEAREST))
		{
			wlsWarpedDisparity32f = wlsResult.disparity32f.clone();
		}

		Mat wlsWarpedDepth32f;
		if (!WarpRoiResultToBoardView(wlsResult.depth32f, m_boardLeftQuad, matchingRoi, wlsWarpedDepth32f, INTER_NEAREST))
		{
			wlsWarpedDepth32f = wlsResult.depth32f.clone();
		}

		Mat wlsDisplayDepth32f;
		Mat wlsCorrectedDisparity32f;
		if (CorrectBoardPlaneDisparity(wlsWarpedDisparity32f, wlsCorrectedDisparity32f))
		{
			ConvertDisparityToDepth(wlsCorrectedDisparity32f, focalLengthPixels, baselineMillimeters, wlsDisplayDepth32f);
		}
		else
		{
			wlsDisplayDepth32f = wlsWarpedDepth32f.clone();
		}

		outputDepth32f = BilateralSmoothDepthKeepingHoles(wlsDisplayDepth32f);
		if (outputDepth32f.empty())
		{
			outputDepth32f = wlsDisplayDepth32f.clone();
		}

		outputView = createDepthVariantView(outputDepth32f);
		return !outputDepth32f.empty() && !outputView.empty();
	};

	bool wlsDetailOk = false;
	bool claheWlsOk = false;
	if (!useAdvancedSgm)
	{
		
		
		wlsDetailOk = runWlsExperiment(
			matchingLeft,
			matchingRight,
			800.0,
			0.8,
			wlsDetailResult,
			wlsDetailBilateralDepth32f,
			m_wlsDepthView);
		claheWlsOk = runWlsExperiment(
			claheLeft,
			claheRight,
			800.0,
			0.8,
			claheWlsResult,
			claheWlsBilateralDepth32f,
			m_claheWlsDepthView);
	}
	if (useAdvancedSgm)
	{
		m_wlsDepthView = CreateBlankGraphView(L"SGBM mode only");
		m_claheWlsDepthView = CreateBlankGraphView(L"SGBM mode only");
	}
	else if (!wlsDetailOk)
	{
		m_wlsDepthView = CreateBlankGraphView(L"WLS Detail 계산 실패");
	}
	if (!useAdvancedSgm && !claheWlsOk)
	{
		m_claheWlsDepthView = CreateBlankGraphView(L"CLAHE + WLS 계산 실패");
	}

	vector<UploadMetricResult> metricResults;
	const StereoMatchingMetrics finalInspectionMetrics = ComputeBoardViewMetrics(bilateralDepth32f, selectedResult.metrics);
	CString primaryMetricName;
	primaryMetricName.Format(_T("1 %s Raw"), selectedAlgorithmName.GetString());
	metricResults.push_back({ primaryMetricName, ComputeBoardViewMetrics(basicDepth32f, selectedResult.metrics) });
	metricResults.push_back({ _T("2 Plane Corrected"), ComputeBoardViewMetrics(planeDepth32f, selectedResult.metrics) });
	metricResults.push_back({ _T("3 Plane + Gaussian"), ComputeBoardViewMetrics(gaussianDepth32f, selectedResult.metrics) });
	metricResults.push_back({ _T("4 Plane + Bilateral"), finalInspectionMetrics });
	if (claheSgbmOk && !claheBasicDepth32f.empty() && !claheBilateralDepth32f.empty())
	{
		metricResults.push_back({ _T("5 CLAHE Basic SGBM"), ComputeBoardViewMetrics(claheBasicDepth32f, claheResult.metrics) });
		metricResults.push_back({ _T("6 CLAHE + Bilateral"), ComputeBoardViewMetrics(claheBilateralDepth32f, claheResult.metrics) });
	}
	if (!wlsDetailBilateralDepth32f.empty())
	{
		metricResults.push_back({ _T("7 WLS Detail"), ComputeBoardViewMetrics(wlsDetailBilateralDepth32f, wlsDetailResult.metrics) });
	}
	if (!claheWlsBilateralDepth32f.empty())
	{
		metricResults.push_back({ _T("8 CLAHE + WLS Detail"), ComputeBoardViewMetrics(claheWlsBilateralDepth32f, claheWlsResult.metrics) });
	}

	vector<UploadRoiResult> roiResults;
	double referenceBoardDepthMm = 0.0;
	const bool hasReferenceBoardDepth = EstimateBoardReferenceDepth(bilateralDepth32f, referenceBoardDepthMm);
	UpdateDepth3DGraph(bilateralDepth32f, hasReferenceBoardDepth ? referenceBoardDepthMm : 0.0);

	Mat currentHeightMap32f;
	int comparisonRoiIndex = 0;
	m_currentHeightMap32f.release();
	if (hasReferenceBoardDepth)
	{
		currentHeightMap32f = CreateHeightMapFromDepth(bilateralDepth32f, referenceBoardDepthMm);
		if (!currentHeightMap32f.empty() && m_referenceHeightMap32f.empty())
		{
			m_referenceHeightMap32f = currentHeightMap32f.clone();
			if (!m_boardLeftView.empty())
			{
				m_referenceBoardView = m_boardLeftView.clone();
			}
		}
		m_currentHeightMap32f = currentHeightMap32f.clone();
	}

	++m_runIndex;
	for (const UploadMetricResult& metricResult : metricResults)
	{
		AppendMetricRow(metricResult.methodName, metricResult.metrics);
	}

	if (m_hasManualPartRoi && !m_currentHeightMap32f.empty())
	{
		const bool hasReferenceHeight = !m_referenceHeightMap32f.empty() &&
			m_referenceHeightMap32f.size() == m_currentHeightMap32f.size();
		m_referenceHistogramView = hasReferenceHeight
			? CreateManualRoiReferenceHistogramView(m_referenceHeightMap32f, m_currentHeightMap32f, m_manualPartRoiRect)
			: Mat();
		m_roiHistogramView = hasReferenceHeight
			? m_referenceHistogramView.clone()
			: CreateManualRoiHistogramView(m_currentHeightMap32f, m_manualPartRoiRect);
		m_roiProfileView = CreateManualRoiProfileView(m_referenceHeightMap32f, m_currentHeightMap32f, m_manualPartRoiRect, false);
		m_roiProfileYView = CreateManualRoiProfileView(m_referenceHeightMap32f, m_currentHeightMap32f, m_manualPartRoiRect, true);
		m_heightErrorHeatmapView = CreateManualRoiErrorHeatmapView(m_referenceHeightMap32f, m_currentHeightMap32f, m_manualPartRoiRect);
	}
	else
	{
		m_roiHistogramView = CreateRoiHistogramSummaryView(currentHeightMap32f);
		m_referenceHistogramView = CreateReferenceCurrentHistogramView(m_referenceHeightMap32f, currentHeightMap32f, comparisonRoiIndex);
		m_roiProfileView = CreateRoiProfileView(m_referenceHeightMap32f, currentHeightMap32f, comparisonRoiIndex, false);
		m_roiProfileYView = CreateRoiProfileView(m_referenceHeightMap32f, currentHeightMap32f, comparisonRoiIndex, true);
		m_heightErrorHeatmapView = CreateHeightErrorHeatmapView(m_referenceHeightMap32f, currentHeightMap32f);
	}

	vector<ComponentMeasurement> componentMeasurements;
	vector<ComponentDefect> componentDefects;
	if (!m_currentHeightMap32f.empty())
	{
		componentMeasurements = MeasureComponentRois(m_currentHeightMap32f, bilateralDepth32f);
		for (const ComponentMeasurement& measurement : componentMeasurements)
		{
			UploadRoiResult roiResult;
			roiResult.partName = measurement.roi.componentName;
			roiResult.metrics.validPercent = measurement.validPercent;
			roiResult.metrics.holePercent = measurement.holePercent;
			roiResult.averageHeightMm = measurement.valid ? measurement.meanHeightMm : numeric_limits<double>::quiet_NaN();
			roiResult.medianHeightMm = measurement.valid ? measurement.medianHeightMm : numeric_limits<double>::quiet_NaN();
			roiResult.stddevHeightMm = measurement.valid ? measurement.stdHeightMm : numeric_limits<double>::quiet_NaN();
			roiResult.maxHeightMm = measurement.valid ? measurement.maxHeightMm : numeric_limits<double>::quiet_NaN();
			roiResults.push_back(roiResult);

			AppendInspectionRoiRow(
				roiResult.partName,
				roiResult.averageHeightMm,
				roiResult.maxHeightMm);
		}
		componentDefects = ClassifyComponentDefects(componentMeasurements, m_currentHeightMap32f);
	}

	DisplayFrame(VIEW_MATCH_LEFT, m_matchingLeftView);
	DisplayFrame(VIEW_MATCH_RIGHT, m_matchingRightView);
	DisplayFrame(VIEW_SELECTED_ROI, m_selectedRoiView);
	DisplayFrame(VIEW_BINARY_MASK, m_binaryMaskView);
	DisplayFrame(VIEW_CONTOUR_RESULT, m_contourResultView);
	DisplayFrame(VIEW_WARPED_BOARD, m_boardLeftView);
	DisplayFrame(VIEW_RAW_DISPARITY, m_rawDisparityView);
	DisplayFrame(VIEW_RAW_DEPTH, m_rawDepthView);
	DisplayFrame(VIEW_FILTERED_DEPTH, m_gaussianDepthView);
	DisplayFinalDepthWithManualRoi();
	UpdateSampleSummaryTable(componentMeasurements, componentDefects);
	UpdateManualRoiCoordinateText();
	UpdateRoiDecisionDetailTable(m_selectedLogicalRoiIndex);
	DisplayFrame(VIEW_ROI_HISTOGRAM, m_roiHistogramView);
	DisplayFrame(VIEW_REFERENCE_HISTOGRAM, m_referenceHistogramView);
	DisplayFrame(VIEW_ROI_PROFILE, m_roiProfileView);
	DisplayFrame(VIEW_ERROR_HEATMAP, m_heightErrorHeatmapView);
	DisplayFrame(VIEW_CLAHE_DEPTH, m_claheDepthView);
	DisplayFrame(VIEW_CLAHE_DIFF, m_claheDifferenceView);
	DisplayFrame(VIEW_WLS_DEPTH, m_wlsDepthView);
	DisplayFrame(VIEW_CLAHE_WLS_DEPTH, m_claheWlsDepthView);
	RefreshRoiOverviewDisplay();

	
	
	m_pendingUploadRunIndex = m_runIndex;
	m_pendingUploadMatchingRoi = matchingRoi;
	m_pendingUploadDisparityEstimate = m_boardDisparityEstimate;
	m_pendingUploadYAlignmentError = m_boardYAlignmentError;
	m_pendingUploadSgbmElapsedMs = selectedElapsedMs;
	m_pendingUploadPlaneCorrectionApplied = planeCorrectionApplied;
	m_pendingUploadBaselineId = m_activeBaselineId;
	m_pendingUploadResultStatus = DetermineInspectionStatusWithDefects(finalInspectionMetrics, componentDefects);
	m_pendingUploadAlgorithmName = selectedAlgorithmName;
	m_pendingMetricResultsJson = BuildMetricResultsJson(metricResults);
	m_pendingRoiResultsJson = BuildRoiResultsJson(roiResults);
	m_pendingDefectResultsJson = BuildDefectResultsJson(componentDefects);
	m_pendingSampleSummaryJson = BuildSampleSummaryResultsJson();
	m_pendingRoiDecisionDetailsJson = BuildRoiDecisionDetailsJson();
	m_pendingRectifiedLeftView = m_stereo.Left().clone();
	m_pendingRectifiedRightView = m_stereo.Right().clone();
	m_pendingWarpedBoardLeftView = m_boardLeftView.clone();
	m_pendingWarpedBoardRightView = m_boardRightView.clone();
	m_pendingBasicDepthView = m_rawDepthView.clone();
	m_pendingPlaneDepthView = m_planeDepthView.clone();
	m_pendingGaussianDepthView = m_gaussianDepthView.clone();
	m_pendingBilateralDepthView = m_bilateralDepthView.clone();
	PreparePendingUploadDetailImages();
	m_hasPendingUpload = true;
	UpdateUploadButtonState();

	AfxMessageBox(BuildInspectionResultDialogMessage(m_pendingUploadResultStatus, componentDefects));
}

void CCameraCalibrationDlg::OnBnClickedUploadResult()
{
	if (!m_hasPendingUpload)
	{
		AfxMessageBox(_T("전송할 검사 결과가 없습니다.\n먼저 RUN PIPELINE으로 검사를 실행해 주세요."));
		return;
	}

	CString uploadResponse;
	CString uploadError;

	CWaitCursor waitCursor;
	const bool uploadOk = UploadInspectionResultToFlask(
		m_pendingUploadRunIndex,
		m_pendingUploadMatchingRoi,
		m_pendingUploadDisparityEstimate,
		m_pendingUploadYAlignmentError,
		m_pendingUploadSgbmElapsedMs,
		m_pendingUploadPlaneCorrectionApplied,
		m_pendingUploadResultStatus,
		m_pendingUploadAlgorithmName,
		m_pendingUploadBaselineId,
		m_pendingMetricResultsJson,
		m_pendingRoiResultsJson,
		m_pendingDefectResultsJson,
		m_pendingSampleSummaryJson,
		m_pendingRoiDecisionDetailsJson,
		m_pendingRectifiedLeftView,
		m_pendingRectifiedRightView,
		m_pendingWarpedBoardLeftView,
		m_pendingWarpedBoardRightView,
		m_pendingBasicDepthView,
		m_pendingPlaneDepthView,
		m_pendingGaussianDepthView,
		m_pendingBilateralDepthView,
		m_pendingFinalDepthMapView,
		m_pendingRoiBoardOverviewViews,
		m_pendingRoiCropViews,
		m_pendingRoiBaselineCropViews,
		m_pendingRoiHistogramViews,
		m_pendingRoiProfileXViews,
		m_pendingRoiProfileYViews,
		uploadResponse,
		uploadError);

	if (uploadOk)
	{
		const int uploadedRunIndex = m_pendingUploadRunIndex;
		const CString uploadedResultStatus = m_pendingUploadResultStatus;
		m_hasPendingUpload = false;
		ClearPendingUploadPayload();
		UpdateUploadButtonState();

		CString message;
		message.Format(
			_T("Flask/MySQL 전송이 완료되었습니다.\nRun: %d\n검사 판정: %s"),
			uploadedRunIndex,
			uploadedResultStatus.GetString());
		AfxMessageBox(message);
		return;
	}

	CString message = _T("Flask/MySQL 전송에 실패했습니다.\n\n")
		_T("1. Flask 서버가 실행 중인지 확인해 주세요.\n")
		_T("2. http://127.0.0.1:5000/api/inspection 주소가 열려 있는지 확인해 주세요.\n")
		_T("3. MySQL 비밀번호와 DB 연결 설정을 확인해 주세요.\n\n");
	message += uploadError;
	AfxMessageBox(message);
}

void CCameraCalibrationDlg::OnBnClickedRegisterRoi()
{
	if (!m_hasManualPartRoi)
	{
		AfxMessageBox(_T("등록할 부품 ROI가 없습니다.\n12번 최종맵에서 마우스로 부품 영역을 먼저 드래그해 주세요."));
		return;
	}

	if (m_componentRois.empty() && m_selectedComponentRoiIndex >= 0)
	{
		m_componentRois = GetInspectionRoisForCurrentRun();
	}

	int targetRoiIndex = m_selectedComponentRoiIndex;
	if ((targetRoiIndex < 0 || targetRoiIndex >= static_cast<int>(m_componentRois.size())) &&
		!m_componentRois.empty())
	{
		const Point manualCenter(
			m_manualPartRoiRect.x + m_manualPartRoiRect.width / 2,
			m_manualPartRoiRect.y + m_manualPartRoiRect.height / 2);
		double bestDistance = numeric_limits<double>::max();
		for (int i = 0; i < static_cast<int>(m_componentRois.size()); ++i)
		{
			const Rect& candidate = m_componentRois[static_cast<size_t>(i)].rect;
			const Point candidateCenter(
				candidate.x + candidate.width / 2,
				candidate.y + candidate.height / 2);
			const double dx = static_cast<double>(manualCenter.x - candidateCenter.x);
			const double dy = static_cast<double>(manualCenter.y - candidateCenter.y);
			const double distance = dx * dx + dy * dy;
			if (distance < bestDistance)
			{
				bestDistance = distance;
				targetRoiIndex = i;
			}
		}
	}

	const bool updateExistingRoi =
		targetRoiIndex >= 0 &&
		targetRoiIndex < static_cast<int>(m_componentRois.size());

	ComponentRoiConfig roi;
	CString actionText;
	int registeredIndex = targetRoiIndex;
	if (updateExistingRoi)
	{
		roi = m_componentRois[static_cast<size_t>(targetRoiIndex)];
		roi.rect = m_manualPartRoiRect;
		m_componentRois[static_cast<size_t>(targetRoiIndex)] = roi;
		m_selectedComponentRoiIndex = targetRoiIndex;
		m_selectedLogicalRoiIndex = targetRoiIndex < kLogicalRoiCount ? targetRoiIndex : -1;
		actionText = _T("수정");
	}
	else
	{
		CString code;
		code.Format(_T("ROI_%d"), static_cast<int>(m_componentRois.size()) + 1);
		roi.componentCode = code;
		roi.componentName = code;
		roi.rect = m_manualPartRoiRect;
		m_componentRois.push_back(roi);
		registeredIndex = static_cast<int>(m_componentRois.size()) - 1;
		m_selectedComponentRoiIndex = registeredIndex;
		m_selectedLogicalRoiIndex = registeredIndex;
		actionText = _T("등록");
	}

	m_normalBaselineSamples.clear();
	m_activeBaselineRois.clear();
	m_referenceBoardView.release();
	m_activeBaselineId = 0;
	m_activeBaselineVersion = 0;
	RefreshDisplayedRoiOverlays();
	UpdateManualRoiCoordinateText();

	CString response;
	CString error;
	if (!UploadRegisteredComponentRois(response, error))
	{
		CString message;
		message.Format(_T("ROI는 로컬에 %s했지만 Flask/MySQL 저장에 실패했습니다.\n\n"), actionText.GetString());
		message += error;
		AfxMessageBox(message);
		return;
	}

	CString message;
	message.Format(
		_T("부품 ROI를 %s했습니다.\n%s: Rect(%d,%d,%d,%d)\n\nROI Index: %d\n등록 ROI 수: %d"),
		actionText.GetString(),
		roi.componentCode.GetString(),
		roi.rect.x,
		roi.rect.y,
		roi.rect.width,
		roi.rect.height,
		registeredIndex + 1,
		static_cast<int>(m_componentRois.size()));
	AfxMessageBox(message);
}

void CCameraCalibrationDlg::OnBnClickedCaptureBaseline()
{
	if (!m_hasPendingUpload || m_currentHeightMap32f.empty() || m_lastDepth3DMap32f.empty())
	{
		AfxMessageBox(_T("정상 기준으로 저장할 최근 검사 결과가 없습니다.\n정상 보드로 RUN PIPELINE을 먼저 실행해 주세요."));
		return;
	}
	if (m_pendingUploadRunIndex == m_lastBaselineSampleRunIndex)
	{
		AfxMessageBox(_T("이 검사 결과는 이미 정상 샘플로 저장되었습니다.\nRUN PIPELINE을 다시 실행한 뒤 CAPTURE NORMAL을 눌러 주세요."));
		return;
	}

	const vector<ComponentMeasurement> measurements = MeasureComponentRois(m_currentHeightMap32f, m_lastDepth3DMap32f);
	if (measurements.empty())
	{
		AfxMessageBox(_T("정상 기준에 사용할 부품 ROI가 없습니다.\nREGISTER ROI로 부품 ROI를 먼저 등록해 주세요."));
		return;
	}

	bool hasValidMeasurement = false;
	for (const ComponentMeasurement& measurement : measurements)
	{
		if (measurement.valid)
		{
			hasValidMeasurement = true;
			break;
		}
	}
	if (!hasValidMeasurement)
	{
		AfxMessageBox(_T("현재 ROI에서 유효한 높이값을 얻지 못했습니다.\nROI 위치와 깊이맵 품질을 확인해 주세요."));
		return;
	}

	if (static_cast<int>(m_normalBaselineSamples.size()) >= kRequiredNormalBaselineSamples)
	{
		m_normalBaselineSamples.clear();
		m_referenceBoardView.release();
		m_lastBaselineSampleRunIndex = 0;
	}

	if (m_referenceBoardView.empty() && !m_pendingWarpedBoardLeftView.empty())
	{
		m_referenceBoardView = m_pendingWarpedBoardLeftView.clone();
	}
	else if (m_referenceBoardView.empty() && !m_boardLeftView.empty())
	{
		m_referenceBoardView = m_boardLeftView.clone();
	}

	m_normalBaselineSamples.push_back(measurements);
	m_lastBaselineSampleRunIndex = m_pendingUploadRunIndex;
	const int sampleCount = static_cast<int>(m_normalBaselineSamples.size());
	if (sampleCount < kRequiredNormalBaselineSamples)
	{
		CString message;
		message.Format(
			_T("정상 샘플을 저장했습니다. (%d/%d)\n정상 보드 위치를 유지하고 RUN PIPELINE 후 CAPTURE NORMAL을 반복해 주세요."),
			sampleCount,
			kRequiredNormalBaselineSamples);
		AfxMessageBox(message);
		return;
	}

	CString response;
	CString error;
	if (!UploadNormalBaseline(response, error))
	{
		CString message = _T("정상 기준 저장에 실패했습니다.\n\n");
		message += error;
		AfxMessageBox(message);
		return;
	}

	CString message;
	message.Format(
		_T("정상 기준 저장이 완료되었습니다.\nBaseline ID: %d\nVersion: %d\n샘플 수: %d"),
		m_activeBaselineId,
		m_activeBaselineVersion,
		sampleCount);
	AfxMessageBox(message);
}

void CCameraCalibrationDlg::OnBnClickedLoadBaseline()
{
	CString response;
	CString error;
	if (!LoadActiveBaselineFromFlask(response, error))
	{
		CString message = _T("활성 정상 기준을 불러오지 못했습니다.\n\n");
		message += error;
		AfxMessageBox(message);
		return;
	}

	CString message;
	message.Format(
		_T("활성 정상 기준을 불러왔습니다.\nBaseline ID: %d\nVersion: %d\nROI 수: %d"),
		m_activeBaselineId,
		m_activeBaselineVersion,
		static_cast<int>(m_activeBaselineRois.size()));
	AfxMessageBox(message);
}

void CCameraCalibrationDlg::OnBnClickedAlgorithmSgbm()
{
	m_inspectionAlgorithmMode = InspectionAlgorithmMode::Sgbm;
	SyncInspectionAlgorithmRadioButtons();
}

void CCameraCalibrationDlg::OnBnClickedAlgorithmSgmAdvanced()
{
	m_inspectionAlgorithmMode = InspectionAlgorithmMode::SgmAdCensus;
	SyncInspectionAlgorithmRadioButtons();
}

void CCameraCalibrationDlg::OnBnClickedRoiSelect(UINT controlId)
{
	int buttonIndex = -1;
	for (int i = 0; i < kLogicalRoiCount; ++i)
	{
		if (kRoiSelectButtonIds[i] == controlId)
		{
			buttonIndex = i;
			break;
		}
	}
	if (buttonIndex < 0 || buttonIndex >= kLogicalRoiCount)
	{
		return;
	}

	
	const vector<ComponentRoiConfig> rois = GetInspectionRoisForCurrentRun();
	const int roiIndex = kLogicalRoiToStoredIndex[buttonIndex];
	if (roiIndex < 0 || roiIndex >= static_cast<int>(rois.size()))
	{
		CString message;
		message.Format(
			_T("ROI%d 버튼에 연결된 저장 ROI%d 데이터가 없습니다.\nREGISTER ROI로 ROI를 먼저 등록하거나 활성 기준을 불러와 주세요."),
			buttonIndex + 1,
			roiIndex + 1);
		AfxMessageBox(message);
		return;
	}

	m_selectedComponentRoiIndex = roiIndex;
	m_selectedLogicalRoiIndex = buttonIndex;
	UpdateRoiDetailViews(rois[static_cast<size_t>(roiIndex)]);
}

void CCameraCalibrationDlg::OnBnClickedShow3dWindow()
{
	if (m_lastDepth3DMap32f.empty() ||
		m_lastDepth3DMap32f.type() != CV_32FC1 ||
		m_lastDepth3DReferenceDepthMm <= 0.0 ||
		!isfinite(m_lastDepth3DReferenceDepthMm))
	{
		
	}

	CDepth3DPopupWnd* pPopup = new CDepth3DPopupWnd(m_lastDepth3DMap32f, m_lastDepth3DReferenceDepthMm);
	if (!pPopup->CreatePopup(this))
	{
		delete pPopup;
		AfxMessageBox(_T("3D 깊이맵 창을 만들지 못했습니다."));
		return;
	}

	pPopup->ShowWindow(SW_SHOW);
	pPopup->UpdateWindow();
}

void CCameraCalibrationDlg::OnBnClickedActForward()
{
	SendArduinoCommand("AF");
}

void CCameraCalibrationDlg::OnBnClickedActBackward()
{
	SendArduinoCommand("AB");
}

void CCameraCalibrationDlg::OnBnClickedStep1Forward()
{
	SendArduinoCommand("S1F");
}

void CCameraCalibrationDlg::OnBnClickedStep1Backward()
{
	SendArduinoCommand("S1B");
}

void CCameraCalibrationDlg::OnBnClickedStep2Forward()
{
	SendArduinoCommand("S2F");
}

void CCameraCalibrationDlg::OnBnClickedStep2Backward()
{
	SendArduinoCommand("S2B");
}

void CCameraCalibrationDlg::OnBnClickedAutoSequence()
{
	if (!m_stereo.IsOpened())
	{
		AfxMessageBox(_T("실시간 자동 검사는 START CAMERA로 Basler 카메라를 시작한 뒤 실행해 주세요."));
		return;
	}

	OnBnClickedStep1Forward();
	OnBnClickedActForward();
	::Sleep(kAutoSequenceSettleMs);

	const int beforeRunIndex = m_runIndex;
	OnBnClickedRunMatching();
	if (m_runIndex == beforeRunIndex)
	{
		return;
	}

	OnBnClickedStep2Forward();

	OnBnClickedActBackward();
	OnBnClickedStep1Backward();
	OnBnClickedActForward();
	OnBnClickedStep2Backward();

}

void CCameraCalibrationDlg::OnBnClickedHomeSequence()
{
	OnBnClickedStep1Forward();
	OnBnClickedActBackward();
	OnBnClickedStep1Backward();
}

void CCameraCalibrationDlg::OnBnClickedAutoRectify()
{

	CWaitCursor waitCursor;

	const Mat rawLeft = m_stereo.RawLeft().clone();
	const Mat rawRight = m_stereo.RawRight().clone();

	Mat leftCameraMatrix;
	Mat leftDistortion;
	Mat rightCameraMatrix;
	Mat rightDistortion;
	Mat currentRotation;
	Mat currentTranslation;
	






	CharucoPoseResult leftPose;
	CharucoPoseResult rightPose;
	if (!DetectCharucoPose(rawLeft, leftCameraMatrix, leftDistortion, leftPose) ||
		!DetectCharucoPose(rawRight, rightCameraMatrix, rightDistortion, rightPose))
	{
		CString message;
		message.Format(
			_T("ChArUco 보드를 충분히 검출하지 못했습니다.\n\n")
			_T("현재 설정: squares %dx%d, square %.1fmm, marker %.1fmm, DICT_4X4_50\n")
			_T("좌우 카메라 모두에서 같은 ChArUco 보드가 잘 보이도록 놓고 다시 실행해 주세요."),
			kCharucoBoardSize.width,
			kCharucoBoardSize.height,
			kCharucoSquareLengthMm,
			kCharucoMarkerLengthMm);
		AfxMessageBox(message);
		return;
	}

	CharucoYErrorResult beforeError;
	if (!ComputeRectifiedCharucoYError(
		leftPose,
		rightPose,
		leftCameraMatrix,
		leftDistortion,
		rightCameraMatrix,
		rightDistortion,
		currentRotation,
		currentTranslation,
		rawLeft.size(),
		beforeError))
	{
		AfxMessageBox(_T("좌우 ChArUco 공통 코너가 부족해서 보정 전 y 오차를 계산하지 못했습니다."));
		return;
	}

	Mat candidateRotation;
	Mat candidateTranslation;
	if (!EstimateStereoExtrinsicsFromCharuco(leftPose, rightPose, currentTranslation, candidateRotation, candidateTranslation))
	{
		AfxMessageBox(_T("ChArUco pose로 새 좌우 카메라 관계 R/T를 계산하지 못했습니다."));
		return;
	}

	CharucoYErrorResult afterError;
	if (!ComputeRectifiedCharucoYError(
		leftPose,
		rightPose,
		leftCameraMatrix,
		leftDistortion,
		rightCameraMatrix,
		rightDistortion,
		candidateRotation,
		candidateTranslation,
		rawLeft.size(),
		afterError))
	{
		AfxMessageBox(_T("보정 후보의 y 오차를 계산하지 못했습니다. 기존 rectification을 유지합니다."));
		return;
	}

	const bool maxErrorOk = afterError.maxErrorPx <= kAcceptedMaxYErrorPx;
	const bool absoluteOk = afterError.meanErrorPx <= kAcceptedMeanYErrorPx &&
		afterError.meanErrorPx <= beforeError.meanErrorPx + kAllowedSmallYErrorWorseningPx;
	const bool improvedOk = beforeError.meanErrorPx > 0.0 &&
		afterError.meanErrorPx <= beforeError.meanErrorPx * kRequiredYErrorImproveRatio;
	const bool acceptCorrection = afterError.commonCornerCount >= kMinimumSharedCharucoCorners &&
		maxErrorOk &&
		(absoluteOk || improvedOk);

	if (!acceptCorrection)
	{
		CString message;
		message.Format(
			_T("자동 rectification 후보를 적용하지 않았습니다.\n\n")
			_T("공통 코너: %d개\n")
			_T("평균 y 오차: %.2f px -> %.2f px\n")
			_T("보정 후 최대 y 오차: %.2f px\n\n")
			_T("보정 후 결과가 충분히 좋아지지 않아서 기존 map을 유지합니다."),
			afterError.commonCornerCount,
			beforeError.meanErrorPx,
			afterError.meanErrorPx,
			afterError.maxErrorPx);
		AfxMessageBox(message);
		return;
	}


	
	m_hasBoardRoi = false;
	m_boardRoiRect = Rect();
	m_boardLeftQuad.clear();
	m_boardYAlignmentError = afterError.meanErrorPx;
	m_boardDisparityEstimate = 0.0;
	m_selectedRoiView.release();
	m_binaryMaskView.release();
	m_contourResultView.release();
	m_boardLeftView.release();
	m_boardRightView.release();
	m_matchingLeftView.release();
	m_matchingRightView.release();
	m_rawDisparityView.release();
	m_rawDepthView.release();
	m_gaussianDepthView.release();
	m_bilateralDepthView.release();
	m_currentHeightMap32f.release();
	m_referenceHeightMap32f.release();
	m_referenceBoardView.release();
	m_lastDepth3DMap32f.release();
	m_manualPartRoiRect = Rect();
	m_hasManualPartRoi = false;
	m_selectedComponentRoiIndex = -1;
	m_selectedLogicalRoiIndex = -1;
	m_hasPendingUpload = false;
	ClearPendingUploadPayload();
	m_normalBaselineSamples.clear();
	m_activeBaselineRois.clear();
	m_activeBaselineId = 0;
	m_activeBaselineVersion = 0;
	m_pendingUploadBaselineId = 0;
	m_lastBaselineSampleRunIndex = 0;
	UpdateManualRoiCoordinateText();
	UpdateUploadButtonState();

	if (m_stereo.GrabFrame())
	{
		m_finalDepthView.DisplayCameraFrame(VIEW_LEFT, m_stereo.Left());
		m_finalDepthView.DisplayCameraFrame(VIEW_RIGHT, m_stereo.Right());
	}

	CString message;
	message.Format(
		_T("자동 rectification 보정을 적용했습니다.\n\n")
		_T("평균 y 오차: %.2f px -> %.2f px\n")
		_T("보정 후 최대 y 오차: %.2f px\n")
		_T("공통 ChArUco 코너: %d개\n\n")
		_T("이제 SELECT BOARD ROI를 다시 눌러 보드 영역을 새 좌표계로 지정해 주세요."),
		beforeError.meanErrorPx,
		afterError.meanErrorPx,
		afterError.maxErrorPx,
		afterError.commonCornerCount);
	AfxMessageBox(message);
}

void CCameraCalibrationDlg::OnDestroy()
{
	KillTimer(TIMER_CAM);
	m_stereo.Release();
	m_arduinoSerial.Close();

	CDialogEx::OnDestroy();
}


