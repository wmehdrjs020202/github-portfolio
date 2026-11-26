// -------------------------------------------------------------------------------
//  OpenGL을 이용한 3D 그래프 glGraphWnd 클래스 v0.1   (참고: NTGraph3D, 기타 site)
//  2019.07.29   Modified by C.H.Han  (liberman@daum.net)
//  본 소스코드는 공개용이며, 수정,배포 가능함. 수정사항 있으면 알려주세요.
// -------------------------------------------------------------------------------

/*  사용법:
  (1) OpenGL 라이브리러리를 현재 폴더 gl/ 복사한다.
		glu.h, glu32.lib, glut.h, glut32.lib, glaux.h, glaux32.lib
		또는 헤더파일은 다음 폴더에 복사하여 쓸 수 있다.
		C:/Program Files (x86)/Windows Kits/8.1/Include/um/gl/
		C:\Program Files (x86)\Windows Kits\10\Include\10.0.17763.0\um\gl
		라이브러리 폴더에 *.lib를 복사하여 쓸 수 있다.
		C:\Program Files (x86)\Windows Kits\8.1\Lib\winv6.3\um\x86
		C:\Program Files (x86)\Windows Kits\10\Lib\10.0.17763.0\um\x64

  (2) *.h 파일에 다음 클래스를 선언한다.
		CglGraphWnd m_Graph3D;

  (3) *.cpp파일에 OnInitDialog()함수에 다음을 추가한다.
  		m_Graph3D.Create(NULL, _T("3D Graph"),
			WS_CHILD | WS_VISIBLE | WS_BORDER, CRect(12, 12, 423, 338), this, 1234);

  (4) 사용함수 내에서 다음과 같이 실행한다.
		float x, y, z;
		m_Graph3D.InitGraph();
		m_Graph3D.m_nGraphType = G3D_SURFACE;
		m_Graph3D.m_NumVertexX = 40;
		m_Graph3D.m_NumVertexY = 40;
		for (int i = 0; i < 40; i++) {
			x = ((i - 20.0f) / 20.0f) * 3.15f;
			for (int j = 0; j < 40; j++) {
				y = ((j - 20.0f) / 20.0f) * 3.15f;
				z = sin(x) * cos(y) + 2.0f;
				m_Graph3D.addXYZ(x, y, z);
			}
		}
		m_Graph3D.SetViewRange();
		m_Graph3D.Invalidate();
*/


// CglGraphWnd.cpp: 구현 파일
//

#include "pch.h"
#include "Laser.h"
#include "glGraphWnd.h"

// 콘솔창을 띄워 debug로 활용한다.
//#pragma comment(linker, "/entry:wWinMainCRTStartup /subsystem:console")

// CglGraphWnd
IMPLEMENT_DYNAMIC(CglGraphWnd, CWnd)

static const FONTDESC _fontdesc =
{ sizeof(FONTDESC), OLESTR("times new roman"), FONTSIZE(14),
FW_BOLD, ANSI_CHARSET, TRUE, FALSE, FALSE };

/////////////////////////////////////////////////////////////////////////////
// CGraphCtl
unsigned char threeto8[8] = { 0, 0111 >> 1, 0222 >> 1, 0333 >> 1, 0444 >> 1, 0555 >> 1, 0666 >> 1, 0377 };
unsigned char twoto8[4] = { 0, 0x55, 0xaa, 0xff };
unsigned char oneto8[2] = { 0, 255 };
static int defaultOverride[13] = { 0, 3, 24, 27, 64, 67, 88, 173, 181, 236, 247, 164, 91 };

static PALETTEENTRY defaultPalEntry[20] =
{
	{ 0,   0,   0,    0 },
	{ 0x80,0,   0,    0 },
	{ 0,   0x80,0,    0 },
	{ 0x80,0x80,0,    0 },
	{ 0,   0,   0x80, 0 },
	{ 0x80,0,   0x80, 0 },
	{ 0,   0x80,0x80, 0 },
	{ 0xC0,0xC0,0xC0, 0 },

	{ 192, 220, 192,  0 },
	{ 166, 202, 240,  0 },
	{ 255, 251, 240,  0 },
	{ 160, 160, 164,  0 },

	{ 0x80,0x80,0x80, 0 },
	{ 0xFF,0,   0,    0 },
	{ 0,   0xFF,0,    0 },
	{ 0xFF,0xFF,0,    0 },
	{ 0,   0,   0xFF, 0 },
	{ 0xFF,0,   0xFF, 0 },
	{ 0,   0xFF,0xFF, 0 },
	{ 0xFF,0xFF,0xFF, 0 }
};


CglGraphWnd::CglGraphWnd()
{
	m_pPal = NULL;
	m_hPal = NULL;
	m_hrc = NULL;

	m_nProjection = G3D_PERSPECTIVE; //set perspective projection
	m_nTrackState = G3D_ROTATE;

	//m_wAngleX = 90.0f + 30.f;
	//m_wAngleY = 180.0f;
	//m_wAngleZ = 45.0f;

	m_wAngleX = 0.0f;
	m_wAngleY = 0.0f;
	m_wAngleZ = 0.0f;

	m_fNearPlane = 1.0f;
	m_fFarPlane = 20.0f;
	m_fMaxObjSize = 3.0f;
	m_fAspect = 1.0f;
	m_fRadius = 4.5f;	// m_fNearPlane + m_fMaxObjSize / 2.0f
	m_PanX = m_PanY = 0;

	m_SurfaceLightColor = RGB(10, 100, 70);

	InitGraph();
}

void CglGraphWnd::InitGraph()
{
	if (!m_VertexList.empty()) m_VertexList.clear();

	m_nGraphType = G3D_LINEPOINTS;
	m_bMouseCaptured = FALSE;

	m_NumVertexX = 0;
	m_NumVertexY = 0;
	m_NumStep = 1;

	for (int i = 0; i < 8; i++) m_bUseLight[i] = FALSE;
	m_bUseMaterial = FALSE;

	////// Initial lighting params //////
	GLfloat position[4] = { 0.4f ,1.f,0.8f,1.f };	// 조명 위치 X,Y,Z,W
	GLfloat ambient[4] = { 0.5f ,0.5f,0.5f,0.f };	// 주변광
	GLfloat diffuse[4] = { 0.5f ,0.5f,0.5f,0.f };	// 분산광
	GLfloat specular[4] = { 0.3f ,0.3f,0.3f,0.f };	// 반사광
	setLight(0, position, ambient, diffuse, specular);

	////// Initial material params //////
	GLfloat mat_ambient[4] = { 0.1f ,0.1f,0.1f,0.f };	// 주변광
	GLfloat mat_diffuse[4] = { 0.1f ,0.1f,0.1f,0.f };	// 분산광
	GLfloat mat_specular[4] = { 0.2f ,0.2f,0.2f,0.f };	// 반사광
	GLfloat mat_emission[4] = { 0.1f ,0.1f,0.1f,0.f };	// 방사광
	GLfloat mat_shininess = 50.f;	// 반짝임
	setMaterial(mat_ambient, mat_diffuse, mat_specular, mat_emission, mat_shininess);
	
	m_strXLabel = "X";
	m_strYLabel = "Y";
	m_strZLabel = "Z";

	m_nGridX = 4;
	m_nGridY = 4;
	m_nGridZ = 4;

	// range of data
	m_DataMin = CPoint3f(MIN_INIT_VALUE, MIN_INIT_VALUE, MIN_INIT_VALUE);
	m_DataMax = CPoint3f(MAX_INIT_VALUE, MAX_INIT_VALUE, MAX_INIT_VALUE);
	// range of view
	m_ViewMin = CPoint3f(MIN_INIT_VALUE, MIN_INIT_VALUE, MIN_INIT_VALUE);
	m_ViewMax = CPoint3f(MAX_INIT_VALUE, MAX_INIT_VALUE, MAX_INIT_VALUE);
}

CglGraphWnd::~CglGraphWnd()
{
}

// CglGraphWnd 메시지 처리기
BEGIN_MESSAGE_MAP(CglGraphWnd, CWnd)
	ON_WM_SIZE()
	ON_WM_CREATE()
	ON_WM_DESTROY()
	ON_WM_LBUTTONDOWN()
	ON_WM_LBUTTONUP()
	ON_WM_MOUSEMOVE()
	ON_WM_PAINT()
END_MESSAGE_MAP()


void CglGraphWnd::OnSize(UINT nType, int cx, int cy)
{
	;/* CWnd::OnSize(nType, cx, cy);

	::wglMakeCurrent(NULL, NULL);
	if (m_hrc)
	{
		::wglDeleteContext(m_hrc);
		m_hrc = NULL;
	}
	
	HDC hdc = ::GetDC(m_hWnd);
	RECT rc;
	GetClientRect(&rc);
	CreateContext(hdc,rc);
	::ReleaseDC(m_hWnd, hdc);
	return;*/
	CWnd::OnSize(nType, cx, cy);

	if (m_hrc && cx > 0 && cy > 0)
	{
		HDC hdc = ::GetDC(m_hWnd);
		wglMakeCurrent(hdc, m_hrc);
		glViewport(0, 0, cx, cy);
		::ReleaseDC(m_hWnd, hdc);
	}
}


void CglGraphWnd::CreateContext(HDC hdc, RECT& rc)
{
	PIXELFORMATDESCRIPTOR pfd = {
		sizeof(PIXELFORMATDESCRIPTOR),  // size of this pfd
		1,                              // version number
		PFD_DRAW_TO_WINDOW |            // support window
		  PFD_SUPPORT_OPENGL |          // support OpenGL
		  PFD_DOUBLEBUFFER,             // float buffered
		PFD_TYPE_RGBA,                  // RGBA type
		24,                             // 24-bit color depth
		0, 0, 0, 0, 0, 0,               // color bits ignored
		0,                              // no alpha buffer
		0,                              // shift bit ignored
		0,                              // no accumulation buffer
		0, 0, 0, 0,                     // accum bits ignored
		32,                             // 32-bit z-buffer
		0,                              // no stencil buffer
		0,                              // no auxiliary buffer
		PFD_MAIN_PLANE,                 // main layer
		0,                              // reserved
		0, 0, 0                         // layer masks ignored
	};
	
	// -------------------------------
	int pixelformat;
	if ((pixelformat = ChoosePixelFormat(hdc, &pfd)) == NULL) { ASSERT(FALSE); return; }
	if (SetPixelFormat(hdc, pixelformat, &pfd) == FALSE) { ASSERT(FALSE); return; }
	
	// -------------------------------
	::DescribePixelFormat(hdc, pixelformat, sizeof(pfd), &pfd);
	if (pfd.dwFlags & PFD_NEED_PALETTE) CreateRGBPalette(&pfd);
	::SelectPalette(hdc, m_hPal, FALSE);// palette 설정
	::RealizePalette(hdc);				// The RealizePalette function maps palette entries from the current logical palette to the system palette.

	// -------------------------------
	// set up for rendering context
	if((m_hrc = wglCreateContext(hdc)) == NULL) { ASSERT(FALSE); return; }
	if (wglMakeCurrent(hdc, m_hrc) == FALSE) { ASSERT(FALSE); return; }

	// -------------------------------
	// set up for a string-drawing display list call 
	CFont m_Font;
	m_Font.CreateFont(
		16,                        // nHeight
		0,                         // nWidth
		0,                         // nEscapement
		0,                         // nOrientation
		FW_NORMAL,                 // nWeight
		FALSE,                     // bItalic
		FALSE,                     // bUnderline
		0,                         // cStrikeOut
		ANSI_CHARSET,              // nCharSet
		OUT_DEFAULT_PRECIS,        // nOutPrecision
		CLIP_DEFAULT_PRECIS,       // nClipPrecision
		DEFAULT_QUALITY,           // nQuality
		DEFAULT_PITCH | FF_SWISS,  // nPitchAndFamily
		_T("Arial")          // lpszFacename  Arial,  Courier New
	);

	//m_base = glGenLists(96);
	CFont* oldFont = (CFont*)SelectObject(hdc, m_Font);
	// create bitmaps for the device context font's first 256 glyphs 
	wglUseFontBitmaps(hdc, 0, 255, 1000);
	SelectObject(hdc, oldFont);
	m_Font.DeleteObject();
}


int CglGraphWnd::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
	if (CWnd::OnCreate(lpCreateStruct) == -1) return -1;
	// Won't be here unless we just got activated and created a window

	HDC hdc = ::GetDC(m_hWnd);
	RECT rc;
	GetClientRect(&rc);

	CreateContext(hdc, rc);

	::ReleaseDC(m_hWnd, hdc);
	return 0;
}


void CglGraphWnd::OnDestroy()
{
	CWnd::OnDestroy();

	::wglMakeCurrent(NULL, NULL);	// 렌더링 context를 NULL로 설정

	if (m_hrc) { ::wglDeleteContext(m_hrc); m_hrc = NULL; }
	if (m_pPal) { delete[] m_pPal; m_pPal = NULL; }
	if (m_hPal) DeleteObject(m_hPal);	
	if (!m_VertexList.empty()) m_VertexList.clear();	// Delete List

	// delete our 256 glyph display lists 
	glDeleteLists(1000, 256);
}


void CglGraphWnd::OnLButtonDown(UINT nFlags, CPoint point)
{
	SetCapture();
	m_bMouseCaptured = TRUE;
	m_xPos = point.x;  // horizontal position of cursor
	m_yPos = point.y;  // vertical position of cursor

	CWnd::OnLButtonDown(nFlags, point);
}


void CglGraphWnd::OnLButtonUp(UINT nFlags, CPoint point)
{
	m_bMouseCaptured = FALSE;
	ReleaseCapture();
	InvalidateRect(NULL);

	CWnd::OnLButtonUp(nFlags, point);
}


void CglGraphWnd::OnMouseMove(UINT nFlags, CPoint point)
{
	if (m_bMouseCaptured)
	{
		if (m_nTrackState == G3D_ZOOM)
		{
			m_fRadius += (float)(m_xPos - point.x) / 100.0f;
			InvalidateRect(NULL);
		}
		else if (m_nTrackState == G3D_ROTATE)
		{
			m_wAngleX -= (float)(m_yPos - point.y) / 2.0f;
			m_wAngleZ -= (float)(m_xPos - point.x) / 2.0f;
			InvalidateRect(NULL);
		}
		else if (m_nTrackState == G3D_PAN)
		{
			float Y1 = (point.y + m_DataMin.y) / (m_DataMax.y - m_DataMin.y) + 0.5f;
			float Y2 = (m_yPos + m_DataMin.y) / (m_DataMax.y - m_DataMin.y) + 0.5f;
			float yOffset = (Y1 - Y2) / 50.0f;

			float X1 = (point.x + m_DataMin.x) / (m_DataMax.x - m_DataMin.x) + 0.5f;
			float X2 = (m_xPos + m_DataMin.x) / (m_DataMax.x - m_DataMin.x) + 0.5f;
			float xOffset = (X1 - X2) / 50.0f;

			m_PanX += xOffset;
			m_PanY -= yOffset;

			InvalidateRect(NULL);
		}

		m_xPos = point.x;
		m_yPos = point.y;
	}
	CWnd::OnMouseMove(nFlags, point);
}


void CglGraphWnd::OnPaint()
{
	CPaintDC dc(this); // device context for painting
					   // TODO: 여기에 메시지 처리기 코드를 추가합니다.
					   // 그리기 메시지에 대해서는 CWnd::OnPaint()을(를) 호출하지 마십시오.

	if (m_NumVertexX == 0 || m_NumVertexY == 0 || m_NumStep == 0) {
		//AfxMessageBox(_T("m_NumVertexX 또는 m_NumVertexY 값이 주어지지 않았습니다!"));
		return;
	}
	
	CRect rect;
	GetClientRect(&rect);
	HDC hdc = ::GetDC(m_hWnd);

	// -----------------------------------------
	wglMakeCurrent(hdc, m_hrc);				// 렌더링 context 설정
	glClearColor(1.0f, 1.0f, 1.0f, 0.0f);	// 배경색 설정
	glClear(GL_COLOR_BUFFER_BIT);			// 배경색으로 칠하기
	glClear(GL_DEPTH_BUFFER_BIT);			// 3D 깊이 설정

	glEnable(GL_DEPTH_TEST);		// The depth of the Z-buffer will be taken into account
	glEnable(GL_COLOR_MATERIAL);	// Material colors will be taken into account
	glEnable(GL_NORMALIZE);

	glMatrixMode(GL_PROJECTION);			// 카메라 모델 설정
	glLoadIdentity();
	if (m_nProjection == G3D_ORTHOGRAPHIC) 
		glOrtho(-1, 1, -1, 1, m_fNearPlane, m_fFarPlane);
	else
		gluPerspective(30.0f, m_fAspect, m_fNearPlane, m_fFarPlane);

	// -----------------------------------------
	glMatrixMode(GL_MODELVIEW);			// 카메라 모델 설정
	glPushMatrix();
		glTranslatef(m_PanX, m_PanY, -m_fRadius);	// 카메라를 앞(z축)으로 이동해야 물체가 보인다.

		PlotColorBar();	// 컬러바

		glRotatef(m_wAngleX, 1.0f, 0.0f, 0.0f);
		glRotatef(m_wAngleY, 0.0f, 1.0f, 0.0f);
		glRotatef(m_wAngleZ, 0.0f, 0.0f, 1.0f);

		DrawAxisPivot();
		DrawAxisGrid(hdc);
		DrawAxisLabels(hdc);

		glRotatef(90, 0.0f, 0.0f, 1.0f);	// 회전

		Plot();		// 물체 그리기
	glPopMatrix();

	SwapBuffers(hdc);
	// -----------------------------------------

	::ReleaseDC(m_hWnd, hdc);
}

void CglGraphWnd::setMaterial(GLfloat* mat_ambient, GLfloat*  mat_diffuse, GLfloat*  mat_specular, GLfloat*  mat_emission, GLfloat mat_shininess = 0.f)
{
	m_bUseMaterial = TRUE;
	if (mat_ambient != NULL) for (int i = 0; i < 4; i++) m_fMatAmbient[i] = mat_ambient[i];
	if (mat_diffuse != NULL) for (int i = 0; i < 4; i++) m_fMatDiffuse[i] = mat_diffuse[i];
	if (mat_specular != NULL) for (int i = 0; i < 4; i++) m_fMatSpecular[i] = mat_specular[i];
	if (mat_emission != NULL) for (int i = 0; i < 4; i++) m_fMatEmission[i] = mat_emission[i];
	m_fMatShininess = mat_shininess;
}

void CglGraphWnd::setLight(int num, GLfloat* position, GLfloat*  ambient, GLfloat* diffuse, GLfloat* specular)
{
	if (num < 0 || num > 7) return;
	m_bUseLight[num] = TRUE;
	if (position != NULL) for (int i = 0; i < 4; i++) m_fPosition[num][i] = position[i];
	if (ambient != NULL) for (int i = 0; i < 4; i++) m_fAmbient[num][i] = ambient[i];
	if (diffuse != NULL) for (int i = 0; i < 4; i++) m_fDiffuse[num][i] = diffuse[i];
	if (specular != NULL) for (int i = 0; i < 4; i++) m_fSpecular[num][i] = specular[i];
}

void CglGraphWnd::glColorRGB(COLORREF rgb) 
{
	glColor3f(
		float(GetRValue(rgb)) / 255, 
		float(GetGValue(rgb)) / 255, 
		float(GetBValue(rgb)) / 255);
}

// draw colorbar
void CglGraphWnd::PlotColorBar()
{	
	float red, green, blue;
	float bottomy = -0.7f;
	float gapy = bottomy * 2.f / 100.f;

	glPushMatrix();
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glShadeModel(GL_SMOOTH);
	glBegin(GL_QUADS);

	for (int i = 0; i < 100; i++) {
		getHeatMapColor((float)i / 100, &red, &green, &blue);
		glColor3f(red, green, blue);
		glVertex2f( 0.95, bottomy - gapy * i);			// LT
		glVertex2f( 1.00, bottomy - gapy * i);			// RT
		glVertex2f( 1.00, bottomy - gapy * (i+1));		// RB
		glVertex2f( 0.95, bottomy - gapy * (i+1));		// LB
	}
	glEnd();
	glPopMatrix();
}

// 3축 화살표
void CglGraphWnd::DrawAxisPivot()
{
	// draw carthesian axes
	glBegin(GL_LINES);
	// red x axis
	glColor3f(1.f, 0.f, 0.f);

	glVertex3f(-0.5f, -0.5f, -0.5f);
	glVertex3f(0.5f, -0.5f, -0.5f);

	glVertex3f(0.4f, -0.4f, -0.5f);
	glVertex3f(0.5f, -0.5f, -0.5f);
	glVertex3f(0.4f, -0.6f, -0.5f);
	glVertex3f(0.5f, -0.5f, -0.5f);
	// X label
	glVertex3f(0.8f, -0.6f, -0.5f);
	glVertex3f(0.7f, -0.5f, -0.5f);
	glVertex3f(0.7f, -0.6f, -0.5f);
	glVertex3f(0.8f, -0.5f, -0.5f);

	// green y axis
	glColor3f(0.0f, 1.0f, 0.0f);

	glVertex3f(-0.5f, -0.5f, -0.5f);
	glVertex3f(-0.5f, 0.5f, -0.5f);

	glVertex3f(-0.5f, 0.5f, -0.5f);
	glVertex3f(-0.4f, 0.4f, -0.5f);
	glVertex3f(-0.5f, 0.5f, -0.5f);
	glVertex3f(-0.6f, 0.4f, -0.5f);
	// y label
	glVertex3f(-0.5f, 0.7f, -0.5f);
	glVertex3f(-0.5f, 0.75f, -0.5f);
	glVertex3f(-0.5f, 0.75f, -0.5f);
	glVertex3f(-0.55f, 0.8f, -0.5f);
	glVertex3f(-0.55f, 0.8f, -0.5f);
	glVertex3f(-0.5f, 0.75f, -0.5f);
	glVertex3f(-0.5f, 0.75f, -0.5f);
	glVertex3f(-0.45f, 0.8f, -0.5f);

	// blue z axis
	glColor3f(0.f, 0.f, 1.f);
	glVertex3f(-0.5f, -0.5f, -0.5f);
	glVertex3f(-0.5f, -0.5f, 0.5f);

	glVertex3f(-0.5f, -0.5f, 0.5f);
	glVertex3f(-0.5f, -0.6f, 0.4f);
	glVertex3f(-0.5f, -0.5f, 0.5f);
	glVertex3f(-0.5f, -0.4f, 0.4f);
	// Z label
	glVertex3f(-0.5f, -0.6f, 0.7f);
	glVertex3f(-0.5f, -0.5f, 0.7f);
	glVertex3f(-0.5f, -0.5f, 0.7f);
	glVertex3f(-0.5f, -0.6f, 0.6f);
	glVertex3f(-0.5f, -0.6f, 0.6f);
	glVertex3f(-0.5f, -0.5f, 0.6f);
	glEnd();
}


void CglGraphWnd::DrawAxisGrid(HDC hdc)
{
	int i;
	CString str;
	glBegin(GL_LINES);
	glColor3f(0.8f, 0.8f, 0.8f);

	// Draw X Grid
	float gap = (m_ViewMax.x - m_ViewMin.x) / m_nGridX;
	for (i = 0; i <= m_nGridX; i++) {
		float x = ((float)i) / m_nGridX;
		// x axis on bottom (x-y)
		glVertex3f(x - 0.5f, -0.5f, -0.5f);
		glVertex3f(x - 0.5f, 0.5f, -0.5f);
		// x axis on side (x-z)
		glVertex3f(x - 0.5f, -0.5f, -0.5f);
		glVertex3f(x - 0.5f, -0.5f, 0.5f);
	}

	// Draw Y Grid	
	gap = (m_ViewMax.y - m_ViewMin.y) / m_nGridY;
	for (i = 0; i <= m_nGridY; i++) {
		float y = ((float)i) / m_nGridY;
		// y axis on bottom (x-y)
		glVertex3f(-0.5f, y - 0.5f, -0.5f);
		glVertex3f( 0.5f, y - 0.5f, -0.5f);
		// y axis on side (y-z)
		glVertex3f(-0.5f, y - 0.5f, -0.5f);
		glVertex3f(-0.5f, y - 0.5f, 0.5f);
	}

	// Draw Z Grid
	gap = (m_ViewMax.z - m_ViewMin.z) / m_nGridZ;
	for (i = 0; i <= m_nGridZ; i++) {
		float z = ((float)i) / m_nGridZ;
		// z axis on bottom (x-z)
		glVertex3f(-0.5f, -0.5f, z - 0.5f);
		glVertex3f( 0.5f, -0.5f, z - 0.5f);
		// z axis on side (y-z)
		glVertex3f(-0.5f, -0.5f, z - 0.5f);
		glVertex3f(-0.5f,  0.5f, z - 0.5f);		
	}

	glEnd();
}

void CglGraphWnd::DrawAxisLabels(HDC hdc)
{
	float x, y, z, gap;
	int i;
	CStringA str;
	CPoint3f pt;

	// Draw X Grid Label
	gap = (m_ViewMax.x - m_ViewMin.x) / m_nGridX;
	for (i = 0; i <= m_nGridX; i++)
	{
		x = ((float)i) / m_nGridX;
		str.Format("%g", m_ViewMin.x + gap * (float)i);
		PrintText(hdc, CPoint3f(x - 0.5f, 0.65f, -0.5f), str);
	}
	glColor3f(1.0f, 0.f, 0.f);
	PrintText(hdc, CPoint3f(0.0f, 0.8f, -0.5f), m_strXLabel);

	// Draw Y Grid Label
	gap = (m_ViewMax.y - m_ViewMin.y) / m_nGridY;
	for (i = 0; i <= m_nGridY; i++)
	{
		y = ((float)i) / m_nGridY;
		str.Format("%g", m_ViewMin.y + (gap * (float)i));
		PrintText(hdc, CPoint3f(0.65f, y - 0.5f, -0.5f), str);
	}
	glColor3f(0.0f, 5.f, 0.f);
	PrintText(hdc, CPoint3f(0.8f, 0.0f, -0.5f), m_strYLabel);

	// Draw Z Grid Label
	gap = (m_ViewMax.z - m_ViewMin.z) / m_nGridZ;
	for (i = 0; i <= m_nGridZ; i++)
	{
		z = ((float)i) / m_nGridZ;
		str.Format("%g", m_ViewMin.z + (gap * (float)i));
		PrintText(hdc, CPoint3f(0.6f, -0.5f, z - 0.5f), str);
	}
	glColor3f(0.0f, 0.f, 1.f);
	PrintText(hdc, CPoint3f(0.8f, -0.5f, 0.0f), m_strZLabel);
}

void CglGraphWnd::PrintText(HDC hdc,CPoint3f pt, CStringA str)
{
	glColor3f(0, 0, 0);
	// move to position
	glRasterPos3f(pt.x, pt.y, pt.z);
	// set up for a string-drawing display list call 
	glListBase(1000);
	// draw a string using font display lists 
	glCallLists(str.GetLength(), GL_UNSIGNED_BYTE, str);
}


unsigned char CglGraphWnd::ComponentFromIndex(int i, UINT nbits, UINT shift)
{
	unsigned char val;

	val = (unsigned char)(i >> shift);
	switch (nbits)
	{

	case 1:
		val &= 0x1;
		return oneto8[val];
	case 2:
		val &= 0x3;
		return twoto8[val];
	case 3:
		val &= 0x7;
		return threeto8[val];

	default:
		return 0;
	}
}


void CglGraphWnd::CreateRGBPalette(PIXELFORMATDESCRIPTOR* pfd)
{
	int numEntry = 1 << pfd->cColorBits;

	if (m_pPal) { delete[] m_pPal; m_pPal = NULL; }

	m_pPal = (PLOGPALETTE) new char[sizeof(LOGPALETTE) + numEntry * sizeof(PALETTEENTRY)];
	ATLASSERT(m_pPal != NULL);

	m_pPal->palVersion = 0x300;
	m_pPal->palNumEntries = numEntry;

	for (int i = 0; i < numEntry; i++)
	{
		m_pPal->palPalEntry[i].peRed = ComponentFromIndex(i, pfd->cRedBits, pfd->cRedShift);
		m_pPal->palPalEntry[i].peGreen = ComponentFromIndex(i, pfd->cGreenBits, pfd->cGreenShift);
		m_pPal->palPalEntry[i].peBlue = ComponentFromIndex(i, pfd->cBlueBits, pfd->cBlueShift);
		m_pPal->palPalEntry[i].peFlags = 0;
	}

	/* fix up the palette to include the default GDI palette */
	if ((pfd->cColorBits == 8) &&
		(pfd->cRedBits == 3) && (pfd->cRedShift == 0) &&
		(pfd->cGreenBits == 3) && (pfd->cGreenShift == 3) &&
		(pfd->cBlueBits == 2) && (pfd->cBlueShift == 6)
		)
	{
		for (int j = 1; j <= 12; j++)
			m_pPal->palPalEntry[ defaultOverride[j] ] = defaultPalEntry[j];
	}

	m_hPal = ::CreatePalette((LPLOGPALETTE)m_pPal);
}


void CglGraphWnd::addXYZ(float x, float y, float z)
{
	// add vertex point
	m_VertexList.push_back(CPoint3f(x, y, z)); 

	// set min, max
	if (m_DataMin.x > x) m_DataMin.x = x;
	if (m_DataMin.y > y) m_DataMin.y = y;
	if (m_DataMin.z > z) m_DataMin.z = z;

	if (m_DataMax.x < x) m_DataMax.x = x;
	if (m_DataMax.y < y) m_DataMax.y = y;
	if (m_DataMax.z < z) m_DataMax.z = z;

	// 입력된 데이터의 열 또는 행의 개수 계산, 한 묶음으로 관리
	if (m_VertexList.size() > 1) {
		if (m_VertexList[0].x == m_VertexList[1].x) m_NumStep = m_NumVertexY;	// y축 데이터 길이
		else m_NumStep = m_NumVertexX;		// x축 데이터 길이 만큼
	}
}

void CglGraphWnd::SetViewRange()
{
	// 범위가 없을 경우 재조정
	float gx=0, gy=0, gz=0;
	if (m_DataMin.x == m_DataMax.x) gx = 1.0f;
	if (m_DataMin.y == m_DataMax.y) gy = 1.0f;
	if (m_DataMin.z == m_DataMax.z) gz = 1.0f;

	// 화면 범위를 설정한다.
	SetViewRange(
		m_DataMin.x - gx, m_DataMax.x + gx,
		m_DataMin.y - gy, m_DataMax.y + gy,
		m_DataMin.z - gz, m_DataMax.z + gz);
}

void CglGraphWnd::SetViewRange(float xmin, float xmax, float ymin, float ymax, float zmin, float zmax)
{
	// set min,max of view
	m_ViewMin.x = floor(xmin);
	m_ViewMax.x = ceil(xmax);
	m_ViewMin.y = floor(ymin);
	m_ViewMax.y = ceil(ymax);
	m_ViewMin.z = floor(zmin);
	m_ViewMax.z = ceil(zmax);

	if (xmin >= xmax) m_ViewMax.x = xmin + 1;
	if (ymin >= ymax) m_ViewMax.y = ymin + 1;
	if (zmin >= zmax) m_ViewMax.z = zmin + 1;

	// set object size
	float xx = m_ViewMax.x - m_ViewMin.x;
	float yy = m_ViewMax.y - m_ViewMin.y;
	float zz = m_ViewMax.z - m_ViewMin.z;

	m_fMaxObjSize = 1;

	if (m_fMaxObjSize < xx) m_fMaxObjSize = xx;
	if (m_fMaxObjSize < yy) m_fMaxObjSize = yy;
	if (m_fMaxObjSize < zz) m_fMaxObjSize = zz;

	//m_fRadius = m_fNearPlane + m_fMaxObjSize / 2.5f;
}

void CglGraphWnd::Plot()
{
	if (m_nGraphType == G3D_SURFACE_LIGHT || m_nGraphType == G3D_TEAPOT) {
		for (int i = 0; i < 8; i++) {
			if (m_bUseLight[i])
			{
				glEnable(GL_LIGHTING);  // Lighting will be used
				glEnable(GL_LIGHT0 + i);    // Only one (first) source of light

				glLightfv(GL_LIGHT0 + i, GL_POSITION, m_fPosition[i]);
				glLightfv(GL_LIGHT0 + i, GL_AMBIENT, m_fAmbient[i]);
				glLightfv(GL_LIGHT0 + i, GL_DIFFUSE, m_fDiffuse[i]);
				glLightfv(GL_LIGHT0 + i, GL_SPECULAR, m_fSpecular[i]);
			}
		}
		if (m_bUseMaterial)
		{
			glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT, m_fMatAmbient);
			glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, m_fMatDiffuse);
			glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, m_fMatSpecular);
			glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, m_fMatShininess);
			glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, m_fMatEmission);
		}
	}

	if (m_nGraphType == G3D_LINES) PlotLine();
	else if (m_nGraphType == G3D_POINTS) PlotPoint();
	else if (m_nGraphType == G3D_TEAPOT) PlotTeapot();
	else if (m_nGraphType == G3D_MESH) PlotMesh();
	else if (m_nGraphType == G3D_SURFACE) PlotSurface();
	else if (m_nGraphType == G3D_SURFACE_LIGHT) PlotSurfaceLight();
	else PlotLine();

	// disable lighting
	if (glIsEnabled(GL_LIGHTING)) glDisable(GL_LIGHTING);
}

void CglGraphWnd::PlotLine()
{
	float red, green, blue;

	glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
	glLineWidth(0.05f);	
	glBegin(GL_LINE_STRIP);

	for (VERTEXVECTOR::iterator aPoint = m_VertexList.begin(); aPoint != m_VertexList.end(); aPoint++)
	{
		getHeatMapColor((aPoint->z - m_ViewMin.z) / (m_ViewMax.z - m_ViewMin.z), &red, &green, &blue);
		glColor3f(red, green, blue);

		glVertex3fInRange(&(*aPoint));	// glVertex3f(pt.x, pt.y, pt.z);
	}
	glEnd();
}

void CglGraphWnd::PlotPoint()
{
	float red, green, blue;

	glPolygonMode(GL_FRONT_AND_BACK, GL_POINT);
	glPointSize(4.5f);
	glColorRGB(RGB(255,0,0));
	glBegin(GL_POINTS);
		
	for (VERTEXVECTOR::iterator aPoint = m_VertexList.begin(); aPoint != m_VertexList.end(); aPoint++)
	{
		getHeatMapColor((aPoint->z - m_ViewMin.z) / (m_ViewMax.z - m_ViewMin.z), &red, &green, &blue);
		glColor3f(red, green, blue);

		glVertex3fInRange(&(*aPoint));	// glVertex3f(pt.x, pt.y, pt.z);
	}
	glEnd();
}

void CglGraphWnd::PlotTeapot()
{
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glShadeModel(GL_SMOOTH);

	// 데이터 범위
	m_DataMin = CPoint3f(0, 0, 0);
	m_DataMax = CPoint3f(8, 8, 8);

	glRotatef(0, 1.0f, 0.0f, 0.0f);
	glRotatef(90, 0.0f, 1.0f, 0.0f);
	glRotatef(90, 0.0f, 0.0f, 1.0f);

	glColor3f(0.0f, 0.4f, 1.0f);
	glutSolidTeapot(0.30);
}

void CglGraphWnd::PlotMesh()
{
	glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
	glShadeModel(GL_FLAT);
	glBegin(GL_QUADS);

	size_t i = 0, j, k, n;
	size_t size = m_VertexList.size();
	for (VERTEXVECTOR::iterator aPoint = m_VertexList.begin(); aPoint != m_VertexList.end(); aPoint++, i++)
	{
		j = i + m_NumStep; // 열 또는 행의 한 묶음길이
		k = j + 1;
		n = i + 1;

		// 마지막 행 또는 열 데이터는 더이상 사각형을 만들수 없어 제외한다.
		if (k == size) k--;
		if (k > size) continue;
		if (i > 0 && ((i + 1) % m_NumStep == 0)) continue;

		// Get coordinates of 4 vertices
		CPoint3f
			iPt = m_VertexList[i],
			jPt = m_VertexList[j],
			kPt = m_VertexList[k],
			nPt = m_VertexList[n];

		// 색깔 설정은 온도맵(heatmap)으로 설정한다.
		float red, green, blue, idx;
		if (m_DataMax.z == m_DataMin.z) idx = 0.5f;
		else idx = (iPt.z - m_DataMin.z) / (m_DataMax.z - m_DataMin.z);
		getHeatMapColor(idx, &red, &green, &blue);
		glColor3f(red, green, blue);

		// 사각형의 점을 CW 또는 CCW 방향으로 입력한다.
		glVertex3fInRange(&iPt);
		glVertex3fInRange(&jPt);
		glVertex3fInRange(&kPt);
		glVertex3fInRange(&nPt);
	}
	glEnd();

}

void CglGraphWnd::PlotSurfaceLight()
{
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glShadeModel(GL_SMOOTH);

	PlotObject();
}

void CglGraphWnd::PlotSurface()
{
	// Set the polygon filling mode
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glShadeModel(GL_SMOOTH);
	//glShadeModel(GL_FLAT);
	PlotObject();
}

// surface 구현을 위해 PointList의 각 4개의 점을 이용해서 삼각형 면을 그린다.
// http://math.hws.edu/bridgeman/courses/324/s06/doc/opengl.html
// http://www.videotutorialsrock.com/opengl_tutorial/terrain/text.php

void CglGraphWnd::PlotObject()
{
	glBegin(GL_TRIANGLE_STRIP);	// 연속된 3개의 점을 이용하여 삼각형을 구성한다.

	size_t i=0, j, k, n;
	size_t size = m_VertexList.size();
	for (VERTEXVECTOR::iterator aPoint = m_VertexList.begin(); aPoint != m_VertexList.end(); aPoint++, i++)
	{				
		// i, j, k, n ?4 indices of a quad. Counter Clockwise direction
		/*   1   3   5              i -- j
				v   v  \             :    :
				2   4   6 ...        n -- k
		*/
		j = i + m_NumStep; // 열 또는 행의 한 묶음길이
		k = j + 1;
		n = i + 1;

		// 마지막 행 또는 열 데이터는 더이상 삼각형을 만들 수 없어 제외한다.
		if (k == size) k--;
		if (k > size) continue;		

		// Get coordinates of 4 vertices
		CPoint3f
			iPt = m_VertexList[i],
			jPt = m_VertexList[j],
			kPt = m_VertexList[k],
			nPt = m_VertexList[n];

		// 색깔 설정은 온도맵(heatmap)으로 설정한다.
		float red, green, blue, idx;
		if (m_nGraphType == G3D_SURFACE_LIGHT) glColorRGB(m_SurfaceLightColor);
		else {
			if (m_DataMax.z == m_DataMin.z) idx = 0.5f;
			else idx = (iPt.z - m_DataMin.z) / (m_DataMax.z - m_DataMin.z);
			getHeatMapColor(idx, &red, &green, &blue);
			glColor3f(red, green, blue);
		}
		// printf("(%d) idx:%f, color: %f,%f,%f\n",i, (iPt.z - m_ViewMin.z) / (m_ViewMax.z - m_ViewMin.z),red, green, blue);

		// Set the normal vector 법선벡터 폴리곤 중앙에서 90도 각도로 위를 향함.
		// 두 개의 삼각형은 방향(CW,CCW)이 동일해야 한다.
		glNormal3f_Point(iPt, jPt, nPt);
		glVertex3fInRange(&iPt);
		glNormal3f_Point(nPt, jPt, kPt);
		glVertex3fInRange(&jPt);

		/* 삼각형을 구성할때 매 행에서 맨 오른쪽은 다시 왼쪽과 연결되는 현상(winding)을 제거해야 한다.
			https://www.learnopengles.com/tag/triangle-strips/
		   1  2  3  4  5
		   6  7  8  9  10
		   11 12 13 14 15
		   indexBuffer = { 1, 6, 2, 7, 3, 8, 4, 9, 5, 10, ..., 6, 11, 7, 12, 8, 13, 9, 14, 10, 15 }
		   indexBuffer = { 1, 6, 2, 7, 3, 8, 4, 9, 5, 10, {10, 6,} 6, 11, 7, 12, 8, 13, 9, 14, 10, 15 }
		*/

		// 맨 오른쪽 데이터를 끝내기를 한다.
		if (i>0 && ((i+1) % m_NumStep == 0)) {
			glVertex3fInRange(&jPt);
			glVertex3fInRange(&nPt);
		}

	}
	glEnd();
}

// 세점을 이용한 법선벡터(vx) https://funnypr.tistory.com/entry/OpenGL-Normal-Vector
// Normal vector https://www.khronos.org/opengl/wiki/Calculating_a_Surface_Normal
void CglGraphWnd::glNormal3f_Point(CPoint3f& iPt, CPoint3f& jPt, CPoint3f& nPt)
{
	float
		// Quad side lines vectors coordinates
		ax = iPt.x - nPt.x,
		ay = iPt.y - nPt.y,
		az = iPt.z - nPt.z,
		bx = jPt.x - iPt.x,
		by = jPt.y - iPt.y,
		bz = jPt.z - iPt.z,

		// Normal vector coordinates
		//vx = ay * bz,
		//vy = -bz * ax,
		//vz = ax * by,
		vx = ay * bz - az * by,
		vy = az * bx - ax * bz,
		vz = ax * by - ay * bx,

		// get Normal vector and Scale to unity
		v = float(sqrt(vx * vx + vy * vy + vz * vz));
	vx /= v;
	vy /= v;
	vz /= v;

	glNormal3f(vx, vy, vz);
}

// Heatmap color
void CglGraphWnd::getHeatMapColor(float value, float *red, float *green, float *blue)
{
	const int NUM_COLORS = 4;
	static float color[NUM_COLORS][3] = { {0,0,1}, {0,1,0}, {1,1,0}, {1,0,0} };
	// A static array of 4 colors:  (blue,   green,  yellow,  red) using {r,g,b} for each.

	int idx1;        // |-- Our desired color will be between these two indexes in "color".
	int idx2;        // |
	float fractBetween = 0;  // Fraction between "idx1" and "idx2" where our value is.

	if (value <= 0) { idx1 = idx2 = 0; }    // accounts for an input <=0
	else if (value >= 1) { idx1 = idx2 = NUM_COLORS - 1; }    // accounts for an input >=0
	else
	{
		value = value * (NUM_COLORS - 1);        // Will multiply value by 3.
		idx1 = floor(value);                  // Our desired color will be after this index.
		idx2 = idx1 + 1;                        // ... and before this index (inclusive).
		fractBetween = value - float(idx1);    // Distance between the two indexes (0-1).
	}

	*red = (color[idx2][0] - color[idx1][0])*fractBetween + color[idx1][0];
	*green = (color[idx2][1] - color[idx1][1])*fractBetween + color[idx1][1];
	*blue = (color[idx2][2] - color[idx1][2])*fractBetween + color[idx1][2];
}


void CglGraphWnd::glVertex3fInRange(CPoint3f *point)
{
	float xF = m_ViewMax.x - m_ViewMin.x;
	float yF = m_ViewMax.y - m_ViewMin.y;
	float zF = m_ViewMax.z - m_ViewMin.z;

	CPoint3f result;

	result.x = (point->x - m_ViewMin.x) / xF - 0.5f;
	result.y = (point->y - m_ViewMin.y) / yF - 0.5f;
	result.z = (point->z - m_ViewMin.z) / zF - 0.5f;

	glVertex3f(result.x, result.y, result.z);
}

//접근 위해서 만든 함수
void CglGraphWnd::SetPointCloudMode()
{
	m_NumVertexX = (unsigned int)m_VertexList.size();
	m_NumVertexY = 1;
	m_NumStep = m_NumVertexX;
}
