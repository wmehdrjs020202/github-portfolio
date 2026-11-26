// YoloDlg.cpp: 구현 파일
//

#include "pch.h"
#include "framework.h"
#include "Yolo.h"
#include "YoloDlg.h"
#include "afxdialogex.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#if __has_include(<opencv2/opencv.hpp>) && __has_include(<opencv2/dnn.hpp>)
#define HAS_OPENCV 1
#include <opencv2/opencv.hpp>
#include <opencv2/dnn.hpp>
#include <cuda_runtime.h>
#include "darknet.h"
#include "image_opencv.h"
#if __has_include(<opencv2/core/cuda.hpp>)
#define HAS_OPENCV_CUDA_HEADER 1
#include <opencv2/core/cuda.hpp>
#else
#define HAS_OPENCV_CUDA_HEADER 0
#endif

using namespace std;
using namespace cv;
using namespace cv::dnn;

extern "C" int recalculate_workspace_size(network* net);
#else
#define HAS_OPENCV 0
#define HAS_OPENCV_CUDA_HEADER 0
#endif

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace
{
	const UINT_PTR TIMER_CAMERA = 1;
	const UINT TIMER_INTERVAL_MS = 15;

	string ToNarrowString(const CString& value)
	{
		CStringA converted(value);
		return string(converted);
	}

	CString BuildInstallMessage()
	{
		return _T("OpenCV가 아직 프로젝트에 연결되지 않았습니다.\r\n")
			_T("OpenCV include/lib 경로와 opencv_world 라이브러리를 설정한 뒤 다시 빌드하세요.");
	}

	void EnsureConsoleWindow()
	{
		static bool consoleReady = false;
		if (consoleReady)
		{
			return;
		}

		AllocConsole();
		SetConsoleTitle(_T("Darknet Console"));
		SetConsoleOutputCP(CP_UTF8);
		SetConsoleCP(CP_UTF8);

		FILE* stream = nullptr;
		freopen_s(&stream, "CONOUT$", "w", stdout);
		freopen_s(&stream, "CONOUT$", "w", stderr);
		freopen_s(&stream, "CONIN$", "r", stdin);

		consoleReady = true;
	}

	CString ReadRegistryString(HKEY rootKey, LPCTSTR subKey, LPCTSTR valueName)
	{
		TCHAR buffer[512] = {};
		DWORD bufferSize = sizeof(buffer);
		LONG result = RegGetValue(rootKey, subKey, valueName, RRF_RT_REG_SZ, nullptr, buffer, &bufferSize);
		if (result != ERROR_SUCCESS)
		{
			return CString();
		}

		CString value(buffer);
		value.Trim();
		return value;
	}

	CString GetProcessorArchitectureName(WORD architecture)
	{
		switch (architecture)
		{
		case PROCESSOR_ARCHITECTURE_AMD64:
			return _T("x64");
		case PROCESSOR_ARCHITECTURE_ARM64:
			return _T("ARM64");
		case PROCESSOR_ARCHITECTURE_INTEL:
			return _T("x86");
		default:
			return _T("알 수 없음");
		}
	}

	CString BuildCpuInfoText()
	{
		CString cpuName = ReadRegistryString(
			HKEY_LOCAL_MACHINE,
			_T("HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0"),
			_T("ProcessorNameString"));
		if (cpuName.IsEmpty())
		{
			cpuName = _T("알 수 없음");
		}

		SYSTEM_INFO systemInfo;
		GetNativeSystemInfo(&systemInfo);

		DWORD logicalCoreCount = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
		if (logicalCoreCount == 0)
		{
			logicalCoreCount = systemInfo.dwNumberOfProcessors;
		}

		CString cpuInfo;
		cpuInfo.Format(
			_T("%s\r\n논리 코어: %lu개\r\n아키텍처: %s"),
			cpuName.GetString(),
			static_cast<unsigned long>(logicalCoreCount),
			GetProcessorArchitectureName(systemInfo.wProcessorArchitecture).GetString());
		return cpuInfo;
	}

	CString FormatCudaVersion(int version)
	{
		if (version <= 0)
		{
			return _T("-");
		}

		CString text;
		text.Format(_T("%d.%d"), version / 1000, (version % 1000) / 10);
		return text;
	}

	CString BuildGpuInfoText()
	{
#if HAS_OPENCV
		int deviceCount = 0;
		cudaError_t error = cudaGetDeviceCount(&deviceCount);
		if (error != cudaSuccess || deviceCount <= 0)
		{
			CStringA errorTextA(cudaGetErrorString(error));
			CString errorText(errorTextA);
			CString gpuInfo;
			gpuInfo.Format(_T("CUDA 장치를 찾지 못했습니다.\r\n%s"), errorText.GetString());
			return gpuInfo;
		}

		cudaDeviceProp deviceProperty = {};
		error = cudaGetDeviceProperties(&deviceProperty, 0);
		if (error != cudaSuccess)
		{
			CStringA errorTextA(cudaGetErrorString(error));
			CString errorText(errorTextA);
			CString gpuInfo;
			gpuInfo.Format(_T("GPU 정보를 읽지 못했습니다.\r\n%s"), errorText.GetString());
			return gpuInfo;
		}

		int driverVersion = 0;
		int runtimeVersion = 0;
		cudaDriverGetVersion(&driverVersion);
		cudaRuntimeGetVersion(&runtimeVersion);

		CStringA gpuNameA(deviceProperty.name);
		CString gpuName(gpuNameA);
		double memoryGb = static_cast<double>(deviceProperty.totalGlobalMem) / (1024.0 * 1024.0 * 1024.0);

		CString gpuInfo;
		gpuInfo.Format(
			_T("%s\r\nVRAM: %.1f GB\r\nCUDA Driver/Runtime: %s / %s"),
			gpuName.GetString(),
			memoryGb,
			FormatCudaVersion(driverVersion).GetString(),
			FormatCudaVersion(runtimeVersion).GetString());
		return gpuInfo;
#else
		return _T("CUDA 정보를 읽을 수 없습니다.");
#endif
	}

#if HAS_OPENCV
	string TrimString(const string& value)
	{
		size_t first = value.find_first_not_of(" \t\r\n");
		if (first == string::npos)
		{
			return "";
		}

		size_t last = value.find_last_not_of(" \t\r\n");
		return value.substr(first, last - first + 1);
	}

	bool FileExists(const CString& path)
	{
		CFileStatus status;
		return CFile::GetStatus(path, status) != FALSE;
	}

	bool IsAbsolutePath(const CString& path)
	{
		if (path.GetLength() >= 2 && path[1] == _T(':'))
		{
			return true;
		}

		return path.Left(2) == _T("\\\\") || path.Left(1) == _T("\\") || path.Left(1) == _T("/");
	}

	CString GetExecutableDirectory()
	{
		TCHAR modulePath[MAX_PATH] = {};
		GetModuleFileName(nullptr, modulePath, MAX_PATH);

		CString directory(modulePath);
		int slashIndex = directory.ReverseFind(_T('\\'));
		if (slashIndex >= 0)
		{
			directory = directory.Left(slashIndex);
		}

		return directory;
	}

	CString CombinePath(const CString& basePath, const CString& relativePath)
	{
		if (basePath.IsEmpty())
		{
			return relativePath;
		}

		CString combined = basePath;
		if (combined.Right(1) != _T("\\") && combined.Right(1) != _T("/"))
		{
			combined += _T("\\");
		}

		combined += relativePath;
		return combined;
	}

	CString GetParentDirectory(const CString& path)
	{
		CString parent = path;
		int slashIndex = parent.ReverseFind(_T('\\'));
		if (slashIndex < 0)
		{
			return CString();
		}

		return parent.Left(slashIndex);
	}

	CString FindProjectRootDirectory()
	{
		const CString markerPath = _T("kdg\\data\\obj_mfc.data");

		TCHAR currentDirectoryBuffer[MAX_PATH] = {};
		GetCurrentDirectory(MAX_PATH, currentDirectoryBuffer);
		CString currentDirectory(currentDirectoryBuffer);
		if (FileExists(CombinePath(currentDirectory, markerPath)))
		{
			return currentDirectory;
		}

		CString candidateDirectory = GetExecutableDirectory();
		for (int depth = 0; depth < 6 && !candidateDirectory.IsEmpty(); ++depth)
		{
			if (FileExists(CombinePath(candidateDirectory, markerPath)))
			{
				return candidateDirectory;
			}

			candidateDirectory = GetParentDirectory(candidateDirectory);
		}

		return currentDirectory;
	}

	CString ResolveExistingPath(const CString& originalPath)
	{
		CString path = originalPath;
		path.Trim();

		if (path.IsEmpty() || FileExists(path) || IsAbsolutePath(path))
		{
			return path;
		}

		// 실행 파일을 직접 열어도 프로젝트 루트의 kdg 폴더를 찾도록 상위 폴더를 순서대로 확인합니다.
		CString parentPrefix;
		for (int depth = 0; depth < 5; ++depth)
		{
			parentPrefix += _T("..\\");
			CString candidate = parentPrefix + path;
			if (FileExists(candidate))
			{
				return candidate;
			}
		}

		CString executableDirectory = GetExecutableDirectory();
		for (int depth = 0; depth < 5 && !executableDirectory.IsEmpty(); ++depth)
		{
			CString candidate = CombinePath(executableDirectory, path);
			if (FileExists(candidate))
			{
				return candidate;
			}

			int slashIndex = executableDirectory.ReverseFind(_T('\\'));
			if (slashIndex < 0)
			{
				break;
			}

			executableDirectory = executableDirectory.Left(slashIndex);
		}

		return path;
	}

	int ClampValue(int value, int minimum, int maximum)
	{
		if (value < minimum)
		{
			return minimum;
		}

		if (value > maximum)
		{
			return maximum;
		}

		return value;
	}

	Scalar GetBoxColor(int classId)
	{
		static const Scalar colors[] = {
			Scalar(70, 220, 90),
			Scalar(80, 170, 255),
			Scalar(245, 200, 80),
			Scalar(220, 100, 230),
			Scalar(90, 210, 210),
			Scalar(255, 120, 90)
		};

		int colorCount = static_cast<int>(sizeof(colors) / sizeof(colors[0]));
		return colors[classId % colorCount];
	}

	void DrawMatToControl(CStatic& control, const Mat& image)
	{
		if (image.empty())
		{
			return;
		}

		Mat rgbImage;
		if (image.channels() == 1)
		{
			cvtColor(image, rgbImage, COLOR_GRAY2RGB);
		}
		else if (image.channels() == 4)
		{
			cvtColor(image, rgbImage, COLOR_BGRA2RGB);
		}
		else
		{
			cvtColor(image, rgbImage, COLOR_BGR2RGB);
		}

		if (!rgbImage.isContinuous())
		{
			rgbImage = rgbImage.clone();
		}

		CRect rect;
		control.GetClientRect(&rect);

		BITMAPINFO bitmapInfo;
		ZeroMemory(&bitmapInfo, sizeof(bitmapInfo));
		bitmapInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		bitmapInfo.bmiHeader.biWidth = rgbImage.cols;
		bitmapInfo.bmiHeader.biHeight = -rgbImage.rows;
		bitmapInfo.bmiHeader.biPlanes = 1;
		bitmapInfo.bmiHeader.biBitCount = 24;
		bitmapInfo.bmiHeader.biCompression = BI_RGB;

		CClientDC dc(&control);
		SetStretchBltMode(dc.GetSafeHdc(), COLORONCOLOR);
		StretchDIBits(
			dc.GetSafeHdc(),
			0,
			0,
			rect.Width(),
			rect.Height(),
			0,
			0,
			rgbImage.cols,
			rgbImage.rows,
			rgbImage.data,
			&bitmapInfo,
			DIB_RGB_COLORS,
			SRCCOPY);
	}
#endif
}

#if HAS_OPENCV
struct CYoloDetection
{
	Rect box;
	int classId;
	float confidence;
};

class CYoloRuntime
{
public:
	CYoloRuntime()
		: m_modelReady(false),
		m_darknetNet(nullptr),
		m_mode(EYoloMode::DarknetGpu),
		m_inputSize(640, 640),
		m_confidenceThreshold(0.25f),
		m_nmsThreshold(0.45f),
		m_averageFps(0.0),
		m_totalFrameCount(0),
		m_lastFrameTick(0),
		m_lastObjectCount(0),
		m_detectionStatus(_T("Darknet CUDA 대기 중"))
	{
	}

	bool Configure(
		CString modelPath,
		CString cfgPath,
		CString namesPath,
		int inputWidth,
		int inputHeight,
		float confidenceThreshold,
		float nmsThreshold,
		EYoloMode mode,
		CString& message)
	{
		modelPath.Trim();
		cfgPath.Trim();
		namesPath.Trim();
		modelPath = ResolveExistingPath(modelPath);
		cfgPath = ResolveExistingPath(cfgPath);
		namesPath = ResolveExistingPath(namesPath);

		m_mode = mode;
		m_confidenceThreshold = confidenceThreshold;
		m_nmsThreshold = nmsThreshold;
		LoadClassNames(namesPath);
		FreeDarknetNetwork();
		m_net = Net();
		m_outputNames.clear();
		m_modelReady = false;
		m_averageFps = 0.0;
		m_totalFrameCount = 0;
		m_lastFrameTick = 0;
		m_lastObjectCount = 0;

		if (cfgPath.IsEmpty() || !FileExists(cfgPath))
		{
			message = _T("Darknet .cfg 파일이 필요합니다.");
			return false;
		}

		if (modelPath.IsEmpty() || !FileExists(modelPath))
		{
			message = _T("Darknet .weights 파일이 필요합니다.");
			return false;
		}

		if (namesPath.IsEmpty() || !FileExists(namesPath))
		{
			message = _T("클래스 이름 파일(.names)이 필요합니다.");
			return false;
		}

		if (m_confidenceThreshold <= 0.0f || m_confidenceThreshold > 1.0f)
		{
			m_confidenceThreshold = 0.25f;
		}
		if (m_nmsThreshold <= 0.0f || m_nmsThreshold > 1.0f)
		{
			m_nmsThreshold = 0.45f;
		}

		if (m_mode == EYoloMode::OpenCvCpu)
		{
			return ConfigureOpenCvDnn(modelPath, cfgPath, inputWidth, inputHeight, message);
		}

		return ConfigureDarknet(modelPath, cfgPath, inputWidth, inputHeight, message);
	}

	bool OpenCamera(int cameraIndex, CString& message)
	{
		if (m_camera.isOpened())
		{
			m_camera.release();
		}

		if (!m_camera.open(cameraIndex, CAP_DSHOW))
		{
			m_camera.open(cameraIndex);
		}

		if (!m_camera.isOpened())
		{
			message.Format(_T("카메라 %d번을 열 수 없습니다."), cameraIndex);
			return false;
		}

		message = m_modelReady ? m_detectionStatus : _T("Darknet 모델이 로드되지 않았습니다.");
		return true;
	}

	bool ReadAndDetect(Mat& frame, CString& message)
	{
		if (!m_camera.isOpened())
		{
			message = _T("카메라가 열려 있지 않습니다.");
			return false;
		}

		if (!m_camera.read(frame) || frame.empty())
		{
			message = _T("카메라 프레임을 읽지 못했습니다.");
			return false;
		}

		if (m_modelReady)
		{
			DrawDetections(frame);
			message = m_detectionStatus;
		}
		else
		{
			message = _T("웹캠 미리보기 중");
		}

		return true;
	}

	void Release()
	{
		if (m_camera.isOpened())
		{
			m_camera.release();
		}

		FreeDarknetNetwork();
		m_net = Net();
		m_outputNames.clear();
		m_modelReady = false;
	}

	double GetAverageFps() const
	{
		return m_averageFps;
	}

	EYoloMode GetMode() const
	{
		return m_mode;
	}

private:
	CString GetModeLabel() const
	{
		switch (m_mode)
		{
		case EYoloMode::DarknetCpu:
			return _T("Darknet CPU");
		case EYoloMode::OpenCvCpu:
			return _T("OpenCV CPU");
		case EYoloMode::DarknetGpu:
		default:
			return _T("Darknet GPU");
		}
	}

	string GetModeLabelA() const
	{
		return ToNarrowString(GetModeLabel());
	}

	bool ConfigureDarknet(
		const CString& modelPath,
		const CString& cfgPath,
		int inputWidth,
		int inputHeight,
		CString& message)
	{
		string cfg = ToNarrowString(cfgPath);
		string weights = ToNarrowString(modelPath);
		string modeName = GetModeLabelA();

		if (m_mode == EYoloMode::DarknetGpu)
		{
			// GPU 모드는 0번 CUDA 장치로 고정해서 비교 기준을 명확히 합니다.
			cuda_set_device(0);
		}
		else
		{
			// Darknet은 gpu_index가 -1이면 GPU 빌드에서도 CPU forward 경로를 사용합니다.
			gpu_index = -1;
		}

		printf("\n[%s] Darknet network loading...\n", modeName.c_str());
		printf("[%s] cfg: %s\n", modeName.c_str(), cfg.c_str());
		printf("[%s] weights: %s\n", modeName.c_str(), weights.c_str());
		fflush(stdout);
		// yolo 네트워크 구조 생성, weights 로드, darnet network* 생성
		m_darknetNet = load_network_custom(&cfg[0], &weights[0], 0, 1);
		if (m_darknetNet == nullptr)
		{
			message.Format(_T("%s 네트워크 로드에 실패했습니다."), GetModeLabel().GetString());
			return false;
		}

		if (m_mode == EYoloMode::DarknetCpu)
		{
			// GPU 빌드 Darknet은 CPU 모드 로드 시 workspace가 비는 경우가 있어 CPU workspace를 강제로 할당합니다.
			recalculate_workspace_size(m_darknetNet);
		}

		int darknetWidth = network_width(m_darknetNet);
		int darknetHeight = network_height(m_darknetNet);
		if (darknetWidth <= 0)
		{
			darknetWidth = inputWidth > 0 ? inputWidth : 416;
		}
		if (darknetHeight <= 0)
		{
			darknetHeight = inputHeight > 0 ? inputHeight : 416;
		}

		m_inputSize = Size(darknetWidth, darknetHeight);
		m_modelReady = true;
		m_detectionStatus.Format(_T("%s 실시간 검출 중"), GetModeLabel().GetString());

		printf("[%s] Darknet network loaded. input: %d x %d\n\n", modeName.c_str(), m_inputSize.width, m_inputSize.height);
		fflush(stdout);

		message.Format(_T("%s 모델 로드 완료. 픽처 컨트롤에서 웹캠을 시작합니다."), GetModeLabel().GetString());
		return true;
	}

	bool ConfigureOpenCvDnn(
		const CString& modelPath,
		const CString& cfgPath,
		int inputWidth,
		int inputHeight,
		CString& message)
	{
		CString lowerModelPath = modelPath;
		lowerModelPath.MakeLower();

		try
		{
			if (lowerModelPath.Right(5) == _T(".onnx"))
			{
				m_net = readNetFromONNX(ToNarrowString(modelPath));
			}
			else
			{
				m_net = readNetFromDarknet(ToNarrowString(cfgPath), ToNarrowString(modelPath));
			}

			if (m_net.empty())
			{
				message = _T("OpenCV DNN 네트워크가 비어 있습니다.");
				return false;
			}

			m_inputSize = Size(inputWidth > 0 ? inputWidth : 416, inputHeight > 0 ? inputHeight : 416);
			m_net.setPreferableBackend(DNN_BACKEND_OPENCV);
			m_net.setPreferableTarget(DNN_TARGET_CPU);
			m_outputNames = m_net.getUnconnectedOutLayersNames();
			m_modelReady = true;
			m_detectionStatus = _T("OpenCV CPU 실시간 검출 중");

			printf("\n[OpenCV CPU] DNN network loaded. input: %d x %d\n\n", m_inputSize.width, m_inputSize.height);
			fflush(stdout);

			message = _T("OpenCV CPU 모델 로드 완료. 픽처 컨트롤에서 웹캠을 시작합니다.");
			return true;
		}
		catch (const Exception& error)
		{
			message.Format(_T("OpenCV DNN 모델 로드 실패:\r\n%S"), error.what());
			return false;
		}
	}

	void LoadClassNames(const CString& namesPath)
	{
		m_classNames.clear();
		if (namesPath.IsEmpty() || !FileExists(namesPath))
		{
			return;
		}

		ifstream input(ToNarrowString(namesPath));
		string line;
		while (getline(input, line))
		{
			line = TrimString(line);
			if (!line.empty())
			{
				m_classNames.push_back(line);
			}
		}
	}

	void ParseRows(
		const float* data,
		int rowCount,
		int attributeCount,
		bool transposed,
		const Size& frameSize,
		vector<Rect>& boxes,
		vector<float>& confidences,
		vector<int>& classIds)
	{
		if (attributeCount < 5)
		{
			return;
		}

		int knownClassCount = static_cast<int>(m_classNames.size());
		bool hasObjectness = true;
		if (knownClassCount > 0 && attributeCount == knownClassCount + 4)
		{
			hasObjectness = false;
		}

		int classStart = hasObjectness ? 5 : 4;
		if (attributeCount <= classStart)
		{
			return;
		}

		for (int row = 0; row < rowCount; ++row)
		{
			auto valueAt = [&](int attribute)
			{
				if (transposed)
				{
					return data[attribute * rowCount + row];
				}

				return data[row * attributeCount + attribute];
			};

			float objectness = hasObjectness ? valueAt(4) : 1.0f;
			float bestClassScore = 0.0f;
			int bestClassId = 0;

			for (int attribute = classStart; attribute < attributeCount; ++attribute)
			{
				float classScore = valueAt(attribute);
				if (classScore > bestClassScore)
				{
					bestClassScore = classScore;
					bestClassId = attribute - classStart;
				}
			}
			//confidence 계산
			float confidence = objectness * bestClassScore;
			if (confidence < m_confidenceThreshold)
			{
				continue;
			}

			float centerX = valueAt(0);
			float centerY = valueAt(1);
			float width = valueAt(2);
			float height = valueAt(3);

			bool normalized = centerX <= 2.0f && centerY <= 2.0f && width <= 2.0f && height <= 2.0f;
			float scaleX = normalized ? static_cast<float>(frameSize.width) : frameSize.width / static_cast<float>(m_inputSize.width);
			float scaleY = normalized ? static_cast<float>(frameSize.height) : frameSize.height / static_cast<float>(m_inputSize.height);

			int left = static_cast<int>((centerX - width * 0.5f) * scaleX);
			int top = static_cast<int>((centerY - height * 0.5f) * scaleY);
			int boxWidth = static_cast<int>(width * scaleX);
			int boxHeight = static_cast<int>(height * scaleY);

			left = ClampValue(left, 0, frameSize.width - 1);
			top = ClampValue(top, 0, frameSize.height - 1);
			boxWidth = ClampValue(boxWidth, 1, frameSize.width - left);
			boxHeight = ClampValue(boxHeight, 1, frameSize.height - top);

			boxes.push_back(Rect(left, top, boxWidth, boxHeight));
			confidences.push_back(confidence);
			classIds.push_back(bestClassId);
		}
	}

	vector<CYoloDetection> GetDetections(const vector<Mat>& outputs, const Size& frameSize)
	{
		vector<Rect> boxes;
		vector<float> confidences;
		vector<int> classIds;

		for (const Mat& output : outputs)
		{
			if (output.empty())
			{
				continue;
			}

			const float* data = reinterpret_cast<const float*>(output.data);

			if (output.dims == 2)
			{
				ParseRows(data, output.rows, output.cols, false, frameSize, boxes, confidences, classIds);
			}
			else if (output.dims == 3)
			{
				int dim1 = output.size[1];
				int dim2 = output.size[2];

				// ONNX YOLO 계열은 [1, box, attr] 또는 [1, attr, box] 형태가 모두 가능합니다.
				if (dim1 > dim2)
				{
					ParseRows(data, dim1, dim2, false, frameSize, boxes, confidences, classIds);
				}
				else
				{
					ParseRows(data, dim2, dim1, true, frameSize, boxes, confidences, classIds);
				}
			}
		}

		vector<int> pickedIndices;
		// DNN 모드 NMS 처리
		NMSBoxes(boxes, confidences, m_confidenceThreshold, m_nmsThreshold, pickedIndices);

		vector<CYoloDetection> detections;
		for (int pickedIndex : pickedIndices)
		{
			CYoloDetection detection;
			detection.box = boxes[pickedIndex];
			detection.classId = classIds[pickedIndex];
			detection.confidence = confidences[pickedIndex];
			detections.push_back(detection);
		}

		return detections;
	}

	int GetDarknetClassCount() const
	{
		int classCount = static_cast<int>(m_classNames.size());
		if (m_darknetNet != nullptr && m_darknetNet->n > 0)
		{
			int darknetClasses = m_darknetNet->layers[m_darknetNet->n - 1].classes;
			if (darknetClasses > 0)
			{
				classCount = darknetClasses;
			}
		}

		return classCount > 0 ? classCount : 1;
	}

	string GetClassName(int classId) const
	{
		if (classId >= 0 && classId < static_cast<int>(m_classNames.size()))
		{
			return m_classNames[classId];
		}

		ostringstream classStream;
		classStream << "class " << classId;
		return classStream.str();
	}

	vector<CYoloDetection> BuildDetectionsFromDarknet(detection* darknetDetections, int detectionCount, const Size& frameSize)
	{
		vector<CYoloDetection> detections;
		int classCount = GetDarknetClassCount();

		for (int index = 0; index < detectionCount; ++index)
		{
			detection& darknetDetection = darknetDetections[index];
			if (darknetDetection.prob == nullptr)
			{
				continue;
			}

			int detectionClassCount = darknetDetection.classes > 0 ? darknetDetection.classes : classCount;
			float bestConfidence = 0.0f;
			int bestClassId = -1;
			for (int classId = 0; classId < detectionClassCount; ++classId)
			{
				if (darknetDetection.prob[classId] > bestConfidence)
				{
					bestConfidence = darknetDetection.prob[classId];
					bestClassId = classId;
				}
			}

			if (bestClassId < 0 || bestConfidence < m_confidenceThreshold)
			{
				continue;
			}

			box darknetBox = darknetDetection.bbox;
			bool normalized = darknetBox.x <= 2.0f && darknetBox.y <= 2.0f
				&& darknetBox.w <= 2.0f && darknetBox.h <= 2.0f;

			float centerX = normalized ? darknetBox.x * frameSize.width : darknetBox.x;
			float centerY = normalized ? darknetBox.y * frameSize.height : darknetBox.y;
			float width = normalized ? darknetBox.w * frameSize.width : darknetBox.w;
			float height = normalized ? darknetBox.h * frameSize.height : darknetBox.h;

			int left = static_cast<int>(centerX - width * 0.5f);
			int top = static_cast<int>(centerY - height * 0.5f);
			int boxWidth = static_cast<int>(width);
			int boxHeight = static_cast<int>(height);

			left = ClampValue(left, 0, frameSize.width - 1);
			top = ClampValue(top, 0, frameSize.height - 1);
			boxWidth = ClampValue(boxWidth, 1, frameSize.width - left);
			boxHeight = ClampValue(boxHeight, 1, frameSize.height - top);

			CYoloDetection detectionResult;
			detectionResult.box = Rect(left, top, boxWidth, boxHeight);
			detectionResult.classId = bestClassId;
			detectionResult.confidence = bestConfidence;
			detections.push_back(detectionResult);
		}

		return detections;
	}

	void DrawDetectionBoxes(Mat& frame, const vector<CYoloDetection>& detections)
	{
		for (const CYoloDetection& detection : detections)
		{
			Scalar color = GetBoxColor(detection.classId);
			rectangle(frame, detection.box, color, 2);

			string className = GetClassName(detection.classId);

			ostringstream labelStream;
			labelStream << className << " " << static_cast<int>(detection.confidence * 100.0f + 0.5f) << "%";
			string label = labelStream.str();

			int baseline = 0;
			Size labelSize = getTextSize(label, FONT_HERSHEY_SIMPLEX, 0.5, 1, &baseline);
			int labelTop = detection.box.y - labelSize.height - baseline - 4;
			if (labelTop < 0)
			{
				labelTop = detection.box.y + 2;
			}

			Rect labelBackground(
				detection.box.x,
				labelTop,
				labelSize.width + 6,
				labelSize.height + baseline + 6);
			rectangle(frame, labelBackground, color, FILLED);
			putText(
				frame,
				label,
				Point(detection.box.x + 3, labelTop + labelSize.height + 2),
				FONT_HERSHEY_SIMPLEX,
				0.5,
				Scalar(20, 20, 20),
				1,
				LINE_AA);
		}
	}

	void PrintConsoleLog(const vector<CYoloDetection>& detections)
	{
		ULONGLONG nowTick = GetTickCount64();
		double currentFps = 0.0;
		if (m_lastFrameTick != 0 && nowTick > m_lastFrameTick)
		{
			currentFps = 1000.0 / static_cast<double>(nowTick - m_lastFrameTick);
			++m_totalFrameCount;
			m_averageFps += (currentFps - m_averageFps) / static_cast<double>(m_totalFrameCount);
		}
		m_lastFrameTick = nowTick;
		m_lastObjectCount = static_cast<int>(detections.size());

		string modeName = GetModeLabelA();
		printf("[%s] FPS:%.1f\t\t AVG_FPS:%.1f\n", modeName.c_str(), currentFps, m_averageFps);
		printf("[%s] Objects:\n", modeName.c_str());
		for (const CYoloDetection& detection : detections)
		{
			string className = GetClassName(detection.classId);
			int percent = static_cast<int>(detection.confidence * 100.0f + 0.5f);
			printf("[%s] %s: %d%%\n", modeName.c_str(), className.c_str(), percent);
		}
		printf("\n");
		fflush(stdout);
	}

	void FreeDarknetNetwork()
	{
		if (m_darknetNet != nullptr)
		{
			free_network(*m_darknetNet);
			free(m_darknetNet);
			m_darknetNet = nullptr;
		}
	}

	void DrawOpenCvDnnDetections(Mat& frame)
	{
		if (m_net.empty())
		{
			return;
		}
		// 픽셀값 정규화 / 416x416변환 / BGR->RGB 변환 / DNN 입력 텐서 생성
		Mat blob = blobFromImage(frame, 1.0 / 255.0, m_inputSize, Scalar(), true, false);
		m_net.setInput(blob);

		vector<Mat> outputs;
		m_net.forward(outputs, m_outputNames);

		vector<CYoloDetection> detections = GetDetections(outputs, frame.size());
		DrawDetectionBoxes(frame, detections);
		PrintConsoleLog(detections);
	}

	void DrawDetections(Mat& frame)
	{
		if (m_mode == EYoloMode::OpenCvCpu)
		{
			DrawOpenCvDnnDetections(frame);
			return;
		}

		if (m_darknetNet == nullptr)
		{
			return;
		}

		Mat rgbFrame;
		cvtColor(frame, rgbFrame, COLOR_BGR2RGB);

		// Darknet은 RGB image 구조체를 입력으로 받으므로 OpenCV Mat을 Darknet image로 변환
		image darknetImage = mat_to_image_cv(reinterpret_cast<mat_cv*>(&rgbFrame));
		// 신경망 forward - convolution, batch... 3개 yolo layer 출력
		network_predict_image_letterbox(m_darknetNet, darknetImage);

		int detectionCount = 0;
		// 임계값보다 낮은 확률의 박스는 버려짐
		detection* darknetDetections = get_network_boxes(
			m_darknetNet,
			frame.cols,
			frame.rows,
			m_confidenceThreshold,
			0.5f,
			nullptr,
			1,
			&detectionCount,
			1);

		int classCount = GetDarknetClassCount();
		if (darknetDetections != nullptr && detectionCount > 0 && darknetDetections[0].classes > 0)
		{
			classCount = darknetDetections[0].classes;
		}

		if (darknetDetections != nullptr && detectionCount > 0 && m_nmsThreshold > 0.0f)
		{
			//nms 임계값 = 0.45 / 중복 박스 제거
			do_nms_sort(darknetDetections, detectionCount, classCount, m_nmsThreshold);
		}

		vector<CYoloDetection> detections;
		if (darknetDetections != nullptr)
		{
			detections = BuildDetectionsFromDarknet(darknetDetections, detectionCount, frame.size());
		}

		DrawDetectionBoxes(frame, detections);
		PrintConsoleLog(detections);

		if (darknetDetections != nullptr)
		{
			free_detections(darknetDetections, detectionCount);
		}
		free_image(darknetImage);
	}

	Net m_net;
	VideoCapture m_camera;
	vector<string> m_classNames;
	vector<string> m_outputNames;
	bool m_modelReady;
	network* m_darknetNet;
	EYoloMode m_mode;
	Size m_inputSize;
	float m_confidenceThreshold;
	float m_nmsThreshold;
	double m_averageFps;
	int m_totalFrameCount;
	ULONGLONG m_lastFrameTick;
	int m_lastObjectCount;
	CString m_detectionStatus;
};
#else
class CYoloRuntime
{
public:
	bool Configure(CString, CString, CString, int, int, float, float, EYoloMode, CString& message)
	{
		message = BuildInstallMessage();
		return false;
	}

	bool OpenCamera(int, CString& message)
	{
		message = BuildInstallMessage();
		return false;
	}

	void Release()
	{
	}

	double GetAverageFps() const
	{
		return 0.0;
	}

	EYoloMode GetMode() const
	{
		return EYoloMode::DarknetGpu;
	}
};
#endif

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


// CYoloDlg 대화 상자

CYoloDlg::CYoloDlg(CWnd* pParent /*=nullptr*/)
	: CDialogEx(IDD_YOLO_DIALOG, pParent),
	m_pRuntime(nullptr),
	m_isRunning(false),
	m_lastFpsTick(0),
	m_frameCount(0),
	m_lastFps(0.0),
	m_darknetCpuAverageFps(-1.0),
	m_openCvCpuAverageFps(-1.0),
	m_darknetGpuAverageFps(-1.0)
{
	m_hIcon = AfxGetApp()->LoadIcon(IDR_MAINFRAME);
}

void CYoloDlg::DoDataExchange(CDataExchange* pDX)
{
	CDialogEx::DoDataExchange(pDX);
	DDX_Control(pDX, IDC_VIDEO_VIEW, m_videoView);
	DDX_Control(pDX, IDC_CPU_INFO_TEXT, m_cpuInfoText);
	DDX_Control(pDX, IDC_GPU_INFO_TEXT, m_gpuInfoText);
	DDX_Control(pDX, IDC_FPS_DARKNET_CPU_TEXT, m_darknetCpuFpsText);
	DDX_Control(pDX, IDC_FPS_OPENCV_CPU_TEXT, m_openCvCpuFpsText);
	DDX_Control(pDX, IDC_FPS_DARKNET_GPU_TEXT, m_darknetGpuFpsText);
}

BEGIN_MESSAGE_MAP(CYoloDlg, CDialogEx)
	ON_WM_SYSCOMMAND()
	ON_WM_PAINT()
	ON_WM_QUERYDRAGICON()
	ON_WM_DESTROY()
	ON_WM_TIMER()
	ON_BN_CLICKED(IDC_BUTTON_START, &CYoloDlg::OnBnClickedButtonStart)
	ON_BN_CLICKED(IDC_BUTTON_STOP, &CYoloDlg::OnBnClickedButtonStop)
END_MESSAGE_MAP()


// CYoloDlg 메시지 처리기

BOOL CYoloDlg::OnInitDialog()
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

	// 이 대화 상자의 아이콘을 설정합니다. 응용 프로그램의 주 창이 대화 상자가 아닐 경우에는
	// 프레임워크가 이 작업을 자동으로 수행합니다.
	SetIcon(m_hIcon, TRUE);			// 큰 아이콘을 설정합니다.
	SetIcon(m_hIcon, FALSE);		// 작은 아이콘을 설정합니다.

	InitializeSystemInfoText();
	RefreshFpsInfoText();
	CheckRadioButton(IDC_RADIO_DARKNET_CPU, IDC_RADIO_DARKNET_GPU, IDC_RADIO_DARKNET_GPU);
	SetStatusText(_T("실행 모드를 선택한 뒤 시작을 누르세요. 기본값은 Darknet GPU입니다."));

	return TRUE;  // 포커스를 컨트롤에 설정하지 않으면 TRUE를 반환합니다.
}

void CYoloDlg::OnSysCommand(UINT nID, LPARAM lParam)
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
// 아래 코드가 필요합니다. 문서/뷰 모델을 사용하는 MFC 애플리케이션의 경우에는
// 프레임워크에서 이 작업을 자동으로 수행합니다.

void CYoloDlg::OnPaint()
{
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
		CDialogEx::OnPaint();
	}
}

// 사용자가 최소화된 창을 끄는 동안에 커서가 표시되도록 시스템에서
// 이 함수를 호출합니다.
HCURSOR CYoloDlg::OnQueryDragIcon()
{
	return static_cast<HCURSOR>(m_hIcon);
}

void CYoloDlg::OnDestroy()
{
	StopCamera();
	CDialogEx::OnDestroy();
}

void CYoloDlg::OnTimer(UINT_PTR nIDEvent)
{
	if (nIDEvent != TIMER_CAMERA)
	{
		CDialogEx::OnTimer(nIDEvent);
		return;
	}

	if (!m_isRunning || m_pRuntime == nullptr)
	{
		return;
	}

#if HAS_OPENCV
	Mat frame;
	CString stateMessage;
	if (!m_pRuntime->ReadAndDetect(frame, stateMessage))
	{
		SetStatusText(stateMessage);
		StopCamera();
		return;
	}

	DrawMatToControl(m_videoView, frame);

	++m_frameCount;
	ULONGLONG nowTick = GetTickCount64();
	if (nowTick - m_lastFpsTick >= 500)
	{
		m_lastFps = m_frameCount * 1000.0 / static_cast<double>(nowTick - m_lastFpsTick);
		m_frameCount = 0;
		m_lastFpsTick = nowTick;

		UpdateSavedAverageFps(m_pRuntime->GetMode(), m_pRuntime->GetAverageFps());
		CString currentMessage;
		currentMessage.Format(
			_T("%s / 화면 FPS: %.1f / AVG_FPS: %.1f"),
			stateMessage.GetString(),
			m_lastFps,
			m_pRuntime->GetAverageFps());
		SetStatusText(currentMessage);
	}
#else
	SetStatusText(BuildInstallMessage());
	StopCamera();
#endif
}

void CYoloDlg::OnBnClickedButtonStart()
{
#if HAS_OPENCV
	// 화면 입력란을 없애고, 프로젝트 폴더의 기본 학습 파일을 고정으로 사용합니다.
	int cameraIndex = 0;
	int inputWidth = 416;
	int inputHeight = 416;
	float confidence = 0.25f;
	float nms = 0.45f;
	CString modelPath = _T("kdg\\backup\\yolo-obj_final.weights");
	CString cfgPath = _T("kdg\\cfg\\yolo-obj.cfg");
	CString namesPath = _T("kdg\\data\\obj.names");
	EYoloMode selectedMode = GetSelectedMode();

	StopCamera();

	CString projectRoot = FindProjectRootDirectory();
	SetCurrentDirectory(projectRoot);
	EnsureConsoleWindow();

	m_pRuntime = new CYoloRuntime();
	CString message;
	if (!m_pRuntime->Configure(modelPath, cfgPath, namesPath, inputWidth, inputHeight, confidence, nms, selectedMode, message))
	{
		SetStatusText(message);
		m_pRuntime->Release();
		delete m_pRuntime;
		m_pRuntime = nullptr;
		return;
	}

	if (!m_pRuntime->OpenCamera(cameraIndex, message))
	{
		SetStatusText(message);
		m_pRuntime->Release();
		delete m_pRuntime;
		m_pRuntime = nullptr;
		return;
	}

	m_isRunning = true;
	m_frameCount = 0;
	m_lastFps = 0.0;
	m_lastFpsTick = GetTickCount64();
	GetDlgItem(IDC_BUTTON_START)->EnableWindow(FALSE);
	GetDlgItem(IDC_RADIO_DARKNET_CPU)->EnableWindow(FALSE);
	GetDlgItem(IDC_RADIO_OPENCV_CPU)->EnableWindow(FALSE);
	GetDlgItem(IDC_RADIO_DARKNET_GPU)->EnableWindow(FALSE);
	SetTimer(TIMER_CAMERA, TIMER_INTERVAL_MS, nullptr);
	SetStatusText(message);
#else
	SetStatusText(BuildInstallMessage());
#endif
}

void CYoloDlg::OnBnClickedButtonStop()
{
	StopCamera();
	SetStatusText(_T("정지되었습니다."));
}

void CYoloDlg::StopCamera()
{
	if (m_isRunning)
	{
		KillTimer(TIMER_CAMERA);
	}

	m_isRunning = false;

	if (m_pRuntime != nullptr)
	{
		m_pRuntime->Release();
		delete m_pRuntime;
		m_pRuntime = nullptr;
	}

	if (GetSafeHwnd() != nullptr)
	{
		GetDlgItem(IDC_BUTTON_START)->EnableWindow(TRUE);
		GetDlgItem(IDC_RADIO_DARKNET_CPU)->EnableWindow(TRUE);
		GetDlgItem(IDC_RADIO_OPENCV_CPU)->EnableWindow(TRUE);
		GetDlgItem(IDC_RADIO_DARKNET_GPU)->EnableWindow(TRUE);
	}
}

void CYoloDlg::SetStatusText(const CString& text)
{
	if (text.IsEmpty())
	{
		return;
	}

	CString debugText = text + _T("\r\n");
	OutputDebugString(debugText);

	if (GetConsoleWindow() != nullptr)
	{
#ifdef _UNICODE
		fwprintf(stderr, L"%s\n", text.GetString());
#else
		fprintf(stderr, "%s\n", text.GetString());
#endif
		fflush(stderr);
	}
}

void CYoloDlg::InitializeSystemInfoText()
{
	if (m_cpuInfoText.GetSafeHwnd() != nullptr)
	{
		m_cpuInfoText.SetWindowText(BuildCpuInfoText());
	}

	if (m_gpuInfoText.GetSafeHwnd() != nullptr)
	{
		m_gpuInfoText.SetWindowText(BuildGpuInfoText());
	}
}

EYoloMode CYoloDlg::GetSelectedMode()
{
	int checkedId = GetCheckedRadioButton(IDC_RADIO_DARKNET_CPU, IDC_RADIO_DARKNET_GPU);
	if (checkedId == IDC_RADIO_DARKNET_CPU)
	{
		return EYoloMode::DarknetCpu;
	}
	if (checkedId == IDC_RADIO_OPENCV_CPU)
	{
		return EYoloMode::OpenCvCpu;
	}

	return EYoloMode::DarknetGpu;
}

void CYoloDlg::UpdateSavedAverageFps(EYoloMode mode, double averageFps)
{
	if (averageFps <= 0.0)
	{
		return;
	}

	switch (mode)
	{
	case EYoloMode::DarknetCpu:
		m_darknetCpuAverageFps = averageFps;
		break;
	case EYoloMode::OpenCvCpu:
		m_openCvCpuAverageFps = averageFps;
		break;
	case EYoloMode::DarknetGpu:
	default:
		m_darknetGpuAverageFps = averageFps;
		break;
	}

	RefreshFpsInfoText();
}

void CYoloDlg::RefreshFpsInfoText()
{
	if (m_darknetCpuFpsText.GetSafeHwnd() != nullptr)
	{
		m_darknetCpuFpsText.SetWindowText(FormatFpsText(_T("Darknet CPU"), m_darknetCpuAverageFps));
	}

	if (m_openCvCpuFpsText.GetSafeHwnd() != nullptr)
	{
		m_openCvCpuFpsText.SetWindowText(FormatFpsText(_T("OpenCV DNN CPU"), m_openCvCpuAverageFps));
	}

	if (m_darknetGpuFpsText.GetSafeHwnd() != nullptr)
	{
		m_darknetGpuFpsText.SetWindowText(FormatFpsText(_T("Darknet GPU"), m_darknetGpuAverageFps));
	}
}

CString CYoloDlg::FormatFpsText(LPCTSTR label, double averageFps) const
{
	CString text;
	if (averageFps > 0.0)
	{
		text.Format(_T("%s FPS: %.1f"), label, averageFps);
	}
	else
	{
		text.Format(_T("%s FPS:"), label);
	}

	return text;
}

CString CYoloDlg::GetModeLabel(EYoloMode mode) const
{
	switch (mode)
	{
	case EYoloMode::DarknetCpu:
		return _T("Darknet CPU");
	case EYoloMode::OpenCvCpu:
		return _T("OpenCV CPU");
	case EYoloMode::DarknetGpu:
	default:
		return _T("Darknet GPU");
	}
}
