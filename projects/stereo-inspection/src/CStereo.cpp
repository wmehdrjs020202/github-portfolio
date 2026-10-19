#include "pch.h"
#include "CStereo.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace cv;
using namespace std;
using namespace Pylon;
using namespace GenApi;

namespace
{
    constexpr wchar_t kCalibrationFileName[] = L"basler_stereo_calibration.yml";
    constexpr unsigned int kGrabTimeoutMs = 1000;
    constexpr double kMinimumUsableBrightness = 3.0;
    constexpr double kMinimumValidMapRatio = 0.35;

    bool ReadBinaryFileWidePath(const CString& filePath, vector<uchar>& bytes)
    {
        bytes.clear();

        FILE* file = nullptr;
        if (_wfopen_s(&file, filePath.GetString(), L"rb") != 0 || file == nullptr)
        {
            return false;
        }

        if (_fseeki64(file, 0, SEEK_END) != 0)
        {
            fclose(file);
            return false;
        }

        const __int64 fileSize = _ftelli64(file);
        if (fileSize <= 0)
        {
            fclose(file);
            return false;
        }

        if (_fseeki64(file, 0, SEEK_SET) != 0)
        {
            fclose(file);
            return false;
        }

        bytes.resize(static_cast<size_t>(fileSize));
        const size_t readCount = fread(bytes.data(), 1, bytes.size(), file);
        fclose(file);
        return readCount == bytes.size();
    }

    Mat ImreadWidePath(const CString& filePath, int flags)
    {
        vector<uchar> bytes;
        if (!ReadBinaryFileWidePath(filePath, bytes))
        {
            return Mat();
        }

        return imdecode(bytes, flags);
    }
}

CStereo::CStereo()
    : m_pylonInitialized(false),
      m_hasCalibration(false),
      m_hasRectification(false),
      m_leftIndex(0),
      m_rightIndex(1),
      m_width(0),
      m_height(0),
      m_fps(0)
{
    
    m_formatConverter.OutputPixelFormat = PixelType_Mono8;
    m_formatConverter.OutputBitAlignment = OutputBitAlignment_MsbAligned;
}

CStereo::~CStereo()
{
    Release();
}

bool CStereo::EnsurePylonInitialized()
{
    if (m_pylonInitialized)
    {
        return true;
    }

    try
    {
        PylonInitialize();
        m_pylonInitialized = true;
        return true;
    }
    catch (const GenericException&)
    {
        m_pylonInitialized = false;
        return false;
    }
}

bool CStereo::ConfigureBaslerCamera(CInstantCamera& camera, int width, int height, int fps, int& actualWidth, int& actualHeight)
{
    INodeMap& nodeMap = camera.GetNodeMap();

    
    CEnumParameter acquisitionMode(nodeMap, "AcquisitionMode");
    if (acquisitionMode.CanSetValue("Continuous"))
    {
        acquisitionMode.SetValue("Continuous");
    }

    CEnumParameter triggerMode(nodeMap, "TriggerMode");
    triggerMode.TrySetValue("Off");

    
    CEnumParameter exposureAuto(nodeMap, "ExposureAuto");
    if (exposureAuto.CanSetValue("Continuous"))
    {
        exposureAuto.SetValue("Continuous");
    }
    else
    {
        exposureAuto.TrySetValue("Once");
    }

    CEnumParameter gainAuto(nodeMap, "GainAuto");
    if (gainAuto.CanSetValue("Continuous"))
    {
        gainAuto.SetValue("Continuous");
    }
    else
    {
        gainAuto.TrySetValue("Once");
    }

    
    CIntegerParameter offsetX(nodeMap, "OffsetX");
    CIntegerParameter offsetY(nodeMap, "OffsetY");
    offsetX.TrySetToMinimum();
    offsetY.TrySetToMinimum();

    CIntegerParameter widthNode(nodeMap, "Width");
    CIntegerParameter heightNode(nodeMap, "Height");
    widthNode.SetValue(width, IntegerValueCorrection_Nearest);
    heightNode.SetValue(height, IntegerValueCorrection_Nearest);
    actualWidth = static_cast<int>(widthNode.GetValue());
    actualHeight = static_cast<int>(heightNode.GetValue());

    CEnumParameter pixelFormat(nodeMap, "PixelFormat");
    if (pixelFormat.CanSetValue("Mono8"))
    {
        pixelFormat.SetValue("Mono8");
    }

    
    CBooleanParameter frameRateEnable(nodeMap, "AcquisitionFrameRateEnable");
    frameRateEnable.TrySetValue(true);

    CFloatParameter frameRate(nodeMap, "AcquisitionFrameRate");
    if (!frameRate.TrySetValue(static_cast<double>(fps)))
    {
        CFloatParameter legacyFrameRate(nodeMap, "AcquisitionFrameRateAbs");
        legacyFrameRate.TrySetValue(static_cast<double>(fps));
    }

    return actualWidth == width && actualHeight == height;
}

bool CStereo::Open(int camIndex, int width, int height, int fps)
{
    return OpenDual(camIndex, camIndex + 1, width, height, fps);
}

bool CStereo::OpenDual(int leftIdx, int rightIdx, int width, int height, int fps)
{
    Release();

    if (leftIdx < 0 || rightIdx < 0 || leftIdx == rightIdx || width <= 0 || height <= 0 || fps <= 0)
    {
        return false;
    }

    if (!EnsurePylonInitialized())
    {
        return false;
    }

    try
    {
        CTlFactory& tlFactory = CTlFactory::GetInstance();
        DeviceInfoList_t devices;
        const size_t deviceCount = tlFactory.EnumerateDevices(devices);
        const int maxIndex = max(leftIdx, rightIdx);
        if (deviceCount <= static_cast<size_t>(maxIndex))
        {
            Release();
            return false;
        }

        m_cameras.Initialize(2);
        m_cameras[0].Attach(tlFactory.CreateDevice(devices[static_cast<size_t>(leftIdx)]));
        m_cameras[1].Attach(tlFactory.CreateDevice(devices[static_cast<size_t>(rightIdx)]));

        int leftWidth = 0;
        int leftHeight = 0;
        int rightWidth = 0;
        int rightHeight = 0;

        m_cameras[0].Open();
        if (!ConfigureBaslerCamera(m_cameras[0], width, height, fps, leftWidth, leftHeight))
        {
            Release();
            return false;
        }

        m_cameras[1].Open();
        if (!ConfigureBaslerCamera(m_cameras[1], width, height, fps, rightWidth, rightHeight))
        {
            Release();
            return false;
        }

        if (leftWidth != rightWidth || leftHeight != rightHeight)
        {
            Release();
            return false;
        }

        m_leftIndex = leftIdx;
        m_rightIndex = rightIdx;
        m_width = leftWidth;
        m_height = leftHeight;
        m_fps = fps;

        LoadCalibration(m_width, m_height);

        
        m_cameras.StartGrabbing(GrabStrategy_LatestImageOnly, GrabLoop_ProvidedByUser);
        return true;
    }
    catch (const GenericException&)
    {
        Release();
        return false;
    }
}

bool CStereo::FindCalibrationFile(CString& calibrationPath) const
{
    vector<CString> candidates;
    candidates.emplace_back(kCalibrationFileName);
    candidates.emplace_back(CString(L".\\") + kCalibrationFileName);
    candidates.emplace_back(CString(L"..\\") + kCalibrationFileName);
    candidates.emplace_back(CString(L"..\\..\\") + kCalibrationFileName);

    wchar_t modulePath[MAX_PATH] = {};
    if (::GetModuleFileNameW(nullptr, modulePath, MAX_PATH) > 0)
    {
        CString path(modulePath);
        const int slash = path.ReverseFind(L'\\');
        if (slash >= 0)
        {
            path = path.Left(slash);
            candidates.emplace_back(path + L"\\" + kCalibrationFileName);

            const int parentSlash = path.ReverseFind(L'\\');
            if (parentSlash >= 0)
            {
                CString parent = path.Left(parentSlash);
                candidates.emplace_back(parent + L"\\" + kCalibrationFileName);

                const int grandParentSlash = parent.ReverseFind(L'\\');
                if (grandParentSlash >= 0)
                {
                    CString grandParent = parent.Left(grandParentSlash);
                    candidates.emplace_back(grandParent + L"\\" + kCalibrationFileName);
                }
            }
        }
    }

    for (const CString& candidate : candidates)
    {
        const DWORD attributes = ::GetFileAttributesW(candidate);
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
        {
            calibrationPath = candidate;
            return true;
        }
    }

    calibrationPath.Empty();
    return false;
}

bool CStereo::LoadCalibration(int width, int height)
{
    ResetCalibration();

    CString calibrationPath;
    if (!FindCalibrationFile(calibrationPath))
    {
        return false;
    }

    const string calibrationPathUtf8 = CT2A(calibrationPath, CP_UTF8);
    FileStorage fs(String(calibrationPathUtf8), FileStorage::READ);
    if (!fs.isOpened())
    {
        return false;
    }

    fs["left_camera_matrix"] >> m_leftCameraMatrix;
    fs["right_camera_matrix"] >> m_rightCameraMatrix;
    fs["left_distortion"] >> m_leftDistortion;
    fs["right_distortion"] >> m_rightDistortion;
    fs["rotation"] >> m_rotation;
    fs["translation"] >> m_translation;

    if (m_leftCameraMatrix.empty() || m_rightCameraMatrix.empty() ||
        m_leftDistortion.empty() || m_rightDistortion.empty() ||
        m_rotation.empty() || m_translation.empty())
    {
        ResetCalibration();
        return false;
    }

    m_hasCalibration = true;
    if (!RebuildRectificationMaps(m_rotation, m_translation, false))
    {
        ResetCalibration();
        return false;
    }

    return true;
}

bool CStereo::GetCalibrationFilePath(CString& calibrationPath) const
{
    return FindCalibrationFile(calibrationPath);
}

bool CStereo::BuildRectificationMaps(const Mat& rotation, const Mat& translation, Size imageSize,
    Mat& leftMapX, Mat& leftMapY, Mat& rightMapX, Mat& rightMapY) const
{
    if (m_leftCameraMatrix.empty() || m_rightCameraMatrix.empty() ||
        m_leftDistortion.empty() || m_rightDistortion.empty() ||
        rotation.empty() || translation.empty() ||
        imageSize.width <= 0 || imageSize.height <= 0)
    {
        return false;
    }

    Mat rotation64;
    if (rotation.rows == 3 && rotation.cols == 1)
    {
        Mat rotationVector64;
        rotation.convertTo(rotationVector64, CV_64F);
        Rodrigues(rotationVector64, rotation64);
    }
    else
    {
        rotation.convertTo(rotation64, CV_64F);
    }

    Mat translation64;
    translation.reshape(1, 3).convertTo(translation64, CV_64F);

    Mat R1, R2, P1, P2, Q;
    Rect roi1, roi2;
    stereoRectify(
        m_leftCameraMatrix, m_leftDistortion,
        m_rightCameraMatrix, m_rightDistortion,
        imageSize, rotation64, translation64,
        R1, R2, P1, P2, Q,
        CALIB_ZERO_DISPARITY,
        0.0,
        imageSize,
        &roi1, &roi2);

    initUndistortRectifyMap(
        m_leftCameraMatrix, m_leftDistortion, R1, P1,
        imageSize, CV_32FC1, leftMapX, leftMapY);
    initUndistortRectifyMap(
        m_rightCameraMatrix, m_rightDistortion, R2, P2,
        imageSize, CV_32FC1, rightMapX, rightMapY);

    return !leftMapX.empty() && !leftMapY.empty() &&
        !rightMapX.empty() && !rightMapY.empty() &&
        HasUsableRectificationMap(leftMapX, leftMapY, imageSize) &&
        HasUsableRectificationMap(rightMapX, rightMapY, imageSize);
}

bool CStereo::RebuildRectificationMaps(const Mat& rotation, const Mat& translation, bool preserveBaselineLength)
{
    if (!m_hasCalibration || m_leftCameraMatrix.empty() || m_rightCameraMatrix.empty() ||
        m_leftDistortion.empty() || m_rightDistortion.empty() ||
        rotation.empty() || translation.empty() ||
        m_width <= 0 || m_height <= 0)
    {
        return false;
    }

    Mat rotation64;
    if (rotation.rows == 3 && rotation.cols == 1)
    {
        Mat rotationVector64;
        rotation.convertTo(rotationVector64, CV_64F);
        Rodrigues(rotationVector64, rotation64);
    }
    else
    {
        rotation.convertTo(rotation64, CV_64F);
    }

    Mat translation64;
    translation.reshape(1, 3).convertTo(translation64, CV_64F);

    if (preserveBaselineLength && !m_translation.empty())
    {
        const double originalBaseline = norm(m_translation);
        const double candidateBaseline = norm(translation64);
        if (originalBaseline <= 0.0 || candidateBaseline <= 0.0)
        {
            return false;
        }
        translation64 *= originalBaseline / candidateBaseline;
    }

    Mat nextLeftMapX;
    Mat nextLeftMapY;
    Mat nextRightMapX;
    Mat nextRightMapY;
    const Size imageSize(m_width, m_height);
    if (!BuildRectificationMaps(rotation64, translation64, imageSize,
        nextLeftMapX, nextLeftMapY, nextRightMapX, nextRightMapY))
    {
        return false;
    }

    m_rotation = rotation64.clone();
    m_translation = translation64.clone();
    m_leftMapX = nextLeftMapX.clone();
    m_leftMapY = nextLeftMapY.clone();
    m_rightMapX = nextRightMapX.clone();
    m_rightMapY = nextRightMapY.clone();
    m_hasRectification = true;
    return true;
}

void CStereo::ResetCalibration()
{
    m_hasCalibration = false;
    m_hasRectification = false;
    m_leftCameraMatrix.release();
    m_rightCameraMatrix.release();
    m_leftDistortion.release();
    m_rightDistortion.release();
    m_rotation.release();
    m_translation.release();
    m_leftMapX.release();
    m_leftMapY.release();
    m_rightMapX.release();
    m_rightMapY.release();
}

void CStereo::ApplyRectification()
{
    if (!m_hasRectification || m_left.empty() || m_right.empty())
    {
        return;
    }

    Mat rectifiedLeft;
    Mat rectifiedRight;
    remap(m_left, rectifiedLeft, m_leftMapX, m_leftMapY, INTER_LINEAR);
    remap(m_right, rectifiedRight, m_rightMapX, m_rightMapY, INTER_LINEAR);

    if (HasUsableBrightness(m_left) && HasUsableBrightness(m_right) &&
        (!HasUsableBrightness(rectifiedLeft) || !HasUsableBrightness(rectifiedRight)))
    {
        m_hasRectification = false;
        return;
    }

    
    if (!rectifiedLeft.empty())
    {
        m_left = rectifiedLeft;
    }
    if (!rectifiedRight.empty())
    {
        m_right = rectifiedRight;
    }
}

bool CStereo::HasUsableBrightness(const Mat& frame) const
{
    if (frame.empty())
    {
        return false;
    }

    Scalar average = mean(frame);
    return average[0] > kMinimumUsableBrightness;
}

bool CStereo::HasUsableRectificationMap(const Mat& mapX, const Mat& mapY, Size imageSize) const
{
    if (mapX.empty() || mapY.empty() || mapX.size() != imageSize || mapY.size() != imageSize)
    {
        return false;
    }

    int validCount = 0;
    const int totalCount = imageSize.width * imageSize.height;
    for (int y = 0; y < imageSize.height; ++y)
    {
        const float* xRow = mapX.ptr<float>(y);
        const float* yRow = mapY.ptr<float>(y);
        for (int x = 0; x < imageSize.width; ++x)
        {
            if (xRow[x] >= 0.0f && xRow[x] < static_cast<float>(imageSize.width) &&
                yRow[x] >= 0.0f && yRow[x] < static_cast<float>(imageSize.height))
            {
                ++validCount;
            }
        }
    }

    const double validRatio = static_cast<double>(validCount) / static_cast<double>(totalCount);
    return validRatio >= kMinimumValidMapRatio;
}

bool CStereo::ConvertGrabResultToMat(const CGrabResultPtr& grabResult, Mat& frame)
{
    if (!grabResult || !grabResult->GrabSucceeded())
    {
        return false;
    }

    CPylonImage convertedImage;
    const void* imageBuffer = nullptr;
    int imageWidth = 0;
    int imageHeight = 0;

    if (m_formatConverter.ImageHasDestinationFormat(grabResult))
    {
        imageBuffer = grabResult->GetBuffer();
        imageWidth = static_cast<int>(grabResult->GetWidth());
        imageHeight = static_cast<int>(grabResult->GetHeight());
    }
    else
    {
        m_formatConverter.Convert(convertedImage, grabResult);
        imageBuffer = convertedImage.GetBuffer();
        imageWidth = static_cast<int>(convertedImage.GetWidth());
        imageHeight = static_cast<int>(convertedImage.GetHeight());
    }

    if (imageBuffer == nullptr || imageWidth <= 0 || imageHeight <= 0)
    {
        return false;
    }

    Mat monoFrame(imageHeight, imageWidth, CV_8UC1, const_cast<void*>(imageBuffer));
    frame = monoFrame.clone();
    return !frame.empty();
}

bool CStereo::GrabFrame()
{
    if (!IsOpened())
    {
        return false;
    }

    Mat nextLeft;
    Mat nextRight;
    bool hasLeft = false;
    bool hasRight = false;

    try
    {
        CGrabResultPtr grabResult;
        for (int attempt = 0; attempt < 8 && (!hasLeft || !hasRight); ++attempt)
        {
            if (!m_cameras.RetrieveResult(kGrabTimeoutMs, grabResult, TimeoutHandling_Return) || !grabResult)
            {
                continue;
            }

            const intptr_t cameraContext = grabResult->GetCameraContext();
            if (cameraContext == 0)
            {
                hasLeft = ConvertGrabResultToMat(grabResult, nextLeft);
            }
            else if (cameraContext == 1)
            {
                hasRight = ConvertGrabResultToMat(grabResult, nextRight);
            }
        }
    }
    catch (const GenericException&)
    {
        return false;
    }

    if (!hasLeft || !hasRight || nextLeft.size() != nextRight.size())
    {
        return false;
    }

    
    m_rawLeft = nextLeft.clone();
    m_rawRight = nextRight.clone();
    m_left = nextLeft;
    m_right = nextRight;
    ApplyRectification();
    return !m_left.empty() && !m_right.empty();
}

bool CStereo::LoadRawImagePair(const CString& leftPath, const CString& rightPath)
{
    Release();

    Mat nextLeft = ImreadWidePath(leftPath, IMREAD_UNCHANGED);
    Mat nextRight = ImreadWidePath(rightPath, IMREAD_UNCHANGED);
    if (nextLeft.empty() || nextRight.empty() || nextLeft.size() != nextRight.size())
    {
        return false;
    }

    if (nextLeft.channels() != 1)
    {
        cvtColor(nextLeft, nextLeft, COLOR_BGR2GRAY);
    }
    if (nextRight.channels() != 1)
    {
        cvtColor(nextRight, nextRight, COLOR_BGR2GRAY);
    }

    m_width = nextLeft.cols;
    m_height = nextLeft.rows;
    m_fps = 0;
    m_rawLeft = nextLeft.clone();
    m_rawRight = nextRight.clone();
    m_left = nextLeft.clone();
    m_right = nextRight.clone();

    if (!LoadCalibration(m_width, m_height))
    {
        return false;
    }

    ApplyRectification();
    return m_hasRectification && !m_left.empty() && !m_right.empty();
}

bool CStereo::IsOpened() const
{
    return m_pylonInitialized && m_cameras.GetSize() == 2 && m_cameras.IsGrabbing();
}

bool CStereo::IsRectificationReady() const
{
    return m_hasCalibration && m_hasRectification;
}

bool CStereo::GetDepthParameters(double& focalLengthPixels, double& baselineMillimeters) const
{
    focalLengthPixels = 0.0;
    baselineMillimeters = 0.0;

    if (!m_hasCalibration || m_leftCameraMatrix.empty() || m_translation.empty())
    {
        return false;
    }

    focalLengthPixels = m_leftCameraMatrix.at<double>(0, 0);
    baselineMillimeters = norm(m_translation);
    return focalLengthPixels > 0.0 && baselineMillimeters > 0.0;
}

bool CStereo::GetCalibrationParameters(Mat& leftCameraMatrix, Mat& leftDistortion,
    Mat& rightCameraMatrix, Mat& rightDistortion) const
{
    if (!m_hasCalibration || m_leftCameraMatrix.empty() || m_rightCameraMatrix.empty() ||
        m_leftDistortion.empty() || m_rightDistortion.empty())
    {
        return false;
    }

    leftCameraMatrix = m_leftCameraMatrix.clone();
    leftDistortion = m_leftDistortion.clone();
    rightCameraMatrix = m_rightCameraMatrix.clone();
    rightDistortion = m_rightDistortion.clone();
    return true;
}

bool CStereo::GetStereoExtrinsics(Mat& rotation, Mat& translation) const
{
    if (!m_hasCalibration || m_rotation.empty() || m_translation.empty())
    {
        return false;
    }

    rotation = m_rotation.clone();
    translation = m_translation.clone();
    return true;
}

void CStereo::Release()
{
    if (m_cameras.GetSize() > 0)
    {
        try
        {
            if (m_cameras.IsGrabbing())
            {
                m_cameras.StopGrabbing();
            }
            m_cameras.Close();
            m_cameras.DestroyDevice();
            m_cameras.Initialize(0);
        }
        catch (const GenericException&)
        {
            m_cameras.Initialize(0);
        }
    }

    m_left.release();
    m_right.release();
    m_rawLeft.release();
    m_rawRight.release();
    ResetCalibration();

    if (m_pylonInitialized)
    {
        PylonTerminate();
        m_pylonInitialized = false;
    }

    m_leftIndex = 0;
    m_rightIndex = 1;
    m_width = 0;
    m_height = 0;
    m_fps = 0;
}

