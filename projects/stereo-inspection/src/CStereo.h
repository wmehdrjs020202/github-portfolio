#pragma once

#include <opencv2/opencv.hpp>
#include <pylon/PylonIncludes.h>

using namespace cv;
using namespace std;

class CStereo
{
public:
    CStereo();
    ~CStereo();

    bool Open(int camIndex = 0, int width = 1920, int height = 1080, int fps = 30);
    bool OpenDual(int leftIdx = 0, int rightIdx = 1, int width = 1920, int height = 1080, int fps = 30);

    bool GrabFrame();
    bool LoadRawImagePair(const CString& leftPath, const CString& rightPath);
    bool IsOpened() const;
    bool IsRectificationReady() const;
    bool GetDepthParameters(double& focalLengthPixels, double& baselineMillimeters) const;
    bool GetCalibrationParameters(Mat& leftCameraMatrix, Mat& leftDistortion, Mat& rightCameraMatrix, Mat& rightDistortion) const;
    bool GetStereoExtrinsics(Mat& rotation, Mat& translation) const;
    bool GetCalibrationFilePath(CString& calibrationPath) const;
    bool RebuildRectificationMaps(const Mat& rotation, const Mat& translation, bool preserveBaselineLength = true);
    void Release();

    const Mat& Left() const { return m_left; }
    const Mat& Right() const { return m_right; }
    const Mat& RawLeft() const { return m_rawLeft; }
    const Mat& RawRight() const { return m_rawRight; }

private:
    bool EnsurePylonInitialized();
    bool ConfigureBaslerCamera(Pylon::CInstantCamera& camera, int width, int height, int fps, int& actualWidth, int& actualHeight);
    bool ConvertGrabResultToMat(const Pylon::CGrabResultPtr& grabResult, Mat& frame);
    bool HasUsableBrightness(const Mat& frame) const;
    bool HasUsableRectificationMap(const Mat& mapX, const Mat& mapY, Size imageSize) const;
    bool LoadCalibration(int width, int height);
    bool FindCalibrationFile(CString& calibrationPath) const;
    bool BuildRectificationMaps(const Mat& rotation, const Mat& translation, Size imageSize,
        Mat& leftMapX, Mat& leftMapY, Mat& rightMapX, Mat& rightMapY) const;
    void ResetCalibration();
    void ApplyRectification();

    Pylon::CInstantCameraArray m_cameras;
    Pylon::CImageFormatConverter m_formatConverter;
    bool m_pylonInitialized;
    bool m_hasCalibration;
    bool m_hasRectification;
    int m_leftIndex;
    int m_rightIndex;
    int m_width;
    int m_height;
    int m_fps;
    Mat m_rawLeft;
    Mat m_rawRight;
    Mat m_left;
    Mat m_right;
    Mat m_leftCameraMatrix;
    Mat m_rightCameraMatrix;
    Mat m_leftDistortion;
    Mat m_rightDistortion;
    Mat m_rotation;
    Mat m_translation;
    Mat m_leftMapX;
    Mat m_leftMapY;
    Mat m_rightMapX;
    Mat m_rightMapY;
};

