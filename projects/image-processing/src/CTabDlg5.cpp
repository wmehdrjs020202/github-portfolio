#include "pch.h"
#include "resource.h"
#include "afxdialogex.h"
#include "CTabDlg5.h"

using namespace cv;
using namespace std;

IMPLEMENT_DYNAMIC(CTabDlg5, CDialogEx)

CTabDlg5::CTabDlg5(CWnd* pParent)
    : CDialogEx(CTabDlg5::IDD, pParent)
{
}

CTabDlg5::~CTabDlg5() {}

void CTabDlg5::DoDataExchange(CDataExchange* pDX)
{
    CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_PIC5, m_pic5);
    DDX_Control(pDX, IDC_PIC51, m_picDst);
    DDX_Control(pDX, IDC_SLD_ROT5, m_sldRot);
    DDX_Control(pDX, IDC_SLD_TX5, m_sldTx);
    DDX_Control(pDX, IDC_SLD_TY5, m_sldTy);
    DDX_Control(pDX, IDC_SLD_ZOOM5, m_sldZoom);
}

BEGIN_MESSAGE_MAP(CTabDlg5, CDialogEx)
    ON_WM_TIMER()
    ON_WM_LBUTTONDOWN()
    ON_WM_HSCROLL()
    ON_BN_CLICKED(IDC_BTN_START5, &CTabDlg5::OnBnClickedBtnStart)
    ON_BN_CLICKED(IDC_BTN_STOP5, &CTabDlg5::OnBnClickedBtnStop)
    ON_BN_CLICKED(IDC_BTN_PERSPECT5, &CTabDlg5::OnBnClickedBtnPerspective)
    ON_BN_CLICKED(IDC_BTN_START6, &CTabDlg5::OnBnClickedBtnStart6)
END_MESSAGE_MAP()

BOOL CTabDlg5::OnInitDialog()
{
    CDialogEx::OnInitDialog();

    m_sldRot.SetRange(-180, 180);  m_sldRot.SetPos(0);
    m_sldTx.SetRange(-300, 300);   m_sldTx.SetPos(0);
    m_sldTy.SetRange(-300, 300);   m_sldTy.SetPos(0);
    m_sldZoom.SetRange(0, 200);   m_sldZoom.SetPos(100);

    SetDlgItemText(IDC_ST_ROT5, L"0°");
    SetDlgItemText(IDC_ST_TX5, L"0 ");
    SetDlgItemText(IDC_ST_TY5, L"0 ");
    SetDlgItemText(IDC_ST_ZOOM5, L"100% ");

    return TRUE;
}


void CTabDlg5::OnBnClickedBtnStart()
{
    if (m_cap.isOpened()) return;
    if (!m_cap.open(0)) return;
    SetTimer(1001, 30, nullptr);
    m_pts.clear();
}

void CTabDlg5::OnBnClickedBtnStop()
{
    KillTimer(1001);
    if (m_cap.isOpened()) m_cap.release();
}

void CTabDlg5::OnTimer(UINT_PTR id)
{
    if (id != 1001) { CDialogEx::OnTimer(id); return; }
    if (!m_cap.isOpened()) return;

    m_cap >> m_frameBGR;
    if (m_frameBGR.empty()) return;
    MakeAffine(m_frameBGR, m_affineView);
    m_show = m_affineView.clone();

    for (size_t i = 0; i < m_pts.size(); ++i) {
        circle(m_show, m_pts[i], 5, Scalar(0, 255, 0), FILLED, LINE_AA);
    }

    if (m_pts.size() == 4) {
        std::vector<Point2f> p = m_pts;
        auto sumxy = [](const Point2f& a) { return a.x + a.y; };
        auto difxy = [](const Point2f& a) { return a.x - a.y; };

        int iTL = 0, iBR = 0;
        for (int i = 1; i < 4; ++i) { if (sumxy(p[i]) < sumxy(p[iTL])) iTL = i; }
        for (int i = 1; i < 4; ++i) { if (sumxy(p[i]) > sumxy(p[iBR])) iBR = i; }

        std::vector<int> idx = { 0,1,2,3 };
        idx.erase(std::find(idx.begin(), idx.end(), iTL));
        idx.erase(std::find(idx.begin(), idx.end(), iBR));
        int iA = idx[0], iB = idx[1];
        int iTR = (difxy(p[iA]) > difxy(p[iB])) ? iA : iB;
        int iBL = (iTR == iA) ? iB : iA;

        std::vector<Point> poly{
            Point((int)std::lround(p[iTL].x), (int)std::lround(p[iTL].y)),
            Point((int)std::lround(p[iTR].x), (int)std::lround(p[iTR].y)),
            Point((int)std::lround(p[iBR].x), (int)std::lround(p[iBR].y)),
            Point((int)std::lround(p[iBL].x), (int)std::lround(p[iBL].y))
        };

        polylines(m_show, poly, /*closed=*/true, Scalar(0, 255, 0), 2, LINE_AA);

    }

    Cam(m_pic5, m_show);
}


void CTabDlg5::OnHScroll(UINT, UINT, CScrollBar*)
{
    m_deg = m_sldRot.GetPos();
    m_tx = m_sldTx.GetPos();
    m_ty = -m_sldTy.GetPos();
    int zp = m_sldZoom.GetPos();
    m_zoom = zp / 100.0;

    CString s;
    s.Format(L"%.0f°", m_deg);
    SetDlgItemText(IDC_ST_ROT5, s);
    s.Format(L"%.0f ", m_tx);
    SetDlgItemText(IDC_ST_TX5, s);
    s.Format(L"%.0f ", -m_ty);
    SetDlgItemText(IDC_ST_TY5, s);
    s.Format(L"%d%% ", zp, m_zoom);
    SetDlgItemText(IDC_ST_ZOOM5, s);
}

void CTabDlg5::OnLButtonDown(UINT nFlags, CPoint pt)
{
    CRect rc; m_pic5.GetWindowRect(&rc);
    ScreenToClient(&rc);
    if (!rc.PtInRect(pt) || m_affineView.empty()) {
        CDialogEx::OnLButtonDown(nFlags, pt);
        return;
    }

    CPoint ptScr = pt; ClientToScreen(&ptScr);
    CRect rcScr; m_pic5.GetWindowRect(&rcScr);

    float xCtrl = (float)(ptScr.x - rcScr.left);
    float yCtrl = (float)(ptScr.y - rcScr.top);
    int   cw = rcScr.Width(), ch = rcScr.Height();
    if (cw <= 0 || ch <= 0) { CDialogEx::OnLButtonDown(nFlags, pt); return; }

    float sx = (float)m_affineView.cols / (float)cw;
    float sy = (float)m_affineView.rows / (float)ch;
    Point2f pImg(xCtrl * sx, yCtrl * sy);

    if (pImg.x >= 0 && pImg.y >= 0 &&
        pImg.x < m_affineView.cols && pImg.y < m_affineView.rows)
    {
        if (m_pts.size() == 4) m_pts.clear();
        m_pts.push_back(pImg);
    }
}


void CTabDlg5::OnBnClickedBtnPerspective()
{
    if (m_affineView.empty() || m_pts.size() != 4) return;

    std::vector<Point2f> p = m_pts;
    
    auto sumxy = [](const Point2f& a) { return a.x + a.y; };
    auto difxy = [](const Point2f& a) { return a.x - a.y; };

    int iTL = 0, iBR = 0;
    for (int i = 1; i < 4; ++i) { if (sumxy(p[i]) < sumxy(p[iTL])) iTL = i; }
    for (int i = 1; i < 4; ++i) { if (sumxy(p[i]) > sumxy(p[iBR])) iBR = i; }

    std::vector<int> idx = { 0,1,2,3 };
    idx.erase(std::find(idx.begin(), idx.end(), iTL));
    idx.erase(std::find(idx.begin(), idx.end(), iBR));
    int iA = idx[0], iB = idx[1];
    int iTR = (difxy(p[iA]) > difxy(p[iB])) ? iA : iB;
    int iBL = (iTR == iA) ? iB : iA;

    std::vector<Point2f> src{
        p[iTL], p[iTR], p[iBR], p[iBL]
    };

    float wTop = norm(src[1] - src[0]);
    float wBot = norm(src[2] - src[3]);
    float hLeft = norm(src[3] - src[0]);
    float hRight = norm(src[2] - src[1]);
    int outW = (int)std::round(std::max(wTop, wBot));
    int outH = (int)std::round(std::max(hLeft, hRight));
    outW = std::max(outW, 10);
    outH = std::max(outH, 10);

    std::vector<Point2f> dst{
        {0,0}, {(float)outW - 1, 0},
        {(float)outW - 1, (float)outH - 1},
        {0, (float)outH - 1}
    };

    Mat H = getPerspectiveTransform(src, dst);
    warpPerspective(m_affineView, m_dstView, H, Size(outW, outH),
        INTER_LINEAR, BORDER_CONSTANT, Scalar(0, 0, 0));

    Cam(m_picDst, m_dstView);
}

void CTabDlg5::Cam(CStatic& ctrl, const Mat& bgr)
{
    if (bgr.empty() || !ctrl.GetSafeHwnd()) return;

    Mat bgra; cvtColor(bgr, bgra, COLOR_BGR2BGRA);
    CRect rc; ctrl.GetClientRect(&rc);

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = bgra.cols;
    bmi.bmiHeader.biHeight = -bgra.rows;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    if (CDC* pDC = ctrl.GetDC()) {
        int old = pDC->SetStretchBltMode(COLORONCOLOR);
        ::StretchDIBits(
            pDC->GetSafeHdc(),
            0, 0, rc.Width(), rc.Height(),
            0, 0, bgra.cols, bgra.rows,
            bgra.data, &bmi, DIB_RGB_COLORS, SRCCOPY
        );
        pDC->SetStretchBltMode(old);
        ctrl.ReleaseDC(pDC);
    }
}

void CTabDlg5::MakeAffine(const Mat& src, Mat& dst)
{
    if (src.empty()) { dst.release(); return; }

    Point2f center((float)src.cols * 0.5f, (float)src.rows * 0.5f);
    Mat R = getRotationMatrix2D(center, m_deg, m_zoom);
    R.at<double>(0, 2) += m_tx;
    R.at<double>(1, 2) += m_ty;

    warpAffine(src, dst, R, src.size(), INTER_LINEAR, BORDER_CONSTANT, Scalar(0, 0, 0));
}


Point2f CTabDlg5::ControlToImage(const CStatic& ctrl, const Mat& img, CPoint ptCtrl)
{
    CRect rc; ((CStatic&)ctrl).GetWindowRect(&rc);
    CPoint pt = ptCtrl;
    ClientToScreen(&pt);
    float xCtrl = (float)(pt.x - rc.left);
    float yCtrl = (float)(pt.y - rc.top);

    int cw = rc.Width();
    int ch = rc.Height();
    if (cw <= 0 || ch <= 0) return Point2f(-1, -1);

    float sx = (float)img.cols / (float)cw;
    float sy = (float)img.rows / (float)ch;

    return Point2f(xCtrl * sx, yCtrl * sy);
}

void CTabDlg5::DrawPointsPreview(const Mat& src, Mat& out)
{
    if (src.empty()) { out.release(); return; }
    out = src.clone();

    for (size_t i = 0; i < m_pts.size(); ++i) {
        circle(out, m_pts[i], 5, Scalar(0, 255, 0), FILLED, LINE_AA);
        putText(out, to_string(i + 1), m_pts[i] + Point2f(6, -6),
            FONT_HERSHEY_SIMPLEX, 0.6, Scalar(0, 255, 0), 2, LINE_AA);
    }
}

void CTabDlg5::OnBnClickedBtnStart6()
{
    m_sldRot.SetPos(0);
    m_sldTx.SetPos(0);
    m_sldTy.SetPos(0);
    m_sldZoom.SetPos(100);

    m_deg = 0.0;
    m_tx = 0.0;
    m_ty = 0.0;
    m_zoom = 1.0;

    SetDlgItemText(IDC_ST_ROT5, L"0°");
    SetDlgItemText(IDC_ST_TX5, L"0");
    SetDlgItemText(IDC_ST_TY5, L"0");
    SetDlgItemText(IDC_ST_ZOOM5, L"100%");

    m_pts.clear();
    m_dstView.release();

    if (!m_frameBGR.empty()) {
        MakeAffine(m_frameBGR, m_affineView);
        Cam(m_pic5, m_affineView);
        Cam(m_picDst, Mat());
    }
}
