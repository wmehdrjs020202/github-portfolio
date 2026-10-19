// Bar_CodeDlg.h: 메인 다이얼로그 선언 파일

#pragma once

#include <opencv2/opencv.hpp>
#include <string>
#include <vector>

using namespace std;
using namespace cv;

// UPC-A 바코드 생성/인식 메인 다이얼로그 클래스
class CBarCodeDlg : public CDialogEx
{
public:
	// 메인 다이얼로그를 생성한다.
	CBarCodeDlg(CWnd* pParent = nullptr);

#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_BAR_CODE_DIALOG };
#endif

protected:
	// MFC 컨트롤과 멤버 변수를 연결한다.
	virtual void DoDataExchange(CDataExchange* pDX);

	// MFC 메시지 핸들러
	virtual BOOL OnInitDialog();
	afx_msg void OnSysCommand(UINT nID, LPARAM lParam);
	afx_msg void OnPaint();
	afx_msg HCURSOR OnQueryDragIcon();
	afx_msg void OnBnClickedBtnGenerate();
	afx_msg void OnBnClickedBtnStart();
	afx_msg void OnBnClickedBtnCapture();
	afx_msg void OnBnClickedBtnSave();
	afx_msg void OnBnClickedBtnStop();
	afx_msg void OnTimer(UINT_PTR nIDEvent);
	afx_msg void OnDestroy();
	DECLARE_MESSAGE_MAP()

private:
	// 카메라 갱신용 타이머 설정값
	static const UINT_PTR kCameraTimerId = 1;
	static const UINT kCameraTimerIntervalMs = 30;

	HICON m_hIcon;
	CString m_CodeStr;           // 입력 바코드 문자열
	CString m_Code;              // 생성된 95비트 UPC-A 코드
	CString m_ScanBits;          // 인식 과정에서 얻은 비트열
	CString m_DecodedText;       // 최종 인식 숫자
	CString m_GroupText;

	// 다이얼로그
	CComboBox m_CbList;          // 바코드 종류 콤보박스
	CStatic m_View;              // 생성된 바코드 표시 영역
	CStatic m_ViewCamera;        // 1. Gray 입력 영상
	CStatic m_ViewBinary;        // 2. 이진화 영상
	CStatic m_ViewWarped;        // 3. Warping / 변환
	CStatic m_ViewHough;         // 4. 에지 추출
	CStatic m_ViewRotated;       // 5. 허프 변환
	CStatic m_ViewScanned;       // 6. 회전 영상
	CStatic m_ViewScanCode;      // 7. 스캔 코드
	CStatic m_ViewResult;        // 8. 해석 결과

	// 카메라/중간 결과 버퍼

	VideoCapture m_Webcam;       // 웹캠
	Mat m_LastFrame;             // 마지막 프레임
	Mat m_LastCapturedFrame;     // 캡처 버튼을 눌렀을 때의 원본 프레임
	Mat m_LastWarpedImage;       // 마지막 보정 영상
	Mat m_LastScannedImage;      // 마지막 스캔 ROI 영상
	Mat m_LastBinaryImage;       // 마지막 이진/에지 계열 영상
	bool m_bCameraRunning;

	void InitializeBarcodeTypeCombo();
	void ShowOnPic(const Mat& image, CStatic& pic);
	void DrawPlaceholder(CStatic& pic, const CString& title, const CString& message);
	CString BuildBarcodeSaveFolder() const;
	bool SaveMatAsBmp(const CString& filePath, const Mat& image) const;

	// UPC-A 생성 관련
	bool IsUpcaSelected() const;
	bool NormalizeUpcaInput(const CString& source, CString& digits12) const;
	int CalculateUpcaCheckDigit(const CString& digits11) const;
	CString BuildUpcaBitPattern(const CString& digits12) const;
	CString FormatDigitsForDisplay(const CString& digits12) const;
	void DrawBarcode(const CString& digits12, const CString& bitPattern);
	Mat RenderBarcodeImage(const CString& digits12, const CString& bitPattern) const;

	// 카메라 제어
	bool StartWebcam();
	void StopWebcam();
	bool GrabWebcamFrame(Mat& frame);

	// 영상 처리/인식
	Mat CreateBinaryMask(const Mat& bgr, bool useAdaptiveThreshold) const;
	bool EstimateBarcodeAngle(const Mat& binaryMask, double& correctionAngle) const;
	bool BuildHoughStage(const Mat& binaryMask, const Mat& baseImage, Mat& edgeView, Mat& houghView, double& correctionAngle) const;
	Mat RotateKeepAll(const Mat& src, double angle, int borderValue = 0) const;
	bool ExtractBarcodeRoi(const Mat& rotatedMask, Mat& roiMask, Rect* roiRect = nullptr) const;
	void BuildColumnProfile(const Mat& roiMask, int centerY, int halfBand, vector<double>& outProfile) const;
	bool TryDecodeProfile(const vector<double>& profile, int left, int right, string& outBits, string& outDigits) const;
	bool DecodeUpcaFromRunLengths(const vector<double>& profile, int left, int right, string& outBits, string& outDigits) const;
	bool DecodeUpcaBits(const string& bits, string& outDigits) const;
	bool ProcessFrameForUpca(
		const Mat& bgr,
		CString& decodedDigits,
		CString& normalizedBits,
		CString& groupText,
		Mat& warpingView,
		Mat& transformView,
		Mat& edgeView,
		Mat& houghView,
		Mat& rotatedView,
		Mat& scanView) const;
};
