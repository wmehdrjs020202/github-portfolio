// CapstoneDlg.h: 헤더 파일
//

#pragma once

#include <pylon/PylonIncludes.h>
#include <opencv2/opencv.hpp>

using namespace Pylon;
using namespace GenApi;
using namespace cv;

// ------------------ 부품 / SURF 관련 공용 구조 ------------------

// Part ID (A~E 5개)
enum { PART_A = 0, PART_B, PART_C, PART_D, PART_E, PART_COUNT };

struct SurfParams
{
    double hessian;
    float  ratio;
    int    diffThresh;
    int    morphK;
    double minArea; 
    double judgeRate; 
};


struct PartProfile
{
    // ROI 찾기용 템플릿 이미지
    CString  roiRefPath;   // ROI템플릿 경로
    cv::Mat  roiRefImg;    // ROI 템플릿 이미지

    // 정상 비교용 이미지
    CString  normalPath;   // 정상 비교용 이미지 경로
    cv::Mat  normalImg;    // 정상 비교용 이미지

    // ROI (테스트 영상 좌표계에서의 다각형)
    std::vector<cv::Point2f>  roi;

    // 차영상/모폴로지 파라미터
    SurfParams  params;

    // SURF 매칭 결과(ROI 찾을 때 나온 특징점 개수)
    int kpRefCount = 0;
    int kpTestCount = 0;
};



// CCapstoneDlg 대화 상자
class CCapstoneDlg : public CDialogEx
{
public:
    CCapstoneDlg(CWnd* pParent = nullptr);	// 표준 생성자입니다.

#ifdef AFX_DESIGN_TIME
    enum { IDD = IDD_CAPSTONE_DIALOG };
#endif

protected:
    virtual void DoDataExchange(CDataExchange* pDX);	// DDX/DDV 지원입니다.

protected:
    HICON m_hIcon;

public:

    CStatic m_picCam;     // IDC_PIC1
    CStatic m_picROI;     // IDC_PIC_ROI
    CStatic m_picStage1;  // IDC_PIC_STAGE1
    CStatic m_picStage2;  // IDC_PIC_STAGE2
    CStatic m_picStage3;  // IDC_PIC_STAGE3
    CStatic m_picStage4;  // IDC_PIC_STAGE4

    CInstantCamera* m_pCamera;
    BOOL            m_bRun;

    Mat             m_frame;
    Mat             m_lastFrame;
    Mat             m_roiFrame; 

    //부품 프로파일 (A~E)
    PartProfile     m_parts[PART_COUNT];

    // ROI 편집 상태
    int             m_curRoiPart;
    bool            m_roiEditing;
    std::vector<Point> m_tmpRoiPts;

    // 리스트 컨트롤 (검사 결과)
    CListCtrl       m_listResult;
    int             m_resultIdx = 0;

    void DrawAll();

    void ShowOnPic(const Mat& bgr, CStatic& pic);
    void InitParts(); 
    bool Detectalgorthm(int partIdx); 

    bool BuildRoiBySurf(int partIdx, const Mat& testImg);
    void DrawAllRoisOn(const Mat& frame, Mat& outVis);

    // 생성된 메시지 맵 함수
protected:
    virtual BOOL OnInitDialog();
    afx_msg void OnSysCommand(UINT nID, LPARAM lParam);
    afx_msg void OnPaint();
    afx_msg HCURSOR OnQueryDragIcon();
    afx_msg void OnDestroy();
    DECLARE_MESSAGE_MAP()

public:
    afx_msg void OnBnClickedCamStart();
    afx_msg void OnBnClickedCamStop();
    afx_msg void OnBnClickedBtnRoi();

    afx_msg void OnBnClickedBtnA();
    afx_msg void OnBnClickedBtnB();
    afx_msg void OnBnClickedBtnC();
    afx_msg void OnBnClickedBtnD();
    afx_msg void OnBnClickedBtnE();
    afx_msg void OnBnClickedGstart();
    afx_msg void OnBnClickedDiff();

private:                
    HANDLE m_hComm;
    bool   m_bSerial;

    bool OpenSerialPort();
    void CloseSerialPort();
    bool SendSerial(const char* text);
public:
    afx_msg void OnBnClickedAll();
    afx_msg void OnBnClickedM1step();
    afx_msg void OnBnClickedM1step2();
    afx_msg void OnBnClickedM1step3();
}; 
