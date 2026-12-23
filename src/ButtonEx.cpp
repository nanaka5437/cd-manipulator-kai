// ButtonEx.cpp : 実装ファイル
//

#include "stdafx.h"
#include "CDM.h"
#include "ButtonEx.h"
#include "DarkMode.h"
#include "Setting.h"


// CButtonEx

IMPLEMENT_DYNAMIC(CButtonEx, CButton)
CButtonEx::CButtonEx()
{
}

CButtonEx::~CButtonEx()
{
}


BEGIN_MESSAGE_MAP(CButtonEx, CButton)
	ON_WM_MOUSEMOVE()
	ON_WM_PAINT()
	ON_WM_MOUSELEAVE()
END_MESSAGE_MAP()



// CButtonEx メッセージ ハンドラ


void CButtonEx::OnMouseMove(UINT nFlags, CPoint point)
{
	// TODO : ここにメッセージ ハンドラ コードを追加するか、既定の処理を呼び出します。
	CButton::OnMouseMove(nFlags, point);
	if (DarkMode_IsDark()) {
		TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, m_hWnd, 0 };
		TrackMouseEvent(&track);
		Invalidate(FALSE);
	}
	if(CWnd *parent = GetParent()){
		parent->SendMessage(WM_MOUSEMOVE,nFlags,MAKELPARAM(point.x,point.y));
	}
}

void CButtonEx::OnPaint()
{
    if (theSetting.m_SkinFile.IsEmpty() && DarkMode_PaintBitmapButton(m_hWnd, GetBitmap())) return;
    Default();
}

void CButtonEx::OnMouseLeave()
{
    Invalidate(FALSE);
}
