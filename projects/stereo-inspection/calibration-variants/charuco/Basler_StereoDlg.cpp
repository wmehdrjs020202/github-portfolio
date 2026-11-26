// Basler_StereoDlg.cpp: UI는 캡처/표시/저장만 담당하고, 캘리브레이션 계산은 CalibrationCore에 위임합니다.
//

#include "pch.h"
#include "framework.h"
#include "Basler_Stereo.h"
#include "Basler_StereoDlg.h"
#include "afxdialogex.h"
#include <afxdlgs.h>

#include <algorithm>
#include <limits>

using namespace cv;
using namespace std;

namespace
{
	constexpr UINT_PTR kCameraTimerId = 1;
	constexpr int kCameraTimerIntervalMs = 30;
	// calib.io 표기 6x9는 바깥 사각형 칸 수입니다. UI는 내부 코너 수를 쓰므로 9x6 칸 -> 8x5 코너입니다.
	constexpr int kFixedCharucoCornersX = 8;
	constexpr int kFixedCharucoCornersY = 5;
	constexpr double kFixedCharucoSquareSizeMm = 10.0;
	constexpr double kFixedCharucoMarkerSizeMm = 7.0;

	CString GetFileNameOnly(const CString& path)
	{
		const int slashIndex = path.ReverseFind(_T('\\'));
		if (slashIndex < 0)
		{
			return path;
		}
		return path.Mid(slashIndex + 1);
	}

	string ToStorageString(const CString& text)
	{
		CT2A converted(text, CP_UTF8);
		return string(static_cast<LPCSTR>(converted));
	}
}

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

class CAboutDlg : public CDialogEx
{
public:
	CAboutDlg();

#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_ABOUTBOX };
#endif

protected:
	virtual void DoDataExchange(CDataExchange* pDX);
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

CBaslerStereoDlg::CBaslerStereoDlg(CWnd* pParent)
	: CDialogEx(IDD_BASLER_STEREO_DIALOG, pParent)
{
	m_hIcon = AfxGetApp()->LoadIcon(IDR_MAINFRAME);
}

void CBaslerStereoDlg::DoDataExchange(CDataExchange* pDX)
{
	CDialogEx::DoDataExchange(pDX);
}

BEGIN_MESSAGE_MAP(CBaslerStereoDlg, CDialogEx)
	ON_WM_SYSCOMMAND()
	ON_WM_PAINT()
	ON_WM_QUERYDRAGICON()
	ON_WM_TIMER()
	ON_WM_DESTROY()
	ON_BN_CLICKED(IDC_BTN_SELECT_FOLDER, &CBaslerStereoDlg::OnBnClickedSelectFolder)
	ON_BN_CLICKED(IDC_START, &CBaslerStereoDlg::OnBnClickedStartCamera)
	ON_BN_CLICKED(IDC_BTN_CAPTURE_BOARD, &CBaslerStereoDlg::OnBnClickedCaptureBoard)
	ON_BN_CLICKED(IDC_BTN_CHECK_CORNERS, &CBaslerStereoDlg::OnBnClickedCheckCorners)
	ON_BN_CLICKED(IDC_BTN_RUN_CALIBRATION, &CBaslerStereoDlg::OnBnClickedRunCalibration)
	ON_BN_CLICKED(IDC_BTN_SAVE_RESULT, &CBaslerStereoDlg::OnBnClickedSaveResult)
	ON_BN_CLICKED(IDC_BTN_CLEAR, &CBaslerStereoDlg::OnBnClickedClear)
END_MESSAGE_MAP()

BOOL CBaslerStereoDlg::OnInitDialog()
{
	CDialogEx::OnInitDialog();

	ASSERT((IDM_ABOUTBOX & 0xFFF0) == IDM_ABOUTBOX);
	ASSERT(IDM_ABOUTBOX < 0xF000);

	CMenu* systemMenu = GetSystemMenu(FALSE);
	if (systemMenu != nullptr)
	{
		CString aboutMenuText;
		if (aboutMenuText.LoadString(IDS_ABOUTBOX) && !aboutMenuText.IsEmpty())
		{
			systemMenu->AppendMenu(MF_SEPARATOR);
			systemMenu->AppendMenu(MF_STRING, IDM_ABOUTBOX, aboutMenuText);
		}
	}

	SetIcon(m_hIcon, TRUE);
	SetIcon(m_hIcon, FALSE);

	m_calibrationLogEdit.SubclassDlgItem(IDC_EDIT_CALIBRATION_LOG, this);
	m_sampleList.SubclassDlgItem(IDC_LIST_SAMPLES, this);
	m_patternCombo.SubclassDlgItem(IDC_COMBO_IMAGE_FILTER, this);
	m_patternCombo.AddString(_T("ChessboardSB"));
	m_patternCombo.AddString(_T("ChArUco 4x4_50"));
	m_patternCombo.SetCurSel(1);

	SetDlgItemInt(IDC_EDIT_BOARD_X, kFixedCharucoCornersX);
	SetDlgItemInt(IDC_EDIT_BOARD_Y, kFixedCharucoCornersY);
	CString squareText;
	squareText.Format(_T("%.1f"), kFixedCharucoSquareSizeMm);
	SetDlgItemText(IDC_EDIT_SQUARE_SIZE, squareText);
	CString markerText;
	markerText.Format(_T("%.1f"), kFixedCharucoMarkerSizeMm);
	SetDlgItemText(IDC_EDIT_MARKER_SIZE, markerText);

	m_imageFolder = GetDefaultImageFolder();
	SetDlgItemText(IDC_EDIT_IMAGE_FOLDER, m_imageFolder);

	UpdateStatusText(_T("START CAMERA로 캡처하거나 SELECT FOLDER로 left/right 사진쌍 폴더를 선택하세요."));
	UpdateSummaryText();
	RefreshResultView();
	DrawEmptyPreview();
	DrawEmptyCameraPreview();
	return TRUE;
}

void CBaslerStereoDlg::OnSysCommand(UINT nID, LPARAM lParam)
{
	if ((nID & 0xFFF0) == IDM_ABOUTBOX)
	{
		CAboutDlg dialog;
		dialog.DoModal();
	}
	else
	{
		CDialogEx::OnSysCommand(nID, lParam);
	}
}

void CBaslerStereoDlg::OnPaint()
{
	if (IsIconic())
	{
		CPaintDC dc(this);
		SendMessage(WM_ICONERASEBKGND, reinterpret_cast<WPARAM>(dc.GetSafeHdc()), 0);
		const int cxIcon = GetSystemMetrics(SM_CXICON);
		const int cyIcon = GetSystemMetrics(SM_CYICON);
		CRect rect;
		GetClientRect(&rect);
		const int x = (rect.Width() - cxIcon + 1) / 2;
		const int y = (rect.Height() - cyIcon + 1) / 2;
		dc.DrawIcon(x, y, m_hIcon);
		return;
	}

	CDialogEx::OnPaint();
	if (!m_lastLeftFrame.empty())
	{
		DisplayFrame(IDC_PIC_L, m_lastLeftFrame);
	}
	if (!m_lastRightFrame.empty())
	{
		DisplayFrame(IDC_PIC_R, m_lastRightFrame);
	}
	if (!m_lastPreviewLeft.empty())
	{
		DisplayFrame(IDC_PIC_PREVIEW, m_lastPreviewLeft);
	}
	if (!m_lastPreviewRight.empty())
	{
		DisplayFrame(IDC_PIC_CORNER_R, m_lastPreviewRight);
	}
}

HCURSOR CBaslerStereoDlg::OnQueryDragIcon()
{
	return static_cast<HCURSOR>(m_hIcon);
}

void CBaslerStereoDlg::OnTimer(UINT_PTR nIDEvent)
{
	if (nIDEvent != kCameraTimerId)
	{
		CDialogEx::OnTimer(nIDEvent);
		return;
	}

	CString errorMessage;
	Mat leftFrame;
	Mat rightFrame;
	if (!m_camera.GrabFrame(leftFrame, rightFrame, errorMessage))
	{
		return;
	}

	if (!leftFrame.empty())
	{
		m_lastLeftFrame = leftFrame.clone();
		DisplayFrame(IDC_PIC_L, m_lastLeftFrame);
	}
	if (!rightFrame.empty())
	{
		m_lastRightFrame = rightFrame.clone();
		DisplayFrame(IDC_PIC_R, m_lastRightFrame);
	}

	if (m_sessionResult.isValid)
	{
		ShowLiveRectifiedPreview(m_lastLeftFrame, m_lastRightFrame);
	}
}

void CBaslerStereoDlg::OnDestroy()
{
	KillTimer(kCameraTimerId);
	m_camera.Close();
	CDialogEx::OnDestroy();
}

void CBaslerStereoDlg::OnBnClickedSelectFolder()
{
	CFolderPickerDialog dialog(m_imageFolder, OFN_FILEMUSTEXIST, this);
	if (dialog.DoModal() != IDOK)
	{
		return;
	}

	m_imageFolder = dialog.GetPathName();
	SetDlgItemText(IDC_EDIT_IMAGE_FOLDER, m_imageFolder);
	ResetSession();
	UpdateStatusText(_T("폴더를 선택했습니다. CHECK CORNERS 또는 RUN CALIBRATION을 실행하세요."));
}

void CBaslerStereoDlg::OnBnClickedStartCamera()
{
	if (m_camera.IsOpened())
	{
		KillTimer(kCameraTimerId);
		m_camera.Close();
		SetDlgItemText(IDC_START, _T("START CAMERA"));
		UpdateStatusText(_T("Basler 카메라를 정지했습니다."));
		return;
	}

	CString errorMessage;
	if (!m_camera.Open(errorMessage))
	{
		UpdateStatusText(errorMessage);
		return;
	}

	SetDlgItemText(IDC_START, _T("STOP CAMERA"));
	SetTimer(kCameraTimerId, kCameraTimerIntervalMs, nullptr);
	CString message;
	message.Format(
		_T("Basler 카메라 시작: L=%s / R=%s"),
		m_camera.GetCameraName(0).GetString(),
		m_camera.GetCameraName(1).GetString());
	UpdateStatusText(message);
}

void CBaslerStereoDlg::OnBnClickedCaptureBoard()
{
	GetDlgItemText(IDC_EDIT_IMAGE_FOLDER, m_imageFolder);
	if (m_imageFolder.IsEmpty())
	{
		m_imageFolder = GetDefaultImageFolder();
		SetDlgItemText(IDC_EDIT_IMAGE_FOLDER, m_imageFolder);
	}

	if (m_lastLeftFrame.empty() || m_lastRightFrame.empty())
	{
		UpdateStatusText(_T("라이브 프레임이 없습니다. START CAMERA를 먼저 누르세요."));
		return;
	}

	CalibrationBoardSpec boardSpec;
	if (!ReadBoardSettings(boardSpec))
	{
		UpdateStatusText(_T("보드 설정이 올바르지 않습니다."));
		return;
	}

	PatternDetector detector;
	const PatternDetectionResult leftDetection = detector.Detect(m_lastLeftFrame, boardSpec);
	const PatternDetectionResult rightDetection = detector.Detect(m_lastRightFrame, boardSpec);

	Mat leftPreview = m_lastLeftFrame.clone();
	Mat rightPreview = m_lastRightFrame.clone();
	if (leftDetection.found)
	{
		DrawDetectedPattern(leftPreview, boardSpec, leftDetection.detectedPatternSize, leftDetection.orderedImagePoints, leftDetection.orderedPointIds);
	}
	if (rightDetection.found)
	{
		DrawDetectedPattern(rightPreview, boardSpec, rightDetection.detectedPatternSize, rightDetection.orderedImagePoints, rightDetection.orderedPointIds);
	}
	m_lastPreviewLeft = leftPreview.clone();
	m_lastPreviewRight = rightPreview.clone();
	SetDlgItemText(IDC_STATIC_CORNER_LEFT_LABEL, _T("Corner L"));
	SetDlgItemText(IDC_STATIC_CORNER_RIGHT_LABEL, _T("Corner R"));
	DisplayFrame(IDC_PIC_PREVIEW, m_lastPreviewLeft);
	DisplayFrame(IDC_PIC_CORNER_R, m_lastPreviewRight);

	if (!leftDetection.found || !rightDetection.found)
	{
		CString detailMessage = _T("좌/우 중 하나 이상 코너 검출 실패. 저장하지 않았습니다.");
		UpdateStatusText(detailMessage);
		AppendLogLine(detailMessage);
		AppendLogLine(_T("Left: ") + leftDetection.qualityFlags);
		AppendLogLine(_T("Right: ") + rightDetection.qualityFlags);
		return;
	}
	if (leftDetection.detectedPatternSize != rightDetection.detectedPatternSize)
	{
		UpdateStatusText(_T("좌/우 검출 패턴 크기가 달라 저장하지 않았습니다."));
		return;
	}

	const int sampleIndex = GetNextCapturedImageIndex();
	if (!SaveCapturedImagePair(m_lastLeftFrame, m_lastRightFrame, sampleIndex))
	{
		UpdateStatusText(_T("이미지 저장에 실패했습니다."));
		return;
	}

	CString message;
	message.Format(_T("캡처 저장 완료: left_%04d.png / right_%04d.png"), sampleIndex, sampleIndex);
	UpdateStatusText(message);
	AppendLogLine(message);
}

void CBaslerStereoDlg::OnBnClickedCheckCorners()
{
	ClearLog();
	GetDlgItemText(IDC_EDIT_IMAGE_FOLDER, m_imageFolder);

	CalibrationBoardSpec boardSpec;
	if (!ReadBoardSettings(boardSpec))
	{
		UpdateStatusText(_T("보드 설정이 올바르지 않습니다."));
		return;
	}

	StereoDatasetManager datasetManager;
	vector<StereoView> views;
	Size imageSize;
	CString reportText;
	if (!datasetManager.LoadAndDetect(m_imageFolder, boardSpec, views, imageSize, reportText))
	{
		UpdateStatusText(_T("사진쌍을 로드하지 못했습니다."));
		AppendLogLine(reportText);
		return;
	}

	ViewQualityInspector qualityInspector;
	qualityInspector.InspectBeforeCalibration(views, boardSpec, reportText);

	if (m_sampleList.GetSafeHwnd() != nullptr)
	{
		m_sampleList.ResetContent();
	}

	int detectedCount = 0;
	for (const StereoView& view : views)
	{
		CString line;
		line.Format(
			_T("Sample %04d  %s  P=%d  Lp=%d/Rp=%d  Lm=%d/Rm=%d  %s"),
			view.sampleIndex,
			view.stateText.GetString(),
			view.commonPointCount,
			view.leftDetectedPointCount,
			view.rightDetectedPointCount,
			view.leftDetectedMarkerCount,
			view.rightDetectedMarkerCount,
			view.rejectionReason.IsEmpty() ? view.qualityFlags.GetString() : view.rejectionReason.GetString());
		if (m_sampleList.GetSafeHwnd() != nullptr)
		{
			m_sampleList.AddString(line);
		}
		AppendLogLine(line);
		if (view.state == CalibrationViewState::Detected)
		{
			++detectedCount;
		}
	}

	for (auto it = views.rbegin(); it != views.rend(); ++it)
	{
		if (it->state != CalibrationViewState::Detected)
		{
			continue;
		}

		Mat leftImage;
		Mat rightImage;
		if (LoadImageFile(it->leftPath, leftImage) && LoadImageFile(it->rightPath, rightImage))
		{
			DrawDetectedPattern(leftImage, boardSpec, Size(boardSpec.cornersX, boardSpec.cornersY), it->leftImagePoints, it->pointIds);
			DrawDetectedPattern(rightImage, boardSpec, Size(boardSpec.cornersX, boardSpec.cornersY), it->rightImagePoints, it->pointIds);
			m_lastPreviewLeft = leftImage.clone();
			m_lastPreviewRight = rightImage.clone();
			DisplayFrame(IDC_PIC_PREVIEW, m_lastPreviewLeft);
			DisplayFrame(IDC_PIC_CORNER_R, m_lastPreviewRight);
		}
		break;
	}

	CString message;
	message.Format(_T("코너 확인 완료: %d쌍 검출 성공"), detectedCount);
	UpdateStatusText(message);
	AppendLogLine(reportText);
}

void CBaslerStereoDlg::OnBnClickedRunCalibration()
{
	ClearLog();
	GetDlgItemText(IDC_EDIT_IMAGE_FOLDER, m_imageFolder);

	CalibrationBoardSpec boardSpec;
	if (!ReadBoardSettings(boardSpec))
	{
		UpdateStatusText(_T("보드 설정이 올바르지 않습니다."));
		return;
	}

	CalibrationSession session;
	CString errorMessage;
	CalibrationSessionResult result;
	if (!session.Run(m_imageFolder, boardSpec, result, errorMessage))
	{
		UpdateStatusText(errorMessage);
		AppendLogLine(errorMessage);
		return;
	}

	m_sessionResult = result;
	m_leftRectifyMap1.release();
	m_leftRectifyMap2.release();
	m_rightRectifyMap1.release();
	m_rightRectifyMap2.release();

	RefreshResultView();
	RefreshSampleList();
	ShowStoredRectifiedPreview();
	UpdateStatusText(_T("스테레오 캘리브레이션이 완료되었습니다."));
}

void CBaslerStereoDlg::OnBnClickedSaveResult()
{
	if (!m_sessionResult.isValid)
	{
		UpdateStatusText(_T("저장할 캘리브레이션 결과가 없습니다. 먼저 RUN CALIBRATION을 실행하세요."));
		return;
	}

	CFileDialog dialog(
		FALSE,
		_T("yml"),
		_T("basler_stereo_calibration.yml"),
		OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT,
		_T("Calibration Files (*.yml;*.yaml;*.xml;*.json)|*.yml;*.yaml;*.xml;*.json|All Files (*.*)|*.*||"),
		this);
	if (dialog.DoModal() != IDOK)
	{
		return;
	}

	if (SaveCalibrationFile(dialog.GetPathName()))
	{
		UpdateStatusText(_T("캘리브레이션 결과와 품질 리포트를 저장했습니다."));
	}
	else
	{
		UpdateStatusText(_T("캘리브레이션 결과 저장에 실패했습니다."));
	}
}

void CBaslerStereoDlg::OnBnClickedClear()
{
	ResetSession();
	UpdateStatusText(_T("캘리브레이션 결과와 샘플 목록을 초기화했습니다."));
}

void CBaslerStereoDlg::ResetSession()
{
	m_sessionResult = {};
	m_lastPreviewLeft.release();
	m_lastPreviewRight.release();
	m_leftRectifyMap1.release();
	m_leftRectifyMap2.release();
	m_rightRectifyMap1.release();
	m_rightRectifyMap2.release();
	if (m_sampleList.GetSafeHwnd() != nullptr)
	{
		m_sampleList.ResetContent();
	}
	ClearLog();
	UpdateSummaryText();
	DrawEmptyPreview();
}

void CBaslerStereoDlg::UpdateStatusText(const CString& status)
{
	CString text = _T("Status: ");
	text += status;
	SetDlgItemText(IDC_STATIC_STATUS, text);
}

void CBaslerStereoDlg::UpdateSummaryText()
{
	CString text;
	if (!m_sessionResult.isValid)
	{
		text.Format(
			_T("Basler 2대 스테레오 캘리브레이션\r\n")
			_T("패턴: ChArUco 고정, 내부 %dx%d / %.1f mm / marker %.1f mm\r\n")
			_T("RUN CALIBRATION으로 전체 파이프라인 실행"),
			kFixedCharucoCornersX,
			kFixedCharucoCornersY,
			kFixedCharucoSquareSizeMm,
			kFixedCharucoMarkerSizeMm);
		SetDlgItemText(IDC_STATIC_SUMMARY, text);
		return;
	}
	if (!m_sessionResult.isValid)
	{
		text.Format(
			_T("Basler 2대 스테레오 캘리브레이션\r\n")
			_T("패턴: ChessboardSB, 기본 %dx%d / %.1f mm\r\n")
			_T("RUN CALIBRATION으로 전체 파이프라인 실행"),
			kFixedCharucoCornersX,
			kFixedCharucoCornersY,
			kFixedCharucoSquareSizeMm);
	}
	else
	{
		text.Format(
			_T("Frame: %d x %d\r\n")
			_T("Used Views: %d / Excluded: %d\r\n")
			_T("Mono RMS L/R: %.4f / %.4f\r\n")
			_T("Stereo RMS: %.4f, Y mean: %.4f"),
			m_sessionResult.imageSize.width,
			m_sessionResult.imageSize.height,
			static_cast<int>(m_sessionResult.usedViewIndices.size()),
			static_cast<int>(m_sessionResult.excludedViewIndices.size()),
			m_sessionResult.leftMono.rms,
			m_sessionResult.rightMono.rms,
			m_sessionResult.stereo.rms,
			m_sessionResult.rectification.meanYDiff);
	}
	SetDlgItemText(IDC_STATIC_SUMMARY, text);
}

void CBaslerStereoDlg::ClearLog()
{
	if (m_calibrationLogEdit.GetSafeHwnd() != nullptr)
	{
		m_calibrationLogEdit.SetWindowText(_T(""));
	}
}

void CBaslerStereoDlg::AppendLogLine(const CString& line)
{
	if (m_calibrationLogEdit.GetSafeHwnd() == nullptr)
	{
		return;
	}

	CString currentText;
	m_calibrationLogEdit.GetWindowText(currentText);
	if (!currentText.IsEmpty())
	{
		currentText += _T("\r\n");
	}
	currentText += line;
	m_calibrationLogEdit.SetWindowText(currentText);
	m_calibrationLogEdit.LineScroll(m_calibrationLogEdit.GetLineCount());
}

void CBaslerStereoDlg::RefreshResultView()
{
	ClearLog();
	if (!m_sessionResult.isValid)
	{
		AppendLogLine(_T("준비 완료"));
		AppendLogLine(_T("1. START CAMERA 후 CAPTURE BOARD로 left/right 이미지쌍을 저장합니다."));
		AppendLogLine(_T("2. CHECK CORNERS로 검출 상태를 확인합니다."));
		AppendLogLine(_T("3. RUN CALIBRATION으로 검출, 단안 보정, 정제, 스테레오 보정, 정렬 평가를 실행합니다."));
		AppendLogLine(_T("4. SAVE RESULT로 파라미터와 품질 리포트를 함께 저장합니다."));
		UpdateSummaryText();
		return;
	}

	AppendLogLine(m_sessionResult.reportText);
	AppendLogLine(_T(""));
	AppendLogLine(BuildQualityText());
	AppendLogLine(_T(""));
	AppendLogLine(_T("[Left Camera Matrix]"));
	AppendLogLine(FormatMatrix(m_sessionResult.leftMono.cameraMatrix));
	AppendLogLine(_T(""));
	AppendLogLine(_T("[Right Camera Matrix]"));
	AppendLogLine(FormatMatrix(m_sessionResult.rightMono.cameraMatrix));
	AppendLogLine(_T(""));
	AppendLogLine(_T("[Rotation R]"));
	AppendLogLine(FormatMatrix(m_sessionResult.stereo.rotation));
	AppendLogLine(_T(""));
	AppendLogLine(_T("[Translation T]"));
	AppendLogLine(FormatMatrix(m_sessionResult.stereo.translation));
	UpdateSummaryText();
}

void CBaslerStereoDlg::RefreshSampleList()
{
	if (m_sampleList.GetSafeHwnd() != nullptr)
	{
		m_sampleList.ResetContent();
	}

	AppendLogLine(_T(""));
	AppendLogLine(_T("[Per View Quality]"));
	for (const int index : m_sessionResult.usedViewIndices)
	{
		const StereoView& view = m_sessionResult.views[index];
		const double worstError = max(max(view.leftMonoError, view.rightMonoError), view.stereoError);
		const CString grade = BuildSampleGrade(worstError);
		CString line;
		line.Format(
			_T("Sample %04d  %s  %s  P=%d  L=%.3f  R=%.3f  S=%.3f  Y=%.3f/%.3f  %s"),
			view.sampleIndex,
			view.stateText.GetString(),
			grade.GetString(),
			view.commonPointCount,
			view.leftMonoError,
			view.rightMonoError,
			view.stereoError,
			view.rectifiedMeanYDiff,
			view.rectifiedMaxYDiff,
			GetFileNameOnly(view.leftPath).GetString());
		if (m_sampleList.GetSafeHwnd() != nullptr)
		{
			m_sampleList.AddString(line);
		}
		AppendLogLine(line);
	}

	if (!m_sessionResult.excludedViewIndices.empty())
	{
		AppendLogLine(_T(""));
		AppendLogLine(_T("[Excluded Views]"));
		for (const int index : m_sessionResult.excludedViewIndices)
		{
			const StereoView& view = m_sessionResult.views[index];
			CString line;
			line.Format(
				_T("Sample %04d  %s  P=%d  L=%.3f  R=%.3f  S=%.3f  Y=%.3f/%.3f  %s"),
				view.sampleIndex,
				view.stateText.GetString(),
				view.commonPointCount,
				view.leftMonoError,
				view.rightMonoError,
				view.stereoError,
				view.rectifiedMeanYDiff,
				view.rectifiedMaxYDiff,
				view.rejectionReason.IsEmpty() ? view.qualityFlags.GetString() : view.rejectionReason.GetString());
			if (m_sampleList.GetSafeHwnd() != nullptr)
			{
				m_sampleList.AddString(line);
			}
			AppendLogLine(line);
		}
	}
}

void CBaslerStereoDlg::DrawEmptyPreview()
{
	const int controlIds[] = { IDC_PIC_PREVIEW, IDC_PIC_CORNER_R };
	for (const int controlId : controlIds)
	{
		CWnd* wnd = GetDlgItem(controlId);
		if (wnd == nullptr || wnd->GetSafeHwnd() == nullptr)
		{
			continue;
		}

		CRect rect;
		wnd->GetClientRect(&rect);
		CClientDC dc(wnd);
		dc.FillSolidRect(rect, RGB(30, 30, 30));
		dc.SetTextColor(RGB(230, 230, 230));
		dc.SetBkMode(TRANSPARENT);
		dc.DrawText(_T("Preview"), rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	}
}

void CBaslerStereoDlg::DrawEmptyCameraPreview()
{
	const int controlIds[] = { IDC_PIC_L, IDC_PIC_R };
	for (const int controlId : controlIds)
	{
		CWnd* wnd = GetDlgItem(controlId);
		if (wnd == nullptr || wnd->GetSafeHwnd() == nullptr)
		{
			continue;
		}

		CRect rect;
		wnd->GetClientRect(&rect);
		CClientDC dc(wnd);
		dc.FillSolidRect(rect, RGB(30, 30, 30));
		dc.SetTextColor(RGB(230, 230, 230));
		dc.SetBkMode(TRANSPARENT);
		dc.DrawText(_T("START CAMERA"), rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	}
}

void CBaslerStereoDlg::DisplayFrame(int controlId, const Mat& image)
{
	if (image.empty())
	{
		return;
	}

	CWnd* wnd = GetDlgItem(controlId);
	if (wnd == nullptr || wnd->GetSafeHwnd() == nullptr)
	{
		return;
	}

	CRect rect;
	wnd->GetClientRect(&rect);
	if (rect.Width() <= 0 || rect.Height() <= 0)
	{
		return;
	}

	Mat bgraImage;
	if (image.channels() == 1)
	{
		cvtColor(image, bgraImage, COLOR_GRAY2BGRA);
	}
	else if (image.channels() == 3)
	{
		cvtColor(image, bgraImage, COLOR_BGR2BGRA);
	}
	else if (image.channels() == 4)
	{
		bgraImage = image.clone();
	}
	else
	{
		return;
	}

	const double scaleX = static_cast<double>(rect.Width()) / static_cast<double>(bgraImage.cols);
	const double scaleY = static_cast<double>(rect.Height()) / static_cast<double>(bgraImage.rows);
	const double scale = min(scaleX, scaleY);
	const int drawWidth = max(1, static_cast<int>(bgraImage.cols * scale));
	const int drawHeight = max(1, static_cast<int>(bgraImage.rows * scale));
	const int drawX = (rect.Width() - drawWidth) / 2;
	const int drawY = (rect.Height() - drawHeight) / 2;

	BITMAPINFO bitmapInfo = {};
	bitmapInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bitmapInfo.bmiHeader.biWidth = bgraImage.cols;
	bitmapInfo.bmiHeader.biHeight = -bgraImage.rows;
	bitmapInfo.bmiHeader.biPlanes = 1;
	bitmapInfo.bmiHeader.biBitCount = 32;
	bitmapInfo.bmiHeader.biCompression = BI_RGB;

	CClientDC dc(wnd);
	CDC memoryDc;
	CBitmap memoryBitmap;
	memoryDc.CreateCompatibleDC(&dc);
	memoryBitmap.CreateCompatibleBitmap(&dc, rect.Width(), rect.Height());
	CBitmap* oldBitmap = memoryDc.SelectObject(&memoryBitmap);
	memoryDc.FillSolidRect(rect, RGB(20, 20, 20));
	memoryDc.SetStretchBltMode(HALFTONE);
	StretchDIBits(
		memoryDc.GetSafeHdc(),
		drawX,
		drawY,
		drawWidth,
		drawHeight,
		0,
		0,
		bgraImage.cols,
		bgraImage.rows,
		bgraImage.data,
		&bitmapInfo,
		DIB_RGB_COLORS,
		SRCCOPY);
	dc.BitBlt(0, 0, rect.Width(), rect.Height(), &memoryDc, 0, 0, SRCCOPY);
	memoryDc.SelectObject(oldBitmap);
}

void CBaslerStereoDlg::DrawDetectedPattern(Mat& image, const CalibrationBoardSpec& boardSpec, const Size& patternSize, const vector<Point2f>& corners, const vector<int>& pointIds) const
{
	if (boardSpec.patternType == CalibrationPatternType::Charuco)
	{
		DrawCharucoCornersThick(image, corners, pointIds);
		return;
	}

	DrawChessboardCornersThick(image, patternSize, corners);
}

void CBaslerStereoDlg::DrawChessboardCornersThick(Mat& image, const Size& patternSize, const vector<Point2f>& corners) const
{
	if (image.empty() || corners.empty())
	{
		return;
	}

	if (image.channels() == 1)
	{
		cvtColor(image, image, COLOR_GRAY2BGR);
	}

	drawChessboardCorners(image, patternSize, corners, true);
	for (int row = 0; row < patternSize.height; ++row)
	{
		for (int col = 0; col < patternSize.width; ++col)
		{
			const int index = row * patternSize.width + col;
			if (index >= static_cast<int>(corners.size()))
			{
				continue;
			}

			const Point point(cvRound(corners[index].x), cvRound(corners[index].y));
			if (col + 1 < patternSize.width)
			{
				const int nextIndex = index + 1;
				line(image, point, Point(cvRound(corners[nextIndex].x), cvRound(corners[nextIndex].y)), Scalar(0, 255, 0), 3, LINE_AA);
			}
			if (row + 1 < patternSize.height)
			{
				const int nextIndex = index + patternSize.width;
				line(image, point, Point(cvRound(corners[nextIndex].x), cvRound(corners[nextIndex].y)), Scalar(0, 180, 255), 3, LINE_AA);
			}
			circle(image, point, 5, Scalar(0, 0, 255), FILLED, LINE_AA);
		}
	}
}

void CBaslerStereoDlg::DrawCharucoCornersThick(Mat& image, const vector<Point2f>& corners, const vector<int>& pointIds) const
{
	if (image.empty() || corners.empty())
	{
		return;
	}

	if (image.channels() == 1)
	{
		cvtColor(image, image, COLOR_GRAY2BGR);
	}

	for (int index = 0; index < static_cast<int>(corners.size()); ++index)
	{
		const Point point(cvRound(corners[index].x), cvRound(corners[index].y));
		const int displayId = index < static_cast<int>(pointIds.size()) ? pointIds[index] : index;
		const string label = to_string(displayId);

		circle(image, point, 5, Scalar(0, 255, 255), FILLED, LINE_AA);
		circle(image, point, 8, Scalar(0, 0, 0), 2, LINE_AA);

		int baseline = 0;
		const double fontScale = 0.62;
		const int thickness = 2;
		const Size textSize = getTextSize(label, FONT_HERSHEY_SIMPLEX, fontScale, thickness, &baseline);
		Point textOrigin(point.x + 9, point.y - 9);
		textOrigin.x = min(max(3, textOrigin.x), max(3, image.cols - textSize.width - 4));
		textOrigin.y = min(max(textSize.height + 4, textOrigin.y), max(textSize.height + 4, image.rows - 4));

		// 축소된 미리보기에서도 코너 번호가 읽히도록 배경을 깔아 표시합니다.
		const Rect labelRect(
			textOrigin.x - 3,
			textOrigin.y - textSize.height - 3,
			textSize.width + 6,
			textSize.height + baseline + 6);
		rectangle(image, labelRect, Scalar(0, 0, 0), FILLED, LINE_AA);

		if (!label.empty())
		{
			// ChArUco는 ID가 대응점 순서를 보장하므로 미리보기에도 ID를 함께 표시합니다.
			putText(
				image,
				label,
				textOrigin,
				FONT_HERSHEY_SIMPLEX,
				fontScale,
				Scalar(0, 255, 255),
				thickness,
				LINE_AA);
		}
	}
}

void CBaslerStereoDlg::DrawCalibrationGrid(Mat& image) const
{
	if (image.empty())
	{
		return;
	}

	const int stepY = max(1, image.rows / 10);
	for (int y = stepY; y < image.rows; y += stepY)
	{
		line(image, Point(0, y), Point(image.cols - 1, y), Scalar(0, 255, 0), 2, LINE_AA);
	}
}

void CBaslerStereoDlg::ShowStoredRectifiedPreview()
{
	if (!m_sessionResult.isValid || m_sessionResult.usedViewIndices.empty())
	{
		return;
	}

	const StereoView& view = m_sessionResult.views[m_sessionResult.usedViewIndices.back()];
	Mat leftImage;
	Mat rightImage;
	if (!LoadImageFile(view.leftPath, leftImage) || !LoadImageFile(view.rightPath, rightImage))
	{
		return;
	}

	if (!EnsureRectificationMaps(leftImage.size()))
	{
		return;
	}

	Mat rectifiedLeft;
	Mat rectifiedRight;
	remap(leftImage, rectifiedLeft, m_leftRectifyMap1, m_leftRectifyMap2, INTER_LINEAR);
	remap(rightImage, rectifiedRight, m_rightRectifyMap1, m_rightRectifyMap2, INTER_LINEAR);
	DrawCalibrationGrid(rectifiedLeft);
	DrawCalibrationGrid(rectifiedRight);
	putText(rectifiedLeft, "RECTIFIED L", Point(16, 34), FONT_HERSHEY_SIMPLEX, 1.0, Scalar(0, 255, 255), 2, LINE_AA);
	putText(rectifiedRight, "RECTIFIED R", Point(16, 34), FONT_HERSHEY_SIMPLEX, 1.0, Scalar(0, 255, 255), 2, LINE_AA);

	m_lastPreviewLeft = rectifiedLeft.clone();
	m_lastPreviewRight = rectifiedRight.clone();
	SetDlgItemText(IDC_STATIC_CORNER_LEFT_LABEL, _T("Rectified L"));
	SetDlgItemText(IDC_STATIC_CORNER_RIGHT_LABEL, _T("Rectified R"));
	DisplayFrame(IDC_PIC_PREVIEW, m_lastPreviewLeft);
	DisplayFrame(IDC_PIC_CORNER_R, m_lastPreviewRight);
}

void CBaslerStereoDlg::ShowLiveRectifiedPreview(const Mat& leftFrame, const Mat& rightFrame)
{
	if (leftFrame.empty() || rightFrame.empty() || leftFrame.size() != rightFrame.size())
	{
		return;
	}
	if (!EnsureRectificationMaps(leftFrame.size()))
	{
		return;
	}

	Mat rectifiedLeft;
	Mat rectifiedRight;
	remap(leftFrame, rectifiedLeft, m_leftRectifyMap1, m_leftRectifyMap2, INTER_LINEAR);
	remap(rightFrame, rectifiedRight, m_rightRectifyMap1, m_rightRectifyMap2, INTER_LINEAR);
	DrawCalibrationGrid(rectifiedLeft);
	DrawCalibrationGrid(rectifiedRight);
	putText(rectifiedLeft, "LIVE RECTIFIED L", Point(16, 34), FONT_HERSHEY_SIMPLEX, 1.0, Scalar(0, 255, 255), 2, LINE_AA);
	putText(rectifiedRight, "LIVE RECTIFIED R", Point(16, 34), FONT_HERSHEY_SIMPLEX, 1.0, Scalar(0, 255, 255), 2, LINE_AA);

	m_lastPreviewLeft = rectifiedLeft.clone();
	m_lastPreviewRight = rectifiedRight.clone();
	SetDlgItemText(IDC_STATIC_CORNER_LEFT_LABEL, _T("Live Rectified L"));
	SetDlgItemText(IDC_STATIC_CORNER_RIGHT_LABEL, _T("Live Rectified R"));
	DisplayFrame(IDC_PIC_PREVIEW, m_lastPreviewLeft);
	DisplayFrame(IDC_PIC_CORNER_R, m_lastPreviewRight);
}

bool CBaslerStereoDlg::EnsureRectificationMaps(const Size& frameSize)
{
	if (!m_sessionResult.isValid || !m_sessionResult.rectification.isValid || frameSize != m_sessionResult.imageSize)
	{
		return false;
	}

	if (!m_leftRectifyMap1.empty() &&
		m_leftRectifyMap1.size() == frameSize &&
		!m_rightRectifyMap1.empty() &&
		m_rightRectifyMap1.size() == frameSize)
	{
		return true;
	}

	initUndistortRectifyMap(
		m_sessionResult.leftMono.cameraMatrix,
		m_sessionResult.leftMono.distCoeffs,
		m_sessionResult.rectification.rectificationLeft,
		m_sessionResult.rectification.projectionLeft,
		frameSize,
		CV_16SC2,
		m_leftRectifyMap1,
		m_leftRectifyMap2);
	initUndistortRectifyMap(
		m_sessionResult.rightMono.cameraMatrix,
		m_sessionResult.rightMono.distCoeffs,
		m_sessionResult.rectification.rectificationRight,
		m_sessionResult.rectification.projectionRight,
		frameSize,
		CV_16SC2,
		m_rightRectifyMap1,
		m_rightRectifyMap2);
	return !m_leftRectifyMap1.empty() && !m_rightRectifyMap1.empty();
}

CString CBaslerStereoDlg::GetDefaultImageFolder() const
{
	TCHAR modulePath[MAX_PATH] = {};
	::GetModuleFileName(nullptr, modulePath, MAX_PATH);
	CString folder(modulePath);
	const int slashIndex = folder.ReverseFind(_T('\\'));
	if (slashIndex >= 0)
	{
		folder = folder.Left(slashIndex);
	}
	folder += _T("\\CalibrationImages");
	return folder;
}

CString CBaslerStereoDlg::BuildCapturedImagePath(bool isLeft, int sampleIndex) const
{
	CString path;
	path.Format(
		_T("%s\\%s_%04d.png"),
		m_imageFolder.GetString(),
		isLeft ? _T("left") : _T("right"),
		sampleIndex);
	return path;
}

int CBaslerStereoDlg::GetNextCapturedImageIndex() const
{
	for (int sampleIndex = 1; sampleIndex <= 9999; ++sampleIndex)
	{
		const bool hasLeft = ::GetFileAttributes(BuildCapturedImagePath(true, sampleIndex)) != INVALID_FILE_ATTRIBUTES;
		const bool hasRight = ::GetFileAttributes(BuildCapturedImagePath(false, sampleIndex)) != INVALID_FILE_ATTRIBUTES;
		if (!hasLeft && !hasRight)
		{
			return sampleIndex;
		}
	}
	return 9999;
}

bool CBaslerStereoDlg::ReadBoardSettings(CalibrationBoardSpec& boardSpec) const
{
	// 기본값은 calib.io 6x9 ChArUco 보드 기준이지만, 사용자가 UI에서 직접 수정할 수 있습니다.
	CString text;
	GetDlgItemText(IDC_EDIT_BOARD_X, text);
	boardSpec.cornersX = _ttoi(text);
	GetDlgItemText(IDC_EDIT_BOARD_Y, text);
	boardSpec.cornersY = _ttoi(text);
	GetDlgItemText(IDC_EDIT_SQUARE_SIZE, text);
	boardSpec.squareSizeMm = _tstof(text);
	GetDlgItemText(IDC_EDIT_MARKER_SIZE, text);
	boardSpec.markerSizeMm = _tstof(text);
	const int patternIndex = m_patternCombo.GetSafeHwnd() == nullptr ? 0 : m_patternCombo.GetCurSel();
	boardSpec.patternType = patternIndex == 1 ? CalibrationPatternType::Charuco : CalibrationPatternType::ChessboardSB;
	if (boardSpec.patternType == CalibrationPatternType::Charuco && boardSpec.markerSizeMm <= 0.0)
	{
		// 마커 크기를 비워 두면 일반적으로 많이 쓰는 사각형 한 변의 70% 비율을 사용합니다.
		boardSpec.markerSizeMm = boardSpec.squareSizeMm * 0.7;
	}
	boardSpec.minUsableViews = 8;
	if (boardSpec.patternType == CalibrationPatternType::Charuco)
	{
		return boardSpec.cornersX >= 2 &&
			boardSpec.cornersY >= 2 &&
			boardSpec.squareSizeMm > 0.0 &&
			boardSpec.markerSizeMm > 0.0 &&
			boardSpec.markerSizeMm < boardSpec.squareSizeMm;
	}
	return boardSpec.cornersX >= 2 && boardSpec.cornersY >= 2 && boardSpec.squareSizeMm > 0.0;
}

bool CBaslerStereoDlg::SaveImageFile(const CString& path, const Mat& image) const
{
	if (image.empty())
	{
		return false;
	}

	CString extension = path.Mid(path.ReverseFind(_T('.')));
	CT2A extensionText(extension, CP_ACP);
	vector<uchar> encodedImage;
	if (!imencode(static_cast<LPCSTR>(extensionText), image, encodedImage) || encodedImage.empty())
	{
		return false;
	}

	CFile file;
	CFileException exception;
	if (!file.Open(path, CFile::modeCreate | CFile::modeWrite | CFile::typeBinary, &exception))
	{
		return false;
	}

	file.Write(encodedImage.data(), static_cast<UINT>(encodedImage.size()));
	file.Close();
	return true;
}

bool CBaslerStereoDlg::SaveCapturedImagePair(const Mat& leftFrame, const Mat& rightFrame, int sampleIndex) const
{
	const DWORD attributes = ::GetFileAttributes(m_imageFolder);
	if (attributes == INVALID_FILE_ATTRIBUTES)
	{
		if (!::CreateDirectory(m_imageFolder, nullptr))
		{
			return false;
		}
	}

	return SaveImageFile(BuildCapturedImagePath(true, sampleIndex), leftFrame) &&
		SaveImageFile(BuildCapturedImagePath(false, sampleIndex), rightFrame);
}

bool CBaslerStereoDlg::LoadImageFile(const CString& path, Mat& image) const
{
	StereoDatasetManager datasetManager;
	return datasetManager.LoadImageFile(path, image);
}

bool CBaslerStereoDlg::SaveCalibrationFile(const CString& path) const
{
	if (!m_sessionResult.isValid)
	{
		return false;
	}

	const CString tempPath = MakeTempStoragePath(path);
	if (tempPath.IsEmpty())
	{
		return false;
	}

	FileStorage storage;
	if (!OpenFileStorageForWrite(tempPath, storage))
	{
		return false;
	}

	storage << "calibration_type" << "basler_stereo_calibration_v2";
	storage << "source_folder" << ToStorageString(m_sessionResult.sourceFolder);
	storage << "frame_width" << m_sessionResult.imageSize.width;
	storage << "frame_height" << m_sessionResult.imageSize.height;
	storage << "pattern_type" << (m_sessionResult.boardSpec.patternType == CalibrationPatternType::Charuco ? "ChArUco" : "ChessboardSB");
	storage << "board_corners_x" << m_sessionResult.boardSpec.cornersX;
	storage << "board_corners_y" << m_sessionResult.boardSpec.cornersY;
	storage << "square_size_mm" << m_sessionResult.boardSpec.squareSizeMm;
	storage << "marker_size_mm" << m_sessionResult.boardSpec.markerSizeMm;
	storage << "used_view_count" << static_cast<int>(m_sessionResult.usedViewIndices.size());
	storage << "excluded_view_count" << static_cast<int>(m_sessionResult.excludedViewIndices.size());
	storage << "left_rms" << m_sessionResult.leftMono.rms;
	storage << "right_rms" << m_sessionResult.rightMono.rms;
	storage << "stereo_rms" << m_sessionResult.stereo.rms;
	storage << "rectified_mean_y_diff" << m_sessionResult.rectification.meanYDiff;
	storage << "rectified_max_y_diff" << m_sessionResult.rectification.maxYDiff;
	storage << "left_camera_matrix" << m_sessionResult.leftMono.cameraMatrix;
	storage << "right_camera_matrix" << m_sessionResult.rightMono.cameraMatrix;
	storage << "left_distortion" << m_sessionResult.leftMono.distCoeffs;
	storage << "right_distortion" << m_sessionResult.rightMono.distCoeffs;
	storage << "rotation" << m_sessionResult.stereo.rotation;
	storage << "translation" << m_sessionResult.stereo.translation;
	storage << "essential" << m_sessionResult.stereo.essential;
	storage << "fundamental" << m_sessionResult.stereo.fundamental;
	storage << "rectification_left" << m_sessionResult.rectification.rectificationLeft;
	storage << "rectification_right" << m_sessionResult.rectification.rectificationRight;
	storage << "projection_left" << m_sessionResult.rectification.projectionLeft;
	storage << "projection_right" << m_sessionResult.rectification.projectionRight;
	storage << "disparity_to_depth" << m_sessionResult.rectification.disparityToDepth;
	storage << "used_view_sample_indices" << "[";
	for (const int index : m_sessionResult.usedViewIndices)
	{
		storage << m_sessionResult.views[index].sampleIndex;
	}
	storage << "]";
	storage << "excluded_view_sample_indices" << "[";
	for (const int index : m_sessionResult.excludedViewIndices)
	{
		storage << m_sessionResult.views[index].sampleIndex;
	}
	storage << "]";
	storage << "per_view_report" << "[";
	for (const StereoView& view : m_sessionResult.views)
	{
		storage << "{:";
		storage << "sample_index" << view.sampleIndex;
		storage << "state" << ToStorageString(view.stateText);
		storage << "rejection_reason" << ToStorageString(view.rejectionReason);
		storage << "left_path" << ToStorageString(view.leftPath);
		storage << "right_path" << ToStorageString(view.rightPath);
		storage << "common_point_count" << view.commonPointCount;
		storage << "left_detected_point_count" << view.leftDetectedPointCount;
		storage << "right_detected_point_count" << view.rightDetectedPointCount;
		storage << "left_detected_marker_count" << view.leftDetectedMarkerCount;
		storage << "right_detected_marker_count" << view.rightDetectedMarkerCount;
		storage << "left_board_coverage_ratio" << view.leftBoardCoverageRatio;
		storage << "right_board_coverage_ratio" << view.rightBoardCoverageRatio;
		storage << "left_min_margin_ratio" << view.leftMinMarginRatio;
		storage << "right_min_margin_ratio" << view.rightMinMarginRatio;
		storage << "left_sharpness" << view.leftSharpness;
		storage << "right_sharpness" << view.rightSharpness;
		storage << "left_mono_error" << view.leftMonoError;
		storage << "right_mono_error" << view.rightMonoError;
		storage << "stereo_error" << view.stereoError;
		storage << "rectified_mean_y_diff" << view.rectifiedMeanYDiff;
		storage << "rectified_max_y_diff" << view.rectifiedMaxYDiff;
		storage << "quality_flags" << ToStorageString(view.qualityFlags);
		storage << "}";
	}
	storage << "]";
	storage << "quality_report" << ToStorageString(m_sessionResult.reportText);
	storage.release();

	const BOOL copied = ::CopyFile(tempPath, path, FALSE);
	::DeleteFile(tempPath);
	return copied == TRUE;
}

bool CBaslerStereoDlg::OpenFileStorageForWrite(const CString& path, FileStorage& fileStorage) const
{
	CT2A systemPath(path, CP_ACP);
	fileStorage.open(static_cast<LPCSTR>(systemPath), FileStorage::WRITE);
	if (fileStorage.isOpened())
	{
		return true;
	}

	fileStorage.release();
	CT2A utf8Path(path, CP_UTF8);
	fileStorage.open(static_cast<LPCSTR>(utf8Path), FileStorage::WRITE);
	return fileStorage.isOpened();
}

CString CBaslerStereoDlg::GetStorageExtension(const CString& path) const
{
	const int dotIndex = path.ReverseFind(_T('.'));
	if (dotIndex < 0)
	{
		return _T(".yml");
	}

	CString extension = path.Mid(dotIndex);
	extension.MakeLower();
	if (extension == _T(".yml") || extension == _T(".yaml") || extension == _T(".xml") || extension == _T(".json"))
	{
		return extension;
	}
	return _T(".yml");
}

CString CBaslerStereoDlg::MakeTempStoragePath(const CString& targetPath) const
{
	TCHAR tempDirectory[MAX_PATH] = {};
	TCHAR tempFileName[MAX_PATH] = {};
	if (::GetTempPath(MAX_PATH, tempDirectory) == 0 ||
		::GetTempFileName(tempDirectory, _T("bsc"), 0, tempFileName) == 0)
	{
		return _T("");
	}

	CString tempPath(tempFileName);
	::DeleteFile(tempPath);
	tempPath += GetStorageExtension(targetPath);
	return tempPath;
}

CString CBaslerStereoDlg::FormatMatrix(const Mat& mat) const
{
	if (mat.empty())
	{
		return _T("(empty)");
	}

	Mat doubleMat;
	mat.convertTo(doubleMat, CV_64F);
	CString text;
	for (int row = 0; row < doubleMat.rows; ++row)
	{
		CString line = _T("[");
		for (int col = 0; col < doubleMat.cols; ++col)
		{
			CString value;
			value.Format(_T("%.8f"), doubleMat.at<double>(row, col));
			line += value;
			if (col + 1 < doubleMat.cols)
			{
				line += _T(", ");
			}
		}
		line += _T("]");
		text += line;
		if (row + 1 < doubleMat.rows)
		{
			text += _T("\r\n");
		}
	}
	return text;
}

CString CBaslerStereoDlg::BuildQualityText() const
{
	if (!m_sessionResult.isValid)
	{
		return _T("");
	}

	const double worstMono = max(m_sessionResult.leftMono.rms, m_sessionResult.rightMono.rms);
	const CString monoGrade = worstMono <= 0.8 ? _T("좋음") :
		(worstMono <= 1.5 ? _T("확인") : _T("재촬영 권장"));
	const CString stereoGrade = m_sessionResult.stereo.rms <= 1.0 ? _T("좋음") :
		(m_sessionResult.stereo.rms <= 2.0 ? _T("확인") : _T("재촬영 권장"));
	const CString rectGrade = m_sessionResult.rectification.meanYDiff <= 0.5 ? _T("좋음") :
		(m_sessionResult.rectification.meanYDiff <= 1.0 ? _T("확인") : _T("재촬영 권장"));

	CString text;
	text.Format(
		_T("품질 판정\r\n")
		_T("- Mono RMS L/R %.4f / %.4f: %s\r\n")
		_T("- Stereo RMS %.4f: %s\r\n")
		_T("- Rectified mean Y diff %.4f px: %s\r\n")
		_T("- 아래 Rectified 또는 Live Rectified 화면에서 같은 물체의 높이가 초록 수평선 기준으로 맞는지 확인하세요."),
		m_sessionResult.leftMono.rms,
		m_sessionResult.rightMono.rms,
		monoGrade.GetString(),
		m_sessionResult.stereo.rms,
		stereoGrade.GetString(),
		m_sessionResult.rectification.meanYDiff,
		rectGrade.GetString());
	return text;
}

CString CBaslerStereoDlg::BuildSampleGrade(double error) const
{
	if (error <= 0.8)
	{
		return _T("OK");
	}
	if (error <= 1.5)
	{
		return _T("CHECK");
	}
	return _T("BAD");
}
