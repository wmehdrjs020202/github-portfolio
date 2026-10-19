// Radial DistortionDlg.cpp: 구현 파일
//

#include "pch.h"
#include "framework.h"
#include "Radial Distortion.h"
#include "Radial DistortionDlg.h"
#include "afxdialogex.h"

#include <opencv2/opencv.hpp>
#include <vector>
#include <cmath>
#include <algorithm>

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

using namespace std;
using namespace cv;

// 응용 프로그램 정보에 사용되는 CAboutDlg 대화 상자입니다.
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


// CRadialDistortionDlg 대화 상자

CRadialDistortionDlg::CRadialDistortionDlg(CWnd* pParent /*=nullptr*/)
	: CDialogEx(IDD_RADIAL_DISTORTION_DIALOG, pParent)
{
	m_hIcon = AfxGetApp()->LoadIcon(IDR_MAINFRAME);
}

void CRadialDistortionDlg::DoDataExchange(CDataExchange* pDX)
{
	CDialogEx::DoDataExchange(pDX);
}

BEGIN_MESSAGE_MAP(CRadialDistortionDlg, CDialogEx)
	ON_WM_SYSCOMMAND()
	ON_WM_PAINT()
	ON_WM_QUERYDRAGICON()
	ON_BN_CLICKED(IDC_BTN_LOAD, &CRadialDistortionDlg::OnBnClickedBtnLoad)
	ON_BN_CLICKED(IDC_BTN_DISTORT, &CRadialDistortionDlg::OnBnClickedBtnDistort)
	ON_BN_CLICKED(IDC_BTN_UNDISTORT, &CRadialDistortionDlg::OnBnClickedBtnUndistort)
END_MESSAGE_MAP()


// =========================
// 내부 헬퍼 함수
// =========================
// 반지름에 따라 얼마나 안쪽으로 끌어당길지 계산하는 배럴 스케일 함수다.
// 핵심 포인트:
// - r은 중심에서의 정규화 반지름이다.
// - 반환값이 1보다 작아질수록 가장자리가 중심 쪽으로 더 당겨진다.
// - 이 함수 하나가 왜곡 강도의 기본 모델을 결정한다.
static double EvaluateBarrelScale(double r, double k1, double k2, double k3)
{
	// 양수 K가 가장자리를 더 강하게 눌러 배럴 왜곡이 되도록 정의한다.
	return 1.0 - k1 * r - k2 * r * r - k3 * r * r * r;
}

// 원형 점 패턴에서 각 점의 중심 좌표를 추출한다.
// 핵심 포인트:
// - calibration은 점 좌표 비교가 전부라서, 이 함수의 정확도가 곧 calibration 정확도다.
// - 검은 점만 깔끔하게 분리하고, blob 중심을 점 중심으로 사용한다.
static std::vector<cv::Point2d> DetectDotCenters(const cv::Mat& src)
{
	std::vector<cv::Point2d> centers;
	if (src.empty())
		return centers;

	// 1) 어떤 채널 수로 들어와도 동일하게 처리되도록 그레이스케일로 맞춘다.
	cv::Mat gray;
	if (src.channels() == 3)
		cv::cvtColor(src, gray, cv::COLOR_BGR2GRAY);
	else if (src.channels() == 4)
		cv::cvtColor(src, gray, cv::COLOR_BGRA2GRAY);
	else
		gray = src.clone();

	cv::Mat binary;
	// 검은 점을 전경으로 분리해 연결요소 중심을 바로 구할 수 있게 만든다.
	threshold(gray, binary, 0, 255, THRESH_BINARY_INV | THRESH_OTSU);

	// 2) 각 점을 연결요소 하나로 보고 중심을 계산한다.
	cv::Mat labels;
	cv::Mat stats;
	cv::Mat centroids;
	const int count = cv::connectedComponentsWithStats(
		binary, labels, stats, centroids, 8, CV_32S);

	for (int i = 1; i < count; ++i)
	{
		// 점처럼 보이지 않는 blob은 여기서 걸러낸다.
		const int area = stats.at<int>(i, cv::CC_STAT_AREA);
		const int width = stats.at<int>(i, cv::CC_STAT_WIDTH);
		const int height = stats.at<int>(i, cv::CC_STAT_HEIGHT);

		if (area < 20 || area > 5000)
			continue;

		if (width <= 2 || height <= 2)
			continue;

		const double ratio = static_cast<double>(width) / static_cast<double>(height);
		if (ratio < 0.4 || ratio > 2.5)
			continue;

		centers.emplace_back(
			centroids.at<double>(i, 0),
			centroids.at<double>(i, 1));
	}

	return centers;
}

// 검출된 점들을 격자 순서로 맞춰 원본/왜곡 점을 1:1로 대응시킨다.
// 핵심 포인트:
// - 점 목록은 순서가 없으므로 그대로는 원본 점과 왜곡 점을 비교할 수 없다.
// - "행 먼저, 열 나중" 순서로 정렬해 대응 관계를 만든다.
static bool SortGridPoints(const std::vector<cv::Point2d>& points, std::vector<cv::Point2d>& sorted)
{
	sorted.clear();
	if (points.size() < 9)
		return false;

	// 1) 점 개수에서 격자의 행/열 개수를 추정한다.
	const int total = static_cast<int>(points.size());
	int rowCount = static_cast<int>(std::round(std::sqrt(static_cast<double>(total))));
	while (rowCount > 1 && (total % rowCount) != 0)
		--rowCount;

	if (rowCount <= 1)
		return false;

	const int colCount = total / rowCount;
	if (colCount <= 1)
		return false;

	// 2) 먼저 y 기준으로 정렬해 같은 행끼리 모이게 만든다.
	std::vector<cv::Point2d> byY = points;
	// 점들을 위에서 아래, 각 행 안에서는 왼쪽에서 오른쪽 순서로 정렬한다.
	std::sort(byY.begin(), byY.end(), [](const cv::Point2d& a, const cv::Point2d& b)
		{
			if (a.y == b.y)
				return a.x < b.x;
			return a.y < b.y;
		});

	sorted.reserve(points.size());
	for (int row = 0; row < rowCount; ++row)
	{
		// 3) 같은 행 안에서는 x 기준으로 정렬해 왼쪽에서 오른쪽 순서를 만든다.
		auto begin = byY.begin() + row * colCount;
		auto end = begin + colCount;
		std::sort(begin, end, [](const cv::Point2d& a, const cv::Point2d& b)
			{
				return a.x < b.x;
			});
		sorted.insert(sorted.end(), begin, end);
	}

	return true;
}

// 계산된 좌표 맵을 실제 이미지에 적용하고, 유효하지 않은 영역은 배경색으로 채운다.
// 핵심 포인트:
// - mapX/mapY는 "출력 픽셀 -> 원본 픽셀" 대응표다.
// - 실제 픽셀 복사는 이 함수의 remap 호출에서 한 번에 이뤄진다.
static cv::Mat ApplyMappedImage(
		const cv::Mat& src,
		const cv::Mat& mapX,
		const cv::Mat& mapY,
		const cv::Scalar& fillColor)
	{
	// 1) 먼저 배경색으로 전체를 채운다.
	cv::Mat dst(src.rows, src.cols, src.type(), fillColor);
	// 계산된 좌표 맵을 실제 영상에 적용한다.
	// 2) 유효한 좌표는 원본에서 가져오고, 밖으로 벗어난 부분은 초기 배경색이 유지된다.
	cv::remap(
			src,
			dst,
			mapX,
			mapY,
			cv::INTER_LINEAR,
			cv::BORDER_TRANSPARENT);
		return dst;
	}

// 출력 픽셀에서 원본 좌표를 역으로 찾는 방식으로 배럴 왜곡 영상을 만든다.
// 핵심 포인트:
// - Distortion 단계의 핵심 함수다.
// - 출력 좌표를 기준으로 원본 좌표를 찾는 역매핑이라 빈 구멍이 생기지 않는다.
// - 여기서 가장 중요한 계산은 뉴턴 반복으로 ru를 찾는 부분이다.
static void RadialInverseRemap(
		const Mat& src, Mat& dst,
		double k1, double k2, double k3,
		const Scalar& fillColor)
	{
		// 중심점과 최대 반지름을 잡아 모든 계산을 방사 좌표계 기준으로 바꾼다.
		const int width = src.cols;
		const int height = src.rows;
		const double cx = width * 0.5;
		const double cy = height * 0.5;
		const double maxRadius = max(1.0, sqrt(cx * cx + cy * cy));

		// remap용 좌표 맵을 준비한다.
		Mat mapX(height, width, CV_32FC1);
		Mat mapY(height, width, CV_32FC1);

	for (int yd = 0; yd < height; ++yd)
	{
			float* rowX = mapX.ptr<float>(yd);
			float* rowY = mapY.ptr<float>(yd);

			for (int xd = 0; xd < width; ++xd)
			{
				const double dx = xd - cx;
				const double dy = yd - cy;
				const double radiusD = sqrt(dx * dx + dy * dy);
				const double rd = radiusD / maxRadius;

				// 왜곡된 반지름 rd를 만드는 원본 반지름 ru를 반복적으로 역산한다.
				double ru = rd;
				// 출력 반지름(rd)에서 원본 반지름(ru)을 뉴턴 반복으로 역산한다.
				for (int i = 0; i < 20; ++i)
				{
					const double scale = EvaluateBarrelScale(ru, k1, k2, k3);
					const double value = ru * scale - rd;
					const double deriv = 1.0 + 2.0 * k1 * ru + 3.0 * k2 * ru * ru
						+ 4.0 * k3 * ru * ru * ru;

					if (abs(deriv) < 1e-12)
						break;

					const double delta = value / deriv;
					ru -= delta;

					if (abs(delta) < 1e-9)
						break;
				}

				// 반지름 비율을 좌표 전체에 동일 적용해 방사 왜곡만 만듬
				const double scale = (rd > 1e-10) ? (ru / rd) : 1.0;
				rowX[xd] = static_cast<float>(dx * scale + cx);
				rowY[xd] = static_cast<float>(dy * scale + cy);
			}
		}

		// 계산된 좌표 맵으로 최종 왜곡 영상을 만든다.
		dst = ApplyMappedImage(src, mapX, mapY, fillColor);
	}

// 복원 단계에서는 원본 반지름에서 왜곡 반지름을 직접 계산하는 맵을 사용한다.
// 핵심 포인트:
// - Calibrate 결과를 실제 복원 영상으로 바꾸는 핵심 함수다.
// - 왜곡 수식이 이미 정해져 있으므로 역산 없이 바로 맵을 계산할 수 있다.
static void BarrelForwardRemap(
		const cv::Mat& src, cv::Mat& dst,
		double k1, double k2, double k3,
		const cv::Scalar& fillColor)
	{
		// 1) 복원도 같은 중심/정규화 반지름 기준을 써야 왜곡과 짝이 맞는다.
		const int width = src.cols;
		const int height = src.rows;
		const double cx = width * 0.5;
		const double cy = height * 0.5;
		const double maxRadius = std::max(1.0, std::sqrt(cx * cx + cy * cy));

		cv::Mat mapX(height, width, CV_32FC1);
		cv::Mat mapY(height, width, CV_32FC1);

		for (int y = 0; y < height; ++y)
		{
			float* rowX = mapX.ptr<float>(y);
			float* rowY = mapY.ptr<float>(y);

			for (int x = 0; x < width; ++x)
			{
				const double dx = x - cx;
				const double dy = y - cy;
				const double ru = std::sqrt(dx * dx + dy * dy) / maxRadius;
				// 2) 복원 영상의 반지름 ru에서 왜곡 영상 반지름 rd를 바로 계산한다.
				const double scale = EvaluateBarrelScale(ru, k1, k2, k3);

				// 복원 영상의 각 픽셀이 왜곡 영상의 어디를 읽어와야 하는지 계산한다.
				rowX[x] = static_cast<float>(dx * scale + cx);
				rowY[x] = static_cast<float>(dy * scale + cy);
			}
		}
	// 3) 완성된 좌표 맵으로 복원 영상을 생성한다.
	dst = ApplyMappedImage(src, mapX, mapY, fillColor);
}


// CRadialDistortionDlg 메시지 처리기

BOOL CRadialDistortionDlg::OnInitDialog()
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

	// 시작 시 바로 테스트할 수 있도록 기본 계수를 넣어 둔다.
	SetDlgItemText(IDC_EDIT_K1, L"0.4");
	SetDlgItemText(IDC_EDIT_K2, L"-0.1");
	SetDlgItemText(IDC_EDIT_K3, L"0.0");
	ClearCalibrationKDisplay();

	// 초기 화면은 빈 흰색 캔버스로 시작한다.
	cv::Mat blank(300, 300, CV_8UC3, cv::Scalar(255, 255, 255));
	ShowOnPic(blank, IDC_PIC1);
	ShowOnPic(blank, IDC_PIC2);
	ShowOnPic(blank, IDC_PIC3);

	return TRUE;
}

void CRadialDistortionDlg::OnSysCommand(UINT nID, LPARAM lParam)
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

void CRadialDistortionDlg::OnPaint()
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

HCURSOR CRadialDistortionDlg::OnQueryDragIcon()
{
	return static_cast<HCURSOR>(m_hIcon);
}


// =========================
// 사용자 함수들
// =========================

bool CRadialDistortionDlg::LoadImageUnicode(const CString& path, cv::Mat& outImg)
{
	// 한글 경로에서도 안정적으로 열기 위해 파일 바이트를 직접 읽어 imdecode로 변환한다.
	// 핵심 포인트:
	// - cv::imread 대신 파일 바이트를 먼저 읽기 때문에 유니코드 경로 문제를 피할 수 있다.
	outImg.release();

	FILE* fp = nullptr;
	_wfopen_s(&fp, path, L"rb");
	if (!fp)
		return false;

	fseek(fp, 0, SEEK_END);
	long size = ftell(fp);
	fseek(fp, 0, SEEK_SET);

	if (size <= 0)
	{
		fclose(fp);
		return false;
	}

	// 실제 파일 내용을 메모리 버퍼로 올린 뒤 OpenCV 디코더에 넘긴다.
	std::vector<uchar> buffer(size);
	fread(buffer.data(), 1, size, fp);
	fclose(fp);

	outImg = cv::imdecode(buffer, cv::IMREAD_COLOR);
	return !outImg.empty();
}

bool CRadialDistortionDlg::GetKValues(double& k1, double& k2, double& k3)
{
	// UI의 edit control 문자열을 실수 계수로 변환한다.
	// 핵심 포인트:
	// - 버튼 핸들러에서 직접 문자열을 다루지 않게 입력 처리를 분리한 함수다.
	CString s1, s2, s3;
	GetDlgItemText(IDC_EDIT_K1, s1);
	GetDlgItemText(IDC_EDIT_K2, s2);
	GetDlgItemText(IDC_EDIT_K3, s3);

	if (s1.IsEmpty() || s2.IsEmpty() || s3.IsEmpty())
		return false;

	k1 = _wtof(s1);
	k2 = _wtof(s2);
	k3 = _wtof(s3);

	return true;
}

bool CRadialDistortionDlg::EstimateCalibrationKValues(
	const cv::Mat& original,
	const cv::Mat& distorted,
	double& k1, double& k2, double& k3)
{
	// 원본 점과 왜곡 점의 반지름 변화를 이용해 배럴 계수를 역추정한다.
	// 핵심 포인트:
	// - 사용자가 입력한 K를 그대로 쓰지 않고, 영상에서 다시 K를 계산한다.
	// - 이 함수의 품질이 calibration 결과의 품질을 결정한다.
	k1 = 0.0;
	k2 = 0.0;
	k3 = 0.0;

	// 원본/왜곡 영상에서 점 중심을 각각 뽑고 점 순서 맞추기
	const vector<cv::Point2d> originalCenters = DetectDotCenters(original);
	const vector<cv::Point2d> distortedCenters = DetectDotCenters(distorted);

	if (originalCenters.size() != distortedCenters.size() || originalCenters.size() < 9)
		return false;

	std::vector<cv::Point2d> srcOrdered;
	std::vector<cv::Point2d> distOrdered;
	// 두 영상의 점 순서를 같게 맞춰야 같은 위치끼리 비교할 수 있다.
	if (!SortGridPoints(originalCenters, srcOrdered) || !SortGridPoints(distortedCenters, distOrdered))
		return false;

	if (srcOrdered.size() != distOrdered.size())
		return false;

	// 2) //반지름 비교를 위해 공통 중심과 정규화 기준 반지름
	const double cx = original.cols * 0.5;
	const double cy = original.rows * 0.5;
	const double maxRadius = std::max(1.0, std::sqrt(cx * cx + cy * cy));

	double sumR2 = 0.0;
	double sumR3 = 0.0;
	double sumR4 = 0.0;
	double sumR5 = 0.0;
	double sumR6 = 0.0;
	double sumLR1 = 0.0;
	double sumLR2 = 0.0;
	double sumLR3 = 0.0;
	int validCount = 0;

	for (size_t i = 0; i < srcOrdered.size(); ++i)
	{
		//    // 같은 점의 원본 반지름과 왜곡 반지름 차이를 관측값으로 만듬
		const double sx = srcOrdered[i].x - cx;
		const double sy = srcOrdered[i].y - cy;
		const double dx = distOrdered[i].x - cx;
		const double dy = distOrdered[i].y - cy;
		const double ru = std::sqrt(sx * sx + sy * sy) / maxRadius;
		const double rd = std::sqrt(dx * dx + dy * dy) / maxRadius;

		if (ru < 1e-10)
			continue;

		const double r2 = ru * ru;
		const double r3 = r2 * ru;
		const double r4 = r2 * r2;
		const double r5 = r4 * ru;
		const double r6 = r3 * r3;
		// 원본 반지름 대비 왜곡된 반지름 감소량을 배럴 다항식의 관측값으로 사용한다.
		const double lr = 1.0 - (rd / ru);
		// 모든 점에 거듭제곱 항 더하기
		sumR2 += r2;
		sumR3 += r3;
		sumR4 += r4;
		sumR5 += r5;
		sumR6 += r6;
		//최소제곱 우벡터
		sumLR1 += ru * lr;
		sumLR2 += r2 * lr;
		sumLR3 += r3 * lr;
		++validCount;
	}

	// 유효한 점이 너무 적으면 안정적으로 계수를 추정할 수 없다.
	if (validCount < 3)
		return false;

	//  A^T A x = A^T b 형태의 3x3 행렬
	double lhsData[] = {
		sumR2, sumR3, sumR4,
		sumR3, sumR4, sumR5,
		sumR4, sumR5, sumR6
	};

	double rhsData[] = {
		sumLR1,
		sumLR2,
		sumLR3
	};

	cv::Mat lhs(3, 3, CV_64F, lhsData);
	cv::Mat rhs(3, 1, CV_64F, rhsData);
	cv::Mat CalK;
	// 최소제곱으로 k1, k2, k3를 추정
	// 최소제곱 해를 구해 k1, k2, k3를 결정
	if (!solve(lhs, rhs, CalK, DECOMP_SVD))
		return false;

	// 5) 계산된 최소제곱 해가 최종 calibration K 값이다.
	k1 = CalK.at<double>(0, 0);
	k2 = CalK.at<double>(1, 0);
	k3 = CalK.at<double>(2, 0);
	return true;
}

void CRadialDistortionDlg::ShowOnPic(const cv::Mat& img, UINT picID)
{
	// OpenCV Mat을 MFC picture control 영역 안에 비율을 유지하며 표시한다.
	// 핵심 포인트:
	// - 계산 결과를 사용자가 보는 최종 출력 경로다.
	CWnd* pWnd = GetDlgItem(picID);
	if (!pWnd || img.empty())
		return;

	CRect rc;
	pWnd->GetClientRect(&rc);

	CDC* pDC = pWnd->GetDC();
	if (!pDC)
		return;

	pDC->FillSolidRect(&rc, RGB(255, 255, 255));

	cv::Mat bgr;
	if (img.channels() == 1)
		cv::cvtColor(img, bgr, cv::COLOR_GRAY2BGR);
	else if (img.channels() == 4)
		cv::cvtColor(img, bgr, cv::COLOR_BGRA2BGR);
	else
		bgr = img.clone();

	// control 크기에 맞춰 비율 유지 스케일을 계산한다.
	double sx = (double)rc.Width() / (double)bgr.cols;
	double sy = (double)rc.Height() / (double)bgr.rows;
	double scale = std::min(sx, sy);

	int newW = std::max(1, (int)(bgr.cols * scale));
	int newH = std::max(1, (int)(bgr.rows * scale));

	cv::Mat resized;
	cv::resize(bgr, resized, cv::Size(newW, newH), 0, 0, cv::INTER_LINEAR);

	cv::Mat bgra;
	cv::cvtColor(resized, bgra, cv::COLOR_BGR2BGRA);

	BITMAPINFO bmi;
	ZeroMemory(&bmi, sizeof(BITMAPINFO));
	bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bmi.bmiHeader.biWidth = bgra.cols;
	bmi.bmiHeader.biHeight = -bgra.rows;
	bmi.bmiHeader.biPlanes = 1;
	bmi.bmiHeader.biBitCount = 32;
	bmi.bmiHeader.biCompression = BI_RGB;

	int offsetX = (rc.Width() - newW) / 2;
	int offsetY = (rc.Height() - newH) / 2;

	// MFC static control 위에 최종 bitmap을 그린다.
	StretchDIBits(
		pDC->GetSafeHdc(),
		offsetX, offsetY, newW, newH,
		0, 0, bgra.cols, bgra.rows,
		bgra.data,
		&bmi,
		DIB_RGB_COLORS,
		SRCCOPY
	);

	pWnd->ReleaseDC(pDC);
}

void CRadialDistortionDlg::UpdateCalibrationKDisplay(double k1, double k2, double k3)
{
	// calibration에서 추정된 계수를 PIC3 아래의 읽기 전용 edit에 표시한다.
	// 핵심 포인트:
	// - 사용자가 "실제로 추정된 값"을 바로 확인할 수 있게 하는 UI 갱신 함수다.
	CString text;
	text.Format(L"%.3f", k1);
	SetDlgItemText(IDC_EDIT_CAL_K1, text);

	text.Format(L"%.3f", k2);
	SetDlgItemText(IDC_EDIT_CAL_K2, text);

	text.Format(L"%.3f", k3);
	SetDlgItemText(IDC_EDIT_CAL_K3, text);
}

void CRadialDistortionDlg::ClearCalibrationKDisplay()
{
	// 새 작업이 시작되면 이전 calibration 결과 표시를 지운다.
	// 핵심 포인트:
	// - 화면에 남은 이전 결과가 현재 결과처럼 보이지 않게 상태를 초기화한다.
	SetDlgItemText(IDC_EDIT_CAL_K1, L"");
	SetDlgItemText(IDC_EDIT_CAL_K2, L"");
	SetDlgItemText(IDC_EDIT_CAL_K3, L"");
}

cv::Mat CRadialDistortionDlg::DistortImage(const cv::Mat& src, double k1, double k2, double k3)
{
	if (src.empty())
		return cv::Mat();

	cv::Mat dst;
	// 원본 -> 배럴 왜곡 영상
	// 핵심 포인트:
	// - 실제 왜곡 생성은 이 함수 한 줄 아래의 RadialInverseRemap 호출에서 일어난다.
	RadialInverseRemap(src, dst, k1, k2, k3, cv::Scalar(0, 0, 0));
	return dst;
}

cv::Mat CRadialDistortionDlg::UndistortImage(const cv::Mat& src, double k1, double k2, double k3)
{
	if (src.empty())
		return cv::Mat();

	cv::Mat dst;
	// 왜곡 영상 -> 복원 영상
	// 핵심 포인트:
	// - calibration으로 얻은 K를 실제 복원 결과에 반영하는 진입점이다.
	BarrelForwardRemap(src, dst, k1, k2, k3, Scalar(255, 255, 255));
	return dst;
}


// =========================
// 버튼 핸들러
// =========================

void CRadialDistortionDlg::OnBnClickedBtnLoad()
{
	// 새 원본 이미지를 불러오고 이전 결과는 모두 초기화한다.
	// 핵심 포인트:
	// - 이 함수는 "새 작업 시작" 상태를 만드는 초기화 함수이기도 하다.
	CFileDialog dlg(TRUE, nullptr, nullptr,
		OFN_FILEMUSTEXIST | OFN_HIDEREADONLY,
		L"Image Files|*.bmp;*.jpg;*.jpeg;*.png;*.tif;*.tiff|All Files|*.*||");

	if (dlg.DoModal() != IDOK)
		return;

	CString path = dlg.GetPathName();

	if (!LoadImageUnicode(path, m_imgSrc))
	{
		AfxMessageBox(L"이미지를 불러오지 못했습니다.");
		return;
	}

	m_imgDist.release();
	m_imgUndist.release();

	// 새 원본만 남기고 나머지 계산 결과 상태는 모두 지운다.
	ShowOnPic(m_imgSrc, IDC_PIC1);
	ClearCalibrationKDisplay();

	// 왜곡/복원 결과 창은 아직 비어 있으므로 검정 배경으로 둔다.
	cv::Mat blankBlack(300, 300, CV_8UC3, cv::Scalar(0, 0, 0));
	ShowOnPic(blankBlack, IDC_PIC2);
	ShowOnPic(blankBlack, IDC_PIC3);
}

void CRadialDistortionDlg::OnBnClickedBtnDistort()
{
	// 사용자가 입력한 배럴 계수로 왜곡 영상을 생성한다.
	// 핵심 포인트:
	// - UI 입력 K를 실제 왜곡 생성 함수로 넘기는 진입점이다.
	if (m_imgSrc.empty())
	{
		AfxMessageBox(L"먼저 이미지를 불러오세요.");
		return;
	}

	double k1, k2, k3;
	if (!GetKValues(k1, k2, k3))
	{
		AfxMessageBox(L"K1, K2, K3 값을 확인하세요.");
		return;
	}

	m_imgDist = DistortImage(m_imgSrc, k1, k2, k3);

	if (m_imgDist.empty())
	{
		AfxMessageBox(L"왜곡 영상 생성에 실패했습니다.");
		return;
	}

	ShowOnPic(m_imgDist, IDC_PIC2);

	m_imgUndist.release();
	ClearCalibrationKDisplay();
	// 왜곡을 다시 만들면 이전 calibration 결과는 더 이상 의미가 없으므로 비운다.
	// 복원은 아직 수행하지 않았으므로 마지막 창은 다시 비워 둔다.
	cv::Mat blankBlack(300, 300, CV_8UC3, cv::Scalar(0, 0, 0));
	ShowOnPic(blankBlack, IDC_PIC3);
}

void CRadialDistortionDlg::OnBnClickedBtnUndistort()
{
	// 왜곡된 영상으로부터 계수를 추정하고 그 값으로 복원을 수행한다.
	// 핵심 포인트:
	// - 이 함수는 "계수 추정 + 복원 + UI 반영"을 한 번에 묶은 최종 calibration 단계다.
	if (m_imgDist.empty())
	{
		AfxMessageBox(L"먼저 Distortion 버튼을 눌러 왜곡 영상을 만드세요.");
		return;
	}

	double k1, k2, k3;
	if (!GetKValues(k1, k2, k3))
	{
		AfxMessageBox(L"K1, K2, K3 값을 확인하세요.");
		return;
	}

	double estK1, estK2, estK3;
	// 사용자가 입력한 값이 아니라, 원본/왜곡 영상에서 다시 K를 추정한다.
	if (!EstimateCalibrationKValues(m_imgSrc, m_imgDist, estK1, estK2, estK3))
	{
		AfxMessageBox(L"왜곡 영상에서 calibration K 값을 추정하지 못했습니다.");
		return;
	}

	m_imgUndist = UndistortImage(m_imgDist, estK1, estK2, estK3);

	if (m_imgUndist.empty())
	{
		AfxMessageBox(L"복원 영상 생성에 실패했습니다.");
		return;
	}

	// 추정된 K 값과 복원 영상을 동시에 갱신해 사용자가 결과를 바로 확인하게 한다.
	UpdateCalibrationKDisplay(estK1, estK2, estK3);
	ShowOnPic(m_imgUndist, IDC_PIC3);
}
