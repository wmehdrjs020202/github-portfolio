// BaslerStereoCamera.h: Basler pylon SDK에서 좌/우 카메라 프레임을 가져오는 얇은 래퍼입니다.
//

#pragma once

#include <pylon/PylonIncludes.h>
#include <opencv2/opencv.hpp>

#include <memory>

using namespace Pylon;
using namespace GenApi;
using namespace cv;
using namespace std;

class CBaslerStereoCamera
{
public:
	CBaslerStereoCamera();
	~CBaslerStereoCamera();

	bool Open(CString& errorMessage);
	bool GrabFrame(Mat& leftFrame, Mat& rightFrame, CString& errorMessage);
	bool IsOpened() const;
	void Close();
	CString GetCameraName(int cameraIndex) const;

private:
	unique_ptr<CInstantCameraArray> m_cameras;
	Mat m_latestLeftFrame;
	Mat m_latestRightFrame;
	bool m_pylonInitialized = false;

	bool ConfigureCamera(CInstantCamera& camera, CString& errorMessage);
	bool ConvertGrabResult(const CGrabResultPtr& grabResult, Mat& frame, CString& errorMessage) const;
	CString ConvertPylonText(const char* text) const;
};
