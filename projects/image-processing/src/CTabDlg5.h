#pragma once
#include "resource.h"
#include "afxdialogex.h"
#include <opencv2/opencv.hpp>

using namespace cv;
using namespace std;

class CTabDlg5 : public CDialogEx
{
    DECLARE_DYNAMIC(CTabDlg5)
public:
    CTabDlg5(CWnd* pParent = nullptr);
    virtual ~CTabDlg5();

    enum { IDD = IDD_DIALOG5 };

protected:
    virtual void DoDataExchange(CDataExchange* pDX);
    virtual BOOL OnInitDialog();
    afx_msg void OnTimer(UINT_PTR id);
    afx_msg void OnHScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar);
    afx_msg void OnBnClickedBtnStart();
    afx_msg void OnBnClickedBtnStop();
    afx_msg void OnBnClickedBtnPerspective();
    afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
    DECLARE_MESSAGE_MAP()

private:
    CStatic m_pic5;
    CStatic m_picDst;

    CSliderCtrl m_sldRot, m_sldTx, m_sldTy, m_sldZoom;

    VideoCapture m_cap;
    Mat m_frameBGR;
    Mat m_affineView;
    Mat m_show;
    Mat m_dstView;

    double m_deg = 0.0, m_tx = 0.0, m_ty = 0.0, m_zoom = 1.0;
    std::vector<Point2f> m_pts;


private:
    void Cam(CStatic& ctrl, const Mat& bgr);
    void MakeAffine(const Mat& src, Mat& dst);
    Point2f ControlToImage(const CStatic& ctrl, const Mat& img, CPoint ptCtrl);
    void DrawPointsPreview(const Mat& src, Mat& out);
public:
    afx_msg void OnBnClickedBtnStart6();
};
