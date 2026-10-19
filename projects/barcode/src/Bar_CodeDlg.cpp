
#include "pch.h"
#include "framework.h"
#include "Bar_Code.h"
#include "Bar_CodeDlg.h"
#include "afxdialogex.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>

using namespace std;
using namespace cv;

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace
{
const char* kUpcaLCode[10] =
{
	"0001101", "0011001", "0010011", "0111101", "0100011",
	"0110001", "0101111", "0111011", "0110111", "0001011"
};

const char* kUpcaRCode[10] =
{
	"1110010", "1100110", "1101100", "1000010", "1011100",
	"1001110", "1010000", "1000100", "1001000", "1110100"
};

// CString을 숫자 해독용 ASCII 문자열로 변환
string CStringToAscii(const CString& text)
{
	CStringA ansi(text);
	return string(ansi.GetString());
}

// ASCII 문자열을 화면 표시용 CString으로 변환
CString AsciiToCString(const string& text)
{
	return CString(text.c_str());
}

// 11자리 UPC-A 본문으로 체크 디지트를 계산
int CalculateUpcaCheckDigitAscii(const string& digits11)
{
	int oddSum = 0;
	int evenSum = 0;

	for (int i = 0; i < 11; ++i)
	{
		const int value = digits11[i] - '0';
		if ((i % 2) == 0)
		{
			oddSum += value;
		}
		else
		{
			evenSum += value;
		}
	}

	const int total = (oddSum * 3) + evenSum;
	return (10 - (total % 10)) % 10;
}

// 열 프로파일을 부드럽게 만들어 스캔 잡음을 줄인다
void SmoothProfile(vector<double>& profile, int radius)
{
	if (profile.empty() || radius <= 0)
	{
		return;
	}

	vector<double> smoothed(profile.size(), 0.0);
	for (size_t i = 0; i < profile.size(); ++i)
	{
		double sum = 0.0;
		int count = 0;
		const int begin = max<int>(0, static_cast<int>(i) - radius);
		const int end = min<int>(static_cast<int>(profile.size()) - 1, static_cast<int>(i) + radius);

		for (int j = begin; j <= end; ++j)
		{
			sum += profile[j];
			++count;
		}

		smoothed[i] = (count > 0) ? (sum / static_cast<double>(count)) : profile[i];
	}

	profile.swap(smoothed);
}

// 여러 후보 값에서 중앙값을 계산
double Median(vector<double> values)
{
	if (values.empty())
	{
		return 0.0;
	}

	sort(values.begin(), values.end());
	return values[values.size() / 2];
}

// 세로 막대가 반복되는 영역을 강조해 바코드 후보 위치를 찾음
Mat CreateLocalizationMaskFromGradient(const Mat& bgr)
{
	Mat gray;
	cvtColor(bgr, gray, COLOR_BGR2GRAY);

	// 바코드는 세로 막대가 반복되므로 X축 방향 미분 전에 약하게 블러링
	GaussianBlur(gray, gray, Size(3, 3), 0.0);

	Mat gradX32f;
	Scharr(gray, gradX32f, CV_32F, 1, 0);

	Mat absGradX;
	convertScaleAbs(gradX32f, absGradX);
	blur(absGradX, absGradX, Size(9, 3));

	Mat mask;
	threshold(absGradX, mask, 0, 255, THRESH_BINARY | THRESH_OTSU);

	// 가로로 긴 구조 요소로 끊긴 세로 막대 묶음을 하나의 후보 영역으로 연결
	Mat closeKernel = getStructuringElement(MORPH_RECT, Size(31, 9));
	morphologyEx(mask, mask, MORPH_CLOSE, closeKernel);
	erode(mask, mask, Mat(), Point(-1, -1), 1);
	dilate(mask, mask, Mat(), Point(-1, -1), 2);

	return mask;
}

// 후보 마스크에서 가장 바코드에 가까운 회전 사각형을 선택
bool FindBestBarcodeRect(const Mat& candidateMask, RotatedRect& bestRect)
{
	vector<vector<Point>> contours;
	findContours(candidateMask, contours, RETR_EXTERNAL, CHAIN_APPROX_SIMPLE);

	double bestScore = 0.0;
	bool found = false;
	// 컨투어의 면적 임계값 -> 바코드에 가장 가까운 사각형 선택
	for (size_t i = 0; i < contours.size(); ++i)
	{
		const double contourAreaValue = contourArea(contours[i]);
		if (contourAreaValue < candidateMask.cols * candidateMask.rows * 0.003)
		{
			continue;
		}

		const RotatedRect rect = minAreaRect(contours[i]);
		const float longSide = max(rect.size.width, rect.size.height);
		const float shortSide = max(1.0f, min(rect.size.width, rect.size.height));
		const double aspect = longSide / shortSide;
		if (longSide < 80.0f || shortSide < 18.0f || aspect < 1.5)
		{
			continue;
		}

		const double rectArea = max(1.0, static_cast<double>(rect.size.width) * rect.size.height);
		const double fillRatio = contourAreaValue / rectArea;
		if (fillRatio < 0.15)
		{
			continue;
		}

		const double score = contourAreaValue * aspect * fillRatio;
		if (score > bestScore)
		{
			bestScore = score;
			bestRect = rect;
			found = true;
		}
	}

	return found;
}

// 투시 변환에 사용할 꼭짓점을 좌상-우상-우하-좌하로 정렬한다.
vector<Point2f> OrderQuadPoints(const Point2f points[4])
{
	vector<Point2f> ordered(4);

	double minSum = DBL_MAX;
	double maxSum = -DBL_MAX;
	double minDiff = DBL_MAX;
	double maxDiff = -DBL_MAX;

	for (int i = 0; i < 4; ++i)
	{
		const double sum = points[i].x + points[i].y;
		const double diff = points[i].x - points[i].y;

		if (sum < minSum)
		{
			minSum = sum;
			ordered[0] = points[i];
		}

		if (sum > maxSum)
		{
			maxSum = sum;
			ordered[2] = points[i];
		}

		if (diff < minDiff)
		{
			minDiff = diff;
			ordered[3] = points[i];
		}

		if (diff > maxDiff)
		{
			maxDiff = diff;
			ordered[1] = points[i];
		}
	}

	// 투시 변환은 점 순서가 좌상-우상-우하-좌하로 정확히 맞아야 좌우가 뒤집히지 않고 정상 방향으로 펴짐
	return ordered;
}

// 검출된 회전 사각형을 기준으로 바코드를 평면처럼 펼침
Mat WarpBarcodeCandidate(const Mat& src, const RotatedRect& detectedRect)
{
	RotatedRect expandedRect = detectedRect;
	expandedRect.size.width *= 1.18F;
	expandedRect.size.height *= 1.35F;
	// 검출된 사각형 4점 기준으로 변환
	Point2f rawPoints[4];
	expandedRect.points(rawPoints);
	const vector<Point2f> ordered = OrderQuadPoints(rawPoints);

	const double topWidth = norm(ordered[1] - ordered[0]);
	const double bottomWidth = norm(ordered[2] - ordered[3]);
	const double leftHeight = norm(ordered[3] - ordered[0]);
	const double rightHeight = norm(ordered[2] - ordered[1]);

	const int targetWidth = max(80, static_cast<int>(round(max(topWidth, bottomWidth))));
	const int targetHeight = max(40, static_cast<int>(round(max(leftHeight, rightHeight))));

	vector<Point2f> destination(4);
	destination[0] = Point2f(0.0F, 0.0F);
	destination[1] = Point2f(static_cast<float>(targetWidth - 1), 0.0F);
	destination[2] = Point2f(static_cast<float>(targetWidth - 1), static_cast<float>(targetHeight - 1));
	destination[3] = Point2f(0.0F, static_cast<float>(targetHeight - 1));

	Mat transform = getPerspectiveTransform(ordered, destination);
	Mat warped;
	warpPerspective(
		src,
		warped,
		transform,
		Size(targetWidth, targetHeight),
		INTER_CUBIC,
		BORDER_CONSTANT,
		Scalar(255, 255, 255));

	if (warped.rows > warped.cols)
	{
		rotate(warped, warped, ROTATE_90_CLOCKWISE);
	}

	if (warped.cols < 480)
	{
		const double scale = 480.0 / static_cast<double>(max(1, warped.cols));
		resize(warped, warped, Size(), scale, scale, INTER_CUBIC);
	}

	return warped;
}

// 영상표시용
Mat Rotate180Copy(const Mat& src)
{
	if (src.empty())
	{
		return src.clone();
	}

	Mat rotated;
	rotate(src, rotated, ROTATE_180);
	return rotated;
}

// 숫자와 가드바 꼬리처럼 짧은 요소만 분리해 방향 판정에 활용
double MeasureNonBarInkInBand(const Mat& binary, const Rect& rect)
{
	if (binary.empty() || rect.width <= 0 || rect.height <= 0)
	{
		return 0.0;
	}

	Mat band = binary(rect).clone();

	// 세로 막대는 남기고 숫자/가드바 꼬리처럼 짧은 요소만 분리해서 방향 판단에 사용
	const int kernelHeight = max(7, static_cast<int>(round(binary.rows * 0.30)));
	Mat tallBarMask;
	morphologyEx(
		band,
		tallBarMask,
		MORPH_OPEN,
		getStructuringElement(MORPH_RECT, Size(1, min(kernelHeight, band.rows))));

	Mat residual;
	subtract(band, tallBarMask, residual);
	morphologyEx(
		residual,
		residual,
		MORPH_OPEN,
		getStructuringElement(MORPH_RECT, Size(2, 2)));

	return static_cast<double>(countNonZero(residual));
}

// 위쪽과 아래쪽 중 어느 쪽이 숫자 영역인지 점수로 계산
double MeasureBarcodeEdgeScore(const Mat& binary, const Rect& rect)
{
	if (binary.empty() || rect.width <= 0 || rect.height <= 0)
	{
		return 0.0;
	}

	const double totalInk = static_cast<double>(countNonZero(binary(rect)));
	const double residualInk = MeasureNonBarInkInBand(binary, rect);

	// 숫자와 가드바 확장부가 있는 쪽의 점수를 더 높게 주기 위해 잔여 잉크를 크게 반영
	return (residualInk * 4.0) + (totalInk * 0.15);
}

// 바코드가 180도 뒤집혔는지 판정
bool ShouldRotateBarcode180(const Mat& candidate)
{
	if (candidate.empty())
	{
		return false;
	}

	Mat gray;
	if (candidate.channels() == 1)
	{
		gray = candidate.clone();
	}
	else
	{
		cvtColor(candidate, gray, COLOR_BGR2GRAY);
	}

	Mat binary;
	threshold(gray, binary, 0, 255, THRESH_BINARY_INV | THRESH_OTSU);

	// 좌우 가장자리는 배경이 섞이기 쉬워서 방향 판단에서 제외
	const int sideMargin = min(binary.cols / 8, 32);
	if ((binary.cols - (sideMargin * 2)) >= 40)
	{
		binary = binary(Rect(sideMargin, 0, binary.cols - (sideMargin * 2), binary.rows)).clone();
	}

	const int bandHeight = max(12, static_cast<int>(round(binary.rows * 0.32)));
	const Rect topRect(0, 0, binary.cols, bandHeight);
	const Rect bottomRect(0, binary.rows - bandHeight, binary.cols, bandHeight);

	const double topScore = MeasureBarcodeEdgeScore(binary, topRect);
	const double bottomScore = MeasureBarcodeEdgeScore(binary, bottomRect);

	return (topScore > (bottomScore * 1.08));
}

// 숫자가 아래로 오도록 최종 방향을 정방향
Mat NormalizeBarcodeOrientation180(const Mat& candidate)
{
	if (ShouldRotateBarcode180(candidate))
	{
		return Rotate180Copy(candidate);
	}

	return candidate.clone();
}
}


// 정보 메뉴에서 사용하는 About 대화상자 클래스이다.

class CAboutDlg : public CDialogEx
{
public:
	CAboutDlg();

#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_ABOUTBOX };
#endif

protected:
	// About 대화상자의 DDX를 처리한다.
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


// 메인 다이얼로그를 생성하고 기본 상태를 준비한다.



CBarCodeDlg::CBarCodeDlg(CWnd* pParent /*=nullptr*/)
	: CDialogEx(IDD_BAR_CODE_DIALOG, pParent)
	, m_CodeStr(L"03600029145")
	, m_GroupText(L"")
	, m_bCameraRunning(false)
{
	m_hIcon = AfxGetApp()->LoadIcon(IDR_MAINFRAME);
}

// 컨트롤과 멤버 변수를 MFC DDX로 연결한다.
void CBarCodeDlg::DoDataExchange(CDataExchange* pDX)
{
	CDialogEx::DoDataExchange(pDX);
	DDX_Text(pDX, IDC_EDCODE, m_CodeStr);
	DDX_Control(pDX, IDC_CBLIST, m_CbList);
	DDX_Text(pDX, IDC_CODE, m_Code);
	DDX_Text(pDX, IDC_SCANBITS, m_ScanBits);
	DDX_Text(pDX, IDC_DECODED, m_DecodedText);
	DDX_Text(pDX, IDC_GROUPTEXT, m_GroupText);
	DDX_Control(pDX, IDC_VIEW, m_View);
	DDX_Control(pDX, IDC_VIEW_CAMERA, m_ViewCamera);
	DDX_Control(pDX, IDC_VIEW_WARPED, m_ViewWarped);
	DDX_Control(pDX, IDC_VIEW_SCANNED, m_ViewScanned);
	DDX_Control(pDX, IDC_VIEW_BINARY, m_ViewBinary);
	DDX_Control(pDX, IDC_VIEW_HOUGH, m_ViewHough);
	DDX_Control(pDX, IDC_VIEW_ROTATED, m_ViewRotated);
	DDX_Control(pDX, IDC_VIEW_SCANCODE, m_ViewScanCode);
	DDX_Control(pDX, IDC_VIEW_RESULT, m_ViewResult);
}

BEGIN_MESSAGE_MAP(CBarCodeDlg, CDialogEx)
	ON_WM_SYSCOMMAND()
	ON_WM_PAINT()
	ON_WM_QUERYDRAGICON()
	ON_BN_CLICKED(IDC_BTN_GENERATE, &CBarCodeDlg::OnBnClickedBtnGenerate)
	ON_BN_CLICKED(IDC_BTN_START, &CBarCodeDlg::OnBnClickedBtnStart)
	ON_BN_CLICKED(IDC_BTN_CAPTURE, &CBarCodeDlg::OnBnClickedBtnCapture)
	ON_BN_CLICKED(IDC_BTN_SAVE, &CBarCodeDlg::OnBnClickedBtnSave)
	ON_BN_CLICKED(IDC_BTN_STOP, &CBarCodeDlg::OnBnClickedBtnStop)
	ON_WM_TIMER()
	ON_WM_DESTROY()
END_MESSAGE_MAP()


// 다이얼로그의 초기 화면과 기본 안내 상태를 설정한다.
BOOL CBarCodeDlg::OnInitDialog()
{
	CDialogEx::OnInitDialog();

	// 시스템 메뉴에 About 항목을 추가한다.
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

	// 큰 아이콘과 작은 아이콘을 모두 등록한다.
	SetIcon(m_hIcon, TRUE);
	SetIcon(m_hIcon, FALSE);

	InitializeBarcodeTypeCombo();
	m_ScanBits.Empty();
	m_DecodedText.Empty();
	m_GroupText.Empty();
	UpdateData(FALSE);

	OnBnClickedBtnGenerate();

	// 첫 포커스를 직접 지정하지 않으므로 TRUE를 반환한다.
	return TRUE;
}

// 시스템 메뉴에서 정보 대화상자를 열 때 호출된다.
void CBarCodeDlg::OnSysCommand(UINT nID, LPARAM lParam)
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

// 최소화 상태일 때 아이콘을 직접 그린다.
void CBarCodeDlg::OnPaint()
{
	if (IsIconic())
	{
		CPaintDC dc(this);

		SendMessage(WM_ICONERASEBKGND, reinterpret_cast<WPARAM>(dc.GetSafeHdc()), 0);

		// 아이콘을 클라이언트 영역의 가운데에 맞춘다.
		int cxIcon = GetSystemMetrics(SM_CXICON);
		int cyIcon = GetSystemMetrics(SM_CYICON);
		CRect rect;
		GetClientRect(&rect);
		int x = (rect.Width() - cxIcon + 1) / 2;
		int y = (rect.Height() - cyIcon + 1) / 2;

		// 실제 아이콘을 그린다.
		dc.DrawIcon(x, y, m_hIcon);
	}
	else
	{
		CDialogEx::OnPaint();
	}
}

// 최소화 상태에서 사용할 커서를 돌려준다.
HCURSOR CBarCodeDlg::OnQueryDragIcon()
{
	return static_cast<HCURSOR>(m_hIcon);
}

// 콤보박스에 지원할 바코드 종류 목록을 채운다.
void CBarCodeDlg::InitializeBarcodeTypeCombo()
{
	m_CbList.ResetContent();
	m_CbList.AddString(L"EAN-13");
	m_CbList.AddString(L"ISBN");
	m_CbList.AddString(L"UPC-A");
	m_CbList.SetCurSel(2);
}

void CBarCodeDlg::ShowOnPic(const Mat& image, CStatic& pic)
{
	if (image.empty())
	{
		return;
	}

	CRect rc;
	pic.GetClientRect(&rc);

	const int targetWidth = rc.Width();
	const int targetHeight = rc.Height();
	if (targetWidth <= 0 || targetHeight <= 0)
	{
		return;
	}

	Mat bgr;
	if (image.channels() == 1)
	{
		cvtColor(image, bgr, COLOR_GRAY2BGR);
	}
	else if (image.channels() == 4)
	{
		cvtColor(image, bgr, COLOR_BGRA2BGR);
	}
	else
	{
		bgr = image;
	}

	const double scaleX = targetWidth / static_cast<double>(bgr.cols);
	const double scaleY = targetHeight / static_cast<double>(bgr.rows);
	double scale = min(scaleX, scaleY);
	if (scale <= 0.0)
	{
		scale = 1.0;
	}

	Mat resized;
	resize(bgr, resized, Size(), scale, scale, INTER_AREA);

	Mat bgra;
	cvtColor(resized, bgra, COLOR_BGR2BGRA);

	CDC* pDC = pic.GetDC();
	if (pDC == nullptr)
	{
		return;
	}

	pDC->FillSolidRect(0, 0, targetWidth, targetHeight, RGB(255, 255, 255));

	const int offsetX = (targetWidth - bgra.cols) / 2;
	const int offsetY = (targetHeight - bgra.rows) / 2;

	BITMAPINFO bmi = { { sizeof(BITMAPINFOHEADER), bgra.cols, -bgra.rows, 1, 32, BI_RGB, 0, 0, 0, 0, 0 }, {0} };
	::StretchDIBits(
		pDC->GetSafeHdc(),
		offsetX, offsetY, bgra.cols, bgra.rows,
		0, 0, bgra.cols, bgra.rows,
		bgra.data, &bmi, DIB_RGB_COLORS, SRCCOPY);

	pic.ReleaseDC(pDC);
}


// 아직 결과가 없을 때 안쪽 영역을 빈 흰 화면으로 초기화
void CBarCodeDlg::DrawPlaceholder(CStatic& pic, const CString& title, const CString& message)
{
	UNREFERENCED_PARAMETER(title);
	UNREFERENCED_PARAMETER(message);

	Mat canvas(240, 360, CV_8UC3, Scalar(250, 250, 250));
	rectangle(canvas, Rect(0, 0, canvas.cols - 1, canvas.rows - 1), Scalar(190, 190, 190), 1);
	ShowOnPic(canvas, pic);
}

// 생성한 바코드 이미지를 저장할 폴더 경로
CString CBarCodeDlg::BuildBarcodeSaveFolder() const
{
	wchar_t modulePath[MAX_PATH] = { 0 };
	::GetModuleFileNameW(nullptr, modulePath, MAX_PATH);

	CString folderPath(modulePath);
	const int slashIndex = folderPath.ReverseFind(L'\\');
	if (slashIndex >= 0)
	{
		folderPath = folderPath.Left(slashIndex);
	}

	folderPath += L"\\barcodes";
	::CreateDirectoryW(folderPath, nullptr);
	return folderPath;
}

// OpenCV Mat을 BMP 파일로 인코딩해 저장
bool CBarCodeDlg::SaveMatAsBmp(const CString& filePath, const Mat& image) const
{
	if (image.empty())
	{
		return false;
	}

	Mat saveImage;
	if (image.depth() == CV_8U)
	{
		saveImage = image;
	}
	else
	{
		image.convertTo(saveImage, CV_8U);
	}

	vector<uchar> encoded;
	if (!imencode(".bmp", saveImage, encoded))
	{
		return false;
	}

	FILE* file = nullptr;
	if (_wfopen_s(&file, static_cast<LPCWSTR>(filePath), L"wb") != 0 || file == nullptr)
	{
		return false;
	}

	const size_t written = fwrite(encoded.data(), 1, encoded.size(), file);
	fclose(file);
	return (written == encoded.size());
}

// 현재 선택된 바코드 종류가 UPC-A인지 확인
bool CBarCodeDlg::IsUpcaSelected() const
{
	return (m_CbList.GetCurSel() == 2);
}

// 입력 문자열을 12자리 UPC-A 형식으로 정규화
bool CBarCodeDlg::NormalizeUpcaInput(const CString& source, CString& digits12) const
{
	CString digitsOnly;
	//숫자와 문자열 구분
	for (int i = 0; i < source.GetLength(); ++i)
	{
		const wchar_t ch = source[i];
		if (ch >= L'0' && ch <= L'9')
		{
			digitsOnly.AppendChar(ch);
		}
		else if (ch == L' ' || ch == L'-')
		{
			continue;
		}
		else
		{
			return false;
		}
	}
	//11자리면 체크디지트 계산
	if (digitsOnly.GetLength() == 11)
	{
		const int checkDigit = CalculateUpcaCheckDigit(digitsOnly);
		digits12 = digitsOnly;
		digits12.AppendChar(static_cast<wchar_t>(L'0' + checkDigit));
		return true;
	}

	if (digitsOnly.GetLength() == 12)
	{
		const int expected = CalculateUpcaCheckDigit(digitsOnly.Left(11));
		const int actual = digitsOnly[11] - L'0';
		if (expected != actual)
		{
			return false;
		}

		digits12 = digitsOnly;
		return true;
	}

	return false;
}

// CString 형태의 11자리 UPC-A 본문으로 체크 디지트를 계산
int CBarCodeDlg::CalculateUpcaCheckDigit(const CString& digits11) const
{
	return CalculateUpcaCheckDigitAscii(CStringToAscii(digits11));
}

// 12자리 UPC-A 숫자를 95비트 바 패턴 문자열로 변환
CString CBarCodeDlg::BuildUpcaBitPattern(const CString& digits12) const
{
	string pattern = "101";
	const string digits = CStringToAscii(digits12);

	for (int i = 0; i < 6; ++i)
	{
		pattern += kUpcaLCode[digits[i] - '0'];
	}

	pattern += "01010";

	for (int i = 6; i < 12; ++i)
	{
		pattern += kUpcaRCode[digits[i] - '0'];
	}

	pattern += "101";
	return AsciiToCString(pattern);
}

// 12자리 숫자를 화면 표시용 간격이 있는 문자열로
CString CBarCodeDlg::FormatDigitsForDisplay(const CString& digits12) const
{
	if (digits12.GetLength() != 12)
	{
		return digits12;
	}

	CString formatted;
	formatted.Format(L"%c  %s  %s  %c",
		digits12[0],
		static_cast<LPCWSTR>(digits12.Mid(1, 5)),
		static_cast<LPCWSTR>(digits12.Mid(6, 5)),
		digits12[11]);
	return formatted;
}

void CBarCodeDlg::DrawBarcode(const CString& digits12, const CString& bitPattern)
{
	if (bitPattern.IsEmpty())
	{
		DrawPlaceholder(m_View, L"바코드 없음", L"생성된 코드가 없습니다.");
		return;
	}

	const Mat canvas = RenderBarcodeImage(digits12, bitPattern);
	ShowOnPic(canvas, m_View);
}

// 저장용/결과용 UPC-A 바코드 이미지를 렌더링
Mat CBarCodeDlg::RenderBarcodeImage(const CString& digits12, const CString& bitPattern) const
{
	if (bitPattern.IsEmpty() || digits12.GetLength() != 12)
	{
		return Mat();
	}

	const int moduleCount = bitPattern.GetLength();
	const int moduleWidth = 4;
	const int quietZoneModules = 11;
	const int quietZoneWidth = quietZoneModules * moduleWidth;
	const int totalBarcodeAreaWidth = (moduleCount * moduleWidth) + (quietZoneWidth * 2);
	const int outerMarginX = 180;
	const int outerMarginTop = 90;
	const int outerMarginBottom = 70;
	const int imageWidth = totalBarcodeAreaWidth + (outerMarginX * 2);
	const int normalHeight = 168;
	const int guardHeight = 198;
	const int textGap = -20;
	const int imageHeight = outerMarginTop + guardHeight + textGap + 42 + outerMarginBottom;
	const int leftMargin = outerMarginX;
	const int barcodeStartX = leftMargin + quietZoneWidth;
	const int topMargin = outerMarginTop;
	const int textBaselineY = topMargin + guardHeight + textGap + 18;
	const int fontFace = FONT_HERSHEY_SIMPLEX;
	const double fontScale = 1;
	const int textThickness = 2;

	// UPC-A는 총 95모듈(시작 3 + 왼쪽 42 + 중앙 5 + 오른쪽 42 + 끝 3)로 구성
	Mat canvas(imageHeight, imageWidth, CV_8UC3, Scalar(255, 255, 255));

	for (int i = 0; i < moduleCount; ++i)
	{
		if (bitPattern[i] != L'1')
		{
			continue;
		}

		const bool isGuardBar = (i < 3) || (i >= 45 && i < 50) || (i >= 92);
		const int barHeight = isGuardBar ? guardHeight : normalHeight;
		const int x = barcodeStartX + (i * moduleWidth);
		rectangle(canvas, Rect(x, topMargin, moduleWidth, barHeight), Scalar(0, 0, 0), FILLED);
	}

	auto DrawCenteredDigit = [&](wchar_t digit, double centerX)
	{
		CString digitText;
		digitText.AppendChar(digit);

		int baseline = 0;
		const string asciiDigit = CStringToAscii(digitText);
		const Size textSize = getTextSize(asciiDigit, fontFace, fontScale, textThickness, &baseline);
		const int drawX = static_cast<int>(round(centerX - (textSize.width * 0.5)));

		putText(
			canvas,
			asciiDigit,
			Point(drawX, textBaselineY),
			fontFace,
			fontScale,
			Scalar(20, 20, 20),
			textThickness,
			LINE_AA);
	};

	DrawCenteredDigit(digits12[0], leftMargin + (quietZoneWidth * 0.5));

	for (int i = 0; i < 5; ++i)
	{
		const double centerModule = 13.5 + (i * 7.0);
		DrawCenteredDigit(digits12[i + 1], barcodeStartX + (centerModule * moduleWidth));
	}

	for (int i = 0; i < 5; ++i)
	{
		const double centerModule = 53.5 + (i * 7.0);
		DrawCenteredDigit(digits12[i + 6], barcodeStartX + (centerModule * moduleWidth));
	}

	DrawCenteredDigit(digits12[11], barcodeStartX + (moduleCount * moduleWidth) + (quietZoneWidth * 0.5));
	return canvas;
}

// 카메라 제어 함수
// 웹캠
bool CBarCodeDlg::StartWebcam()
{
	if (m_bCameraRunning)
	{
		return true;
	}

	/* 바슬러 카메라로 할때 이거 쓰기
	if (!m_Basler.Open()) return false;
	m_Basler.StartGrabbing();
	*/

	if (!m_Webcam.open(0, CAP_DSHOW))
	{
		if (!m_Webcam.open(0))
		{
			return false;
		}
	}

	m_Webcam.set(CAP_PROP_FRAME_WIDTH, 1280);
	m_Webcam.set(CAP_PROP_FRAME_HEIGHT, 720);

	SetTimer(kCameraTimerId, kCameraTimerIntervalMs, nullptr);
	m_bCameraRunning = true;
	return true;
}

// 웹캠 정지
void CBarCodeDlg::StopWebcam()
{
	if (m_bCameraRunning)
	{
		KillTimer(kCameraTimerId);
	}

	m_bCameraRunning = false;

	if (m_Webcam.isOpened())
	{
		m_Webcam.release();
	}

	m_LastFrame.release();
	m_LastCapturedFrame.release();
	m_LastWarpedImage.release();
	m_LastScannedImage.release();
	m_LastBinaryImage.release();
}

// 웹캠에서 프레임 한 장을 읽고 마지막 프레임 버퍼에 보관
bool CBarCodeDlg::GrabWebcamFrame(Mat& frame)
{
	if (!m_Webcam.isOpened())
	{
		return false;
	}

	if (!m_Webcam.read(frame) || frame.empty())
	{
		return false;
	}

	m_LastFrame = frame.clone();
	return true;
}

// 영상 처리와 UPC-A 해독 함수

// 그레이 영상에 전처리와 이진화를 적용해 바코드 마스크
Mat CBarCodeDlg::CreateBinaryMask(const Mat& bgr, bool useAdaptiveThreshold) const
{
	Mat gray;

	cvtColor(bgr, gray, COLOR_BGR2GRAY);


	Mat denoised;

	// Median 필터로 작은 잡음과 점상 반사 노이즈 제거
	medianBlur(gray, denoised, 3);


	Mat binary;

	if (useAdaptiveThreshold)
	{
		// daptive Threshold는 조명이 고르지 않을 때 국소 영역 기준으로
		// 임계값을 잡아 주기 때문에 그림자나 밝기 변화가 있는 영상에 유리
		adaptiveThreshold(
			denoised,
			binary,
			255,
			ADAPTIVE_THRESH_GAUSSIAN_C,
			THRESH_BINARY_INV,
			31,
			7);
	}
	else
	{
		// TopHat + Otsu 조합
		// 반전 영상에서 TopHat으로 어두운 바 막대 대비를 키우고
		// Otsu로 전역 임계값을 자동 결정해 이진화
		// 조명이 비교적 안정적일 때
		Mat inverted;
		bitwise_not(denoised, inverted);

		Mat topHat;
		// 입력영상에서 침식, 팽창을 뺌
		//작고 밝은 성분만 남음
		Mat topHatKernel = getStructuringElement(MORPH_RECT, Size(15, 15));
		morphologyEx(inverted, topHat, MORPH_TOPHAT, topHatKernel);

		threshold(topHat, binary, 0, 255, THRESH_BINARY | THRESH_OTSU);
	}

	// 세로 막대 구조를 살리면서 자잘한 노이즈를 정리한다.
	// 세로 방향 Open은 작은 점 노이즈를 제거하고,
	// 가로 방향 Close는 끊긴 막대 부분을 이어 주어 바코드 형태를 더 분명하게 만든다.
	// open=흰 점 잡음, close=검은 구멍 매우기
	Mat openKernel = getStructuringElement(MORPH_RECT, Size(1, 3));
	morphologyEx(binary, binary, MORPH_OPEN, openKernel);

	Mat closeKernel = getStructuringElement(MORPH_RECT, Size(3, 1));
	morphologyEx(binary, binary, MORPH_CLOSE, closeKernel);

	return binary;
}

// 이진 영상의 세로 직선 분포로 보정 회전 각도를 추정
bool CBarCodeDlg::EstimateBarcodeAngle(const Mat& binaryMask, double& correctionAngle) const
{
	correctionAngle = 0.0;

	Mat edges;
	Canny(binaryMask, edges, 50, 150);

	// 허프 변환 전에 Canny로 에지를 추출해 직선 후보

	vector<Vec4i> lines;
	HoughLinesP(edges, lines, 1.0, CV_PI / 180.0, 35, binaryMask.rows * 0.18, 10.0);

	vector<double> correctionCandidates;
	for (size_t i = 0; i < lines.size(); ++i)
	{
		const Vec4i& detectedLine = lines[i];
		const double dx = static_cast<double>(detectedLine[2] - detectedLine[0]);
		const double dy = static_cast<double>(detectedLine[3] - detectedLine[1]);
		const double length = sqrt((dx * dx) + (dy * dy));

		if (length < min(binaryMask.cols, binaryMask.rows) * 0.15)
		{
			continue;
		}

		// atan2로 각 직선의 기울기를 구한 뒤, 세로에 가까운 선만 회전 보정 후보로 사용
		// 바코드 숫자 글자선이나 짧은 잡선이 각도 계산을 흔들지 않도록 길이와 각도로 한 번 걸러냄
		double angle = atan2(dy, dx) * 180.0 / CV_PI;
		if (angle < 0.0)
		{
			angle += 180.0;
		}

		if (angle < 45.0 || angle > 135.0)
		{
			continue;
		}

		// 세로 직선의 목표 각도는 90도이므로, 90 - 현재각도를 보정 각도로 저장
		correctionCandidates.push_back(90.0 - angle);
	}

	if (correctionCandidates.empty())
	{
		return false;
	}

	correctionAngle = Median(correctionCandidates);
	return true;
}

// 에지 영상과 허프 직선 시각화 영상을 동시에 만듬
bool CBarCodeDlg::BuildHoughStage(const Mat& binaryMask, const Mat& baseImage, Mat& edgeView, Mat& houghView, double& correctionAngle) const
{
	correctionAngle = 0.0;
	edgeView.release();
	houghView.release();

	if (binaryMask.empty())
	{
		return false;
	}

	Mat edges;
	Canny(binaryMask, edges, 50, 150);
	cvtColor(edges, edgeView, COLOR_GRAY2BGR);

	if (baseImage.channels() == 1)
	{
		cvtColor(baseImage, houghView, COLOR_GRAY2BGR);
	}
	else
	{
		houghView = baseImage.clone();
	}

	vector<Vec4i> lines;
	// (x1,y1,x2,y2)형식 저장, 최소 선 길이, 끊킴 길이
	HoughLinesP(edges, lines, 1.0, CV_PI / 180.0, 35, binaryMask.rows * 0.18, 10.0);

	vector<double> correctionCandidates;
	for (size_t i = 0; i < lines.size(); ++i)
	{
		const Vec4i& detectedLine = lines[i];
		// dx = x2-x1 선 길이 계산
		const double dx = static_cast<double>(detectedLine[2] - detectedLine[0]);
		const double dy = static_cast<double>(detectedLine[3] - detectedLine[1]);
		const double length = sqrt((dx * dx) + (dy * dy));
		if (length < min(binaryMask.cols, binaryMask.rows) * 0.15)
		{
			continue;
		}
		// 직선 각도를 세로 기준(90도)에 맞추기 위한 보정 각도로 변환
		// 여러 후보의 중앙값을 최종 회전 각도로 사용
		double angle = atan2(dy, dx) * 180.0 / CV_PI;
		if (angle < 0.0)
		{
			angle += 180.0;
		}

		if (angle < 45.0 || angle > 135.0)
		{
			continue;
		}

		// 이 값이 Affine 회전 보정 각도
		correctionCandidates.push_back(90.0 - angle);
		// 허프 변환으로 검출한 직선을 단계 화면에 겹쳐 그린다.
		line(houghView, Point(detectedLine[0], detectedLine[1]), Point(detectedLine[2], detectedLine[3]), Scalar(0, 0, 255), 2, LINE_AA);
	}

	if (correctionCandidates.empty())
	{
		return false;
	}

	correctionAngle = Median(correctionCandidates);
	return true;
}

// 원본이 잘리지 않도록 확장 캔버스 기준으로 회전
Mat CBarCodeDlg::RotateKeepAll(const Mat& src, double angle, int borderValue) const
{
	if (src.empty() || abs(angle) < 0.01)
	{
		return src.clone();
	}

	const Point2f center(src.cols / 2.0F, src.rows / 2.0F);
	Mat rotationMatrix = getRotationMatrix2D(center, angle, 1.0);
	const Rect boundingBox = RotatedRect(Point2f(), src.size(), static_cast<float>(angle)).boundingRect();

	// Affine 회전
	// 단순 warpAffine만 쓰면 모서리가 잘릴 수 있어서, 먼저 회전 후의 bounding box를 계산한 뒤
	// 회전 행렬의 평행이동 성분을 보정해 전체 바코드가 화면 안에 남도록 만듬

	rotationMatrix.at<double>(0, 2) += (boundingBox.width / 2.0) - center.x;
	rotationMatrix.at<double>(1, 2) += (boundingBox.height / 2.0) - center.y;

	Mat rotated;
	warpAffine(
		src,
		rotated,
		rotationMatrix,
		boundingBox.size(),
		INTER_NEAREST,
		BORDER_CONSTANT,
		Scalar::all(borderValue));

	return rotated;
}

bool CBarCodeDlg::ExtractBarcodeRoi(const Mat& rotatedMask, Mat& roiMask, Rect* roiRect) const
{
	Mat merged;
	Mat mergeKernel = getStructuringElement(MORPH_RECT, Size(31, 5));
	morphologyEx(rotatedMask, merged, MORPH_CLOSE, mergeKernel);
	dilate(merged, merged, getStructuringElement(MORPH_RECT, Size(5, 5)));

	vector<vector<Point>> contours;
	findContours(merged, contours, RETR_EXTERNAL, CHAIN_APPROX_SIMPLE);

	Rect bestRect;
	double bestScore = 0.0;

	for (size_t i = 0; i < contours.size(); ++i)
	{
		const Rect rect = boundingRect(contours[i]);
		if (rect.area() < rotatedMask.cols * rotatedMask.rows * 0.01)
		{
			continue;
		}

		const double aspect = rect.width / static_cast<double>(max(1, rect.height));
		if (aspect < 1.2)
		{
			continue;
		}

		const double score = rect.area() * aspect;
		if (score > bestScore)
		{
			bestScore = score;
			bestRect = rect;
		}
	}

	if (bestRect.area() <= 0)
	{
		vector<Point> points;
		findNonZero(rotatedMask, points);
		if (points.empty())
		{
			return false;
		}

		bestRect = boundingRect(points);
	}

	bestRect.x = max(0, bestRect.x - 6);
	bestRect.y = max(0, bestRect.y - 6);
	bestRect.width = min(rotatedMask.cols - bestRect.x, bestRect.width + 12);
	bestRect.height = min(rotatedMask.rows - bestRect.y, bestRect.height + 12);

	if (bestRect.width < 95 || bestRect.height < 20)
	{
		return false;
	}

	roiMask = rotatedMask(bestRect).clone();
	if (roiRect != nullptr)
	{
		*roiRect = bestRect;
	}
	return true;
}

void CBarCodeDlg::BuildColumnProfile(const Mat& roiMask, int centerY, int halfBand, vector<double>& outProfile) const
{
	const int yStart = max(0, centerY - halfBand);
	const int yEnd = min(roiMask.rows - 1, centerY + halfBand);
	const int sampleHeight = max(1, yEnd - yStart + 1);

	outProfile.assign(roiMask.cols, 0.0);
	for (int x = 0; x < roiMask.cols; ++x)
	{
		int whiteCount = 0;
		for (int y = yStart; y <= yEnd; ++y)
		{
			if (roiMask.at<uchar>(y, x) > 0)
			{
				++whiteCount;
			}
		}

		// 각 열마다 막대가 얼마나 많이 지나가는지 수치화
		// whiteCount 비율이 곧 막대 밀도
		outProfile[x] = whiteCount / static_cast<double>(sampleHeight);
	}
}

// 95비트 UPC-A 패턴을 숫자 12자리로 해독한다.
bool CBarCodeDlg::DecodeUpcaBits(const string& bits, string& outDigits) const
{
	if (bits.size() != 95)
	{
		return false;
	}

	if (bits.substr(0, 3) != "101" || bits.substr(45, 5) != "01010" || bits.substr(92, 3) != "101")
	{
		return false;
	}

	// UPC-A의 기본 구조 검사다.
	// 시작 가드바 101, 중앙 가드바 01010, 끝 가드바 101이 맞아야 UPC-A 후보로 인정

	string digits;
	digits.reserve(12);

	for (int digitIndex = 0; digitIndex < 6; ++digitIndex)
	{
		const string token = bits.substr(3 + (digitIndex * 7), 7);
		bool matched = false;

		for (int number = 0; number < 10; ++number)
		{
			// 왼쪽 6자리는 UPC-A에서 L 코드만 사용
			if (token == kUpcaLCode[number])
			{
				digits.push_back(static_cast<char>('0' + number));
				matched = true;
				break;
			}
		}

		if (!matched)
		{
			return false;
		}
	}

	for (int digitIndex = 0; digitIndex < 6; ++digitIndex)
	{
		const string token = bits.substr(50 + (digitIndex * 7), 7);
		bool matched = false;

		for (int number = 0; number < 10; ++number)
		{
			// 오른쪽 6자리는 UPC-A에서 R 코드만 사용
			if (token == kUpcaRCode[number])
			{
				digits.push_back(static_cast<char>('0' + number));
				matched = true;
				break;
			}
		}

		if (!matched)
		{
			return false;
		}
	}

	if (digits.size() != 12)
	{
		return false;
	}

	// 마지막 숫자는 체크 디지트이므로, 앞 11자리로 다시 계산해 일치 여부 검증
	const int expectedCheckDigit = CalculateUpcaCheckDigitAscii(digits.substr(0, 11));
	if (expectedCheckDigit != (digits[11] - '0'))
	{
		return false;
	}

	outDigits = digits;
	return true;
}

bool CBarCodeDlg::TryDecodeProfile(const vector<double>& profile, int left, int right, string& outBits, string& outDigits) const
{
	if (profile.empty() || left < 0 || right >= static_cast<int>(profile.size()) || (right - left + 1) < 95)
	{
		return false;
	}

	const auto minmax = minmax_element(profile.begin(), profile.end());
	const double autoThreshold = (*minmax.first + *minmax.second) * 0.5;
	const double baseModuleWidth = (right - left + 1) / 95.0;
	const double thresholds[] = { autoThreshold, 0.35, 0.45, 0.55, 0.65 };

	// 바코드 전체 폭을 95모듈로 나눠 1모듈 폭을 추정한다
	// 하지만 실제 촬영 영상은 원근/흔들림/이진화 오차가 있으므로
	// 임계값, 모듈 폭, 시작 위치(offset)를 조금씩 바꿔 가며 가장 잘 맞는 해를 찾는다.
	// 여러 임계값, 여러 바코드 폭(scale), 여러 시작 위치(offset)를
	// 바꿔가며 95개 모듈 비트열을 만들고, 그 비트열이 UPC-A로 해독되면 성공
	for (int thresholdIndex = 0; thresholdIndex < 5; ++thresholdIndex)
	{
		const double signalThreshold = thresholds[thresholdIndex];

		for (double scale = 0.88; scale <= 1.121; scale += 0.01)
		{
			const double moduleWidth = baseModuleWidth * scale;

			for (double offset = -1.50; offset <= 1.501; offset += 0.25)
			{
				const double startX = left + (offset * baseModuleWidth);
				string candidateBits;
				candidateBits.reserve(95);

				bool isValidCandidate = true;
				for (int moduleIndex = 0; moduleIndex < 95; ++moduleIndex)
				{
					const int segmentStart = static_cast<int>(floor(startX + (moduleIndex * moduleWidth)));
					const int segmentEnd = static_cast<int>(ceil(startX + ((moduleIndex + 1) * moduleWidth))) - 1;
					if (segmentStart < 0 || segmentEnd >= static_cast<int>(profile.size()) || segmentEnd < segmentStart)
					{
						isValidCandidate = false;
						break;
					}

					double sum = 0.0;
					int count = 0;
					for (int x = segmentStart; x <= segmentEnd; ++x)
					{
						sum += profile[x];
						++count;
					}

					const double meanValue = (count > 0) ? (sum / static_cast<double>(count)) : 0.0;
					candidateBits.push_back((meanValue >= signalThreshold) ? '1' : '0');
				}

				if (!isValidCandidate)
				{
					continue;
				}

				string candidateDigits;
				if (DecodeUpcaBits(candidateBits, candidateDigits))
				{
					outBits = candidateBits;
					outDigits = candidateDigits;
					return true;
				}
			}
		}
	}

	return DecodeUpcaFromRunLengths(profile, left, right, outBits, outDigits);
}

// 연속 구간 길이를 기준으로 모듈 폭을 다시 맞춰 비트열을 복원한다.
bool CBarCodeDlg::DecodeUpcaFromRunLengths(const vector<double>& profile, int left, int right, string& outBits, string& outDigits) const
{
	if (profile.empty() || left < 0 || right >= static_cast<int>(profile.size()) || right <= left)
	{
		return false;
	}

	const auto minmax = minmax_element(profile.begin() + left, profile.begin() + right + 1);
	const double autoThreshold = (*minmax.first + *minmax.second) * 0.5;
	const double thresholds[] = { autoThreshold, 0.35, 0.45, 0.55, 0.65 };
	const int totalWidth = right - left + 1;
	const double moduleWidth = totalWidth / 95.0;
	if (moduleWidth <= 0.0)
	{
		return false;
	}

	for (int thresholdIndex = 0; thresholdIndex < 5; ++thresholdIndex)
	{
		const double signalThreshold = thresholds[thresholdIndex];
		vector<pair<int, int>> runs;

		// 간격에 유연한 길이에 따른 코드 해석
		// 111111 / 0000 같은 연속 길이를 run-length로 묶은 뒤,
		// 각 run이 몇 개의 모듈에 해당하는지 가장 자연스럽게 배분한다.
		for (int x = left; x <= right; ++x)
		{
			const int bit = (profile[x] >= signalThreshold) ? 1 : 0;
			if (runs.empty() || runs.back().first != bit)
			{
				runs.push_back(make_pair(bit, 1));
			}
			else
			{
				runs.back().second += 1;
			}
		}

		if (runs.empty() || runs.front().first != 1 || runs.back().first != 1)
		{
			continue;
		}

		const int runCount = static_cast<int>(runs.size());
		const int targetModules = 95;
		const int maxModulesPerRun = 6;
		const double kInf = 1.0e18;

		vector<vector<double>> dp(runCount + 1, vector<double>(targetModules + 1, kInf));
		vector<vector<int>> choice(runCount + 1, vector<int>(targetModules + 1, -1));
		dp[0][0] = 0.0;

		for (int i = 0; i < runCount; ++i)
		{
			const double estimatedModules = runs[i].second / moduleWidth;
			const int lower = max(1, static_cast<int>(floor(estimatedModules - 2.0)));
			const int upper = min(maxModulesPerRun, static_cast<int>(ceil(estimatedModules + 2.0)));

			for (int used = 0; used <= targetModules; ++used)
			{
				if (dp[i][used] >= kInf)
				{
					continue;
				}

				for (int assigned = lower; assigned <= upper; ++assigned)
				{
					if (used + assigned > targetModules)
					{
						break;
					}

					// assigned는 이 연속 구간이 1모듈인지 2모듈인지 같은 가설이다.
					const double expectedWidth = assigned * moduleWidth;
					const double error = runs[i].second - expectedWidth;
					const double cost = dp[i][used] + (error * error);

					if (cost < dp[i + 1][used + assigned])
					{
						dp[i + 1][used + assigned] = cost;
						choice[i + 1][used + assigned] = assigned;
					}
				}
			}
		}

		if (choice[runCount][targetModules] < 0)
		{
			continue;
		}

		vector<int> assignedModules(runCount, 1);
		int used = targetModules;
		for (int i = runCount; i >= 1; --i)
		{
			const int assigned = choice[i][used];
			if (assigned < 0)
			{
				break;
			}

			assignedModules[i - 1] = assigned;
			used -= assigned;
		}

		if (used != 0)
		{
			continue;
		}

		string candidateBits;
		candidateBits.reserve(95);
		for (int i = 0; i < runCount; ++i)
		{
			candidateBits.append(assignedModules[i], runs[i].first ? '1' : '0');
		}

		if (candidateBits.size() != 95)
		{
			continue;
		}

		string candidateDigits;
		if (DecodeUpcaBits(candidateBits, candidateDigits))
		{
			outBits = candidateBits;
			outDigits = candidateDigits;
			return true;
		}
	}

	return false;
}

// 한 프레임 전체에 대해 보정, 회전, 스캔, 해독 단계를 순차적으로 수행한다.
bool CBarCodeDlg::ProcessFrameForUpca(
	const Mat& bgr,
	CString& decodedDigits,
	CString& normalizedBits,
	CString& groupText,
	Mat& warpingView,
	Mat& transformView,
	Mat& edgeView,
	Mat& houghView,
	Mat& rotatedView,
	Mat& scanView) const
{
	warpingView.release();
	transformView.release();
	edgeView.release();
	houghView.release();
	rotatedView.release();
	scanView.release();
	groupText.Empty();

	struct ThresholdPass
	{
		bool useAdaptive;
		CString name;
	};

	const ThresholdPass passes[2] =
	{
		{ false, L"TopHat + Otsu" },
		{ true,  L"Adaptive Threshold" }
	};

	// 1) 위치 추정  2) 이진화  3) 허프 각도 계산  4) 회전 보정
	// 5) ROI 추출  6) 중심부 X축 스캔  7) UPC-A 해독

	Mat localizationMask = CreateLocalizationMaskFromGradient(bgr);
	Mat coarseBinaryMask = CreateBinaryMask(bgr, false);
	Mat coarseMerged;
	morphologyEx(
		coarseBinaryMask,
		coarseMerged,
		MORPH_CLOSE,
		getStructuringElement(MORPH_RECT, Size(31, 7)));
	dilate(coarseMerged, coarseMerged, getStructuringElement(MORPH_RECT, Size(5, 5)));
	bitwise_or(localizationMask, coarseMerged, localizationMask);

	RotatedRect barcodeRect;
	if (!FindBestBarcodeRect(localizationMask, barcodeRect))
	{
		cvtColor(localizationMask, edgeView, COLOR_GRAY2BGR);
		return false;
	}

	Mat warpedCandidate = WarpBarcodeCandidate(bgr, barcodeRect);
	if (warpedCandidate.empty())
	{
		return false;
	}

	Mat normalizedCandidate = NormalizeBarcodeOrientation180(warpedCandidate);
	warpingView = normalizedCandidate.clone();


	for (int passIndex = 0; passIndex < 2; ++passIndex)
	{
		const Mat binaryMask = CreateBinaryMask(normalizedCandidate, passes[passIndex].useAdaptive);
		cvtColor(binaryMask, transformView, COLOR_GRAY2BGR);

		double correctionAngle = 0.0;
		BuildHoughStage(binaryMask, normalizedCandidate, edgeView, houghView, correctionAngle);

		Mat rotatedCandidate = RotateKeepAll(normalizedCandidate, correctionAngle, 255);
		Mat rotatedMask = RotateKeepAll(binaryMask, correctionAngle, 0);


		if (ShouldRotateBarcode180(rotatedCandidate))
		{
			rotatedCandidate = Rotate180Copy(rotatedCandidate);
			rotatedMask = Rotate180Copy(rotatedMask);
		}

		rotatedView = rotatedCandidate.clone();

		Mat roiMask;
		Rect roiRect;
		if (!ExtractBarcodeRoi(rotatedMask, roiMask, &roiRect))
		{
			scanView = rotatedCandidate.clone();
			continue;
		}

		Mat roiCandidate = rotatedCandidate(roiRect).clone();

		if (ShouldRotateBarcode180(roiCandidate))
		{
			roiCandidate = Rotate180Copy(roiCandidate);
			roiMask = Rotate180Copy(roiMask);
		}

		scanView = roiCandidate.clone();

		const int usableHeight = max(20, static_cast<int>(roiMask.rows * 0.72));
		Mat analysisMask = roiMask(Rect(0, 0, roiMask.cols, usableHeight)).clone();


		string decodedAscii;
		string bitAscii;
		int chosenCenterY = analysisMask.rows / 2;
		int chosenLeft = 0;
		int chosenRight = analysisMask.cols - 1;
		bool decoded = false;

		const double sampleRatios[] = { 0.35, 0.45, 0.55, 0.65 };
		for (int ratioIndex = 0; ratioIndex < 4 && !decoded; ++ratioIndex)
		{
			// X축 스캔을 한 줄만 보지 않고, 중심 근처 여러 높이에서 시도
			const int centerY = max(0, min(analysisMask.rows - 1, static_cast<int>(analysisMask.rows * sampleRatios[ratioIndex])));
			const int halfBand = max(2, analysisMask.rows / 12);

			vector<double> profile;
			BuildColumnProfile(analysisMask, centerY, halfBand, profile);
			SmoothProfile(profile, 2);

			const auto minmax = minmax_element(profile.begin(), profile.end());
			const double threshold = (*minmax.first + *minmax.second) * 0.5;
			if (*minmax.second < 0.15)
			{
				continue;
			}

			// 프로파일에서 처음/마지막으로 막대가 나타나는 위치를 찾아
			// 실제 바코드 시작점과 끝점을 추정
			int left = -1;
			int right = -1;
			for (int x = 0; x < static_cast<int>(profile.size()); ++x)
			{
				if (profile[x] >= threshold)
				{
					left = x;
					break;
				}
			}

			for (int x = static_cast<int>(profile.size()) - 1; x >= 0; --x)
			{
				if (profile[x] >= threshold)
				{
					right = x;
					break;
				}
			}

			if (left < 0 || right <= left)
			{
				continue;
			}

			if (TryDecodeProfile(profile, left, right, bitAscii, decodedAscii))
			{
				chosenCenterY = centerY;
				chosenLeft = left;
				chosenRight = right;
				decoded = true;
			}
		}

		if (!decoded)
		{
			continue;
		}

		line(scanView, Point(0, chosenCenterY), Point(scanView.cols - 1, chosenCenterY), Scalar(0, 0, 255), 2, LINE_AA);
		line(scanView, Point(chosenLeft, 0), Point(chosenLeft, scanView.rows - 1), Scalar(0, 255, 0), 1, LINE_AA);
		line(scanView, Point(chosenRight, 0), Point(chosenRight, scanView.rows - 1), Scalar(0, 255, 0), 1, LINE_AA);

		decodedDigits = AsciiToCString(decodedAscii);
		normalizedBits = AsciiToCString(bitAscii);
		groupText = L"LLLLLLRRRRRR";
		return true;
	}

	if (scanView.empty())
	{
		scanView = normalizedCandidate.clone();
	}

	return false;
}


void CBarCodeDlg::OnBnClickedBtnGenerate()
{
	UpdateData(TRUE);

	if (!IsUpcaSelected())
	{
		return;
	}

	CString digits12;
	if (!NormalizeUpcaInput(m_CodeStr, digits12))
	{
		return;
	}

	m_CodeStr = digits12;
	m_Code = BuildUpcaBitPattern(digits12);
	UpdateData(FALSE);

	DrawBarcode(digits12, m_Code);
}

void CBarCodeDlg::OnBnClickedBtnStart()
{
	StartWebcam();
}

void CBarCodeDlg::OnBnClickedBtnCapture()
{
	if (!IsUpcaSelected())
	{
		return;
	}

	if (!m_bCameraRunning)
	{
		return;
	}

	Mat frame = m_LastFrame.clone();
	if (frame.empty() && !GrabWebcamFrame(frame))
	{
		return;
	}

	CString decodedDigits;
	CString normalizedBits;
	CString groupText;
	Mat warpingView;
	Mat transformView;
	Mat edgeView;
	Mat houghView;
	Mat rotatedView;
	Mat scanView;
	Mat resultView;

	Mat grayView;
	cvtColor(frame, grayView, COLOR_BGR2GRAY);

	m_LastCapturedFrame = frame.clone();
	m_LastWarpedImage.release();
	m_LastScannedImage.release();
	m_LastBinaryImage.release();

	if (ProcessFrameForUpca(frame, decodedDigits, normalizedBits, groupText, warpingView, transformView, edgeView, houghView, rotatedView, scanView))
	{
		if (!decodedDigits.IsEmpty())
		{
			resultView = RenderBarcodeImage(decodedDigits, BuildUpcaBitPattern(decodedDigits));
		}

		m_LastWarpedImage = rotatedView.clone();
		m_LastScannedImage = scanView.clone();
		m_LastBinaryImage = edgeView.clone();

		m_DecodedText = decodedDigits;
		m_ScanBits = normalizedBits;
		m_GroupText = groupText;
		UpdateData(FALSE);

		ShowOnPic(grayView, m_ViewCamera);
		if (!transformView.empty())
		{
			ShowOnPic(transformView, m_ViewBinary);
		}
		if (!warpingView.empty())
		{
			ShowOnPic(warpingView, m_ViewWarped);
		}
		if (!edgeView.empty())
		{
			ShowOnPic(edgeView, m_ViewHough);
		}
		if (!houghView.empty())
		{
			ShowOnPic(houghView, m_ViewRotated);
		}
		if (!rotatedView.empty())
		{
			ShowOnPic(rotatedView, m_ViewScanned);
		}
		if (!scanView.empty())
		{
			ShowOnPic(scanView, m_ViewScanCode);
		}
		if (!resultView.empty())
		{
			ShowOnPic(resultView, m_ViewResult);
		}
	}
	else
	{
		m_LastWarpedImage = rotatedView.clone();
		m_LastScannedImage = scanView.clone();
		m_LastBinaryImage = edgeView.clone();

		m_DecodedText.Empty();
		m_ScanBits.Empty();
		m_GroupText.Empty();
		UpdateData(FALSE);

		ShowOnPic(grayView, m_ViewCamera);

		if (!transformView.empty())
		{
			ShowOnPic(transformView, m_ViewBinary);
		}
		else
		{
			DrawPlaceholder(m_ViewBinary, L"2. 이진화 영상", L"");
		}

		if (!warpingView.empty())
		{
			ShowOnPic(warpingView, m_ViewWarped);
		}
		else
		{
			DrawPlaceholder(m_ViewWarped, L"3. Warping / 변환", L"");
		}

		if (!edgeView.empty())
		{
			ShowOnPic(edgeView, m_ViewHough);
		}
		else
		{
			DrawPlaceholder(m_ViewHough, L"4. 에지 추출", L"");
		}

		if (!houghView.empty())
		{
			ShowOnPic(houghView, m_ViewRotated);
		}
		else
		{
			DrawPlaceholder(m_ViewRotated, L"5. 허프 변환", L"");
		}

		if (!rotatedView.empty())
		{
			ShowOnPic(rotatedView, m_ViewScanned);
		}
		else
		{
			DrawPlaceholder(m_ViewScanned, L"6. 회전 영상", L"");
		}

		if (!scanView.empty())
		{
			ShowOnPic(scanView, m_ViewScanCode);
		}
		else
		{
			DrawPlaceholder(m_ViewScanCode, L"7. 스캔 코드", L"");
		}

		DrawPlaceholder(m_ViewResult, L"8. 해석 결과", L"");
	}
}

void CBarCodeDlg::OnBnClickedBtnSave()
{
	UpdateData(TRUE);

	if (!IsUpcaSelected())
	{
		return;
	}

	CString digits12;
	if (!NormalizeUpcaInput(m_CodeStr, digits12))
	{
		return;
	}

	const CString bitPattern = BuildUpcaBitPattern(digits12);
	if (bitPattern.IsEmpty())
	{
		return;
	}

	m_CodeStr = digits12;
	m_Code = bitPattern;
	UpdateData(FALSE);
	DrawBarcode(digits12, bitPattern);

	const Mat barcodeImage = RenderBarcodeImage(digits12, bitPattern);
	const CString saveFolder = BuildBarcodeSaveFolder();

	SYSTEMTIME localTime = { 0 };
	::GetLocalTime(&localTime);
	CString stamp;
	stamp.Format(L"%04d%02d%02d_%02d%02d%02d",
		localTime.wYear,
		localTime.wMonth,
		localTime.wDay,
		localTime.wHour,
		localTime.wMinute,
		localTime.wSecond);

	CString filePath;
	filePath.Format(L"%s\\barcode_%s_%s.bmp",
		static_cast<LPCWSTR>(saveFolder),
		static_cast<LPCWSTR>(digits12),
		static_cast<LPCWSTR>(stamp));

	if (!SaveMatAsBmp(filePath, barcodeImage))
	{
		return;
	}
}

void CBarCodeDlg::OnBnClickedBtnStop()
{
	StopWebcam();
}

void CBarCodeDlg::OnTimer(UINT_PTR nIDEvent)
{
	if (nIDEvent == kCameraTimerId && m_bCameraRunning)
	{
		Mat frame;
		if (GrabWebcamFrame(frame))
		{
			Mat gray;
			cvtColor(frame, gray, COLOR_BGR2GRAY);
			ShowOnPic(gray, m_ViewCamera);
		}
	}

	CDialogEx::OnTimer(nIDEvent);
}

void CBarCodeDlg::OnDestroy()
{
	StopWebcam();
	CDialogEx::OnDestroy();
}
