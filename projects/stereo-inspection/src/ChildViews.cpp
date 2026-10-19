#include "pch.h"
#include "ChildViews.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <sstream>
#include <string>
#include <vector>
#include <winhttp.h>

#pragma comment(lib, "winhttp.lib")

using namespace cv;
using namespace std;

namespace
{
	const UINT kPipelineViewControlIds[kPipelineViewCount] =
	{
		IDC_CAM_L,
		IDC_CAM_R,
		IDC_MATCH_L,
		IDC_MATCH_R,
		IDC_BOARD_L,
		IDC_BOARD_R,
		IDC_DISP_MAP,
		IDC_DEPTH_MAP,
		IDC_COMPARE_DISP_MAP,
		IDC_COMPARE_DEPTH_MAP,
		IDC_DEBUG_GAUSSIAN_MAP,
		IDC_DEBUG_BILATERAL_MAP,
		IDC_ROI_HISTOGRAM_MAP,
		IDC_REF_HISTOGRAM_MAP,
		IDC_ROI_PROFILE_MAP,
		IDC_ERROR_HEATMAP_MAP,
		IDC_CLAHE_DEPTH_MAP,
		IDC_CLAHE_DIFF_MAP,
		IDC_WLS_DEPTH_MAP,
		IDC_WLS_DIFF_MAP
	};

	const int kTabPersistentScrollPixels = 160;

	const wchar_t* kHistoryApiUrl = L"http://127.0.0.1:5000/api/mfc/history";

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

	CString WinHttpError(const CString& actionText, DWORD errorCode)
	{
		CString errorText;
		errorText.Format(_T("%s 실패. WinHTTP 오류 코드: %lu"), actionText.GetString(), errorCode);
		return errorText;
	}

	bool HttpGetText(const CString& apiUrl, CString& responseText, CString& errorMessage)
	{
		URL_COMPONENTS urlComponents = {};
		urlComponents.dwStructSize = sizeof(urlComponents);
		urlComponents.dwSchemeLength = static_cast<DWORD>(-1);
		urlComponents.dwHostNameLength = static_cast<DWORD>(-1);
		urlComponents.dwUrlPathLength = static_cast<DWORD>(-1);
		urlComponents.dwExtraInfoLength = static_cast<DWORD>(-1);

		if (!WinHttpCrackUrl(apiUrl.GetString(), 0, 0, &urlComponents))
		{
			errorMessage = WinHttpError(_T("API URL 분석"), GetLastError());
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
			errorMessage = WinHttpError(_T("WinHTTP 세션 생성"), GetLastError());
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
				errorMessage = WinHttpError(_T("Flask 서버 연결"), GetLastError());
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
				errorMessage = WinHttpError(_T("HTTP 요청 생성"), GetLastError());
				break;
			}

			CString headers(_T("Accept: application/json\r\n"));
			if (!WinHttpSendRequest(request, headers.GetString(), static_cast<DWORD>(-1), nullptr, 0, 0, 0))
			{
				errorMessage = WinHttpError(_T("HTTP 요청 전송"), GetLastError());
				break;
			}

			if (!WinHttpReceiveResponse(request, nullptr))
			{
				errorMessage = WinHttpError(_T("Flask 응답 수신"), GetLastError());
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
					errorMessage = WinHttpError(_T("Flask 응답 읽기"), GetLastError());
					break;
				}
				responseUtf8.append(buffer.data(), readBytes);
			}

			responseText = Utf8ToCString(responseUtf8);
			if (statusCode < 200 || statusCode >= 300)
			{
				errorMessage.Format(_T("Flask API가 HTTP %lu를 반환했습니다.\r\n응답: %s"), statusCode, responseText.GetString());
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

	bool HttpGetBinary(const CString& apiUrl, vector<uchar>& responseBytes, CString& errorMessage)
	{
		responseBytes.clear();

		URL_COMPONENTS urlComponents = {};
		urlComponents.dwStructSize = sizeof(urlComponents);
		urlComponents.dwSchemeLength = static_cast<DWORD>(-1);
		urlComponents.dwHostNameLength = static_cast<DWORD>(-1);
		urlComponents.dwUrlPathLength = static_cast<DWORD>(-1);
		urlComponents.dwExtraInfoLength = static_cast<DWORD>(-1);

		if (!WinHttpCrackUrl(apiUrl.GetString(), 0, 0, &urlComponents))
		{
			errorMessage = WinHttpError(_T("image URL"), GetLastError());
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
			errorMessage = WinHttpError(_T("WinHTTP image session"), GetLastError());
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
				errorMessage = WinHttpError(_T("Flask image connect"), GetLastError());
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
				errorMessage = WinHttpError(_T("HTTP image request"), GetLastError());
				break;
			}

			CString headers(_T("Accept: image/*\r\n"));
			if (!WinHttpSendRequest(request, headers.GetString(), static_cast<DWORD>(-1), nullptr, 0, 0, 0))
			{
				errorMessage = WinHttpError(_T("HTTP image send"), GetLastError());
				break;
			}

			if (!WinHttpReceiveResponse(request, nullptr))
			{
				errorMessage = WinHttpError(_T("Flask image response"), GetLastError());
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
			if (statusCode < 200 || statusCode >= 300)
			{
				errorMessage.Format(_T("Image API HTTP %lu"), statusCode);
				break;
			}

			bool readOk = true;
			DWORD availableBytes = 0;
			while (WinHttpQueryDataAvailable(request, &availableBytes) && availableBytes > 0)
			{
				const size_t oldSize = responseBytes.size();
				responseBytes.resize(oldSize + availableBytes);
				DWORD readBytes = 0;
				if (!WinHttpReadData(request, responseBytes.data() + oldSize, availableBytes, &readBytes))
				{
					errorMessage = WinHttpError(_T("Flask image read"), GetLastError());
					readOk = false;
					break;
				}
				responseBytes.resize(oldSize + readBytes);
			}

			success = readOk;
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

	string CStringToUtf8(const CString& text)
	{
		if (text.IsEmpty())
		{
			return string();
		}

		const int utf8Length = WideCharToMultiByte(
			CP_UTF8,
			0,
			text.GetString(),
			text.GetLength(),
			nullptr,
			0,
			nullptr,
			nullptr);
		if (utf8Length <= 0)
		{
			return string();
		}

		string utf8(static_cast<size_t>(utf8Length), '\0');
		WideCharToMultiByte(
			CP_UTF8,
			0,
			text.GetString(),
			text.GetLength(),
			&utf8[0],
			utf8Length,
			nullptr,
			nullptr);
		return utf8;
	}

	Mat ConvertMatToDisplayBgr(const Mat& frame)
	{
		if (frame.empty())
		{
			return Mat();
		}

		Mat displaySource;
		if (frame.depth() == CV_8U)
		{
			displaySource = frame;
		}
		else
		{
			Mat numericSource;
			if (frame.depth() == CV_64F)
			{
				frame.convertTo(numericSource, CV_MAKETYPE(CV_32F, frame.channels()));
			}
			else
			{
				numericSource = frame;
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

		Mat bgrFrame;
		if (displaySource.channels() == 1)
		{
			cvtColor(displaySource, bgrFrame, COLOR_GRAY2BGR);
		}
		else if (displaySource.channels() == 3)
		{
			bgrFrame = displaySource;
		}
		else if (displaySource.channels() == 4)
		{
			cvtColor(displaySource, bgrFrame, COLOR_BGRA2BGR);
		}
		return bgrFrame;
	}

	void DrawMatToDevice(CDC& dc, const CRect& rect, const Mat& frame)
	{
		if (rect.Width() <= 0 || rect.Height() <= 0)
		{
			return;
		}

		dc.FillSolidRect(rect, ::GetSysColor(COLOR_3DFACE));
		dc.Draw3dRect(rect, RGB(150, 150, 150), RGB(255, 255, 255));
		if (frame.empty())
		{
			return;
		}

		CRect imageRect = rect;
		imageRect.DeflateRect(1, 1);

		const int w = (imageRect.Width() / 4) * 4;
		const int h = imageRect.Height();
		if (w <= 0 || h <= 0)
		{
			return;
		}

		Mat bgrFrame = ConvertMatToDisplayBgr(frame);
		if (bgrFrame.empty())
		{
			return;
		}

		Mat display;
		resize(bgrFrame, display, Size(w, h));

		Mat dib(h, w, CV_8UC3);
		for (int y = 0; y < h; ++y)
		{
			memcpy(dib.ptr(y), display.ptr(y), static_cast<size_t>(w) * 3);
		}

		BITMAPINFOHEADER bih = {};
		bih.biSize = sizeof(BITMAPINFOHEADER);
		bih.biWidth = w;
		bih.biHeight = -h;
		bih.biPlanes = 1;
		bih.biBitCount = 24;
		bih.biCompression = BI_RGB;

		::SetStretchBltMode(dc.GetSafeHdc(), COLORONCOLOR);
		::StretchDIBits(
			dc.GetSafeHdc(),
			imageRect.left, imageRect.top, imageRect.Width(), imageRect.Height(),
			0, 0, w, h,
			dib.data,
			reinterpret_cast<BITMAPINFO*>(&bih),
			DIB_RGB_COLORS,
			SRCCOPY);
	}

	void DrawMatToControl(CWnd* pWnd, const Mat& frame)
	{
		if (pWnd == nullptr || !::IsWindow(pWnd->GetSafeHwnd()))
		{
			return;
		}

		CRect rect;
		pWnd->GetClientRect(&rect);
		CClientDC dc(pWnd);
		DrawMatToDevice(dc, rect, frame);
	}

	bool TryConvertControlPointToImagePoint(CWnd* pWnd, const CPoint& screenPoint, const Mat& sourceImage, Point& imagePoint)
	{
		if (pWnd == nullptr || !::IsWindow(pWnd->GetSafeHwnd()) || sourceImage.empty())
		{
			return false;
		}

		CRect viewRect;
		pWnd->GetWindowRect(&viewRect);
		if (!viewRect.PtInRect(screenPoint) || viewRect.Width() <= 0 || viewRect.Height() <= 0)
		{
			return false;
		}

		const int localX = screenPoint.x - viewRect.left;
		const int localY = screenPoint.y - viewRect.top;
		imagePoint.x = max(0, min(sourceImage.cols - 1, localX * sourceImage.cols / viewRect.Width()));
		imagePoint.y = max(0, min(sourceImage.rows - 1, localY * sourceImage.rows / viewRect.Height()));
		return true;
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

	CString FormatHistoryMm(double value)
	{
		if (!isfinite(value))
		{
			return _T("-");
		}

		CString text;
		text.Format(_T("%.2f mm"), value);
		return text;
	}

	CString FormatHistoryNumber(double value)
	{
		if (!isfinite(value))
		{
			return _T("-");
		}

		CString text;
		text.Format(_T("%.2f"), value);
		return text;
	}

	CString BuildAbsoluteFlaskUrl(const string& urlValue)
	{
		if (urlValue.empty())
		{
			return CString();
		}

		CString url = Utf8ToCString(urlValue);
		if (url.Left(7).CompareNoCase(_T("http://")) == 0 ||
			url.Left(8).CompareNoCase(_T("https://")) == 0)
		{
			return url;
		}

		if (url.Left(1) != _T("/"))
		{
			url = _T("/") + url;
		}

		return CString(_T("http://127.0.0.1:5000")) + url;
	}

	string FindImageUrlByType(const string& responseUtf8, const string& imageType)
	{
		const vector<string> imageRows = ExtractJsonObjects(responseUtf8, "images");
		for (const string& imageJson : imageRows)
		{
			if (ExtractJsonValue(imageJson, "image_type") == imageType)
			{
				return ExtractJsonValue(imageJson, "image_url");
			}
		}
		return string();
	}

	Mat LoadHistoryImageByType(const string& responseUtf8, const string& imageType)
	{
		const CString imageUrl = BuildAbsoluteFlaskUrl(FindImageUrlByType(responseUtf8, imageType));
		if (imageUrl.IsEmpty())
		{
			return Mat();
		}

		vector<uchar> bytes;
		CString error;
		if (!HttpGetBinary(imageUrl, bytes, error) || bytes.empty())
		{
			return Mat();
		}

		return imdecode(bytes, IMREAD_COLOR);
	}
}

BEGIN_MESSAGE_MAP(CMatStatic, CStatic)
	ON_WM_PAINT()
	ON_WM_ERASEBKGND()
END_MESSAGE_MAP()

void CMatStatic::SetFrame(const Mat& frame)
{
	m_frame = frame.empty() ? Mat() : frame.clone();
	if (::IsWindow(GetSafeHwnd()))
	{
		Invalidate(FALSE);
		if (IsWindowVisible())
		{
			UpdateWindow();
		}
	}
}

void CMatStatic::OnPaint()
{
	CPaintDC dc(this);
	CRect rect;
	GetClientRect(&rect);
	DrawMatToDevice(dc, rect, m_frame);
}

BOOL CMatStatic::OnEraseBkgnd(CDC* pDC)
{
	return TRUE;
}

BEGIN_MESSAGE_MAP(CFinalDepthView, CDialogEx)
	ON_COMMAND_RANGE(IDC_CAM_START, IDC_LOAD_BASELINE, &CFinalDepthView::OnBnClickedMainCommand)
	ON_CONTROL_RANGE(BN_CLICKED, IDC_ALGO_SGBM, IDC_ALGO_SGM_ADVANCED, &CFinalDepthView::OnBnClickedMainCommand)
	ON_BN_CLICKED(IDC_AUTO_SEQUENCE, &CFinalDepthView::OnBnClickedAutoSequence)
	ON_BN_CLICKED(IDC_HOME_SEQUENCE, &CFinalDepthView::OnBnClickedHomeSequence)
	ON_WM_SIZE()
	ON_WM_SHOWWINDOW()
	ON_WM_HSCROLL()
	ON_WM_VSCROLL()
	ON_WM_MOUSEWHEEL()
END_MESSAGE_MAP()

CFinalDepthView::CFinalDepthView()
	: CDialogEx(IDD_FINAL_DEPTH_VIEW)
	, m_isForwardingFinalDepthDrag(false)
	, m_scrollPosY(0)
	, m_contentHeight(0)
{
}

BOOL CFinalDepthView::Create(CWnd* pParent)
{
	return CDialogEx::Create(IDD_FINAL_DEPTH_VIEW, pParent);
}

BOOL CFinalDepthView::OnInitDialog()
{
	CDialogEx::OnInitDialog();
	m_leftCameraMap.SubclassDlgItem(IDC_FINAL_LEFT_CAMERA_MAP, this);
	m_rightCameraMap.SubclassDlgItem(IDC_FINAL_RIGHT_CAMERA_MAP, this);
	m_finalDepthMap.SubclassDlgItem(IDC_FINAL_DEPTH_MAP, this);
	m_errorHeatmapMap.SubclassDlgItem(IDC_FINAL_ERROR_HEATMAP_MAP, this);
	m_sampleSummaryTable.SubclassDlgItem(IDC_ROI_RESULT_TABLE, this);
	InitializeSampleSummaryTable();

	CWnd* pLedSlider = GetDlgItem(IDC_LED_BRIGHTNESS_SLIDER);
	if (pLedSlider != nullptr && ::IsWindow(pLedSlider->GetSafeHwnd()))
	{
		::SendMessage(pLedSlider->GetSafeHwnd(), TBM_SETRANGE, TRUE, MAKELPARAM(0, 255));
		::SendMessage(pLedSlider->GetSafeHwnd(), TBM_SETTICFREQ, 32, 0);
		::SendMessage(pLedSlider->GetSafeHwnd(), TBM_SETPOS, TRUE, 0);
	}
	CheckRadioButton(IDC_ALGO_SGBM, IDC_ALGO_SGM_ADVANCED, IDC_ALGO_SGBM);
	m_contentHeight = CalculateContentHeight();
	UpdateVerticalScrollBar();
	return TRUE;
}

void CFinalDepthView::InitializeSampleSummaryTable()
{
	if (!::IsWindow(m_sampleSummaryTable.GetSafeHwnd()))
	{
		return;
	}

	m_sampleSummaryTable.SetExtendedStyle(
		m_sampleSummaryTable.GetExtendedStyle() |
		LVS_EX_FULLROWSELECT |
		LVS_EX_GRIDLINES |
		LVS_EX_DOUBLEBUFFER);

	m_sampleSummaryTable.DeleteAllItems();
	while (m_sampleSummaryTable.DeleteColumn(0))
	{
	}

	m_sampleSummaryTable.InsertColumn(0, _T("부품"), LVCFMT_LEFT, 120);
	m_sampleSummaryTable.InsertColumn(1, _T("결함 유무"), LVCFMT_CENTER, 80);
	m_sampleSummaryTable.InsertColumn(2, _T("평균 높이(outlier 제거)"), LVCFMT_RIGHT, 180);
	m_sampleSummaryTable.InsertColumn(3, _T("최대높이"), LVCFMT_RIGHT, 80);
	m_sampleSummaryTable.InsertColumn(4, _T("표준편차"), LVCFMT_RIGHT, 80);
	while (m_sampleSummaryTable.DeleteColumn(0))
	{
	}

	m_sampleSummaryTable.InsertColumn(0, _T("부품"), LVCFMT_LEFT, 92);
	m_sampleSummaryTable.InsertColumn(1, _T("결함 유무"), LVCFMT_CENTER, 68);
	m_sampleSummaryTable.InsertColumn(2, _T("평균 높이"), LVCFMT_RIGHT, 76);
	m_sampleSummaryTable.InsertColumn(3, _T("최대높이"), LVCFMT_RIGHT, 64);
	m_sampleSummaryTable.InsertColumn(4, _T("표준편차"), LVCFMT_RIGHT, 58);
	m_sampleSummaryTable.InsertColumn(5, _T("기준 높이"), LVCFMT_RIGHT, 72);
	m_sampleSummaryTable.InsertColumn(6, _T("차이"), LVCFMT_RIGHT, 60);
	m_sampleSummaryTable.InsertColumn(7, _T("판정 근거"), LVCFMT_LEFT, 160);
}

void CFinalDepthView::SetSampleSummaryRows(const vector<vector<CString>>& rows)
{
	if (!::IsWindow(m_sampleSummaryTable.GetSafeHwnd()))
	{
		return;
	}

	m_sampleSummaryTable.DeleteAllItems();
	for (const vector<CString>& rowValues : rows)
	{
		if (rowValues.empty())
		{
			continue;
		}

		const int row = m_sampleSummaryTable.InsertItem(m_sampleSummaryTable.GetItemCount(), rowValues[0]);
		for (int column = 1; column < min(8, static_cast<int>(rowValues.size())); ++column)
		{
			m_sampleSummaryTable.SetItemText(row, column, rowValues[static_cast<size_t>(column)]);
		}
	}

	if (m_sampleSummaryTable.GetItemCount() > 0)
	{
		m_sampleSummaryTable.EnsureVisible(0, FALSE);
	}
}

BOOL CFinalDepthView::PreTranslateMessage(MSG* pMsg)
{
	if (pMsg != nullptr)
	{
		const CPoint screenPoint(pMsg->pt);
		if (pMsg->message == WM_LBUTTONDOWN && IsFinalDepthMapPoint(screenPoint))
		{
			m_isForwardingFinalDepthDrag = true;
			SetCapture();
			ForwardFinalDepthRoiMouse(FINAL_DEPTH_ROI_BEGIN, screenPoint);
			return TRUE;
		}
		if (pMsg->message == WM_MOUSEMOVE && m_isForwardingFinalDepthDrag)
		{
			ForwardFinalDepthRoiMouse(FINAL_DEPTH_ROI_MOVE, screenPoint);
			return TRUE;
		}
		if (pMsg->message == WM_LBUTTONUP && m_isForwardingFinalDepthDrag)
		{
			ForwardFinalDepthRoiMouse(FINAL_DEPTH_ROI_END, screenPoint);
			m_isForwardingFinalDepthDrag = false;
			if (::GetCapture() == GetSafeHwnd())
			{
				::ReleaseCapture();
			}
			return TRUE;
		}
	}

	return CDialogEx::PreTranslateMessage(pMsg);
}

void CFinalDepthView::OnSize(UINT nType, int cx, int cy)
{
	CDialogEx::OnSize(nType, cx, cy);

	if (GetSafeHwnd() == nullptr)
	{
		return;
	}

	m_contentHeight = CalculateContentHeight();
	UpdateVerticalScrollBar();
	RedrawStoredFrames();
}

bool CFinalDepthView::HandleMouseWheel(UINT nFlags, short zDelta, CPoint screenPoint)
{
	const int wheelStep = 48;
	const int direction = (zDelta > 0) ? -1 : 1;
	ScrollDialogTo(m_scrollPosY + direction * wheelStep);
	return true;
}

int CFinalDepthView::CalculateContentHeight() const
{
	int maxBottom = 0;

	for (CWnd* pChild = const_cast<CFinalDepthView*>(this)->GetWindow(GW_CHILD);
		pChild != nullptr;
		pChild = pChild->GetNextWindow())
	{
		if ((pChild->GetStyle() & WS_VISIBLE) == 0)
		{
			continue;
		}

		CRect childRect;
		pChild->GetWindowRect(&childRect);
		const_cast<CFinalDepthView*>(this)->ScreenToClient(&childRect);
		maxBottom = max(maxBottom, static_cast<int>(childRect.bottom) + m_scrollPosY);
	}

	CRect clientRect;
	const_cast<CFinalDepthView*>(this)->GetClientRect(&clientRect);
	const int naturalContentHeight = maxBottom + 16;
	if (clientRect.Height() <= 0)
	{
		return naturalContentHeight;
	}

	return max(naturalContentHeight, clientRect.Height() + kTabPersistentScrollPixels);
}

void CFinalDepthView::ScrollDialogTo(int newScrollPos)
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
	RedrawStoredFrames();

	SCROLLINFO scrollInfo = {};
	scrollInfo.cbSize = sizeof(scrollInfo);
	scrollInfo.fMask = SIF_POS;
	scrollInfo.nPos = m_scrollPosY;
	SetScrollInfo(SB_VERT, &scrollInfo, TRUE);
}

void CFinalDepthView::UpdateVerticalScrollBar()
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

void CFinalDepthView::ForwardCommand(UINT controlId)
{
	CWnd* pParent = GetParent();
	if (pParent == nullptr || !::IsWindow(pParent->GetSafeHwnd()))
	{
		return;
	}

	CWnd* pControl = GetDlgItem(controlId);
	pParent->SendMessage(WM_COMMAND, MAKEWPARAM(controlId, BN_CLICKED), reinterpret_cast<LPARAM>(pControl != nullptr ? pControl->GetSafeHwnd() : nullptr));
}

bool CFinalDepthView::IsFinalDepthMapPoint(const CPoint& screenPoint) const
{
	CWnd* pMap = const_cast<CFinalDepthView*>(this)->GetDlgItem(IDC_FINAL_DEPTH_MAP);
	if (pMap == nullptr || !::IsWindow(pMap->GetSafeHwnd()))
	{
		return false;
	}

	CRect mapRect;
	pMap->GetWindowRect(&mapRect);
	return mapRect.PtInRect(screenPoint);
}

void CFinalDepthView::ForwardFinalDepthRoiMouse(UINT action, const CPoint& screenPoint)
{
	CWnd* pParent = GetParent();
	if (pParent == nullptr || !::IsWindow(pParent->GetSafeHwnd()))
	{
		return;
	}

	const LPARAM pointParam = MAKELPARAM(static_cast<SHORT>(screenPoint.x), static_cast<SHORT>(screenPoint.y));
	pParent->SendMessage(WM_FINAL_DEPTH_ROI_MOUSE, static_cast<WPARAM>(action), pointParam);
}

void CFinalDepthView::OnBnClickedMainCommand(UINT controlId)
{
	ForwardCommand(controlId);
}

void CFinalDepthView::OnBnClickedAutoSequence()
{
	ForwardCommand(IDC_AUTO_SEQUENCE);
}

void CFinalDepthView::OnBnClickedHomeSequence()
{
	ForwardCommand(IDC_HOME_SEQUENCE);
}

void CFinalDepthView::OnHScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar)
{
	if (pScrollBar != nullptr && ::GetDlgCtrlID(pScrollBar->GetSafeHwnd()) == IDC_LED_BRIGHTNESS_SLIDER)
	{
		CWnd* pParent = GetParent();
		if (pParent != nullptr && ::IsWindow(pParent->GetSafeHwnd()))
		{
			pParent->SendMessage(WM_HSCROLL, MAKEWPARAM(nSBCode, nPos), reinterpret_cast<LPARAM>(pScrollBar->GetSafeHwnd()));
			return;
		}
	}

	CDialogEx::OnHScroll(nSBCode, nPos, pScrollBar);
}

void CFinalDepthView::OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar)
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

BOOL CFinalDepthView::OnMouseWheel(UINT nFlags, short zDelta, CPoint pt)
{
	return HandleMouseWheel(nFlags, zDelta, pt) ? TRUE : CDialogEx::OnMouseWheel(nFlags, zDelta, pt);
}

void CFinalDepthView::OnShowWindow(BOOL bShow, UINT nStatus)
{
	CDialogEx::OnShowWindow(bShow, nStatus);
	if (bShow)
	{
		m_contentHeight = CalculateContentHeight();
		UpdateVerticalScrollBar();
		RedrawStoredFrames();
	}
}

void CFinalDepthView::DisplayCameraFrame(int viewIndex, const Mat& frame)
{
	if (viewIndex == VIEW_LEFT)
	{
		m_lastLeftFrame = frame.empty() ? Mat() : frame.clone();
		m_leftCameraMap.SetFrame(m_lastLeftFrame);
	}
	else if (viewIndex == VIEW_RIGHT)
	{
		m_lastRightFrame = frame.empty() ? Mat() : frame.clone();
		m_rightCameraMap.SetFrame(m_lastRightFrame);
	}
}

void CFinalDepthView::DisplayFinalDepth(const Mat& frame)
{
	m_lastFinalFrame = frame.empty() ? Mat() : frame.clone();
	m_finalDepthMap.SetFrame(m_lastFinalFrame);
}

void CFinalDepthView::DisplayErrorHeatmap(const Mat& frame)
{
	m_lastErrorHeatmapFrame = frame.empty() ? Mat() : frame.clone();
	m_errorHeatmapMap.SetFrame(m_lastErrorHeatmapFrame);
}

void CFinalDepthView::DisplayRoiDetailFrames(const Mat& cropFrame, const Mat& histogramFrame, const Mat& profileFrame)
{
	m_lastRoiCropFrame = cropFrame.empty() ? Mat() : cropFrame.clone();
	m_lastRoiHistogramFrame = histogramFrame.empty() ? Mat() : histogramFrame.clone();
	m_lastRoiProfileFrame = profileFrame.empty() ? Mat() : profileFrame.clone();

	DrawMatToControl(GetDlgItem(IDC_ROI_DETAIL_CROP_MAP), m_lastRoiCropFrame);
	DrawMatToControl(GetDlgItem(IDC_ROI_DETAIL_HISTOGRAM_MAP), m_lastRoiHistogramFrame);
	DrawMatToControl(GetDlgItem(IDC_ROI_DETAIL_PROFILE_MAP), m_lastRoiProfileFrame);
}

void CFinalDepthView::SetManualRoiText(const CString& text)
{
	CWnd* pText = GetDlgItem(IDC_MANUAL_ROI_COORD_TEXT);
	if (pText != nullptr)
	{
		pText->SetWindowText(text);
	}
}

bool CFinalDepthView::TryConvertPointToImagePoint(const CPoint& screenPoint, const Mat& sourceImage, Point& imagePoint) const
{
	CWnd* pMap = const_cast<CFinalDepthView*>(this)->GetDlgItem(IDC_FINAL_DEPTH_MAP);
	return TryConvertControlPointToImagePoint(pMap, screenPoint, sourceImage, imagePoint);
}

void CFinalDepthView::RedrawStoredFrames()
{
	if (!::IsWindow(GetSafeHwnd()))
	{
		return;
	}

	m_leftCameraMap.SetFrame(m_lastLeftFrame);
	m_rightCameraMap.SetFrame(m_lastRightFrame);
	m_finalDepthMap.SetFrame(m_lastFinalFrame);
	m_errorHeatmapMap.SetFrame(m_lastErrorHeatmapFrame);
	DrawMatToControl(GetDlgItem(IDC_ROI_DETAIL_CROP_MAP), m_lastRoiCropFrame);
	DrawMatToControl(GetDlgItem(IDC_ROI_DETAIL_HISTOGRAM_MAP), m_lastRoiHistogramFrame);
	DrawMatToControl(GetDlgItem(IDC_ROI_DETAIL_PROFILE_MAP), m_lastRoiProfileFrame);
}

BEGIN_MESSAGE_MAP(CPipelineView, CDialogEx)
	ON_CONTROL_RANGE(BN_CLICKED, IDC_ROI_SELECT_1, IDC_ROI_SELECT_7, &CPipelineView::OnBnClickedMainCommand)
	ON_CONTROL_RANGE(BN_CLICKED, IDC_ROI_SELECT_8, IDC_ROI_SELECT_12, &CPipelineView::OnBnClickedMainCommand)
	ON_WM_DESTROY()
	ON_WM_SIZE()
	ON_WM_VSCROLL()
	ON_WM_MOUSEWHEEL()
	ON_WM_SHOWWINDOW()
END_MESSAGE_MAP()

CPipelineView::CPipelineView()
	: CDialogEx(IDD_PIPELINE_VIEW)
	, m_scrollPosY(0)
	, m_contentHeight(0)
{
}

BOOL CPipelineView::Create(CWnd* pParent)
{
	return CDialogEx::Create(IDD_PIPELINE_VIEW, pParent);
}

BOOL CPipelineView::OnInitDialog()
{
	CDialogEx::OnInitDialog();

	const struct RoiButtonLabel
	{
		UINT controlId;
		const wchar_t* label;
	} roiButtonLabels[] =
	{
		{ IDC_ROI_SELECT_1, L"스위치" },
		{ IDC_ROI_SELECT_2, L"터미널1" },
		{ IDC_ROI_SELECT_3, L"릴레이1" },
		{ IDC_ROI_SELECT_4, L"릴레이2" },
		{ IDC_ROI_SELECT_5, L"터미널2" },
		{ IDC_ROI_SELECT_6, L"다이오드" },
		{ IDC_ROI_SELECT_7, L"기울기" },
		{ IDC_ROI_SELECT_8, L"핀1" },
		{ IDC_ROI_SELECT_9, L"릴레이3" },
		{ IDC_ROI_SELECT_10, L"다이오드핀" },
		{ IDC_ROI_SELECT_11, L"핀2" },
		{ IDC_ROI_SELECT_12, L"핀3" }
	};
	for (const RoiButtonLabel& buttonLabel : roiButtonLabels)
	{
		CWnd* pButton = GetDlgItem(buttonLabel.controlId);
		if (pButton != nullptr)
		{
			pButton->SetWindowText(CString(buttonLabel.label));
			pButton->ShowWindow(SW_SHOW);
		}
	}

	for (int i = 0; i < kPipelineViewCount; ++i)
	{
		m_imageMaps[i].SubclassDlgItem(kPipelineViewControlIds[i], this);
	}
	m_roiBoardOverviewMap.SubclassDlgItem(IDC_ROI_BOARD_OVERVIEW_MAP, this);
	m_roiDetailCropMap.SubclassDlgItem(IDC_ROI_DETAIL_CROP_MAP, this);
	m_roiBaselineCropMap.SubclassDlgItem(IDC_ROI_BASELINE_CROP_MAP, this);
	m_roiDetailHistogramMap.SubclassDlgItem(IDC_ROI_DETAIL_HISTOGRAM_MAP, this);
	m_roiDetailProfileMap.SubclassDlgItem(IDC_ROI_DETAIL_PROFILE_MAP, this);
	m_roiDetailProfileYMap.SubclassDlgItem(IDC_ROI_DETAIL_PROFILE_Y_MAP, this);

	m_resultTable.SubclassDlgItem(IDC_RESULT_TABLE, this);
	InitializeResultTable();
	if (GetDlgItem(IDC_ROI_RESULT_TABLE) != nullptr)
	{
		m_roiResultTable.SubclassDlgItem(IDC_ROI_RESULT_TABLE, this);
		InitializeRoiResultTable();
	}
	if (GetDlgItem(IDC_ROI_DECISION_DETAIL_LIST) != nullptr)
	{
		m_roiDecisionDetailTable.SubclassDlgItem(IDC_ROI_DECISION_DETAIL_LIST, this);
		InitializeRoiDecisionDetailTable();
	}
	ConfigureSgbmOnlyView();
	RefreshViewRects();

	if (!::IsWindow(m_graph3D.GetSafeHwnd()))
	{
		CRect graphRect(322, 392, 622, 562);
		CWnd* pGraphPlaceholder = GetDlgItem(IDC_DEPTH_3D_GRAPH);
		if (pGraphPlaceholder != nullptr)
		{
			pGraphPlaceholder->GetWindowRect(&graphRect);
			ScreenToClient(&graphRect);
			pGraphPlaceholder->DestroyWindow();
		}

		if (m_graph3D.Create(
			nullptr,
			_T("3D Depth Graph"),
			WS_CHILD | WS_VISIBLE | WS_BORDER,
			graphRect,
			this,
			IDC_DEPTH_3D_GRAPH))
		{
			m_graph3D.ShowTestSurface();
		}
	}

	m_contentHeight = CalculateContentHeight();
	UpdateVerticalScrollBar();
	return TRUE;
}

void CPipelineView::OnDestroy()
{
	if (::IsWindow(m_graph3D.GetSafeHwnd()))
	{
		m_graph3D.DestroyWindow();
	}
	CDialogEx::OnDestroy();
}

void CPipelineView::OnSize(UINT nType, int cx, int cy)
{
	CDialogEx::OnSize(nType, cx, cy);
	if (GetSafeHwnd() != nullptr)
	{
		m_contentHeight = CalculateContentHeight();
		UpdateVerticalScrollBar();
		RedrawStoredFrames();
	}
}

void CPipelineView::DisplayFrame(int viewIndex, const Mat& frame)
{
	if (viewIndex < 0 || viewIndex >= kPipelineViewCount)
	{
		return;
	}

	m_lastFrames[viewIndex] = frame.empty() ? Mat() : frame.clone();
	m_imageMaps[viewIndex].SetFrame(m_lastFrames[viewIndex]);
}

void CPipelineView::DisplayRoiDetailFrames(
	const Mat& cropFrame,
	const Mat& histogramFrame,
	const Mat& profileXFrame,
	const Mat& profileYFrame)
{
	m_lastRoiCropFrame = cropFrame.empty() ? Mat() : cropFrame.clone();
	m_lastRoiHistogramFrame = histogramFrame.empty() ? Mat() : histogramFrame.clone();
	m_lastRoiProfileFrame = profileXFrame.empty() ? Mat() : profileXFrame.clone();
	m_lastRoiProfileYFrame = profileYFrame.empty() ? Mat() : profileYFrame.clone();

	m_roiDetailCropMap.SetFrame(m_lastRoiCropFrame);
	m_roiDetailHistogramMap.SetFrame(m_lastRoiHistogramFrame);
	m_roiDetailProfileMap.SetFrame(m_lastRoiProfileFrame);
	m_roiDetailProfileYMap.SetFrame(m_lastRoiProfileYFrame);
}

void CPipelineView::DisplayRoiBoardOverviewFrame(const Mat& frame)
{
	m_lastRoiBoardOverviewFrame = frame.empty() ? Mat() : frame.clone();
	m_roiBoardOverviewMap.SetFrame(m_lastRoiBoardOverviewFrame);
}

void CPipelineView::DisplayRoiBaselineCropFrame(const Mat& frame)
{
	m_lastRoiBaselineCropFrame = frame.empty() ? Mat() : frame.clone();
	m_roiBaselineCropMap.SetFrame(m_lastRoiBaselineCropFrame);
}

void CPipelineView::ForwardCommand(UINT controlId)
{
	CWnd* pParent = GetParent();
	if (pParent == nullptr || !::IsWindow(pParent->GetSafeHwnd()))
	{
		return;
	}

	CWnd* pControl = GetDlgItem(controlId);
	pParent->SendMessage(WM_COMMAND, MAKEWPARAM(controlId, BN_CLICKED), reinterpret_cast<LPARAM>(pControl != nullptr ? pControl->GetSafeHwnd() : nullptr));
}

void CPipelineView::OnBnClickedMainCommand(UINT controlId)
{
	ForwardCommand(controlId);
}

void CPipelineView::ConfigureSgbmOnlyView()
{
	struct LabelText
	{
		UINT controlId;
		const wchar_t* text;
	};

	const LabelText labelTexts[] =
	{
		{ IDC_LABEL_AD_DISP, L"7 Matching Left" },
		{ IDC_LABEL_AD_DEPTH, L"8 Matching Right" },
		{ IDC_LABEL_SGBM_DISP, L"9 Raw Disparity" },
		{ IDC_LABEL_SGBM_DEPTH, L"10 Raw Depth" },
		{ IDC_LABEL_GAUSSIAN, L"11 Plane + Gaussian" },
		{ IDC_LABEL_BILATERAL, L"12 Plane + Bilateral" }
	};

	for (const LabelText& labelText : labelTexts)
	{
		CWnd* pWnd = GetDlgItem(labelText.controlId);
		if (pWnd != nullptr)
		{
			pWnd->ShowWindow(SW_SHOW);
			pWnd->SetWindowText(CString(labelText.text));
		}
	}
}

void CPipelineView::RefreshViewRects()
{
	for (int i = 0; i < kPipelineViewCount; ++i)
	{
		CWnd* pWnd = GetDlgItem(kPipelineViewControlIds[i]);
		if (pWnd != nullptr)
		{
			pWnd->Invalidate(FALSE);
		}
	}
}

void CPipelineView::InitializeResultTable()
{
	if (!::IsWindow(m_resultTable.GetSafeHwnd()))
	{
		return;
	}

	m_resultTable.SetExtendedStyle(
		m_resultTable.GetExtendedStyle() |
		LVS_EX_FULLROWSELECT |
		LVS_EX_GRIDLINES |
		LVS_EX_DOUBLEBUFFER);

	m_resultTable.InsertColumn(0, _T("Run"), LVCFMT_CENTER, 50);
	m_resultTable.InsertColumn(1, _T("Method"), LVCFMT_LEFT, 180);
	m_resultTable.InsertColumn(2, _T("Valid (%)"), LVCFMT_RIGHT, 90);
	m_resultTable.InsertColumn(3, _T("Hole (%)"), LVCFMT_RIGHT, 90);
	m_resultTable.InsertColumn(4, _T("LR Fail (%)"), LVCFMT_RIGHT, 100);
}

void CPipelineView::InitializeRoiResultTable()
{
	if (!::IsWindow(m_roiResultTable.GetSafeHwnd()))
	{
		return;
	}

	m_roiResultTable.SetExtendedStyle(
		m_roiResultTable.GetExtendedStyle() |
		LVS_EX_FULLROWSELECT |
		LVS_EX_GRIDLINES |
		LVS_EX_DOUBLEBUFFER);

	while (m_roiResultTable.DeleteColumn(0))
	{
	}

	m_roiResultTable.InsertColumn(0, _T("부품"), LVCFMT_LEFT, 120);
	m_roiResultTable.InsertColumn(1, _T("결함 유무"), LVCFMT_CENTER, 80);
	m_roiResultTable.InsertColumn(2, _T("평균 높이(outlier 제거)"), LVCFMT_RIGHT, 150);
	m_roiResultTable.InsertColumn(3, _T("최대높이"), LVCFMT_RIGHT, 80);
	m_roiResultTable.InsertColumn(4, _T("표준편차"), LVCFMT_RIGHT, 80);
}

void CPipelineView::InitializeRoiDecisionDetailTable()
{
	if (!::IsWindow(m_roiDecisionDetailTable.GetSafeHwnd()))
	{
		return;
	}

	m_roiDecisionDetailTable.SetExtendedStyle(
		m_roiDecisionDetailTable.GetExtendedStyle() |
		LVS_EX_FULLROWSELECT |
		LVS_EX_GRIDLINES |
		LVS_EX_DOUBLEBUFFER);

	m_roiDecisionDetailTable.DeleteAllItems();
	while (m_roiDecisionDetailTable.DeleteColumn(0))
	{
	}

	m_roiDecisionDetailTable.InsertColumn(0, _T("검사항목"), LVCFMT_LEFT, 72);
	m_roiDecisionDetailTable.InsertColumn(1, _T("판정"), LVCFMT_CENTER, 62);
	m_roiDecisionDetailTable.InsertColumn(2, _T("기준 높이"), LVCFMT_RIGHT, 72);
	m_roiDecisionDetailTable.InsertColumn(3, _T("검사 높이"), LVCFMT_RIGHT, 72);
	m_roiDecisionDetailTable.InsertColumn(4, _T("판정 근거"), LVCFMT_LEFT, 180);
}

void CPipelineView::AppendMetricRow(int runIndex, const CString& methodName, const StereoMatchingMetrics& metrics)
{
	if (!::IsWindow(m_resultTable.GetSafeHwnd()))
	{
		return;
	}

	CString runText;
	runText.Format(_T("%d"), runIndex);

	const int row = m_resultTable.InsertItem(m_resultTable.GetItemCount(), runText);
	m_resultTable.SetItemText(row, 1, methodName);

	CString valueText;
	valueText.Format(_T("%.2f"), metrics.validPercent);
	m_resultTable.SetItemText(row, 2, valueText);

	valueText.Format(_T("%.2f"), metrics.holePercent);
	m_resultTable.SetItemText(row, 3, valueText);

	valueText.Format(_T("%.2f"), metrics.lrFailPercent);
	m_resultTable.SetItemText(row, 4, valueText);

	m_resultTable.EnsureVisible(row, FALSE);
}

void CPipelineView::AppendInspectionRoiRow(
	const CString& roiName,
	double averageHeightMm,
	double maxHeightMm)
{
	if (!::IsWindow(m_roiResultTable.GetSafeHwnd()))
	{
		return;
	}

	const int row = m_roiResultTable.InsertItem(m_roiResultTable.GetItemCount(), roiName);
	m_roiResultTable.SetItemText(row, 1, _T("측정"));

	CString valueText;
	if (isfinite(averageHeightMm) && isfinite(maxHeightMm))
	{
		valueText.Format(_T("%.2f mm"), averageHeightMm);
		m_roiResultTable.SetItemText(row, 2, valueText);

		valueText.Format(_T("%.2f mm"), maxHeightMm);
		m_roiResultTable.SetItemText(row, 3, valueText);
	}
	else
	{
		m_roiResultTable.SetItemText(row, 2, _T("-"));
		m_roiResultTable.SetItemText(row, 3, _T("-"));
	}

	m_roiResultTable.SetItemText(row, 4, _T("-"));

	m_roiResultTable.EnsureVisible(row, FALSE);
}

void CPipelineView::SetSampleSummaryRows(const vector<vector<CString>>& rows)
{
	if (!::IsWindow(m_roiResultTable.GetSafeHwnd()))
	{
		return;
	}

	m_roiResultTable.DeleteAllItems();
	for (const vector<CString>& rowValues : rows)
	{
		if (rowValues.empty())
		{
			continue;
		}

		const int row = m_roiResultTable.InsertItem(m_roiResultTable.GetItemCount(), rowValues[0]);
		for (int column = 1; column < min(5, static_cast<int>(rowValues.size())); ++column)
		{
			m_roiResultTable.SetItemText(row, column, rowValues[static_cast<size_t>(column)]);
		}
	}

	if (m_roiResultTable.GetItemCount() > 0)
	{
		m_roiResultTable.EnsureVisible(0, FALSE);
	}
}

void CPipelineView::SetRoiDecisionDetailRows(const vector<vector<CString>>& rows)
{
	if (!::IsWindow(m_roiDecisionDetailTable.GetSafeHwnd()))
	{
		return;
	}

	m_roiDecisionDetailTable.DeleteAllItems();
	for (const vector<CString>& rowValues : rows)
	{
		if (rowValues.empty())
		{
			continue;
		}

		const int row = m_roiDecisionDetailTable.InsertItem(m_roiDecisionDetailTable.GetItemCount(), rowValues[0]);
		for (int column = 1; column < min(5, static_cast<int>(rowValues.size())); ++column)
		{
			m_roiDecisionDetailTable.SetItemText(row, column, rowValues[static_cast<size_t>(column)]);
		}
	}

	if (m_roiDecisionDetailTable.GetItemCount() > 0)
	{
		m_roiDecisionDetailTable.EnsureVisible(0, FALSE);
	}
}

void CPipelineView::SetManualRoiText(const CString& text)
{
	CWnd* pText = GetDlgItem(IDC_MANUAL_ROI_COORD_TEXT);
	if (pText != nullptr)
	{
		pText->SetWindowText(text);
	}
}

void CPipelineView::UpdateDepth3DGraph(const Mat& depth32f, double referenceDepthMm)
{
	if (!::IsWindow(m_graph3D.GetSafeHwnd()))
	{
		return;
	}

	if (depth32f.empty() || depth32f.type() != CV_32FC1 ||
		referenceDepthMm <= 0.0 || !isfinite(referenceDepthMm))
	{
		m_graph3D.InitGraph();
		return;
	}

	m_graph3D.m_nGraphType = G3D_SURFACE;
	m_graph3D.SetDepthMap(depth32f, referenceDepthMm, 80, 45);
}

bool CPipelineView::TryConvertFinalDepthPointToImagePoint(const CPoint& screenPoint, const Mat& sourceImage, Point& imagePoint) const
{
	CWnd* pFinalView = const_cast<CPipelineView*>(this)->GetDlgItem(IDC_DEBUG_BILATERAL_MAP);
	return TryConvertControlPointToImagePoint(pFinalView, screenPoint, sourceImage, imagePoint);
}

bool CPipelineView::ForwardGraphMouseWheel(UINT nFlags, short zDelta, CPoint screenPoint)
{
	if (!::IsWindow(m_graph3D.GetSafeHwnd()))
	{
		return false;
	}

	CRect graphRect;
	m_graph3D.GetWindowRect(&graphRect);
	if (!graphRect.PtInRect(screenPoint))
	{
		return false;
	}

	const WPARAM wheelParam = MAKEWPARAM(nFlags, static_cast<WORD>(zDelta));
	const LPARAM pointParam = MAKELPARAM(screenPoint.x, screenPoint.y);
	m_graph3D.SendMessage(WM_MOUSEWHEEL, wheelParam, pointParam);
	return true;
}

bool CPipelineView::HandleMouseWheel(UINT nFlags, short zDelta, CPoint screenPoint)
{
	if (ForwardGraphMouseWheel(nFlags, zDelta, screenPoint))
	{
		return true;
	}

	const int wheelStep = 48;
	const int direction = (zDelta > 0) ? -1 : 1;
	ScrollDialogTo(m_scrollPosY + direction * wheelStep);
	return true;
}

int CPipelineView::CalculateContentHeight() const
{
	int maxBottom = 0;

	for (CWnd* pChild = const_cast<CPipelineView*>(this)->GetWindow(GW_CHILD);
		pChild != nullptr;
		pChild = pChild->GetNextWindow())
	{
		if ((pChild->GetStyle() & WS_VISIBLE) == 0)
		{
			continue;
		}

		CRect childRect;
		pChild->GetWindowRect(&childRect);
		const_cast<CPipelineView*>(this)->ScreenToClient(&childRect);
		maxBottom = max(maxBottom, static_cast<int>(childRect.bottom) + m_scrollPosY);
	}

	CRect clientRect;
	const_cast<CPipelineView*>(this)->GetClientRect(&clientRect);
	const int naturalContentHeight = maxBottom + 16;
	if (clientRect.Height() <= 0)
	{
		return naturalContentHeight;
	}

	return max(naturalContentHeight, clientRect.Height() + kTabPersistentScrollPixels);
}

void CPipelineView::ScrollDialogTo(int newScrollPos)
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
	if (::IsWindow(m_graph3D.GetSafeHwnd()))
	{
		m_graph3D.Invalidate(FALSE);
	}
	RedrawStoredFrames();

	SCROLLINFO scrollInfo = {};
	scrollInfo.cbSize = sizeof(scrollInfo);
	scrollInfo.fMask = SIF_POS;
	scrollInfo.nPos = m_scrollPosY;
	SetScrollInfo(SB_VERT, &scrollInfo, TRUE);
}

void CPipelineView::UpdateVerticalScrollBar()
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

void CPipelineView::OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar)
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

BOOL CPipelineView::OnMouseWheel(UINT nFlags, short zDelta, CPoint pt)
{
	return HandleMouseWheel(nFlags, zDelta, pt) ? TRUE : CDialogEx::OnMouseWheel(nFlags, zDelta, pt);
}

void CPipelineView::OnShowWindow(BOOL bShow, UINT nStatus)
{
	CDialogEx::OnShowWindow(bShow, nStatus);
	if (bShow)
	{
		m_contentHeight = CalculateContentHeight();
		UpdateVerticalScrollBar();
		RedrawStoredFrames();
		if (::IsWindow(m_graph3D.GetSafeHwnd()))
		{
			m_graph3D.Invalidate(FALSE);
		}
	}
}

void CPipelineView::RedrawStoredFrames()
{
	if (!::IsWindow(GetSafeHwnd()))
	{
		return;
	}

	for (int i = 0; i < kPipelineViewCount; ++i)
	{
		m_imageMaps[i].SetFrame(m_lastFrames[i]);
	}

	m_roiDetailCropMap.SetFrame(m_lastRoiCropFrame);
	m_roiBoardOverviewMap.SetFrame(m_lastRoiBoardOverviewFrame);
	m_roiBaselineCropMap.SetFrame(m_lastRoiBaselineCropFrame);
	m_roiDetailHistogramMap.SetFrame(m_lastRoiHistogramFrame);
	m_roiDetailProfileMap.SetFrame(m_lastRoiProfileFrame);
	m_roiDetailProfileYMap.SetFrame(m_lastRoiProfileYFrame);
}

BEGIN_MESSAGE_MAP(CHistoryView, CDialogEx)
	ON_BN_CLICKED(IDC_HISTORY_REFRESH, &CHistoryView::OnBnClickedHistoryRefresh)
	ON_NOTIFY(LVN_ITEMCHANGED, IDC_HISTORY_LIST, &CHistoryView::OnLvnItemchangedHistoryList)
	ON_NOTIFY(LVN_ITEMCHANGED, IDC_HISTORY_DETAIL_LIST, &CHistoryView::OnLvnItemchangedHistoryDetailList)
	ON_WM_SIZE()
	ON_WM_VSCROLL()
	ON_WM_MOUSEWHEEL()
	ON_WM_SHOWWINDOW()
END_MESSAGE_MAP()

CHistoryView::CHistoryView()
	: CDialogEx(IDD_HISTORY_VIEW)
	, m_isRefreshing(false)
	, m_scrollPosY(0)
	, m_contentHeight(0)
{
}

BOOL CHistoryView::Create(CWnd* pParent)
{
	return CDialogEx::Create(IDD_HISTORY_VIEW, pParent);
}

BOOL CHistoryView::OnInitDialog()
{
	CDialogEx::OnInitDialog();
	m_historyList.SubclassDlgItem(IDC_HISTORY_LIST, this);
	m_detailList.SubclassDlgItem(IDC_HISTORY_DETAIL_LIST, this);
	m_finalDepthMap.SubclassDlgItem(IDC_HISTORY_FINAL_DEPTH_MAP, this);
	m_boardRoiMap.SubclassDlgItem(IDC_HISTORY_BOARD_ROI_MAP, this);
	m_roiCropMap.SubclassDlgItem(IDC_HISTORY_ROI_CROP_MAP, this);
	m_normalRoiMap.SubclassDlgItem(IDC_HISTORY_NORMAL_ROI_MAP, this);
	m_histogramMap.SubclassDlgItem(IDC_HISTORY_HISTOGRAM_MAP, this);
	m_profileXMap.SubclassDlgItem(IDC_HISTORY_PROFILE_X_MAP, this);
	m_profileYMap.SubclassDlgItem(IDC_HISTORY_PROFILE_Y_MAP, this);
	InitializeTables();
	m_contentHeight = CalculateContentHeight();
	UpdateVerticalScrollBar();
	SetStatusText(_T("Flask 이력 API를 조회하려면 REFRESH를 누르세요."));
	return TRUE;
}

void CHistoryView::InitializeTables()
{
	m_historyList.SetExtendedStyle(m_historyList.GetExtendedStyle() | LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
	m_historyList.InsertColumn(0, _T("Run"), LVCFMT_RIGHT, 60);
	m_historyList.InsertColumn(1, _T("Board"), LVCFMT_LEFT, 150);
	m_historyList.InsertColumn(2, _T("Status"), LVCFMT_CENTER, 70);
	m_historyList.InsertColumn(3, _T("Time"), LVCFMT_LEFT, 150);

	m_detailList.SetExtendedStyle(m_detailList.GetExtendedStyle() | LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
	m_detailList.InsertColumn(0, _T("결함 유무"), LVCFMT_CENTER, 90);
	m_detailList.InsertColumn(1, _T("부품"), LVCFMT_LEFT, 130);
	m_detailList.InsertColumn(2, _T("기준 높이"), LVCFMT_RIGHT, 85);
	m_detailList.InsertColumn(3, _T("검사 높이"), LVCFMT_RIGHT, 85);
	m_detailList.InsertColumn(4, _T("차이"), LVCFMT_RIGHT, 80);
	m_detailList.InsertColumn(5, _T("최대높이"), LVCFMT_RIGHT, 80);
	m_detailList.InsertColumn(6, _T("표준편차"), LVCFMT_RIGHT, 80);
	m_detailList.InsertColumn(7, _T("판정 근거"), LVCFMT_LEFT, 240);
}

void CHistoryView::SetStatusText(const CString& text)
{
	CWnd* pStatus = GetDlgItem(IDC_HISTORY_STATUS);
	if (pStatus != nullptr)
	{
		pStatus->SetWindowText(text);
	}
}

void CHistoryView::DisplayHistoryImage(UINT controlId, const Mat& frame)
{
	if (controlId == IDC_HISTORY_FINAL_DEPTH_MAP)
	{
		m_lastFinalDepthFrame = frame.clone();
		m_finalDepthMap.SetFrame(m_lastFinalDepthFrame);
	}
	else if (controlId == IDC_HISTORY_BOARD_ROI_MAP)
	{
		m_lastBoardRoiFrame = frame.clone();
		m_boardRoiMap.SetFrame(m_lastBoardRoiFrame);
	}
	else if (controlId == IDC_HISTORY_ROI_CROP_MAP)
	{
		m_lastRoiCropFrame = frame.clone();
		m_roiCropMap.SetFrame(m_lastRoiCropFrame);
	}
	else if (controlId == IDC_HISTORY_NORMAL_ROI_MAP)
	{
		m_lastNormalRoiFrame = frame.clone();
		m_normalRoiMap.SetFrame(m_lastNormalRoiFrame);
	}
	else if (controlId == IDC_HISTORY_HISTOGRAM_MAP)
	{
		m_lastHistogramFrame = frame.clone();
		m_histogramMap.SetFrame(m_lastHistogramFrame);
	}
	else if (controlId == IDC_HISTORY_PROFILE_X_MAP)
	{
		m_lastProfileXFrame = frame.clone();
		m_profileXMap.SetFrame(m_lastProfileXFrame);
	}
	else if (controlId == IDC_HISTORY_PROFILE_Y_MAP)
	{
		m_lastProfileYFrame = frame.clone();
		m_profileYMap.SetFrame(m_lastProfileYFrame);
	}
}

void CHistoryView::ClearDetailImages()
{
	m_lastDetailResponseUtf8.clear();
	DisplayHistoryImage(IDC_HISTORY_FINAL_DEPTH_MAP, Mat());
	DisplayHistoryImage(IDC_HISTORY_BOARD_ROI_MAP, Mat());
	DisplayHistoryImage(IDC_HISTORY_ROI_CROP_MAP, Mat());
	DisplayHistoryImage(IDC_HISTORY_NORMAL_ROI_MAP, Mat());
	DisplayHistoryImage(IDC_HISTORY_HISTOGRAM_MAP, Mat());
	DisplayHistoryImage(IDC_HISTORY_PROFILE_X_MAP, Mat());
	DisplayHistoryImage(IDC_HISTORY_PROFILE_Y_MAP, Mat());
}

void CHistoryView::DisplayHistoryRoiImages(int logicalRoiIndex)
{
	if (logicalRoiIndex <= 0 || m_lastDetailResponseUtf8.empty())
	{
		DisplayHistoryImage(IDC_HISTORY_BOARD_ROI_MAP, Mat());
		DisplayHistoryImage(IDC_HISTORY_ROI_CROP_MAP, Mat());
		DisplayHistoryImage(IDC_HISTORY_NORMAL_ROI_MAP, Mat());
		DisplayHistoryImage(IDC_HISTORY_HISTOGRAM_MAP, Mat());
		DisplayHistoryImage(IDC_HISTORY_PROFILE_X_MAP, Mat());
		DisplayHistoryImage(IDC_HISTORY_PROFILE_Y_MAP, Mat());
		return;
	}

	const string prefix = "roi_" + to_string(logicalRoiIndex) + "_";
	DisplayHistoryImage(IDC_HISTORY_BOARD_ROI_MAP, LoadHistoryImageByType(m_lastDetailResponseUtf8, prefix + "board_overview"));
	DisplayHistoryImage(IDC_HISTORY_ROI_CROP_MAP, LoadHistoryImageByType(m_lastDetailResponseUtf8, prefix + "crop"));
	DisplayHistoryImage(IDC_HISTORY_NORMAL_ROI_MAP, LoadHistoryImageByType(m_lastDetailResponseUtf8, prefix + "normal_roi"));
	DisplayHistoryImage(IDC_HISTORY_HISTOGRAM_MAP, LoadHistoryImageByType(m_lastDetailResponseUtf8, prefix + "histogram"));
	DisplayHistoryImage(IDC_HISTORY_PROFILE_X_MAP, LoadHistoryImageByType(m_lastDetailResponseUtf8, prefix + "x_profile"));
	DisplayHistoryImage(IDC_HISTORY_PROFILE_Y_MAP, LoadHistoryImageByType(m_lastDetailResponseUtf8, prefix + "y_profile"));
}

void CHistoryView::RefreshHistory()
{
	if (!::IsWindow(m_historyList.GetSafeHwnd()))
	{
		return;
	}

	m_isRefreshing = true;
	m_historyList.DeleteAllItems();
	m_detailList.DeleteAllItems();
	ClearDetailImages();
	CWnd* pDetail = GetDlgItem(IDC_HISTORY_DETAIL_TEXT);
	if (pDetail != nullptr)
	{
		pDetail->SetWindowText(_T(""));
	}

	CString response;
	CString error;
	if (!HttpGetText(CString(kHistoryApiUrl), response, error))
	{
		SetStatusText(error);
		m_isRefreshing = false;
		return;
	}

	const string responseUtf8 = CStringToUtf8(response);
	const vector<string> rows = ExtractJsonObjects(responseUtf8, "rows");
	for (const string& rowJson : rows)
	{
		const int runId = ExtractJsonInt(rowJson, "run_id");
		CString runText;
		runText.Format(_T("%d"), runId);
		const int row = m_historyList.InsertItem(m_historyList.GetItemCount(), runText);
		m_historyList.SetItemText(row, 1, Utf8ToCString(ExtractJsonValue(rowJson, "board_name")));
		m_historyList.SetItemText(row, 2, Utf8ToCString(ExtractJsonValue(rowJson, "result_status")));
		m_historyList.SetItemText(row, 3, Utf8ToCString(ExtractJsonValue(rowJson, "inspected_at")));
		m_historyList.SetItemData(row, static_cast<DWORD_PTR>(runId));
	}

	CString status;
	status.Format(_T("이력 %d건을 불러왔습니다."), static_cast<int>(rows.size()));
	SetStatusText(status);
	m_isRefreshing = false;
}

void CHistoryView::LoadDetail(int runId)
{
	if (runId <= 0)
	{
		return;
	}

	CString url;
	url.Format(_T("%s/%d"), kHistoryApiUrl, runId);

	CString response;
	CString error;
	if (!HttpGetText(url, response, error))
	{
		SetStatusText(error);
		return;
	}

	m_detailList.DeleteAllItems();
	const string responseUtf8 = CStringToUtf8(response);
	m_lastDetailResponseUtf8 = responseUtf8;

	CWnd* pDetail = GetDlgItem(IDC_HISTORY_DETAIL_TEXT);
	if (pDetail != nullptr)
	{
		CString summary;
		summary.Format(_T("Run %d DB 저장 결과 - 표 행을 선택하면 해당 ROI 사진/그래프를 표시합니다."), runId);
		pDetail->SetWindowText(summary);
	}

	DisplayHistoryImage(IDC_HISTORY_FINAL_DEPTH_MAP, LoadHistoryImageByType(responseUtf8, "final_depth_map"));

	vector<string> roiRows = ExtractJsonObjects(responseUtf8, "summary_rows");
	if (roiRows.empty())
	{
		roiRows = ExtractJsonObjects(responseUtf8, "roi_results");
	}

	int firstLogicalRoiIndex = 0;
	for (const string& roiJson : roiRows)
	{
		int logicalRoiIndex = ExtractJsonInt(roiJson, "logical_roi_index");
		if (logicalRoiIndex <= 0)
		{
			logicalRoiIndex = m_detailList.GetItemCount() + 1;
		}
		if (firstLogicalRoiIndex <= 0)
		{
			firstLogicalRoiIndex = logicalRoiIndex;
		}

		const CString defectStatus = Utf8ToCString(ExtractJsonValue(roiJson, "defect_status"));
		const int row = m_detailList.InsertItem(
			m_detailList.GetItemCount(),
			defectStatus.IsEmpty() ? _T("-") : defectStatus);
		m_detailList.SetItemText(row, 1, Utf8ToCString(ExtractJsonValue(roiJson, "part_name")));
		m_detailList.SetItemText(row, 2, FormatHistoryMm(ExtractJsonDouble(roiJson, "baseline_height_mm")));
		m_detailList.SetItemText(row, 3, FormatHistoryMm(ExtractJsonDouble(roiJson, "avg_height_mm")));
		m_detailList.SetItemText(row, 4, FormatHistoryMm(ExtractJsonDouble(roiJson, "difference_mm")));
		m_detailList.SetItemText(row, 5, FormatHistoryMm(ExtractJsonDouble(roiJson, "max_height_mm")));
		m_detailList.SetItemText(row, 6, FormatHistoryNumber(ExtractJsonDouble(roiJson, "std_height_mm")));
		m_detailList.SetItemText(row, 7, Utf8ToCString(ExtractJsonValue(roiJson, "decision_reason")));
		m_detailList.SetItemData(row, static_cast<DWORD_PTR>(logicalRoiIndex));
	}

	if (firstLogicalRoiIndex > 0)
	{
		DisplayHistoryRoiImages(firstLogicalRoiIndex);
		m_detailList.SetItemState(0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
	}
	else
	{
		DisplayHistoryRoiImages(0);
	}

	CString status;
	status.Format(_T("Run %d 상세 내역을 불러왔습니다."), runId);
	SetStatusText(status);
}

void CHistoryView::OnBnClickedHistoryRefresh()
{
	RefreshHistory();
}

void CHistoryView::OnLvnItemchangedHistoryList(NMHDR* pNMHDR, LRESULT* pResult)
{
	if (pResult != nullptr)
	{
		*pResult = 0;
	}

	if (m_isRefreshing)
	{
		return;
	}

	const LPNMLISTVIEW pListView = reinterpret_cast<LPNMLISTVIEW>(pNMHDR);
	if (pListView == nullptr || pListView->iItem < 0)
	{
		return;
	}

	if ((pListView->uChanged & LVIF_STATE) != 0 &&
		(pListView->uNewState & LVIS_SELECTED) != 0)
	{
		const int runId = static_cast<int>(m_historyList.GetItemData(pListView->iItem));
		LoadDetail(runId);
	}
}

void CHistoryView::OnLvnItemchangedHistoryDetailList(NMHDR* pNMHDR, LRESULT* pResult)
{
	if (pResult != nullptr)
	{
		*pResult = 0;
	}

	const LPNMLISTVIEW pListView = reinterpret_cast<LPNMLISTVIEW>(pNMHDR);
	if (pListView == nullptr || pListView->iItem < 0)
	{
		return;
	}

	if ((pListView->uChanged & LVIF_STATE) != 0 &&
		(pListView->uNewState & LVIS_SELECTED) != 0)
	{
		const int logicalRoiIndex = static_cast<int>(m_detailList.GetItemData(pListView->iItem));
		DisplayHistoryRoiImages(logicalRoiIndex);
	}
}

void CHistoryView::OnSize(UINT nType, int cx, int cy)
{
	CDialogEx::OnSize(nType, cx, cy);

	m_contentHeight = CalculateContentHeight();
	UpdateVerticalScrollBar();
	RedrawStoredFrames();
}

bool CHistoryView::HandleMouseWheel(UINT nFlags, short zDelta, CPoint screenPoint)
{
	const int wheelStep = 48;
	const int direction = (zDelta > 0) ? -1 : 1;
	ScrollDialogTo(m_scrollPosY + direction * wheelStep);
	return true;
}

int CHistoryView::CalculateContentHeight() const
{
	int maxBottom = 0;

	for (CWnd* pChild = const_cast<CHistoryView*>(this)->GetWindow(GW_CHILD);
		pChild != nullptr;
		pChild = pChild->GetNextWindow())
	{
		if ((pChild->GetStyle() & WS_VISIBLE) == 0)
		{
			continue;
		}

		CRect childRect;
		pChild->GetWindowRect(&childRect);
		const_cast<CHistoryView*>(this)->ScreenToClient(&childRect);
		maxBottom = max(maxBottom, static_cast<int>(childRect.bottom) + m_scrollPosY);
	}

	CRect clientRect;
	const_cast<CHistoryView*>(this)->GetClientRect(&clientRect);
	const int naturalContentHeight = maxBottom + 16;
	if (clientRect.Height() <= 0)
	{
		return naturalContentHeight;
	}

	return max(naturalContentHeight, clientRect.Height() + kTabPersistentScrollPixels);
}

void CHistoryView::ScrollDialogTo(int newScrollPos)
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
	RedrawStoredFrames();

	SCROLLINFO scrollInfo = {};
	scrollInfo.cbSize = sizeof(scrollInfo);
	scrollInfo.fMask = SIF_POS;
	scrollInfo.nPos = m_scrollPosY;
	SetScrollInfo(SB_VERT, &scrollInfo, TRUE);
}

void CHistoryView::UpdateVerticalScrollBar()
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

void CHistoryView::OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar)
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

BOOL CHistoryView::OnMouseWheel(UINT nFlags, short zDelta, CPoint pt)
{
	return HandleMouseWheel(nFlags, zDelta, pt) ? TRUE : CDialogEx::OnMouseWheel(nFlags, zDelta, pt);
}

void CHistoryView::OnShowWindow(BOOL bShow, UINT nStatus)
{
	CDialogEx::OnShowWindow(bShow, nStatus);
	if (bShow)
	{
		m_contentHeight = CalculateContentHeight();
		UpdateVerticalScrollBar();
		RedrawStoredFrames();
	}
}

void CHistoryView::RedrawStoredFrames()
{
	m_finalDepthMap.SetFrame(m_lastFinalDepthFrame);
	m_boardRoiMap.SetFrame(m_lastBoardRoiFrame);
	m_roiCropMap.SetFrame(m_lastRoiCropFrame);
	m_normalRoiMap.SetFrame(m_lastNormalRoiFrame);
	m_histogramMap.SetFrame(m_lastHistogramFrame);
	m_profileXMap.SetFrame(m_lastProfileXFrame);
	m_profileYMap.SetFrame(m_lastProfileYFrame);
}
