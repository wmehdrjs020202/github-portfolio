#include "pch.h"
#include "BaslerCamera.h"

using namespace Pylon;
using namespace GenApi;
using namespace cv;

BaslerCamera::BaslerCamera()
    : m_ready(false)
{
    m_fc.OutputPixelFormat = PixelType_BGR8packed;
}

BaslerCamera::~BaslerCamera()
{
    Stop();
}

bool BaslerCamera::Initialize()
{
    try
    {
        CTlFactory& tlFactory = CTlFactory::GetInstance();
        DeviceInfoList_t devs;
        if (tlFactory.EnumerateDevices(devs) == 0)
            return false;

        m_cam.Attach(tlFactory.CreateDevice(devs[0]));
        m_cam.Open();

        INodeMap& nodemap = m_cam.GetNodeMap();

        CEnumerationPtr trig(nodemap.GetNode("TriggerMode"));
        if (IsWritable(trig)) trig->FromString("Off");

        CEnumerationPtr acqMode(nodemap.GetNode("AcquisitionMode"));
        if (IsWritable(acqMode)) acqMode->FromString("Continuous");

        CEnumerationPtr pix(nodemap.GetNode("PixelFormat"));
        if (IsWritable(pix))
        {
            try {
                pix->FromString("BayerBG8");
            }
            catch (...) {
                
            }
        }


        m_cam.StartGrabbing(GrabStrategy_LatestImageOnly,
            GrabLoop_ProvidedByUser);

        m_ready = true;
        return true;
    }
    catch (GenICam::GenericException&)
    {
        m_ready = false;
        return false;
    }
}

cv::Mat BaslerCamera::Capture()
{
    if (!m_ready || !m_cam.IsGrabbing())
        return cv::Mat();

    CGrabResultPtr grab;
    try
    {
        if (!m_cam.RetrieveResult(30, grab, TimeoutHandling_Return))
            return cv::Mat();
    }
    catch (...)
    {
        return cv::Mat();
    }

    if (!grab || !grab->GrabSucceeded())
        return cv::Mat();

    m_fc.Convert(m_img, grab);

    Mat img(grab->GetHeight(),
        grab->GetWidth(),
        CV_8UC3,
        (uint8_t*)m_img.GetBuffer());

    return img.clone(); 
}

void BaslerCamera::Stop()
{
    m_ready = false;
    try
    {
        if (m_cam.IsGrabbing())
            m_cam.StopGrabbing();
        if (m_cam.IsOpen())
            m_cam.Close();
    }
    catch (...) {}
}
