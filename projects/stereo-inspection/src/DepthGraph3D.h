


#pragma once

#include <afxwin.h>
#include <opencv2/core.hpp>

#include <vector>

using namespace cv;
using namespace std;

enum Graph3DType
{
	G3D_LINES = 0,
	G3D_MESH,
	G3D_SURFACE,
	G3D_SURFACE_LIGHT
};

enum Graph3DTrackState
{
	G3D_ROTATE = 0,
	G3D_PAN
};


class CDepthGraph3D : public CWnd
{
public:
	CDepthGraph3D();
	virtual ~CDepthGraph3D();

	BOOL Create(
		LPCTSTR lpszClassName,
		LPCTSTR lpszWindowName,
		DWORD dwStyle,
		const RECT& rect,
		CWnd* pParentWnd,
		UINT nID,
		CCreateContext* pContext = nullptr);

	void InitGraph();
	void addXYZ(float x, float y, float z);
	void SetViewRange();
	void SetDepthMap(const Mat& depth32f, double referenceDepthMm, int sampleX = 80, int sampleY = 45);
	void ShowTestSurface();
	void ResetView();

	int m_nGraphType;
	int m_nTrackState;
	int m_NumVertexX;
	int m_NumVertexY;

protected:
	afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);
	afx_msg void OnDestroy();
	afx_msg void OnPaint();
	afx_msg BOOL OnEraseBkgnd(CDC* pDC);
	afx_msg void OnSize(UINT nType, int cx, int cy);
	afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
	afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
	afx_msg void OnMouseMove(UINT nFlags, CPoint point);
	afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
	afx_msg void OnLButtonDblClk(UINT nFlags, CPoint point);
	DECLARE_MESSAGE_MAP()

private:
	struct GraphVertex
	{
		float x = 0.0f;
		float y = 0.0f;
		float z = 0.0f;
		bool valid = false;
	};

	bool InitializeOpenGL();
	void ReleaseOpenGL();
	void RenderScene();
	void RenderAxes() const;
	void RenderLines() const;
	void RenderMesh() const;
	void RenderSurface(bool useLight) const;
	void EmitVertex(const GraphVertex& vertex) const;
	void SetHeightColor(float z) const;
	bool GetVertex(int x, int y, GraphVertex& vertex) const;
	float NormalizeToRange(float value, float minValue, float maxValue, float newMin, float newMax) const;
	float Normalize01(float value, float minValue, float maxValue) const;

	HDC m_hDC;
	HGLRC m_hGLRC;
	bool m_glReady;
	bool m_isDragging;
	CPoint m_lastMousePoint;
	float m_rotateX;
	float m_rotateY;
	float m_zoom;
	float m_minX;
	float m_maxX;
	float m_minY;
	float m_maxY;
	float m_minZ;
	float m_maxZ;
	vector<GraphVertex> m_vertices;
};

