
// LaserDlg.cpp: 구현 파일
// 구 함수 에러막기

#include "pch.h"
#include "framework.h"
#include "Laser.h"
#include "LaserDlg.h"
#include "afxdialogex.h"

#include <cmath>

#include <vector>
#include <fstream>
#include <sstream>
#include <string>
#include <map>
#include <utility>

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

const double PI = 3.14159265358979323846;
const double DEG2RAD_GLOBAL = PI / 180.0;
const double LASER_ZERO_DEG = 100.0;
const double LASER_Y = 225.0;  
const double WALL_D = 500.0;
const double SCAN_STEP_MM = 1.0;
const double START_WALL_X = 50.0;

int scanCount = 220; //270 -50 220

struct AutoScanParam
{
	CLaserDlg* pDlg;
	std::string outputPointCloudName;
};

UINT AutoScanThreadFunc(LPVOID param)
{
	AutoScanParam* p = (AutoScanParam*)param;

	p->pDlg->RunAutoScan(p->outputPointCloudName);

	delete p;
	return 0;
}

cv::Vec3d GetLaserPlaneNormal(double motorAngleDeg);
double GetLaserPlaneD(double motorAngleDeg);
// 응용 프로그램 정보에 사용되는 CAboutDlg 대화 상자입니다.

class CAboutDlg : public CDialogEx
{
public:
	CAboutDlg();

// 대화 상자 데이터입니다.
#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_ABOUTBOX };
#endif

	protected:
	virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV 지원입니다.
	
// 구현입니다.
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


// CLaserDlg 대화 상자



CLaserDlg::CLaserDlg(CWnd* pParent /*=nullptr*/)
	: CDialogEx(IDD_LASER_DIALOG, pParent)
{
	m_hIcon = AfxGetApp()->LoadIcon(IDR_MAINFRAME);
}

void CLaserDlg::DoDataExchange(CDataExchange* pDX)
{
	CDialogEx::DoDataExchange(pDX);
	DDX_Control(pDX, IDC_VIEW, m_View);
	DDX_Control(pDX, IDC_VIEW_BIN, m_BinView);
}

BEGIN_MESSAGE_MAP(CLaserDlg, CDialogEx)
	ON_WM_SYSCOMMAND()
	ON_WM_PAINT()
	ON_WM_QUERYDRAGICON()
	ON_BN_CLICKED(IDC_motor_set_angle, &CLaserDlg::OnBnClickedmotorsetangle)
	ON_BN_CLICKED(IDC_CAM_START, &CLaserDlg::OnBnClickedCamStart)
	ON_BN_CLICKED(IDC_CAM_STOP, &CLaserDlg::OnBnClickedCamStop)
	ON_BN_CLICKED(IDC_IMG_LOAD, &CLaserDlg::OnBnClickedImgLoad)
	ON_BN_CLICKED(IDC_IMG_SAVE, &CLaserDlg::OnBnClickedImgSave)
//	ON_WM_LBUTTONDOWN()
//ON_BN_CLICKED(IDC_AUTO_SCAN, &CLaserDlg::OnBnClickedAutoScan)
ON_MESSAGE(WM_UPDATE_IMAGE, &CLaserDlg::OnUpdateImage)
ON_BN_CLICKED(IDC_Calibration, &CLaserDlg::OnBnClickedCalibration)

ON_BN_CLICKED(IDC_CALIB_RUN, &CLaserDlg::OnBnClickedCalibRun)
//ON_BN_CLICKED(IDC_TRIANGULATE, &CLaserDlg::OnBnClickedTriangulate)
ON_STN_CLICKED(IDC_VIEW_BIN, &CLaserDlg::OnStnClickedViewBin)
//ON_BN_CLICKED(IDC_PointPreview, &CLaserDlg::OnBnClickedPointpreview)
ON_BN_CLICKED(IDC_GLViewButton, &CLaserDlg::OnBnClickedGlviewbutton)
ON_BN_CLICKED(IDC_MAKE_HEIGHTMAP, &CLaserDlg::OnBnClickedMakeHeightmap)
ON_BN_CLICKED(IDC_ReferenceScan, &CLaserDlg::OnBnClickedReferencescan)
ON_BN_CLICKED(IDC_ObjectScan, &CLaserDlg::OnBnClickedObjectscan)
ON_BN_CLICKED(IDC_GLViewButtonCompare, &CLaserDlg::OnBnClickedGlviewbuttoncompare)
END_MESSAGE_MAP()




// CLaserDlg 메시지 처리기

BOOL CLaserDlg::OnInitDialog()
{
	CDialogEx::OnInitDialog();

	// 시스템 메뉴에 "정보..." 메뉴 항목을 추가합니다.

	// IDM_ABOUTBOX는 시스템 명령 범위에 있어야 합니다.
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

	// 이 대화 상자의 아이콘을 설정합니다.  응용 프로그램의 주 창이 대화 상자가 아닐 경우에는
	//  프레임워크가 이 작업을 자동으로 수행합니다.
	SetIcon(m_hIcon, TRUE);			// 큰 아이콘을 설정합니다.
	SetIcon(m_hIcon, FALSE);		// 작은 아이콘을 설정합니다.

	// TODO: 여기에 추가 초기화 작업을 추가합니다.
	InitSocket();
	m_Capture.open(0);   // 카메라 연결
	if (!m_Capture.isOpened()) AfxMessageBox(_T("There is no camera captured!"));

	m_Graph3D.Create(NULL, _T("3D Graph"),WS_CHILD | WS_VISIBLE | WS_BORDER, CRect(620, 20, 1100, 420), this, 1234);

	return TRUE;  // 포커스를 컨트롤에 설정하지 않으면 TRUE를 반환합니다.
}

void CLaserDlg::OnSysCommand(UINT nID, LPARAM lParam)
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

// 대화 상자에 최소화 단추를 추가할 경우 아이콘을 그리려면
//  아래 코드가 필요합니다.  문서/뷰 모델을 사용하는 MFC 애플리케이션의 경우에는
//  프레임워크에서 이 작업을 자동으로 수행합니다.

void CLaserDlg::OnPaint()
{

	TRACE("CglGraphWnd::OnPaint called\n");
	if (IsIconic())
	{
		CPaintDC dc(this); // 그리기를 위한 디바이스 컨텍스트입니다.

		SendMessage(WM_ICONERASEBKGND, reinterpret_cast<WPARAM>(dc.GetSafeHdc()), 0);

		// 클라이언트 사각형에서 아이콘을 가운데에 맞춥니다.
		int cxIcon = GetSystemMetrics(SM_CXICON);
		int cyIcon = GetSystemMetrics(SM_CYICON);
		CRect rect;
		GetClientRect(&rect);
		int x = (rect.Width() - cxIcon + 1) / 2;
		int y = (rect.Height() - cyIcon + 1) / 2;

		// 아이콘을 그립니다.
		dc.DrawIcon(x, y, m_hIcon);

	}
	else
	{
		// Mat 이미지인 m_Image를 화면 m_View에 출력해보자.
		if (m_Image.data != NULL) {
			CRect rect;
			CDC* pDC = m_View.GetDC();           // 출력한 부분의 DC 얻기
			m_View.GetClientRect(rect);               // 출력할 영역 얻기
			DisplayImage(pDC, rect, m_Image);  // 카메라에서 읽어들인 영상을 화면에 그리기
			ReleaseDC(pDC);

			// ---------------------------------------------------------------
			// 다음 소스를 통해 영상 데이터를 다루는 법을 익힌다.
			// ---------------------------------------------------------------
			// 칼라영상을 이진화 한다.

			pDC = m_BinView.GetDC();
			m_BinView.GetClientRect(rect);

			cv::Mat debug = m_Image.clone();

			std::vector<cv::Point2d> centers;
			std::vector<cv::Point2d> smoothedCenters;

			ExtractLaserCenter(m_Image, centers);
			SmoothCentersMovingAverage(centers, smoothedCenters, 7);
			DrawLaserCenterLine(debug, smoothedCenters);

			DisplayImage(pDC, rect, debug);

			m_BinView.ReleaseDC(pDC);

			CDialogEx::OnPaint();
		}
	}
}

// 사용자가 최소화된 창을 끄는 동안에 커서가 표시되도록 시스템에서
//  이 함수를 호출합니다.

HCURSOR CLaserDlg::OnQueryDragIcon()
{
	return static_cast<HCURSOR>(m_hIcon);
}


void CLaserDlg::OnBnClickedmotorsetangle()
{
	// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
	//------------- cmd /k : cmd 안닫기 > log.txt 2>&1 출력 저장  1 이랑 출력 2 에러출력 > 리다이렉션  & 채널 방향으로 이동------------////
	/*system(
		"cmd /k \""
		"\"D:\\project\\venv\\Scripts\\python.exe\" "
		"\"D:\\project\\move_motor.py\" "
		"180"
		"\""
	);*/
	x++;

	double D = 500.0;          // 벽까지 거리 mm
	double step = 1.0;         // x 1 증가 = 벽면 1mm 이동이라고 가정
	double wall_x = x * step;  // 벽면 목표 위치

	double theta_rad = atan(wall_x / D);

	double offset_deg = 100.0;
	double theta_deg = offset_deg + theta_rad * 180.0 / 3.141592653589793;

	CStringA msg;
	msg.Format("%.6f\n", theta_deg);   // Python으로 보낼 각도(deg)

	send(sock, msg.GetString(), msg.GetLength(), 0);

}

void CLaserDlg::InitSocket()
{
	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
	{
		AfxMessageBox(_T("WSAStartup failed"));
		return;
	}



	sock = socket(AF_INET, SOCK_STREAM, 0);
	if (sock == INVALID_SOCKET)
	{
		AfxMessageBox(_T("socket create failed"));
		return;
	}

	sockaddr_in server = {};
	server.sin_family = AF_INET;
	server.sin_port = htons(9999);
	server.sin_addr.s_addr = inet_addr("127.0.0.1");

	if (connect(sock, (sockaddr*)&server, sizeof(server)) == SOCKET_ERROR)
	{
		AfxMessageBox(_T("Python motor server connect failed"));
		closesocket(sock);
		sock = INVALID_SOCKET;
		return;
	}

	AfxMessageBox(_T("Python motor server connected"));
}

void CLaserDlg::FillBitmapInfo(BITMAPINFO* bmi, int width, int height, int bpp, int origin)
{
	assert(bmi && width >= 0 && height >= 0 && (bpp == 8 || bpp == 24 || bpp == 32));
	BITMAPINFOHEADER* bmih = &(bmi->bmiHeader);
	memset(bmih, 0, sizeof(*bmih));
	bmih->biSize = sizeof(BITMAPINFOHEADER);
	bmih->biWidth = width;
	bmih->biHeight = origin ? abs(height) : -abs(height);
	bmih->biPlanes = 1;
	bmih->biBitCount = (unsigned short)bpp;
	bmih->biCompression = BI_RGB;
	if (bpp == 8) {
		RGBQUAD* palette = bmi->bmiColors;
		for (int i = 0; i < 256; i++) {
			palette[i].rgbBlue = palette[i].rgbGreen = palette[i].rgbRed = (BYTE)i;
			palette[i].rgbReserved = 0;
		}
	}
}

void CLaserDlg::DisplayImage(CDC* pDC, CRect rect, Mat& srcimg)
{
	Mat img;
	int step = ((int)(rect.Width() / 4)) * 4; // 4byte 단위조정해야 영상이 기울어지지 않는다.

	if (srcimg.empty()) return;
	resize(srcimg, img, Size(step, rect.Height()));
	uchar buffer[sizeof(BITMAPINFOHEADER) * 1024];
	BITMAPINFO* bmi = (BITMAPINFO*)buffer;

	int bmp_w = img.cols;
	int bmp_h = img.rows;
	int depth = img.depth();
	int channels = img.channels();
	int bpp = 8 * channels;

	FillBitmapInfo(bmi, bmp_w, bmp_h, bpp, 0);

	int from_x = MIN(0, bmp_w - 1);
	int from_y = MIN(0, bmp_h - 1);
	int sw = MAX(MIN(bmp_w - from_x, rect.Width()), 0);
	int sh = MAX(MIN(bmp_h - from_y, rect.Height()), 0);

	SetDIBitsToDevice(pDC->m_hDC, rect.left, rect.top, sw, sh, from_x, from_y, 0, sh, img.data + from_y * img.step, bmi, 0);
	img.release();
}

UINT ThreadImageCaptureFunc(LPVOID param)
{
	CLaserDlg* pDlg = (CLaserDlg*)param;
	while (pDlg->m_bThreadFlag) {
		pDlg->m_Capture >> pDlg->m_Image;  // 영상 획득
		pDlg->Invalidate(FALSE);                     // OnPaint()에서 이미지 출력
	}
	return 0;
}
void CLaserDlg::OnBnClickedCamStart()
{
	// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
	m_bThreadFlag = TRUE;

	CWinThread* pThread = ::AfxBeginThread(ThreadImageCaptureFunc, this);
}

void CLaserDlg::OnBnClickedCamStop()
{
	// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
	m_bThreadFlag = FALSE;
	
}

void CLaserDlg::OnBnClickedImgLoad()
{
	// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
	// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.

	wchar_t szFilter[] = _T("Image (*.BMP) | *.BMP;*.GIF;*.JPG | All Files(*.*)|*.*||");
	CFileDialog dlg(TRUE, _T("bmp"), _T("test"), OFN_HIDEREADONLY, szFilter);

	if (dlg.DoModal() == IDOK) {
		CT2CA ansiStr(dlg.GetPathName().GetBuffer(0));  // Unicode T to Ascii
		std::string filename(ansiStr);
		m_Image = imread(filename, 1); // 1 for color
		Invalidate(FALSE);

	}
}

	void CLaserDlg::OnBnClickedImgSave()
	{
		// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.

		wchar_t szFilter[] = _T("Image (*.BMP) | *.BMP;*.GIF;*.JPG | All Files(*.*)|*.*||");
		CFileDialog dlg(FALSE, _T("bmp"), _T("test"), OFN_HIDEREADONLY, szFilter);

		if (dlg.DoModal() == IDOK) {
			// flip(m_Image, m_Image, 0); // vertical
			std::string filename(CT2CA(dlg.GetPathName()));  // 유니코드변환
			//CStringA filename(dlg.GetPathName().GetBuffer(0));
			imwrite(filename, m_Image);
		}
	}

	

	void CLaserDlg::DrawLaserCenterLine(
		cv::Mat& img,
		const std::vector<cv::Point2d>& centers)
	{
		if (img.empty() || centers.size() < 2) return;

		for (size_t i = 1; i < centers.size(); i++)
		{
			cv::line(
				img,
				cv::Point((int)std::round(centers[i - 1].x),
					(int)std::round(centers[i - 1].y)),
				cv::Point((int)std::round(centers[i].x),
					(int)std::round(centers[i].y)),
				cv::Scalar(0, 255, 0),
				1
			);
		}
	}


	void CLaserDlg::SaveLaserCenterCSV(
		const std::string& filename,
		int scanIndex,
		double motorAngleDeg,
		const std::vector<cv::Point2d>& centers)
	{
		std::ofstream file(filename, std::ios::app);

		if (!file.is_open()) return;

		for (const auto& p : centers)
		{
			file << scanIndex << ","
				<< motorAngleDeg << ","
				<< p.x << ","
				<< p.y << "\n";
		}

		file.close();
	}


	void CLaserDlg::ExtractLaserCenter(
		const cv::Mat& src,
		std::vector<cv::Point2d>& centers)
	{
		centers.clear();
		if (src.empty()) return;

		cv::Mat gray;
		cv::cvtColor(src, gray, cv::COLOR_BGR2GRAY);

		cv::Mat blur;
		cv::GaussianBlur(gray, blur, cv::Size(5, 5), 1.5);

		cv::Mat lap;
		cv::Laplacian(blur, lap, CV_16S, 3);

		int minAbsVal = 15;      // 작은 노이즈 제거
		double minWidth = 5.0;   // 레이저 최소 폭
		double maxWidth = 40.0;  // 레이저 최대 폭

		for (int x = 0; x < lap.cols; x++) //x축 한 줄에 대해 y 방향 한줄을 계산해서 엣지를 찾는 것
		{
			std::vector<double> edges;

			for (int y = 0; y < lap.rows - 1; y++)
			{
				short v1 = lap.at<short>(y, x);
				short v2 = lap.at<short>(y + 1, x); //레이저 가로기 때문에 1아래하고 비교

				if (std::abs(v1) < minAbsVal && std::abs(v2) < minAbsVal)   //기준보다 값이 작으면  좌표 지우고
					continue;

				if ((v1 > 0 && v2 < 0) || (v1 < 0 && v2 > 0)) //0보다 크고 0보다 작아지는 값을 가지거나 0보다 작고 0보다 커지는 값을 가진 픽셀들을 이용하여
				{
					double y1 = y;
					double y2 = y + 1;

					double edgeY = y1 + (0.0 - v1) * (y2 - y1) / (double)(v2 - v1); //선형을 통해서 정확한 엣지를 구한다
					edges.push_back(edgeY);
				}
			}

			if (edges.size() < 2) continue;

			bool found = false;
			double bestCenter = 0.0;
			double bestScore = -1.0;

			for (size_t i = 0; i < edges.size() - 1; i++)
			{
				double e1 = edges[i];
				double e2 = edges[i + 1];
				double width = e2 - e1; //검출된 두 엣지 넓이를 구함

				if (width < minWidth || width > maxWidth) //너무 좁은 엣지와 너무 넓은 엣지는 제거
					continue;

				int yMid = (int)((e1 + e2) * 0.5); //두 엣지의 중간 좌표를 이용해서 중심선 구하기
				if (yMid < 0 || yMid >= gray.rows) continue; //중심선의 좌표가  0 이하거나 최대 값이면 버리기

				// 에지 사이가 밝은 레이저인지 확인
				double brightness = gray.at<uchar>(yMid, x);

				if (brightness > bestScore)  //밝지 않은 레이저면 버리기 
				{
					bestScore = brightness;
					bestCenter = (e1 + e2) * 0.5;
					found = true;
				}
			}

			if (found)
			{
				centers.push_back(cv::Point2d(x, bestCenter)); //가장 적합해보이는 엣지 검출해서 센터에 저장
			}
		}
		
	}

	void CLaserDlg::MakeLaplacianEdgeImage(const cv::Mat& src, cv::Mat& dst)
	{
		if (src.empty()) return;

		cv::Mat gray;
		cv::cvtColor(src, gray, cv::COLOR_BGR2GRAY);

		cv::Mat blur;
		cv::GaussianBlur(gray, blur, cv::Size(5, 5), 1.2);

		cv::Mat lap16;
		cv::Laplacian(blur, lap16, CV_16S, 3);

		cv::Mat absLap;
		cv::convertScaleAbs(lap16, absLap);

		cv::Mat bin;
		cv::threshold(absLap, bin, 40, 255, cv::THRESH_BINARY);

		cv::cvtColor(bin, dst, cv::COLOR_GRAY2BGR);
	}

	void CLaserDlg::SmoothCentersMovingAverage(
		const std::vector<cv::Point2d>& input,
		std::vector<cv::Point2d>& output,
		int windowSize)
	{
		output.clear();
		if (input.empty()) return;

		int half = windowSize / 2;

		for (int i = 0; i < (int)input.size(); i++)
		{
			double sumX = 0.0;
			double sumY = 0.0;
			int count = 0;

			for (int j = i - half; j <= i + half; j++)
			{
				if (j >= 0 && j < (int)input.size())
				{
					sumX += input[j].x;
					sumY += input[j].y;
					count++;
				}
			}

			output.push_back(cv::Point2d(input[i].x, sumY / count));
		}
	}

	void CLaserDlg::RunAutoScan(
		const std::string& outputPointCloudName)
	{
		// 캘리브레이션
		cv::Mat cameraMatrix, distCoeffs;
		cv::FileStorage fs("camera.yml", cv::FileStorage::READ);
		fs["cameraMatrix"] >> cameraMatrix;
		fs["distCoeffs"] >> distCoeffs;
		fs.release();

		std::string csvName;

		if (outputPointCloudName == "reference_point_cloud.csv")
			csvName = "reference_scan_points.csv";
		else
			csvName = "object_scan_points.csv";

		std::ofstream header(csvName);
		header << "scan_index,motor_angle_deg,u,v\n";
		header.close();

		//270mm 
		
		double D = WALL_D;
		double step = SCAN_STEP_MM;
		double offsetDeg = LASER_ZERO_DEG;
		double startWallX = START_WALL_X;

		for (int i = 0; i < scanCount; i++)
		{
			double wall_x = startWallX + i * step;
			double theta_rad = atan(wall_x / D);
			double theta_deg = offsetDeg + theta_rad * 180.0 / PI;

			CStringA msg;
			msg.Format("%.6f\n", theta_deg);
			send(sock, msg.GetString(), msg.GetLength(), 0);

			Sleep(500);

			cv::Mat frame;
			m_Capture >> frame;
			if (frame.empty()) continue;

			cv::Mat undistorted;
			cv::undistort(frame, undistorted, cameraMatrix, distCoeffs);

			std::vector<cv::Point2d> centers;
			std::vector<cv::Point2d> smoothCenters;

			ExtractLaserCenter(undistorted, centers);
			SmoothCentersMovingAverage(centers, smoothCenters, 7);

			SaveLaserCenterCSV(csvName, i, theta_deg, smoothCenters);

			CString bmpName;
			bmpName.Format(_T("scan_%03d.bmp"), i);

			std::string saveName = CT2CA(bmpName);
			cv::imwrite(saveName, undistorted);

			m_Image = undistorted.clone();
			PostMessage(WM_UPDATE_IMAGE);
		}

		ConvertScanCSVToPointCloud(
			csvName,
			outputPointCloudName);

		AfxMessageBox(_T("Auto scan + triangulation finished"));
	}
	

	

	LRESULT CLaserDlg::OnUpdateImage(WPARAM wParam, LPARAM lParam)
	{
		Invalidate(FALSE);
		UpdateWindow();
		return 0;
	}

	void CLaserDlg::RunCameraCalibration()
	{
		cv::Size boardSize(9, 6);       // 내부 코너 개수
		float squareSize = 11.0f;       // 한 칸 크기 mm

		std::vector<std::vector<cv::Point3f>> objectPoints; // 실제 코너 좌표
		std::vector<std::vector<cv::Point2f>> imagePoints; //2차원 좌표 묶음(코너)의 묶음(이미지)

		std::vector<cv::Point3f> obj;

		for (int y = 0; y < boardSize.height; y++)
		{
			for (int x = 0; x < boardSize.width; x++)
			{
				obj.push_back(cv::Point3f(
					x * squareSize,
					y * squareSize,
					0.0f
				));
			}
		}

		cv::Size imageSize;

		for (int i = 0; i < 20; i++)
		{
			CString filename;
			filename.Format(_T("calib_%03d.bmp"), i);

			std::string name = CT2CA(filename);
			cv::Mat img = cv::imread(name);

			if (img.empty()) continue;

			imageSize = img.size();

			cv::Mat gray;
			cv::cvtColor(img, gray, cv::COLOR_BGR2GRAY);

			std::vector<cv::Point2f> corners;

			bool found = cv::findChessboardCorners(
				gray,
				boardSize,
				corners
			);

			if (found)
			{
				cv::cornerSubPix(
					gray,
					corners,
					cv::Size(11, 11), //코너 주변 픽셀 범위 +-
					cv::Size(-1, -1), //무시 영역 없음
					cv::TermCriteria(
						cv::TermCriteria::EPS + cv::TermCriteria::COUNT, //EPS 0.001 오차 허용
						30,
						0.001
					)//종료 조건 30번 반복하거나 움직인 량이 0.001 픽셀보다 작아지면
				);//주변 밝기 기울기로 코너 근처에서 오차가 최소화 되는 위치를 계산

				imagePoints.push_back(corners);
				objectPoints.push_back(obj);
			}
		}

		if (imagePoints.size() < 10)
		{
			AfxMessageBox(_T("Calibration images are not enough"));
			return;
		}

		cv::Mat cameraMatrix;
		cv::Mat distCoeffs;
		std::vector<cv::Mat> rvecs, tvecs;

		double rms = cv::calibrateCamera(
			objectPoints,//실제 좌표
			imagePoints,//영상좌표
			imageSize,//영상 사이즈
			cameraMatrix,//카메라 메트릭스 f
			distCoeffs,// 왜곡계수
			rvecs, //Rotation Vector 체커보드가 얼마나 회전했는가
			tvecs //Translation Vector 체커보드 원점이 카메라 좌표계에서 어디 있는가
		);

		cv::FileStorage fs("camera.yml", cv::FileStorage::WRITE);
		fs << "cameraMatrix" << cameraMatrix;
		fs << "distCoeffs" << distCoeffs;
		fs << "rms" << rms;
		fs.release();

		CString msg;
		msg.Format(_T("Calibration done. RMS = %.4f"), rms);
		AfxMessageBox(msg);
	}


	void CLaserDlg::OnBnClickedCalibration()
	{
		static int calibIndex = 0;

		cv::Mat frame;
		m_Capture >> frame;

		if (frame.empty())
		{
			AfxMessageBox(_T("No frame"));
			return;
		}

		cv::Size boardSize(9, 6);

		cv::Mat gray;
		cv::cvtColor(frame, gray, cv::COLOR_BGR2GRAY);

		std::vector<cv::Point2f> corners;

		bool found = cv::findChessboardCorners(
			gray,
			boardSize,
			corners
		);

		cv::Mat display = frame.clone();

		if (found)
		{
			cv::drawChessboardCorners(
				display,
				boardSize,
				corners,
				found);

			printf("FOUND\n");
		}
		else
		{
			printf("NOT FOUND\n");
		}

		CString filename;
		filename.Format(_T("calib_%03d.bmp"), calibIndex++);

		std::string name = CT2CA(filename);
		cv::imwrite(name, frame);

		m_Image = display.clone();
		Invalidate(FALSE);
	}

	void CLaserDlg::OnBnClickedCalibRun()
	{
		RunCameraCalibration();
	}
	

	void CLaserDlg::ConvertScanCSVToPointCloud(
		const std::string& scanCsvName,
		const std::string& pointCloudName)
	{
		cv::Mat cameraMatrix, distCoeffs;

		cv::FileStorage fs("camera.yml", cv::FileStorage::READ);
		if (!fs.isOpened())
		{
			AfxMessageBox(_T("camera.yml open failed"));
			return;
		}

		fs["cameraMatrix"] >> cameraMatrix;
		fs["distCoeffs"] >> distCoeffs;
		fs.release();

		if (cameraMatrix.empty())
		{
			AfxMessageBox(_T("cameraMatrix is empty"));
			return;
		}

		double fx = cameraMatrix.at<double>(0, 0);
		double fy = cameraMatrix.at<double>(1, 1);
		double cx = cameraMatrix.at<double>(0, 2);
		double cy = cameraMatrix.at<double>(1, 2);

		std::ifstream in(scanCsvName);
		if (!in.is_open())
		{
			AfxMessageBox(_T("laser_scan_points.csv open failed"));
			return;
		}

		std::ofstream out(pointCloudName);
		if (!out.is_open())
		{
			AfxMessageBox(_T("point_cloud.csv open failed"));
			return;
		}

		out << "scan_index,motor_angle_deg,u,v,x,y,z\n";

		std::string line;
		std::getline(in, line); // header skip

		// ============================
		// 실측해서 수정해야 하는 값들
		// ============================
		double b = 225.0;                 // 레이저 회전축-카메라 중심 거리 mm
		double laserZeroDeg = 100.0;     // 기준 레이저 각도 보정 값
		double cameraPitchDeg = 0;     // 카메라가 위로 들린 각도, 일단 0으로 시작  25.4
		//double startWallX = 30.0;

		const double DEG2RAD = 3.14159265358979323846 / 180.0;

		int count = 0;

		while (std::getline(in, line))
		{
			if (line.empty()) continue;

			std::stringstream ss(line);
			std::string token;

			int scanIndex;
			double motorAngleDeg;
			double u, v;

			std::getline(ss, token, ',');
			scanIndex = std::stoi(token);

			std::getline(ss, token, ',');
			motorAngleDeg = std::stod(token);

			std::getline(ss, token, ',');
			u = std::stod(token);

			std::getline(ss, token, ',');
			v = std::stod(token);

			double alpha = (motorAngleDeg - laserZeroDeg) * DEG2RAD;
			cv::Vec3d ray((u - cx) / fx, (v - cy) / fy, 1.0); //카메라 광선

			// 현재 모터 각도에서의 레이저 평면
			cv::Vec3d n = GetLaserPlaneNormal(motorAngleDeg);  //법선벡터
			double d = GetLaserPlaneD(motorAngleDeg);  //평면의 d값
			

			//광삼각 카메라 광선과 레이저 평면의 교점을 구하는 과정
			double denom = n.dot(ray); //nt r
			if (std::abs(denom) < 1e-6) continue;//카메라 뒤 쪽 교점 제거

			double t = -d / denom; //레이저 평면 
			if (t <= 0) continue;

			double x = ray[0] * t; //카메라광선
			double y = ray[1] * t; //
			double z = ray[2] * t; // 카메라 광선

			out << scanIndex << ","
				<< motorAngleDeg << ","
				<< u << ","
				<< v << ","
				<< x << ","
				<< y << ","
				<< z << "\n";

			count++;
		}

		in.close();
		out.close();

		CString msg;
		msg.Format(_T("Triangulation finished\nPoint count: %d"), count);
		AfxMessageBox(msg);
	}
	void CLaserDlg::OnStnClickedViewBin()
	{
		// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
	}


	void CLaserDlg::DrawPointCloudPreview()
	{
		cv::Mat canvas(600, 800, CV_8UC3, cv::Scalar(255, 255, 255));

		std::ifstream file("point_cloud.csv");
		if (!file.is_open())
		{
			AfxMessageBox(_T("point_cloud.csv open failed"));
			return;
		}

		std::string line;
		std::getline(file, line);

		std::vector<cv::Point2d> pts;
		while (std::getline(file, line))
		{
			std::stringstream ss(line);
			std::string token;
			double scanIndex, motorAngle, u, v, x, y, z;

			std::getline(ss, token, ','); scanIndex = std::stod(token);
			std::getline(ss, token, ','); motorAngle = std::stod(token);
			std::getline(ss, token, ','); u = std::stod(token);
			std::getline(ss, token, ','); v = std::stod(token);
			std::getline(ss, token, ','); x = std::stod(token);
			std::getline(ss, token, ','); y = std::stod(token);
			std::getline(ss, token, ','); z = std::stod(token);

			pts.push_back(cv::Point2d(x, z)); // X-Z 투영
		}

		file.close();

		for (auto& p : pts)
		{
			int px = (int)(p.x * 3.0 + 400);
			int py = (int)(600 - (p.y * 1.5));

			if (px >= 0 && px < 800 && py >= 0 && py < 600)
				cv::circle(canvas, cv::Point(px, py), 1, cv::Scalar(0, 0, 0), -1);
		}

		m_Image = canvas.clone();
		Invalidate(FALSE);
	}


	void CLaserDlg::LoadPointCloudToGL()
	{
		m_Graph3D.InitGraph();
		m_Graph3D.m_nGraphType = G3D_POINTS;

		std::ifstream file("object_point_cloud.csv");
		if (!file.is_open())
		{
			AfxMessageBox(_T("object_point_cloud.csv open failed"));
			return;
		}

		std::string line;
		std::getline(file, line);

		while (std::getline(file, line))
		{
			if (line.empty()) continue;

			std::stringstream ss(line);
			std::string token;

			double scanIndex, motorAngle, u, v, x, y, z;

			std::getline(ss, token, ','); scanIndex = std::stod(token);
			std::getline(ss, token, ','); motorAngle = std::stod(token);
			std::getline(ss, token, ','); u = std::stod(token);
			std::getline(ss, token, ','); v = std::stod(token);
			std::getline(ss, token, ','); x = std::stod(token);
			std::getline(ss, token, ','); y = std::stod(token);
			std::getline(ss, token, ','); z = std::stod(token);

			m_Graph3D.addXYZ(-(float)y, (float)x, -(float)z);
		}

		file.close();

		m_Graph3D.m_NumVertexX = (unsigned int)m_Graph3D.m_VertexList.size();
		m_Graph3D.m_NumVertexY = 1;

		m_Graph3D.SetPointCloudMode();

		m_Graph3D.ShowWindow(SW_SHOW);
		m_Graph3D.SetViewRange(-300, 300, -300, 300, -800, -500 );

		m_Graph3D.Invalidate(FALSE);
		m_Graph3D.RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);

		CString str;
		str.Format(_T("Vertex Count = %d"),
			(int)m_Graph3D.m_VertexList.size());
		//디버그용
		//AfxMessageBox(str);
	}

	void CLaserDlg::LoadCamparePointCloudToGL()
	{
		m_Graph3D.InitGraph();
		m_Graph3D.m_nGraphType = G3D_POINTS;

		std::ifstream file("height_map.csv");
		if (!file.is_open())
		{
			AfxMessageBox(_T("height_map.csv open failed"));
			return;
		}

		std::string line;
		std::getline(file, line);

		while (std::getline(file, line))
		{
			if (line.empty()) continue;

			std::stringstream ss(line);
			std::string token;

			double scanIndex, motorAngle, u, v, x, y, height;

			std::getline(ss, token, ','); scanIndex = std::stod(token);
			
			std::getline(ss, token, ','); u = std::stod(token);
			std::getline(ss, token, ','); v = std::stod(token);
			std::getline(ss, token, ','); x = std::stod(token);
			std::getline(ss, token, ','); y = std::stod(token);
			std::getline(ss, token, ','); height = std::stod(token);

			m_Graph3D.addXYZ(-(float)y, (float)x, (float)height);
		}

		file.close();

		m_Graph3D.m_NumVertexX = (unsigned int)m_Graph3D.m_VertexList.size();
		m_Graph3D.m_NumVertexY = 1;

		m_Graph3D.SetPointCloudMode();

		m_Graph3D.ShowWindow(SW_SHOW);
		m_Graph3D.SetViewRange(-300,300, -300, 300, -180, 120);

		m_Graph3D.Invalidate(FALSE);
		m_Graph3D.RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);

		CString str;
		str.Format(_T("Vertex Count = %d"),
			(int)m_Graph3D.m_VertexList.size());
		//디버그용
		//AfxMessageBox(str);
	}

	void CLaserDlg::OnBnClickedGlviewbutton()
	{
		// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
		LoadPointCloudToGL();
	}


	void CLaserDlg::MakeHeightMap()
	{
		std::ifstream ref("reference_point_cloud.csv");
		std::ifstream obj("object_point_cloud.csv");

		if (!ref.is_open()) {
			AfxMessageBox(_T("reference open failed"));
			return;
		}

		if (!obj.is_open()) {
			AfxMessageBox(_T("object open failed"));
			return;
		}

		std::ofstream out("height_map.csv");
		out << "scan,u,v,x,y,height\n";

		// key = (scan_index, rounded u)
		std::map<std::pair<int, int>, cv::Vec3d> refMap;
		std::map<std::pair<int, int>, cv::Vec3d> refPixelMap;

		std::string line;
		std::getline(ref, line); // header skip

		while (std::getline(ref, line))
		{
			if (line.empty()) continue;

			std::stringstream ss(line);
			std::string token;

			int scan;
			double angle, u, v, x, y, z;

			std::getline(ss, token, ','); scan = std::stoi(token);
			std::getline(ss, token, ','); angle = std::stod(token);
			std::getline(ss, token, ','); u = std::stod(token);
			std::getline(ss, token, ','); v = std::stod(token);
			std::getline(ss, token, ','); x = std::stod(token);
			std::getline(ss, token, ','); y = std::stod(token);
			std::getline(ss, token, ','); z = std::stod(token);

			int uKey = (int)std::round(u);

			refMap[{scan, uKey}] = cv::Vec3d(x, y, z);
			refPixelMap[{scan, uKey}] = cv::Vec3d(u, v, 0);
		}

		std::getline(obj, line); // header skip

		int count = 0;

		while (std::getline(obj, line))
		{
			if (line.empty()) continue;

			std::stringstream ss(line);
			std::string token;

			int scan;
			double angle, u, v, xObj, yObj, zObj;

			std::getline(ss, token, ','); scan = std::stoi(token);
			std::getline(ss, token, ','); angle = std::stod(token);
			std::getline(ss, token, ','); u = std::stod(token);
			std::getline(ss, token, ','); v = std::stod(token);
			std::getline(ss, token, ','); xObj = std::stod(token);
			std::getline(ss, token, ','); yObj = std::stod(token);
			std::getline(ss, token, ','); zObj = std::stod(token);

			int uKey = (int)std::round(u);
			auto key = std::make_pair(scan, uKey);

			auto it = refMap.find(key);
			if (it == refMap.end()) continue;

			cv::Vec3d pRef = it->second;

			double height = pRef[2] - zObj;  // zRef - zObj

			out << scan << ","
				<< u << ","
				<< v << ","
				<< xObj << ","
				<< yObj << ","
				<< height << "\n";

			count++;
		}

		ref.close();
		obj.close();
		out.close();

		CString msg;
		msg.Format(_T("Height Map Created\nMatched Points=%d"), count);
		AfxMessageBox(msg);

	}
	void CLaserDlg::OnBnClickedMakeHeightmap()
	{
		// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
		MakeHeightMap();
	}

	void CLaserDlg::OnBnClickedReferencescan()
	{
		// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
		AutoScanParam* p = new AutoScanParam;
		p->pDlg = this;
		p->outputPointCloudName = "reference_point_cloud.csv";

		AfxBeginThread(AutoScanThreadFunc, p);
	}

	void CLaserDlg::OnBnClickedObjectscan()
	{
		// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
		AutoScanParam* p = new AutoScanParam;
		p->pDlg = this;
		p->outputPointCloudName = "object_point_cloud.csv";

		AfxBeginThread(AutoScanThreadFunc, p);
	}

	void CLaserDlg::OnBnClickedGlviewbuttoncompare()
	{
		// TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
		LoadCamparePointCloudToGL();
	}

	
	const double DEG2RAD = 3.14159265358979323846 / 180.0;


	//모터 회전 시에 레이저 평면 회전 계산 라디안 기준
	//법선 벡터
	cv::Vec3d GetLaserPlaneNormal(double motorAngleDeg)
	{
		double theta = (motorAngleDeg - LASER_ZERO_DEG) * DEG2RAD_GLOBAL;
		cv::Vec3d n(0.0, -cos(theta), sin(theta));
		return n / cv::norm(n);

	}
	//기준 점
	double GetLaserPlaneD(double motorAngleDeg)
	{
		double theta = (motorAngleDeg - LASER_ZERO_DEG) * DEG2RAD_GLOBAL;
		cv::Vec3d n(0.0, -cos(theta), sin(theta));
		n = n / cv::norm(n);

		cv::Vec3d P0(0.0, -LASER_Y, 0.0);
		return -n.dot(P0);
	}