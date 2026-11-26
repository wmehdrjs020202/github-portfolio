// CapstoneDlg.cpp: 구현 파일
//

#include "pch.h"
#include "framework.h"
#include "Capstone.h"
#include "CapstoneDlg.h"
#include "afxdialogex.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

#include <pylon/PylonIncludes.h>
#include <opencv2/opencv.hpp>
#include "SurfMatcher.h"
#include <vector>

#include <mysql.h>
#include <cstdio>

using namespace Pylon;
using namespace GenApi;
using namespace cv;

//MySQL 전역 DB 접속 정보 상수
static const char* DB_HOST = "127.0.0.1";
static const char* DB_USER = "YOUR_DB_USER";
static const char* DB_PASS = "";
static const char* DB_NAME = "inspection_example";

void MySQLDB(int partIdx,
    const PartProfile& prof,
    int defectPix,
    int defectCnt,
    bool isNg,
    const CString& imgSrcPath,
    const CString& imgResultPath)
{
    // MYSQL 핸들 생성
    MYSQL* conn = mysql_init(nullptr);
    if (!conn) {
        AfxMessageBox(L"mysql_init 실패");
        return;
    }

    // MySQL 서버 접속
    if (!mysql_real_connect(conn,
        DB_HOST,
        DB_USER,
        DB_PASS,
        DB_NAME,
        3306,
        nullptr, 0))
    {
        CString msg;
        msg.Format(L"mysql_real_connect 실패: %S", mysql_error(conn));
        AfxMessageBox(msg, MB_ICONERROR);
        mysql_close(conn);
        return;
    }

    // 3) ROI 문자
    char roiBuf[4];
    roiBuf[0] = 'A' + partIdx;
    roiBuf[1] = '\0';

    // CString -> UTF-8 char*
    CStringA srcA(imgSrcPath, CP_UTF8);
    CStringA resA(imgResultPath, CP_UTF8);

    const char* srcStr = (const char*)srcA;
    const char* resStr = (const char*)resA;

    // 판정 문자열
    const char* judgeStr = isNg ? "NG" : "OK";

    // INSERT 쿼리 만들기
    char query[1024];
    sprintf_s(query, sizeof(query),
        "INSERT INTO roi_result "
        "(datetime, roi, feat_ref, feat_test, defect_pixels, defect_count, "
        " judge, img_src, img_result) "
        "VALUES (NOW(), '%s', %d, %d, %d, %d, '%s', '%s', '%s')",
        roiBuf,              // roi
        prof.kpRefCount,     // feat_ref
        prof.kpTestCount,    // feat_test
        defectPix,           // defect_pixels
        defectCnt,           // defect_count
        judgeStr,            // judge
        srcStr,              // img_src
        resStr);             // img_result

    // 실행
    if (mysql_query(conn, query) != 0) {
        CString msg;
        msg.Format(L"INSERT 실패: %S", mysql_error(conn));
        AfxMessageBox(msg, MB_ICONERROR);
    }

    mysql_close(conn);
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



CCapstoneDlg::CCapstoneDlg(CWnd* pParent /*=nullptr*/)
    : CDialogEx(IDD_CAPSTONE_DIALOG, pParent)
{
    m_hIcon = AfxGetApp()->LoadIcon(IDR_MAINFRAME);
    m_pCamera = nullptr;
    m_bRun = FALSE;
    m_curRoiPart = PART_A;
    m_roiEditing = false;

    // 아두이노 연동 코드
    m_hComm = INVALID_HANDLE_VALUE;
    m_bSerial = false;
}

void CCapstoneDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_PIC1, m_picCam);
    DDX_Control(pDX, IDC_PIC_ROI, m_picROI);
    DDX_Control(pDX, IDC_PIC_STAGE1, m_picStage1);
    DDX_Control(pDX, IDC_PIC_STAGE2, m_picStage2);
    DDX_Control(pDX, IDC_PIC_STAGE3, m_picStage3);
    DDX_Control(pDX, IDC_PIC_STAGE4, m_picStage4);
    DDX_Control(pDX, IDC_LIST_RESULT, m_listResult);
}

BEGIN_MESSAGE_MAP(CCapstoneDlg, CDialogEx)
    ON_WM_SYSCOMMAND()
    ON_WM_PAINT()
    ON_WM_QUERYDRAGICON()
    ON_WM_DESTROY()
    ON_BN_CLICKED(IDC_CAM_START, &CCapstoneDlg::OnBnClickedCamStart)
    ON_BN_CLICKED(IDC_CAM_STOP, &CCapstoneDlg::OnBnClickedCamStop)
    ON_BN_CLICKED(IDC_BTN_ROI, &CCapstoneDlg::OnBnClickedBtnRoi)
    ON_BN_CLICKED(IDC_BTN_A, &CCapstoneDlg::OnBnClickedBtnA)
    ON_BN_CLICKED(IDC_BTN_B, &CCapstoneDlg::OnBnClickedBtnB)
    ON_BN_CLICKED(IDC_BTN_C, &CCapstoneDlg::OnBnClickedBtnC)
    ON_BN_CLICKED(IDC_BTN_D, &CCapstoneDlg::OnBnClickedBtnD)
    ON_BN_CLICKED(IDC_BTN_E, &CCapstoneDlg::OnBnClickedBtnE)
    ON_BN_CLICKED(IDC_GSTART, &CCapstoneDlg::OnBnClickedGstart)
    ON_BN_CLICKED(IDC_DIFF, &CCapstoneDlg::OnBnClickedDiff)
    ON_BN_CLICKED(IDC_ALL, &CCapstoneDlg::OnBnClickedAll)
    ON_BN_CLICKED(IDC_M1STEP, &CCapstoneDlg::OnBnClickedM1step)
    ON_BN_CLICKED(IDC_M1STEP2, &CCapstoneDlg::OnBnClickedM1step2)
    ON_BN_CLICKED(IDC_M1STEP3, &CCapstoneDlg::OnBnClickedM1step3)
END_MESSAGE_MAP()



// ===================== CCapstoneDlg 메시지 처리기 =====================

BOOL CCapstoneDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();

    // 시스템 메뉴에 "정보..." 메뉴 항목 추가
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

    SetIcon(m_hIcon, TRUE);   // 큰 아이콘
    SetIcon(m_hIcon, FALSE);  // 작은 아이콘

    try
    {
        PylonInitialize();

        CTlFactory& tlFactory = CTlFactory::GetInstance();
        DeviceInfoList_t devs;
        if (tlFactory.EnumerateDevices(devs) == 0)
        {
            MessageBox(L"Basler 카메라를 찾을 수 없습니다.", L"오류", MB_ICONERROR);
        }
        else
        {
            m_pCamera = new CInstantCamera(tlFactory.CreateDevice(devs[0]));
        }
    }
    catch (...)
    {
        MessageBox(L"Pylon 초기화 오류", L"오류", MB_ICONERROR);
    }

    // 부품별 기준영상/파라미터/정상영상 초기값
    InitParts();

    // 리스트 초기화
    m_listResult.SetExtendedStyle(
        m_listResult.GetExtendedStyle() |
        LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);

    m_listResult.InsertColumn(0, L"#", LVCFMT_RIGHT, 40);
    m_listResult.InsertColumn(1, L"ROI", LVCFMT_CENTER, 50);
    m_listResult.InsertColumn(2, L"특징점(원본)", LVCFMT_RIGHT, 180);
    m_listResult.InsertColumn(3, L"특징점(검사)", LVCFMT_RIGHT, 180);
    m_listResult.InsertColumn(4, L"결함픽셀", LVCFMT_RIGHT, 80);
    m_listResult.InsertColumn(5, L"결함개수", LVCFMT_RIGHT, 80);
    m_listResult.InsertColumn(6, L"판정", LVCFMT_CENTER, 60);
    m_listResult.InsertColumn(7, L"결함률(%)", LVCFMT_RIGHT, 80);


    OpenSerialPort(); // 아두이노 
    return TRUE;
}

void CCapstoneDlg::OnSysCommand(UINT nID, LPARAM lParam)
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

void CCapstoneDlg::OnPaint()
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

HCURSOR CCapstoneDlg::OnQueryDragIcon()
{
    return static_cast<HCURSOR>(m_hIcon);
}

void CCapstoneDlg::OnDestroy()
{
    CDialogEx::OnDestroy();

    m_bRun = FALSE;

    if (m_pCamera)
    {
        try
        {
            if (m_pCamera->IsGrabbing())
                m_pCamera->StopGrabbing();
            if (m_pCamera->IsOpen())
                m_pCamera->Close();
        }
        catch (...) {}

        delete m_pCamera;
        m_pCamera = nullptr;
    }

    try { PylonTerminate(); }
    catch (...) {}

    CloseSerialPort(); // 아두이노 시리얼 닫기
}

UINT GrabThread(LPVOID pParam)
{
    CCapstoneDlg* pDlg = (CCapstoneDlg*)pParam;
    if (!pDlg || !pDlg->m_pCamera) return 0;

    while (pDlg->m_bRun)
    {
        if (!pDlg->m_pCamera->IsGrabbing())
            break;

        CGrabResultPtr grab;
        try {
            if (!pDlg->m_pCamera->RetrieveResult(50, grab, TimeoutHandling_Return))
                continue;
        }
        catch (...) {
            continue;
        }

        if (!grab || !grab->GrabSucceeded())
            continue;

        Mat bayer(
            grab->GetHeight(),
            grab->GetWidth(),
            CV_8UC1,
            (uint8_t*)grab->GetBuffer()
        );

        Mat color;
        cv::cvtColor(bayer, color, cv::COLOR_BayerBG2BGR);

        pDlg->m_frame = color.clone();
        pDlg->m_lastFrame = pDlg->m_frame.clone(); 

        pDlg->ShowOnPic(pDlg->m_frame, pDlg->m_picCam);
    }

    return 0;
}

void CCapstoneDlg::ShowOnPic(const Mat& bgr, CStatic& pic)
{
    CRect rc;
    pic.GetClientRect(&rc);
    int W = rc.Width(), H = rc.Height();
    if (W <= 0 || H <= 0) return;

    CDC* pDC = pic.GetDC();
    if (!pDC) return;

    // 먼저 전체를 검정으로 지움
    pDC->FillSolidRect(&rc, RGB(0, 0, 0));

    if (bgr.empty()) {
        pic.ReleaseDC(pDC);
        return;
    }

    double sx = W / (double)bgr.cols, sy = H / (double)bgr.rows;
    double s = (sx < sy) ? sx : sy;
    if (s <= 0.0) s = 1.0;

    Mat resized;
    cv::resize(bgr, resized, Size(), s, s, INTER_AREA);
    Mat bgra;
    cv::cvtColor(resized, bgra, COLOR_BGR2BGRA);

    int x = (W - bgra.cols) / 2;
    int y = (H - bgra.rows) / 2;

    BITMAPINFO bmi = {
        { sizeof(BITMAPINFOHEADER), bgra.cols, -bgra.rows, 1, 32, BI_RGB, 0, 0, 0, 0, 0 },
        {0}
    };

    ::StretchDIBits(
        pDC->GetSafeHdc(),
        x, y, bgra.cols, bgra.rows,
        0, 0, bgra.cols, bgra.rows,
        bgra.data, &bmi, DIB_RGB_COLORS, SRCCOPY
    );

    pic.ReleaseDC(pDC);
}

void CCapstoneDlg::OnBnClickedCamStart()
{
    if (!m_pCamera)
    {
        MessageBox(L"카메라 객체가 없습니다. (OnInitDialog에서 생성 실패)", L"오류", MB_ICONERROR);
        return;
    }
    if (m_bRun) return;

    try
    {
        m_pCamera->Open();

        INodeMap& nodemap = m_pCamera->GetNodeMap();
        CEnumerationPtr trig(nodemap.GetNode("TriggerMode"));
        if (IsWritable(trig)) trig->FromString("Off");

        CEnumerationPtr acqMode(nodemap.GetNode("AcquisitionMode"));
        if (IsWritable(acqMode)) acqMode->FromString("Continuous");

        m_pCamera->StartGrabbing(GrabStrategy_LatestImageOnly,
            GrabLoop_ProvidedByUser);

        m_bRun = TRUE;
        AfxBeginThread(GrabThread, this);
    }
    catch (...)
    {
        MessageBox(L"카메라 시작 실패", L"오류", MB_ICONERROR);
    }
}

void CCapstoneDlg::OnBnClickedCamStop()
{
    m_bRun = FALSE;

    if (m_pCamera)
    {
        try
        {
            if (m_pCamera->IsGrabbing())
                m_pCamera->StopGrabbing();
            if (m_pCamera->IsOpen())
                m_pCamera->Close();
        }
        catch (...) {}
    }
}

void CCapstoneDlg::InitParts()
{
    // ROI 찾기용 템플릿 이미지 경로
    m_parts[PART_A].roiRefPath = L"C:/PortfolioData/Desktop/1/roi1.jpg";
    m_parts[PART_B].roiRefPath = L"C:/PortfolioData/Desktop/1/roi2.jpg";
    m_parts[PART_C].roiRefPath = L"C:/PortfolioData/Desktop/1/roi3.jpg";
    m_parts[PART_D].roiRefPath = L"C:/PortfolioData/Desktop/1/roi4.jpg";
    m_parts[PART_E].roiRefPath = L"C:/PortfolioData/Desktop/1/roi5.jpg";

    //정상 비교용 이미지 경로
    m_parts[PART_A].normalPath = L"C:/PortfolioData/Desktop/1/test1.jpg";
    m_parts[PART_B].normalPath = L"C:/PortfolioData/Desktop/1/test2.jpg";
    m_parts[PART_C].normalPath = L"C:/PortfolioData/Desktop/1/test3.jpg";
    m_parts[PART_D].normalPath = L"C:/PortfolioData/Desktop/1/test4.jpg";
    m_parts[PART_E].normalPath = L"C:/PortfolioData/Desktop/1/test5.jpg";

    for (int i = 0; i < PART_COUNT; ++i)
    {
        if (!m_parts[i].roiRefPath.IsEmpty())
        {
            std::string p = CT2A(m_parts[i].roiRefPath);
            m_parts[i].roiRefImg = imread(p);
        }
        if (!m_parts[i].normalPath.IsEmpty()) {
            std::string p2 = CT2A(m_parts[i].normalPath);
            m_parts[i].normalImg = imread(p2);
        }
            
        if (!m_parts[i].normalPath.IsEmpty())
        {
            std::string q = CT2A(m_parts[i].normalPath);
            m_parts[i].normalImg = imread(q);

            if (m_parts[i].normalImg.empty())
            {
                CString msg;
                msg.Format(L"normalImg 로드 실패: %s", m_parts[i].normalPath);
                AfxMessageBox(msg);
            }
        }

        // 공통 SURF 매칭 파라미터
        m_parts[i].params.hessian = 500.0;
        m_parts[i].params.ratio = 0.7f;

        m_parts[i].kpRefCount = 0;
        m_parts[i].kpTestCount = 0;
    }

    // ROI1 : 전해 커패시터 프린팅 
    m_parts[PART_A].params.diffThresh = 20; 
    m_parts[PART_A].params.morphK = 3; 
    m_parts[PART_A].params.minArea = 30.0; 
    m_parts[PART_A].params.judgeRate = 10.0;

    // ROI2 : opencm9.04 그림 스크래치
    m_parts[PART_B].params.diffThresh = 30;
    m_parts[PART_B].params.morphK = 5; 
    m_parts[PART_B].params.minArea = 80.0; 
    m_parts[PART_B].params.judgeRate = 10.0;
    // ROI3 : 보드 상단 스크래치 
    m_parts[PART_C].params.diffThresh = 35;
    m_parts[PART_C].params.morphK = 5;
    m_parts[PART_C].params.minArea = 100.0; 
    m_parts[PART_C].params.judgeRate = 10.0; 
    // ROI4 : 보드 좌상단 캐패시터 스크래치 
    m_parts[PART_D].params.diffThresh = 40;
    m_parts[PART_D].params.morphK = 7; 
    m_parts[PART_D].params.minArea = 400.0; 
    m_parts[PART_D].params.judgeRate = 10.0; 
    // ROI5 : 보드 중앙 캐패시터 스크래치 
    m_parts[PART_E].params.diffThresh = 45;
    m_parts[PART_E].params.morphK = 7; 
    m_parts[PART_E].params.minArea = 600.0; 
    m_parts[PART_E].params.judgeRate = 8.0;

}


bool CCapstoneDlg::BuildRoiBySurf(int partIdx, const cv::Mat& testImg)
{
    PartProfile& prof = m_parts[partIdx];

    if (testImg.empty())
        return false;

    SurfMatchParams P;
    P.hessian = prof.params.hessian;
    P.ratio = prof.params.ratio;
    P.topN = 300;
    P.ransacReproj = 2.5;
    P.resizeH = 900;

    SurfMatcher matcher(P);

    const cv::Mat* tpl = nullptr;  
    SurfMatchResult R;

    if (!prof.roiRefImg.empty())
    {
        R = matcher.Run(prof.roiRefImg, testImg);
        if (R.ok && !R.H.empty() && R.good.size() >= 10)
        {
            tpl = &prof.roiRefImg;
        }
    }

    //위에서 실패했으면 정상보드로 시도
    if (!tpl && !prof.normalImg.empty())
    {
        R = matcher.Run(prof.normalImg, testImg);
        if (R.ok && !R.H.empty() && R.good.size() >= 10)
        {
            tpl = &prof.normalImg;
        }
    }

    if (!tpl)
        return false;


    // 리사이즈 스케일 보정
    double sr = P.resizeH / (double)tpl->rows;
    double st = P.resizeH / (double)testImg.rows;

    cv::Matx33d S_r(sr, 0, 0,
        0, sr, 0,
        0, 0, 1);
    cv::Matx33d S_t(st, 0, 0,
        0, st, 0,
        0, 0, 1);

    cv::Matx33d Hres;
    R.H.convertTo(Hres, CV_64F);
    cv::Matx33d Hfull = S_t.inv() * Hres * S_r;

    std::vector<cv::Point2f> refQuad = {
        {0.f,                 0.f},
        {(float)tpl->cols,    0.f},
        {(float)tpl->cols, (float)tpl->rows},
        {0.f,              (float)tpl->rows}
    };

    std::vector<cv::Point2f> testQuad;
    cv::perspectiveTransform(refQuad, testQuad, cv::Mat(Hfull));

    // 화면 밖으로 나간 좌표 클램프
    for (auto& p : testQuad)
    {
        if (p.x < 0) p.x = 0;
        if (p.x > testImg.cols - 1) p.x = (float)testImg.cols - 1;
        if (p.y < 0) p.y = 0;
        if (p.y > testImg.rows - 1) p.y = (float)testImg.rows - 1;
    }

    cv::Rect br = cv::boundingRect(testQuad) &
        cv::Rect(0, 0, testImg.cols, testImg.rows);
    if (br.width < 40 || br.height < 40)
        return false;

    // ROI 저장
    prof.roi.clear();
    prof.roi = testQuad;

    // 리스트에 찍을 특징점 개수 저장
    prof.kpRefCount = (int)R.kpRef.size();
    prof.kpTestCount = (int)R.kpTest.size();

    return true;
}

void CCapstoneDlg::DrawAllRoisOn(const Mat& frame, Mat& outVis)
{
    if (frame.empty())
        return;

    outVis = frame.clone();

    for (int i = 0; i < PART_COUNT; ++i)
    {
        const auto& roi = m_parts[i].roi;
        if (roi.size() < 4) continue;

        std::vector<Point> poly;
        poly.reserve(roi.size());
        for (auto& p : roi)
            poly.emplace_back(cvRound(p.x), cvRound(p.y));

        std::vector<std::vector<Point>> polys(1, poly);

        polylines(outVis, polys, true, Scalar(0, 255, 0), 2, LINE_AA);
    }
}

bool CCapstoneDlg::Detectalgorthm(int partIdx)
{
    if (partIdx < 0 || partIdx >= PART_COUNT)
        return false;

    PartProfile& prof = m_parts[partIdx];

    if (m_roiFrame.empty())
    {
        MessageBox(L"ROI 지정안됨.",
            L"검사 오류", MB_ICONERROR);
        return false;
    }
    if (prof.normalImg.empty())
    {
        CString msg;
        msg.Format(L"원본 이미지 없음.", partIdx + 1);
        MessageBox(msg, L"검사 오류", MB_ICONERROR);
        return false;
    }
    if (prof.roi.size() < 4)
    {
        MessageBox(L"ROI 지정안됨.",
            L"검사 오류", MB_ICONERROR);
        return false;
    }

    Mat src = m_roiFrame.clone();

    //원본 + ROI
    Mat stage1 = src.clone();
    {
        std::vector<Point> poly;
        poly.reserve(prof.roi.size());
        for (auto& p : prof.roi)
            poly.emplace_back(cvRound(p.x), cvRound(p.y));

        polylines(stage1, poly, true, Scalar(0, 255, 0), 2, LINE_AA);
        ShowOnPic(stage1, m_picStage1);
    }

    // ROI boundingRect + 정상 영상 ROI 준비
    std::vector<Point> poly;
    poly.reserve(prof.roi.size());
    for (auto& p : prof.roi)
        poly.emplace_back(cvRound(p.x), cvRound(p.y));

    Rect br = boundingRect(poly) & Rect(0, 0, src.cols, src.rows);
    if (br.width <= 0 || br.height <= 0)
        return false;

    Mat srcRoi = src(br).clone();
    Mat refRoi;
    resize(prof.normalImg, refRoi, br.size(), 0, 0, INTER_AREA);

    ShowOnPic(refRoi, m_picStage2);

    // Gray + 차영상 + 이진 + 모폴로지
    Mat srcG, refG;
    cvtColor(srcRoi, srcG, COLOR_BGR2GRAY);
    cvtColor(refRoi, refG, COLOR_BGR2GRAY);

    Mat diff;
    absdiff(srcG, refG, diff);

    int thr = prof.params.diffThresh;
    Mat bin;
    threshold(diff, bin, thr, 255, THRESH_BINARY);

    Mat mask = Mat::zeros(srcG.size(), CV_8U);
    {
        std::vector<Point> roiLocal;
        roiLocal.reserve(prof.roi.size());
        for (auto& p : prof.roi)
            roiLocal.emplace_back(cvRound(p.x) - br.x, cvRound(p.y) - br.y);

        std::vector<std::vector<Point>> polys(1, roiLocal);
        fillPoly(mask, polys, Scalar(255));
    }

    Mat binMask;
    bin.copyTo(binMask, mask);

    int ksz = prof.params.morphK;
    if (ksz < 1) ksz = 1;
    if (ksz % 2 == 0) ksz += 1;
    Mat k = getStructuringElement(MORPH_RECT, Size(ksz, ksz));
    morphologyEx(binMask, binMask, MORPH_CLOSE, k);
    morphologyEx(binMask, binMask, MORPH_OPEN, k);  

    ShowOnPic(binMask, m_picStage3);

    // 컨투어 -> 결함 개수 / 위치
    int defectCnt = 0;
    Mat stage4 = src.clone();
    std::vector<std::vector<Point>> contours;
    findContours(binMask, contours, RETR_EXTERNAL, CHAIN_APPROX_SIMPLE);

    double minArea = 30.0;
    for (auto& c : contours)
    {
        double a = contourArea(c);
        if (a < minArea) continue;

        defectCnt++;

        for (auto& pt : c)
        {
            pt.x += br.x;
            pt.y += br.y;
        }
        Rect r = boundingRect(c);
        rectangle(stage4, r, Scalar(0, 0, 255), 2);
    }

    // 결함 픽셀 수 & 결함률 계산
    int roiPix = countNonZero(mask);
    int defectPix = countNonZero(binMask);

    double defectRate = 0.0;
    if (roiPix > 0)
        defectRate = (double)defectPix * 100.0 / (double)roiPix;

    // 리스트 컨트롤에 결과 기록
    int row = m_listResult.GetItemCount();
    CString s;

    // 0열: 번호
    s.Format(L"%d", row + 1);
    m_listResult.InsertItem(row, s);

    // 1열: ROI
    wchar_t roiChar = L'A' + partIdx;
    s.Format(L"%c", roiChar);
    m_listResult.SetItemText(row, 1, s);

    // 2열: 특징점(원본)
    s.Format(L"%d", prof.kpRefCount);
    m_listResult.SetItemText(row, 2, s);

    // 3열: 특징점(검사)
    s.Format(L"%d", prof.kpTestCount);
    m_listResult.SetItemText(row, 3, s);

    // 4열: 결함픽셀 수
    s.Format(L"%d", defectPix);
    m_listResult.SetItemText(row, 4, s);

    // 5열: 판정(OK/NG)
    s.Format(L"%d", defectCnt);
    m_listResult.SetItemText(row, 5, s);

    // 6열: 결함개수(Blob 수)
    bool isNg = (defectRate >= prof.params.judgeRate);
    s = isNg ? L"결함" : L"정상";
    m_listResult.SetItemText(row, 6, s);

    // 7열: 결함률(%)
    s.Format(L"%.3f", defectRate);
    m_listResult.SetItemText(row, 7, s);

    // 검사 결과 이미지 2개 파일로 저장
// 1) 기준(normal) 이미지 경로에서 폴더 경로만 추출
    CString folder = prof.normalPath;
    int posBack = folder.ReverseFind('\\');
    int posSlash = folder.ReverseFind('/');
    int pos = max(posBack, posSlash);

    if (pos != -1)
        folder = folder.Left(pos + 1);
    else
        folder = L"C:/PortfolioData/Desktop/1/2/";

    // 시간 문자열로 파일 이름 만들기
    CTime now = CTime::GetCurrentTime();
    CString timeStr;
    timeStr.Format(L"%04d%02d%02d_%02d%02d%02d",
        now.GetYear(), now.GetMonth(), now.GetDay(),
        now.GetHour(), now.GetMinute(), now.GetSecond());


    // 검사 원본(src) / 결과(stage4) 경로 2개 만들기
    CString imgSrcPath, imgResultPath;
    imgSrcPath.Format(L"%s%c_src_%s.jpg", folder, roiChar, timeStr);
    imgResultPath.Format(L"%s%c_res_%s.jpg", folder, roiChar, timeStr);

    // 실제 이미지 파일 저장
    try {
        CStringA srcA(imgSrcPath);
        CStringA resA(imgResultPath);

        std::string srcPath(srcA.GetString());
        std::string resPath(resA.GetString());

        imwrite(srcPath, src);      // 검사에 사용한 원본 프레임
        imwrite(resPath, stage4);   // 빨간 박스가 그려진 결과
    }
    catch (...) {
        
    }

    // DB
    MySQLDB(partIdx, prof,
        defectPix, defectCnt, isNg,
        imgSrcPath, imgResultPath);

    ShowOnPic(stage4, m_picStage4);

    return true;

}


void CCapstoneDlg::OnBnClickedBtnRoi()
{
    if (m_lastFrame.empty())
    {
        MessageBox(L"카메라 프레임이 없습니다.\nCAM_START로 카메라를 켠 후 다시 시도하세요.",
            L"ROI 스냅 실패", MB_ICONERROR);
        return;
    }

    // ROI 기준 프레임 고정
    m_roiFrame = m_lastFrame.clone();
    Mat snap = m_roiFrame;

    // 기존 ROI 초기화
    for (int i = 0; i < PART_COUNT; ++i)
        m_parts[i].roi.clear();

    // 자동 SURF ROI 생성
    int okCnt = 0;
    for (int i = 0; i < PART_COUNT; ++i)
    {
        if (!m_parts[i].roiRefImg.empty())
        {
            if (BuildRoiBySurf(i, snap))
                ++okCnt;
        }
    }

    // ROI 표시
    Mat vis;
    DrawAllRoisOn(snap, vis);
    ShowOnPic(vis, m_picROI);

    /*
    CString msg;
    msg.Format(L"ROI 지정 완료: %d개", okCnt);
    MessageBox(msg, L"ROI", MB_OK | MB_ICONINFORMATION);
    */
}


void CCapstoneDlg::OnBnClickedBtnA()
{
    Detectalgorthm(PART_A);
}

void CCapstoneDlg::OnBnClickedBtnB()
{
    Detectalgorthm(PART_B);
}

void CCapstoneDlg::OnBnClickedBtnC()
{
    Detectalgorthm(PART_C);
}

void CCapstoneDlg::OnBnClickedBtnD()
{
    Detectalgorthm(PART_D);
}

void CCapstoneDlg::OnBnClickedBtnE()
{
    Detectalgorthm(PART_E);
}


void CCapstoneDlg::OnBnClickedM1step2()
{
    // TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
    //정상
    SendSerial("K\n");
}

void CCapstoneDlg::OnBnClickedM1step3()
{
    // TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다
// 결함
    SendSerial("F\n");
}


void CCapstoneDlg::OnBnClickedM1step()
{
    const int steps = 14000;

    char buf[32];
    sprintf_s(buf, "M %d\n", steps);

    if (!SendSerial(buf))
    {
        MessageBox(L"M 명령 전송 실패", L"Serial", MB_ICONERROR);
    }
}


void CCapstoneDlg::OnBnClickedGstart()
{
    // 모터1: 초음파 거리 안에 들어오기 전까지 회전, 들어오면 멈춤
    SendSerial("G\n");
}


void CCapstoneDlg::OnBnClickedDiff()
{
    // TODO: 여기에 컨트롤 알림 처리기 코드를 추가합니다.
    SendSerial("D\n");
}

// 시리얼 통신 (Arduino)
bool CCapstoneDlg::OpenSerialPort()
{
    if (m_bSerial && m_hComm != INVALID_HANDLE_VALUE)
        return true;
    LPCWSTR portName = L"\\\\.\\COM13";

    m_hComm = CreateFile(
        portName,
        GENERIC_READ | GENERIC_WRITE,
        0,
        nullptr,
        OPEN_EXISTING,
        0,
        nullptr
    );

    if (m_hComm == INVALID_HANDLE_VALUE)
    {
        MessageBox(L"아두이노 포트를 다름.",
            L"Serial Error", MB_ICONERROR);
        m_bSerial = false;
        return false;
    }

    DCB dcb{};
    dcb.DCBlength = sizeof(DCB);

    if (!GetCommState(m_hComm, &dcb))
    {
        MessageBox(L"GetCommState 실패", L"Serial Error", MB_ICONERROR);
        CloseHandle(m_hComm);
        m_hComm = INVALID_HANDLE_VALUE;
        m_bSerial = false;
        return false;
    }

    dcb.BaudRate = CBR_9600;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;

    if (!SetCommState(m_hComm, &dcb))
    {
        MessageBox(L"SetCommState 실패", L"Serial Error", MB_ICONERROR);
        CloseHandle(m_hComm);
        m_hComm = INVALID_HANDLE_VALUE;
        m_bSerial = false;
        return false;
    }

    // 타임아웃 설정
    COMMTIMEOUTS to{};
    to.ReadIntervalTimeout = 50;
    to.ReadTotalTimeoutConstant = 50;
    to.ReadTotalTimeoutMultiplier = 10;
    to.WriteTotalTimeoutConstant = 50;
    to.WriteTotalTimeoutMultiplier = 10;
    SetCommTimeouts(m_hComm, &to);

    m_bSerial = true;
    return true;
}

void CCapstoneDlg::CloseSerialPort()
{
    if (m_hComm != INVALID_HANDLE_VALUE)
    {
        CloseHandle(m_hComm);
        m_hComm = INVALID_HANDLE_VALUE;
    }
    m_bSerial = false;
}

bool CCapstoneDlg::SendSerial(const char* text)
{
    if (!m_bSerial || m_hComm == INVALID_HANDLE_VALUE)
    {
        if (!OpenSerialPort())
            return false;
    }

    DWORD toWrite = (DWORD)strlen(text);
    DWORD written = 0;

    BOOL ok = WriteFile(m_hComm, text, toWrite, &written, nullptr);
    if (!ok || written != toWrite)
    {
        MessageBox(L"시리얼 전송 실패", L"Serial Error", MB_ICONERROR);
        return false;
    }
    return true;
}

void CCapstoneDlg::DrawAll()
{
    if (m_roiFrame.empty())
        return;

    Mat src = m_roiFrame.clone();
    Mat stageAll = src.clone();

    for (int partIdx = 0; partIdx < PART_COUNT; ++partIdx)
    {
        PartProfile& prof = m_parts[partIdx];
        if (prof.roi.size() < 4 || prof.normalImg.empty())
            continue;

        // ROI boundingRect
        std::vector<Point> poly;
        poly.reserve(prof.roi.size());
        for (auto& p : prof.roi)
            poly.emplace_back(cvRound(p.x), cvRound(p.y));

        Rect br = boundingRect(poly) & Rect(0, 0, src.cols, src.rows);
        if (br.width <= 0 || br.height <= 0)
            continue;

        Mat srcRoi = src(br).clone();
        Mat refRoi;
        resize(prof.normalImg, refRoi, br.size(), 0, 0, INTER_AREA);

        // --- Gray + 차영상 + 이진 ---
        Mat srcG, refG;
        cvtColor(srcRoi, srcG, COLOR_BGR2GRAY);
        cvtColor(refRoi, refG, COLOR_BGR2GRAY);

        Mat diff;
        absdiff(srcG, refG, diff);

        int thr = prof.params.diffThresh;
        Mat bin;
        threshold(diff, bin, thr, 255, THRESH_BINARY);

        // ROI 마스크
        Mat mask = Mat::zeros(srcG.size(), CV_8U);
        {
            std::vector<Point> roiLocal;
            roiLocal.reserve(prof.roi.size());
            for (auto& p : prof.roi)
                roiLocal.emplace_back(cvRound(p.x) - br.x, cvRound(p.y) - br.y);

            std::vector<std::vector<Point>> polys(1, roiLocal);
            fillPoly(mask, polys, Scalar(255));
        }

        Mat binMask;
        bin.copyTo(binMask, mask);

        // 모폴로지
        int ksz = prof.params.morphK;
        if (ksz < 1) ksz = 1;
        if (ksz % 2 == 0) ksz += 1;
        Mat k = getStructuringElement(MORPH_RECT, Size(ksz, ksz));
        morphologyEx(binMask, binMask, MORPH_CLOSE, k);
        morphologyEx(binMask, binMask, MORPH_OPEN, k);

        // 컨투어
        std::vector<std::vector<Point>> contours;
        findContours(binMask, contours, RETR_EXTERNAL, CHAIN_APPROX_SIMPLE);

        double minArea = prof.params.minArea;   // ROI별로 설정해둔 최소 면적 사용

        for (auto& c : contours)
        {
            double a = contourArea(c);
            if (a < minArea) continue;

            for (auto& pt : c)
            {
                pt.x += br.x;
                pt.y += br.y;
            }
            Rect r = boundingRect(c);
            rectangle(stageAll, r, Scalar(0, 0, 255), 2);
        }
    }

    // 최종 전체 결함 이미지 한 장을 PIC_STAGE4에 표시
    ShowOnPic(stageAll, m_picStage4);
}


void CCapstoneDlg::OnBnClickedAll()
{
    int startRow = m_listResult.GetItemCount();
    OnBnClickedGstart();
    Sleep(1000);

    OnBnClickedBtnRoi();
    Sleep(5000);

    OnBnClickedBtnA();
    Sleep(5000);
    OnBnClickedBtnB();
    Sleep(5000);
    OnBnClickedBtnC();
    Sleep(5000);
    OnBnClickedBtnD();
    Sleep(5000);
    OnBnClickedBtnE();

    int endRow = m_listResult.GetItemCount();
    int okCnt = 0;
    int ngCnt = 0;

    for (int row = startRow; row < endRow; ++row)
    {
        CString res = m_listResult.GetItemText(row, 6);
        res.Trim();

        if (res == L"결함")
            ++ngCnt;
        else if (res == L"정상")
            ++okCnt;
    }

    CString msg;
    msg.Format(L"검사 결과\n정상 : %d개\n결함 : %d개", okCnt, ngCnt);
    MessageBox(msg, L"ALL 검사 결과", MB_ICONINFORMATION);

    OnBnClickedDiff();
    Sleep(5000);

    OnBnClickedM1step();
}



