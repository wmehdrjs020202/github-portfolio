


#include "pch.h"
#include "DepthGraph3D.h"

#include "gl.h"
#include "glu.h"

#include <algorithm>
#include <cmath>
#include <limits>

using namespace cv;
using namespace std;

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace
{
	const float kDefaultRotateX = 58.0f;
	const float kDefaultRotateY = -34.0f;
	const float kDefaultZoom = 8.0f;

	float ClampFloat(float value, float minValue, float maxValue)
	{
		return max(minValue, min(value, maxValue));
	}

	float Lerp(float a, float b, float t)
	{
		return a + (b - a) * t;
	}
}

BEGIN_MESSAGE_MAP(CDepthGraph3D, CWnd)
	ON_WM_CREATE()
	ON_WM_DESTROY()
	ON_WM_PAINT()
	ON_WM_ERASEBKGND()
	ON_WM_SIZE()
	ON_WM_LBUTTONDOWN()
	ON_WM_LBUTTONUP()
	ON_WM_MOUSEMOVE()
	ON_WM_MOUSEWHEEL()
	ON_WM_LBUTTONDBLCLK()
END_MESSAGE_MAP()

CDepthGraph3D::CDepthGraph3D()
	: m_nGraphType(G3D_SURFACE)
	, m_nTrackState(G3D_ROTATE)
	, m_NumVertexX(0)
	, m_NumVertexY(0)
	, m_hDC(nullptr)
	, m_hGLRC(nullptr)
	, m_glReady(false)
	, m_isDragging(false)
	, m_rotateX(kDefaultRotateX)
	, m_rotateY(kDefaultRotateY)
	, m_zoom(kDefaultZoom)
	, m_minX(-1.0f)
	, m_maxX(1.0f)
	, m_minY(-1.0f)
	, m_maxY(1.0f)
	, m_minZ(-1.0f)
	, m_maxZ(1.0f)
{
}

CDepthGraph3D::~CDepthGraph3D()
{
	ReleaseOpenGL();
}

BOOL CDepthGraph3D::Create(
	LPCTSTR lpszClassName,
	LPCTSTR lpszWindowName,
	DWORD dwStyle,
	const RECT& rect,
	CWnd* pParentWnd,
	UINT nID,
	CCreateContext* pContext)
{
	CString className(lpszClassName);
	if (className.IsEmpty())
	{
		className = AfxRegisterWndClass(
			CS_OWNDC | CS_HREDRAW | CS_VREDRAW,
			::LoadCursor(nullptr, IDC_ARROW),
			reinterpret_cast<HBRUSH>(::GetStockObject(BLACK_BRUSH)),
			nullptr);
	}

	return CWnd::Create(
		className,
		lpszWindowName,
		dwStyle | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
		rect,
		pParentWnd,
		nID,
		pContext);
}

int CDepthGraph3D::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
	if (CWnd::OnCreate(lpCreateStruct) == -1)
	{
		return -1;
	}

	return InitializeOpenGL() ? 0 : -1;
}

void CDepthGraph3D::OnDestroy()
{
	ReleaseOpenGL();
	CWnd::OnDestroy();
}

void CDepthGraph3D::InitGraph()
{
	m_vertices.clear();
	m_minX = -1.0f;
	m_maxX = 1.0f;
	m_minY = -1.0f;
	m_maxY = 1.0f;
	m_minZ = -1.0f;
	m_maxZ = 1.0f;

	if (::IsWindow(GetSafeHwnd()))
	{
		Invalidate(FALSE);
	}
}

void CDepthGraph3D::addXYZ(float x, float y, float z)
{
	GraphVertex vertex;
	vertex.x = x;
	vertex.y = y;
	vertex.z = z;
	vertex.valid = isfinite(z);
	m_vertices.push_back(vertex);
}

void CDepthGraph3D::SetViewRange()
{
	vector<float> validZValues;
	validZValues.reserve(m_vertices.size());

	bool hasValidVertex = false;
	for (const GraphVertex& vertex : m_vertices)
	{
		if (!vertex.valid)
		{
			continue;
		}

		if (!hasValidVertex)
		{
			m_minX = m_maxX = vertex.x;
			m_minY = m_maxY = vertex.y;
			m_minZ = m_maxZ = vertex.z;
			hasValidVertex = true;
		}
		else
		{
			m_minX = min(m_minX, vertex.x);
			m_maxX = max(m_maxX, vertex.x);
			m_minY = min(m_minY, vertex.y);
			m_maxY = max(m_maxY, vertex.y);
			m_minZ = min(m_minZ, vertex.z);
			m_maxZ = max(m_maxZ, vertex.z);
		}

		validZValues.push_back(vertex.z);
	}

	if (!hasValidVertex)
	{
		m_minX = m_minY = m_minZ = -1.0f;
		m_maxX = m_maxY = m_maxZ = 1.0f;
		return;
	}

	sort(validZValues.begin(), validZValues.end());
	if (validZValues.size() >= 20)
	{
		
		const size_t lowIndex = static_cast<size_t>(0.02 * static_cast<double>(validZValues.size() - 1));
		const size_t highIndex = static_cast<size_t>(0.98 * static_cast<double>(validZValues.size() - 1));
		m_minZ = validZValues[lowIndex];
		m_maxZ = validZValues[highIndex];
	}

	if (fabs(m_maxX - m_minX) < 0.001f)
	{
		m_minX -= 1.0f;
		m_maxX += 1.0f;
	}
	if (fabs(m_maxY - m_minY) < 0.001f)
	{
		m_minY -= 1.0f;
		m_maxY += 1.0f;
	}
	if (fabs(m_maxZ - m_minZ) < 0.001f)
	{
		m_minZ -= 0.5f;
		m_maxZ += 0.5f;
	}
}

void CDepthGraph3D::SetDepthMap(const Mat& depth32f, double referenceDepthMm, int sampleX, int sampleY)
{
	InitGraph();
	if (depth32f.empty() || depth32f.type() != CV_32FC1 ||
		referenceDepthMm <= 0.0 || !isfinite(referenceDepthMm))
	{
		return;
	}

	m_nGraphType = G3D_SURFACE;
	m_NumVertexX = max(2, min(sampleX, depth32f.cols));
	m_NumVertexY = max(2, min(sampleY, depth32f.rows));
	m_vertices.reserve(static_cast<size_t>(m_NumVertexX * m_NumVertexY));

	for (int xIndex = 0; xIndex < m_NumVertexX; ++xIndex)
	{
		const int srcX = (m_NumVertexX <= 1) ? 0 :
			static_cast<int>(round(static_cast<double>(xIndex) * (depth32f.cols - 1) / (m_NumVertexX - 1)));
		const float graphX = NormalizeToRange(static_cast<float>(xIndex), 0.0f, static_cast<float>(m_NumVertexX - 1), -3.2f, 3.2f);

		for (int yIndex = 0; yIndex < m_NumVertexY; ++yIndex)
		{
			const int srcY = (m_NumVertexY <= 1) ? 0 :
				static_cast<int>(round(static_cast<double>(yIndex) * (depth32f.rows - 1) / (m_NumVertexY - 1)));
			const float graphY = NormalizeToRange(static_cast<float>(yIndex), 0.0f, static_cast<float>(m_NumVertexY - 1), 1.8f, -1.8f);
			const float depth = depth32f.at<float>(srcY, srcX);

			if (depth > 0.0f && isfinite(depth))
			{
				const float heightMm = static_cast<float>(referenceDepthMm - static_cast<double>(depth));
				addXYZ(graphX, graphY, heightMm);
			}
			else
			{
				addXYZ(graphX, graphY, numeric_limits<float>::quiet_NaN());
			}
		}
	}

	SetViewRange();
	Invalidate(FALSE);
}

void CDepthGraph3D::ShowTestSurface()
{
	InitGraph();
	m_nGraphType = G3D_SURFACE;
	m_NumVertexX = 40;
	m_NumVertexY = 40;

	for (int xIndex = 0; xIndex < m_NumVertexX; ++xIndex)
	{
		const float x = ((xIndex - 20.0f) / 20.0f) * 3.15f;
		for (int yIndex = 0; yIndex < m_NumVertexY; ++yIndex)
		{
			const float y = ((yIndex - 20.0f) / 20.0f) * 3.15f;
			const float z = sinf(x) * cosf(y) + 2.0f;
			addXYZ(x, y, z);
		}
	}

	SetViewRange();
	Invalidate(FALSE);
}

void CDepthGraph3D::ResetView()
{
	m_rotateX = kDefaultRotateX;
	m_rotateY = kDefaultRotateY;
	m_zoom = kDefaultZoom;
	Invalidate(FALSE);
}

bool CDepthGraph3D::InitializeOpenGL()
{
	if (m_glReady)
	{
		return true;
	}

	m_hDC = ::GetDC(GetSafeHwnd());
	if (m_hDC == nullptr)
	{
		return false;
	}

	PIXELFORMATDESCRIPTOR pfd = {};
	pfd.nSize = sizeof(PIXELFORMATDESCRIPTOR);
	pfd.nVersion = 1;
	pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
	pfd.iPixelType = PFD_TYPE_RGBA;
	pfd.cColorBits = 24;
	pfd.cDepthBits = 24;
	pfd.iLayerType = PFD_MAIN_PLANE;

	const int pixelFormat = ::ChoosePixelFormat(m_hDC, &pfd);
	if (pixelFormat == 0 || !::SetPixelFormat(m_hDC, pixelFormat, &pfd))
	{
		ReleaseOpenGL();
		return false;
	}

	m_hGLRC = ::wglCreateContext(m_hDC);
	if (m_hGLRC == nullptr)
	{
		ReleaseOpenGL();
		return false;
	}

	m_glReady = true;
	return true;
}

void CDepthGraph3D::ReleaseOpenGL()
{
	if (m_hGLRC != nullptr)
	{
		::wglMakeCurrent(nullptr, nullptr);
		::wglDeleteContext(m_hGLRC);
		m_hGLRC = nullptr;
	}

	if (m_hDC != nullptr && GetSafeHwnd() != nullptr)
	{
		::ReleaseDC(GetSafeHwnd(), m_hDC);
		m_hDC = nullptr;
	}

	m_glReady = false;
}

void CDepthGraph3D::OnPaint()
{
	CPaintDC dc(this);
	(void)dc;
	RenderScene();
}

BOOL CDepthGraph3D::OnEraseBkgnd(CDC* pDC)
{
	(void)pDC;
	return TRUE;
}

void CDepthGraph3D::OnSize(UINT nType, int cx, int cy)
{
	CWnd::OnSize(nType, cx, cy);
	(void)cx;
	(void)cy;
	if (nType != SIZE_MINIMIZED)
	{
		Invalidate(FALSE);
	}
}

void CDepthGraph3D::OnLButtonDown(UINT nFlags, CPoint point)
{
	m_isDragging = true;
	m_lastMousePoint = point;
	SetFocus();
	SetCapture();
	CWnd::OnLButtonDown(nFlags, point);
}

void CDepthGraph3D::OnLButtonUp(UINT nFlags, CPoint point)
{
	if (m_isDragging)
	{
		m_isDragging = false;
		ReleaseCapture();
	}
	CWnd::OnLButtonUp(nFlags, point);
}

void CDepthGraph3D::OnMouseMove(UINT nFlags, CPoint point)
{
	if (m_isDragging)
	{
		const int dx = point.x - m_lastMousePoint.x;
		const int dy = point.y - m_lastMousePoint.y;
		m_lastMousePoint = point;

		m_rotateY += static_cast<float>(dx) * 0.45f;
		m_rotateX += static_cast<float>(dy) * 0.45f;
		m_rotateX = ClampFloat(m_rotateX, -88.0f, 88.0f);
		Invalidate(FALSE);
	}

	CWnd::OnMouseMove(nFlags, point);
}

BOOL CDepthGraph3D::OnMouseWheel(UINT nFlags, short zDelta, CPoint pt)
{
	(void)nFlags;
	(void)pt;
	m_zoom += (zDelta > 0) ? -0.45f : 0.45f;
	m_zoom = ClampFloat(m_zoom, 3.5f, 20.0f);
	Invalidate(FALSE);
	return TRUE;
}

void CDepthGraph3D::OnLButtonDblClk(UINT nFlags, CPoint point)
{
	ResetView();
	CWnd::OnLButtonDblClk(nFlags, point);
}

void CDepthGraph3D::RenderScene()
{
	if (!m_glReady || m_hDC == nullptr || m_hGLRC == nullptr)
	{
		return;
	}

	CRect clientRect;
	GetClientRect(&clientRect);
	const int width = max(1, clientRect.Width());
	const int height = max(1, clientRect.Height());

	if (!::wglMakeCurrent(m_hDC, m_hGLRC))
	{
		return;
	}

	glViewport(0, 0, width, height);
	glClearColor(0.035f, 0.040f, 0.050f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	glEnable(GL_DEPTH_TEST);
	glDisable(GL_LIGHTING);

	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	gluPerspective(42.0, static_cast<double>(width) / static_cast<double>(height), 0.1, 100.0);

	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	glTranslatef(0.0f, 0.0f, -m_zoom);
	glRotatef(m_rotateX, 1.0f, 0.0f, 0.0f);
	glRotatef(m_rotateY, 0.0f, 0.0f, 1.0f);

	RenderAxes();
	switch (m_nGraphType)
	{
	case G3D_LINES:
		RenderLines();
		break;
	case G3D_MESH:
		RenderMesh();
		break;
	case G3D_SURFACE_LIGHT:
		RenderSurface(true);
		break;
	case G3D_SURFACE:
	default:
		RenderSurface(false);
		break;
	}

	::SwapBuffers(m_hDC);
	::wglMakeCurrent(nullptr, nullptr);
}

void CDepthGraph3D::RenderAxes() const
{
	glLineWidth(2.0f);
	glBegin(GL_LINES);
	glColor3f(0.95f, 0.25f, 0.25f);
	glVertex3f(-3.8f, -2.2f, 0.0f);
	glVertex3f(3.8f, -2.2f, 0.0f);

	glColor3f(0.35f, 0.95f, 0.35f);
	glVertex3f(-3.8f, -2.2f, 0.0f);
	glVertex3f(-3.8f, 2.2f, 0.0f);

	glColor3f(0.35f, 0.55f, 1.0f);
	glVertex3f(-3.8f, -2.2f, -1.2f);
	glVertex3f(-3.8f, -2.2f, 1.2f);
	glEnd();
	glLineWidth(1.0f);
}

void CDepthGraph3D::RenderLines() const
{
	if (m_vertices.empty() || m_NumVertexX <= 1 || m_NumVertexY <= 1)
	{
		return;
	}

	glLineWidth(1.0f);
	for (int x = 0; x < m_NumVertexX; ++x)
	{
		bool drawing = false;
		for (int y = 0; y < m_NumVertexY; ++y)
		{
			GraphVertex vertex;
			if (!GetVertex(x, y, vertex) || !vertex.valid)
			{
				if (drawing)
				{
					glEnd();
					drawing = false;
				}
				continue;
			}

			if (!drawing)
			{
				glBegin(GL_LINE_STRIP);
				drawing = true;
			}
			EmitVertex(vertex);
		}
		if (drawing)
		{
			glEnd();
		}
	}

	for (int y = 0; y < m_NumVertexY; ++y)
	{
		bool drawing = false;
		for (int x = 0; x < m_NumVertexX; ++x)
		{
			GraphVertex vertex;
			if (!GetVertex(x, y, vertex) || !vertex.valid)
			{
				if (drawing)
				{
					glEnd();
					drawing = false;
				}
				continue;
			}

			if (!drawing)
			{
				glBegin(GL_LINE_STRIP);
				drawing = true;
			}
			EmitVertex(vertex);
		}
		if (drawing)
		{
			glEnd();
		}
	}
}

void CDepthGraph3D::RenderMesh() const
{
	if (m_vertices.empty() || m_NumVertexX <= 1 || m_NumVertexY <= 1)
	{
		return;
	}

	for (int x = 0; x < m_NumVertexX - 1; ++x)
	{
		for (int y = 0; y < m_NumVertexY - 1; ++y)
		{
			GraphVertex v00, v10, v11, v01;
			if (!GetVertex(x, y, v00) || !GetVertex(x + 1, y, v10) ||
				!GetVertex(x + 1, y + 1, v11) || !GetVertex(x, y + 1, v01) ||
				!v00.valid || !v10.valid || !v11.valid || !v01.valid)
			{
				continue;
			}

			glBegin(GL_LINE_LOOP);
			EmitVertex(v00);
			EmitVertex(v10);
			EmitVertex(v11);
			EmitVertex(v01);
			glEnd();
		}
	}
}

void CDepthGraph3D::RenderSurface(bool useLight) const
{
	if (m_vertices.empty() || m_NumVertexX <= 1 || m_NumVertexY <= 1)
	{
		return;
	}

	if (useLight)
	{
		const GLfloat lightPosition[] = { 0.0f, -2.0f, 5.0f, 1.0f };
		const GLfloat lightDiffuse[] = { 0.85f, 0.85f, 0.85f, 1.0f };
		glEnable(GL_LIGHTING);
		glEnable(GL_LIGHT0);
		glEnable(GL_COLOR_MATERIAL);
		glLightfv(GL_LIGHT0, GL_POSITION, lightPosition);
		glLightfv(GL_LIGHT0, GL_DIFFUSE, lightDiffuse);
	}

	for (int x = 0; x < m_NumVertexX - 1; ++x)
	{
		for (int y = 0; y < m_NumVertexY - 1; ++y)
		{
			GraphVertex v00, v10, v11, v01;
			if (!GetVertex(x, y, v00) || !GetVertex(x + 1, y, v10) ||
				!GetVertex(x + 1, y + 1, v11) || !GetVertex(x, y + 1, v01) ||
				!v00.valid || !v10.valid || !v11.valid || !v01.valid)
			{
				continue;
			}

			glBegin(GL_QUADS);
			glNormal3f(0.0f, 0.0f, 1.0f);
			EmitVertex(v00);
			EmitVertex(v10);
			EmitVertex(v11);
			EmitVertex(v01);
			glEnd();
		}
	}

	if (useLight)
	{
		glDisable(GL_COLOR_MATERIAL);
		glDisable(GL_LIGHT0);
		glDisable(GL_LIGHTING);
	}
}

void CDepthGraph3D::EmitVertex(const GraphVertex& vertex) const
{
	SetHeightColor(vertex.z);
	const float x = NormalizeToRange(vertex.x, m_minX, m_maxX, -3.5f, 3.5f);
	const float y = NormalizeToRange(vertex.y, m_minY, m_maxY, -2.0f, 2.0f);
	const float z = NormalizeToRange(vertex.z, m_minZ, m_maxZ, -1.15f, 1.15f);
	glVertex3f(x, y, z);
}

void CDepthGraph3D::SetHeightColor(float z) const
{
	const float t = Normalize01(z, m_minZ, m_maxZ);
	float r = 0.0f;
	float g = 0.0f;
	float b = 0.0f;

	if (t < 0.25f)
	{
		const float localT = t / 0.25f;
		r = 0.0f;
		g = Lerp(0.10f, 0.85f, localT);
		b = 1.0f;
	}
	else if (t < 0.50f)
	{
		const float localT = (t - 0.25f) / 0.25f;
		r = 0.0f;
		g = 1.0f;
		b = Lerp(1.0f, 0.20f, localT);
	}
	else if (t < 0.75f)
	{
		const float localT = (t - 0.50f) / 0.25f;
		r = Lerp(0.0f, 1.0f, localT);
		g = 1.0f;
		b = 0.0f;
	}
	else
	{
		const float localT = (t - 0.75f) / 0.25f;
		r = 1.0f;
		g = Lerp(1.0f, 0.05f, localT);
		b = 0.0f;
	}

	glColor3f(r, g, b);
}

bool CDepthGraph3D::GetVertex(int x, int y, GraphVertex& vertex) const
{
	if (x < 0 || y < 0 || x >= m_NumVertexX || y >= m_NumVertexY)
	{
		return false;
	}

	const size_t index = static_cast<size_t>(x) * static_cast<size_t>(m_NumVertexY) + static_cast<size_t>(y);
	if (index >= m_vertices.size())
	{
		return false;
	}

	vertex = m_vertices[index];
	return true;
}

float CDepthGraph3D::NormalizeToRange(float value, float minValue, float maxValue, float newMin, float newMax) const
{
	if (fabs(maxValue - minValue) < 0.0001f)
	{
		return (newMin + newMax) * 0.5f;
	}

	const float t = (value - minValue) / (maxValue - minValue);
	return Lerp(newMin, newMax, ClampFloat(t, 0.0f, 1.0f));
}

float CDepthGraph3D::Normalize01(float value, float minValue, float maxValue) const
{
	if (fabs(maxValue - minValue) < 0.0001f)
	{
		return 0.5f;
	}

	return ClampFloat((value - minValue) / (maxValue - minValue), 0.0f, 1.0f);
}

