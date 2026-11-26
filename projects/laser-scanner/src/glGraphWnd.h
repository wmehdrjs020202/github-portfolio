// -------------------------------------------------------------------
//

#pragma once

#include <atlctl.h>
#include <vector>
#include <math.h>

//Add support for OpenGL headers. 
#include <gl/gl.h>
#include <gl/glu.h>
#include "gl/glaux.h"
#include "gl/glut.h"

#pragma warning(disable: 4996)	// _CRT_SECURE_NO_WARNINGS

//Add support for OpenGL libs
//#pragma comment(lib, "../gl/opengl32.lib")
//#pragma comment(lib, "../gl/glut32.lib")	// x86모드
//#pragma comment(lib, "../gl/glaux.lib")

using namespace std;

#define MAX_INIT_VALUE	-100000
#define MIN_INIT_VALUE	100000

enum TRACKMODESTATE { G3D_ZOOM, G3D_ROTATE, G3D_PAN };
enum PROJECTIONSTYLE { G3D_PERSPECTIVE, G3D_ORTHOGRAPHIC };
enum BORDERSTYLE { G3D_BUMP = 1, G3D_ETHED, G3D_RAISED };
enum GRAPHTYPE { 
	G3D_LINES, 
	G3D_POINTS, 
	G3D_LINEPOINTS, 
	G3D_MESH,			// MESH는 면이 없는 wire 프레임
	G3D_SURFACE,		// 3차원 곡면 플롯
	G3D_SURFACE_LIGHT,	// smooth 모드 surface
	G3D_TEAPOT };

// -------------------------------------------------------------------
// Define a template class for a vector of 3D Points.

class CPoint3f
{
public:
	float x, y, z;
	CPoint3f() { x = y = z = 0; }
	CPoint3f(float c1, float c2, float c3) { x = c1; y = c2; z = c3; }
	CPoint3f& operator=(const CPoint3f& pt) { x = pt.x; z = pt.z; y = pt.y; return *this; }
	CPoint3f(const CPoint3f& pt) { *this = pt; }
	void Translate(float cx, float cy, float cz) { x += cx; y += cy; z += cz; }
};
typedef vector<CPoint3f> VERTEXVECTOR;



// -------------------------------------------------------------------
// glGraphWnd

class CglGraphWnd : public CWnd
{
	DECLARE_DYNAMIC(CglGraphWnd)

public:
	CglGraphWnd();
	virtual ~CglGraphWnd();


	// --------------------------------------------------------------
private:
	// Light parameters
	BOOL m_bUseLight[8];
	GLfloat m_fPosition[8][4];
	GLfloat m_fAmbient[8][4];
	GLfloat m_fDiffuse[8][4];
	GLfloat m_fSpecular[8][4];
	// Material parameters
	BOOL m_bUseMaterial;
	GLfloat m_fMatAmbient[4];
	GLfloat m_fMatDiffuse[4];
	GLfloat m_fMatSpecular[4];
	GLfloat m_fMatEmission[4];
	GLfloat m_fMatShininess;
public:
	void setLight(int num, GLfloat* position, GLfloat*  ambient, GLfloat* diffuse, GLfloat* specular);
	void setMaterial(GLfloat* mat_ambient, GLfloat*  mat_diffuse, GLfloat*  mat_specular, GLfloat*  mat_emission, GLfloat mat_shininess);

	// --------------------------------------------------------------
	// vertex 정보
	VERTEXVECTOR m_VertexList;
	unsigned int m_NumVertexX;	// x축 크기
	unsigned int m_NumVertexY;	// y축 크기
	//접근위해 만들기
	void SetPointCloudMode();


private:
	unsigned int m_NumStep;		// x축 또는 y축으로 입력된 데이터와 구분길이 (중요!!)

	CPoint3f m_DataMin, m_DataMax;	// 데이터 영역
	CPoint3f m_ViewMin, m_ViewMax;	// 화면 영역
	
public:
	void SetViewRange();	// view 범위 설정
	void SetViewRange(float xmin, float xmax, float ymin, float ymax, float zmin, float zmax);
	void addXYZ(float x, float y, float z);	// 데이터 (vertex point) 추가하기


	// --------------------------------------------------------------
	// 그래프 속성 line and point parameters
	//COLORREF m_LineColor;	// 선 색
	//COLORREF m_PointColor;// 점 색
	//GLfloat  m_LineWidth;	// 선 두께
	//GLfloat  m_PointSize;	// 점 크기
	GRAPHTYPE m_nGraphType;	// 그래프 타입
	COLORREF m_SurfaceLightColor;	// SurfaceLight 색

	// --------------------------------------------------------------
	// camera projection
	long m_nProjection;		// 투명 방식, perspectiv, orthographic
	GLfloat m_fNearPlane;	// 가까운 면
	GLfloat m_fFarPlane;	// 먼 면
	GLfloat m_fMaxObjSize;	// 물체 크기
	GLfloat m_fAspect;		// 비율
	float m_fRadius;		// 반경

	// --------------------------------------------------------------
	// 그래프 화면 제어 및 변수들 
	BOOL m_bMouseCaptured;
	int m_nTrackState;	// 마우스로 track할 때 상태
	int m_xPos;				// 마우스 전 좌표	
	int m_yPos;
	GLfloat m_wAngleX;		// 그래프 회전각도
	GLfloat m_wAngleY;
	GLfloat m_wAngleZ;
	GLfloat m_PanX, m_PanY;	// Pan functin

	// 그리드
	int m_nGridX; 	// XGridNumber	1~10
	int m_nGridY;	// YGridNumber	1~10
	int m_nGridZ;   // ZGridNumber	1~10

	// 레이블 - CStringA는 사용하면 Ascii코드이며, CString은 unicode이다.
	CStringA m_strXLabel;
	CStringA m_strYLabel;
	CStringA m_strZLabel;

private:
	// --------------------------------------------------------------
	// 렌더링 context와 palette 생성하기
	HGLRC m_hrc;		// rendering context
	HPALETTE m_hPal;	// palette handle
	LOGPALETTE *m_pPal;	// palette info
	void CreateContext(HDC hdc, RECT& rc);
	void CreateRGBPalette(PIXELFORMATDESCRIPTOR* pfd);
	unsigned char ComponentFromIndex(int i, UINT nbits, UINT shift);	// palette 구할때 index값에 따른 shift값 구하기

public:
	// --------------------------------------------------------------
	// 그래프 그리기
	void InitGraph();
	void DrawAxisPivot();
	void DrawAxisGrid(HDC hdc);
	void DrawAxisLabels(HDC hdc);	
	void Plot();
	void PlotLine();
	void PlotPoint();
	void PlotTeapot();
	void PlotMesh();
	void PlotSurface();
	void PlotSurfaceLight();
	void PlotObject();
	void PlotColorBar();	// 컬러바

private:
	void glNormal3f_Point(CPoint3f& iPt, CPoint3f& jPt, CPoint3f& nPt);	// normal 구하기
	void PrintText(HDC hdc, CPoint3f pt, CStringA str);
	void glVertex3fInRange(CPoint3f *point);	// 그래프 크기를 [0..1] 범위로 조정하여 출력한다.
	void getHeatMapColor(float value, float *red, float *green, float *blue);	// heatcolor 색 구하기
	void glColorRGB(COLORREF rgb);

protected:
	DECLARE_MESSAGE_MAP()
public:
	afx_msg void OnSize(UINT nType, int cx, int cy);
	afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);
	afx_msg void OnDestroy();
	afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
	afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
	afx_msg void OnMouseMove(UINT nFlags, CPoint point);
	afx_msg void OnPaint();
};


