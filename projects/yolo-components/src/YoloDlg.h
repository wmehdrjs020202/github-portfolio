
// YoloDlg.h: 헤더 파일
//

#pragma once

class CYoloRuntime;

enum class EYoloMode
{
	DarknetCpu,
	OpenCvCpu,
	DarknetGpu
};

// CYoloDlg 대화 상자
class CYoloDlg : public CDialogEx
{
// 생성입니다.
public:
	CYoloDlg(CWnd* pParent = nullptr);	// 표준 생성자입니다.

// 대화 상자 데이터입니다.
#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_YOLO_DIALOG };
#endif

	protected:
	virtual void DoDataExchange(CDataExchange* pDX);	// DDX/DDV 지원입니다.


// 구현입니다.
protected:
	HICON m_hIcon;
	CStatic m_videoView;
	CStatic m_cpuInfoText;
	CStatic m_gpuInfoText;
	CStatic m_darknetCpuFpsText;
	CStatic m_openCvCpuFpsText;
	CStatic m_darknetGpuFpsText;
	CYoloRuntime* m_pRuntime;
	bool m_isRunning;
	ULONGLONG m_lastFpsTick;
	int m_frameCount;
	double m_lastFps;
	double m_darknetCpuAverageFps;
	double m_openCvCpuAverageFps;
	double m_darknetGpuAverageFps;

	// 생성된 메시지 맵 함수
	virtual BOOL OnInitDialog();
	afx_msg void OnSysCommand(UINT nID, LPARAM lParam);
	afx_msg void OnPaint();
	afx_msg HCURSOR OnQueryDragIcon();
	afx_msg void OnDestroy();
	afx_msg void OnTimer(UINT_PTR nIDEvent);
	afx_msg void OnBnClickedButtonStart();
	afx_msg void OnBnClickedButtonStop();
	DECLARE_MESSAGE_MAP()

private:
	void StopCamera();
	void SetStatusText(const CString& text);
	void InitializeSystemInfoText();
	EYoloMode GetSelectedMode();
	void UpdateSavedAverageFps(EYoloMode mode, double averageFps);
	void RefreshFpsInfoText();
	CString FormatFpsText(LPCTSTR label, double averageFps) const;
	CString GetModeLabel(EYoloMode mode) const;
};
