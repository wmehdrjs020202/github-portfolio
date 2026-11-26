// BaslerStereoCamera.cpp: Basler 프레임을 OpenCV Mat으로 변환하고 좌/우 최신 프레임을 유지합니다.
//

#include "pch.h"
#include "BaslerStereoCamera.h"

namespace
{
	constexpr size_t kRequiredStereoCameraCount = 2;
	constexpr int kGrabTimeoutMs = 5;
	constexpr int kMaxGrabResultsPerTimerTick = 8;
}

CBaslerStereoCamera::CBaslerStereoCamera()
{
}

CBaslerStereoCamera::~CBaslerStereoCamera()
{
	Close();
}

bool CBaslerStereoCamera::Open(CString& errorMessage)
{
	Close();

	try
	{
		PylonInitialize();
		m_pylonInitialized = true;

		CTlFactory& factory = CTlFactory::GetInstance();
		DeviceInfoList_t devices;
		const size_t foundCount = factory.EnumerateDevices(devices);
		if (foundCount < kRequiredStereoCameraCount)
		{
			errorMessage.Format(_T("Basler 카메라가 2대 필요합니다. 현재 감지: %d대"), static_cast<int>(foundCount));
			Close();
			return false;
		}

		m_cameras = make_unique<CInstantCameraArray>(kRequiredStereoCameraCount);
		for (size_t i = 0; i < kRequiredStereoCameraCount; ++i)
		{
			CInstantCamera& camera = (*m_cameras)[i];
			camera.Attach(factory.CreateDevice(devices[i]));
			camera.Open();
			camera.SetCameraContext(i);
			if (!ConfigureCamera(camera, errorMessage))
			{
				Close();
				return false;
			}
		}

		m_cameras->StartGrabbing(GrabStrategy_LatestImageOnly);
		return true;
	}
	catch (const GenericException& e)
	{
		errorMessage = _T("Basler 카메라 시작 실패: ");
		errorMessage += ConvertPylonText(e.GetDescription());
		Close();
		return false;
	}
}

bool CBaslerStereoCamera::GrabFrame(Mat& leftFrame, Mat& rightFrame, CString& errorMessage)
{
	if (!IsOpened())
	{
		errorMessage = _T("Basler 카메라가 시작되지 않았습니다.");
		return false;
	}

	try
	{
		CGrabResultPtr grabResult;
		bool hasNewFrame = false;
		for (int grabCount = 0; grabCount < kMaxGrabResultsPerTimerTick; ++grabCount)
		{
			if (!m_cameras->RetrieveResult(kGrabTimeoutMs, grabResult, TimeoutHandling_Return) || !grabResult.IsValid())
			{
				break;
			}

			if (!grabResult->GrabSucceeded())
			{
				errorMessage = _T("Basler 프레임 획득 실패: ");
				errorMessage += ConvertPylonText(grabResult->GetErrorDescription());
				return false;
			}

			Mat frame;
			if (!ConvertGrabResult(grabResult, frame, errorMessage))
			{
				return false;
			}

			const intptr_t physicalIndex = grabResult->GetCameraContext();
			// 장비 배치 기준으로 pylon 1번을 좌측, 0번을 우측으로 사용합니다.
			if (physicalIndex == 1)
			{
				m_latestLeftFrame = frame.clone();
				hasNewFrame = true;
			}
			else if (physicalIndex == 0)
			{
				m_latestRightFrame = frame.clone();
				hasNewFrame = true;
			}
		}

		if (!hasNewFrame)
		{
			return false;
		}
		if (m_latestLeftFrame.empty() || m_latestRightFrame.empty())
		{
			errorMessage = _T("좌/우 Basler 프레임을 아직 모두 받지 못했습니다.");
			return false;
		}

		leftFrame = m_latestLeftFrame.clone();
		rightFrame = m_latestRightFrame.clone();
		return true;
	}
	catch (const GenericException& e)
	{
		errorMessage = _T("Basler 프레임 처리 실패: ");
		errorMessage += ConvertPylonText(e.GetDescription());
		return false;
	}
}

bool CBaslerStereoCamera::IsOpened() const
{
	return m_cameras != nullptr && m_cameras->IsGrabbing();
}

void CBaslerStereoCamera::Close()
{
	if (m_cameras != nullptr)
	{
		if (m_cameras->IsGrabbing())
		{
			m_cameras->StopGrabbing();
		}

		for (size_t i = 0; i < m_cameras->GetSize(); ++i)
		{
			if ((*m_cameras)[i].IsOpen())
			{
				(*m_cameras)[i].Close();
			}
		}
		m_cameras.reset();
	}

	m_latestLeftFrame.release();
	m_latestRightFrame.release();

	if (m_pylonInitialized)
	{
		PylonTerminate();
		m_pylonInitialized = false;
	}
}

CString CBaslerStereoCamera::GetCameraName(int cameraIndex) const
{
	if (m_cameras == nullptr)
	{
		return _T("");
	}

	const int physicalIndex = cameraIndex == 0 ? 1 : 0;
	if (physicalIndex < 0 || static_cast<size_t>(physicalIndex) >= m_cameras->GetSize())
	{
		return _T("");
	}

	return ConvertPylonText((*m_cameras)[physicalIndex].GetDeviceInfo().GetModelName().c_str());
}

bool CBaslerStereoCamera::ConfigureCamera(CInstantCamera& camera, CString& errorMessage)
{
	UNREFERENCED_PARAMETER(camera);
	UNREFERENCED_PARAMETER(errorMessage);
	// 카메라 노드 설정은 장비별 차이가 커서 기본값을 유지하고 pylon 변환기로 BGR Mat만 생성합니다.
	return true;
}

bool CBaslerStereoCamera::ConvertGrabResult(const CGrabResultPtr& grabResult, Mat& frame, CString& errorMessage) const
{
	try
	{
		CImageFormatConverter converter;
		converter.OutputPixelFormat = PixelType_BGR8packed;

		CPylonImage pylonImage;
		converter.Convert(pylonImage, grabResult);

		const int width = static_cast<int>(pylonImage.GetWidth());
		const int height = static_cast<int>(pylonImage.GetHeight());
		if (width <= 0 || height <= 0 || pylonImage.GetBuffer() == nullptr)
		{
			errorMessage = _T("Basler 프레임 버퍼가 비어 있습니다.");
			return false;
		}

		Mat wrappedFrame(height, width, CV_8UC3, static_cast<unsigned char*>(pylonImage.GetBuffer()));
		frame = wrappedFrame.clone();
		return true;
	}
	catch (const GenericException& e)
	{
		errorMessage = _T("Basler 이미지 변환 실패: ");
		errorMessage += ConvertPylonText(e.GetDescription());
		return false;
	}
}

CString CBaslerStereoCamera::ConvertPylonText(const char* text) const
{
	if (text == nullptr)
	{
		return _T("");
	}

	CA2T converted(text, CP_UTF8);
	return CString(converted);
}
