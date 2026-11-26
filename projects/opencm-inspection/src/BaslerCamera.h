#pragma once

#include <pylon/PylonIncludes.h>
#include <opencv2/opencv.hpp>

using namespace Pylon;


class BaslerCamera
{
public:
    BaslerCamera();
    ~BaslerCamera();

    bool Initialize();  
    cv::Mat Capture();  
    void Stop();     

private:
    Pylon::CInstantCamera      m_cam;
    Pylon::CImageFormatConverter m_fc;
    Pylon::CPylonImage         m_img;
    bool                       m_ready;
};
