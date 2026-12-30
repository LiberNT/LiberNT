/*
 * COPYRIGHT:        See COPYING in the top level directory
 * COPYRIGHT:        Copyright 2026 Earzu Chan
 * PROJECT:          ReactOS Win32k subsystem
 * PURPOSE:          Win32ss internal drawing support.
 * FILE:             win32ss/user/ntuser/draw.c
 * PROGRAMER:        
 */

//
//	Original code from Wine see user32/windows/draw.c.
//
//

#include <win32k.h>
#include <classicdraw.h>
DBG_DEFAULT_CHANNEL(UserDefwnd);

BOOL FASTCALL UITOOLS95_DrawFrameMenu(HDC dc, LPRECT r, UINT uFlags)
{
    UINT Kind = uFlags & 0x1f;
    HBRUSH Brush;
    BOOL TempBrush = FALSE;
    BOOL Ret;

    ASSERT(dc != NULL);
    ASSERT(r != NULL);

    if (Kind == DFCS_MENUARROWUP || Kind == DFCS_MENUARROWDOWN)
    {
        Brush = IntGetSysColorBrush((uFlags & DFCS_INACTIVE) ? COLOR_BTNSHADOW : COLOR_BTNTEXT);
    }
    else
    {
        COLORREF Color = GreGetTextColor(dc);
        if (Color == RGB(0, 0, 0))
        {
            Brush = (HBRUSH)NtGdiGetStockObject(BLACK_BRUSH);
        }
        else
        {
            Brush = IntGdiCreateSolidBrush(Color);
            TempBrush = (Brush != NULL);
            if (!Brush)
                Brush = (HBRUSH)NtGdiGetStockObject(BLACK_BRUSH);
        }
    }

    Ret = CD_DrawFrameMenuGlyph(dc, r, uFlags, Brush);

    if (TempBrush)
        NtGdiDeleteObjectApp(Brush);

    return Ret;
}

//
//
//	Win32ss API support.
//
//


INT WINAPI
FrameRect(HDC hDC, CONST RECT *lprc, HBRUSH hbr)
{
    HBRUSH oldbrush;
    RECT r = *lprc;

    if ((r.right <= r.left) || (r.bottom <= r.top)) return 0;
    if (!(oldbrush = NtGdiSelectBrush(hDC, hbr))) return 0;

    NtGdiPatBlt(hDC, r.left, r.top, 1, r.bottom - r.top, PATCOPY);
    NtGdiPatBlt(hDC, r.right - 1, r.top, 1, r.bottom - r.top, PATCOPY);
    NtGdiPatBlt(hDC, r.left, r.top, r.right - r.left, 1, PATCOPY);
    NtGdiPatBlt(hDC, r.left, r.bottom - 1, r.right - r.left, 1, PATCOPY);

    NtGdiSelectBrush(hDC, oldbrush);
    return TRUE;
}


INT WINAPI
FillRect(HDC hDC, CONST RECT *lprc, HBRUSH hbr)
{
    BOOL Ret;
    HBRUSH prevhbr = NULL;

    /* Select brush if specified */
    if (hbr)
    {
        /* Handle system colors */
        if (hbr <= (HBRUSH)(COLOR_MENUBAR + 1))
            hbr = IntGetSysColorBrush(PtrToUlong(hbr) - 1);
        
        prevhbr = NtGdiSelectBrush(hDC, hbr);
        if (prevhbr == NULL)
            return (INT)FALSE;
    }

    Ret = NtGdiPatBlt(hDC, lprc->left, lprc->top, lprc->right - lprc->left,
                 lprc->bottom - lprc->top, PATCOPY);

    /* Select old brush */
    if (prevhbr)
        NtGdiSelectBrush(hDC, prevhbr);

    return (INT)Ret;
}

BOOL WINAPI
DrawEdge(HDC hDC, LPRECT rc, UINT edge, UINT flags)
{
    INT Width;

    ASSERT(hDC != NULL);
    ASSERT(rc != NULL);

    Width = CD_GetEdgeWidth(hDC);
    if (flags & BF_DIAGONAL)
        return CD_DrawDiagEdge(hDC, rc, edge, flags, (UINT)Width);
    else
        return CD_DrawRectEdge(hDC, rc, edge, flags, (UINT)Width);
}

BOOL WINAPI
DrawFrameControl(HDC hDC, LPRECT rc, UINT uType, UINT uState)
{
    ASSERT(hDC != NULL);
    ASSERT(rc != NULL);

    switch(uType)
    {
        case DFC_BUTTON:
            return CD_DrawFrameButton(hDC, rc, uState);
        case DFC_CAPTION:
            return CD_DrawFrameCaption(hDC, rc, uState);
        case DFC_MENU:
        {
            HBRUSH Brush;

            if (uState & (DFCS_MENUARROWUP | DFCS_MENUARROWDOWN))
            {
                if (!(uState & DFCS_TRANSPARENT))
                    FillRect(hDC, rc, IntGetSysColorBrush(COLOR_MENU)); /* Fill by menu color */
                Brush = IntGetSysColorBrush((uState & DFCS_INACTIVE) ? COLOR_BTNSHADOW : COLOR_BTNTEXT);
            }
            else
            {
                FillRect(hDC, rc, (HBRUSH)NtGdiGetStockObject(WHITE_BRUSH)); /* Fill by white */
                Brush = (HBRUSH)NtGdiGetStockObject(BLACK_BRUSH);
            }

            return CD_DrawFrameMenuGlyph(hDC, rc, uState, Brush);
        }
#if 0
        case DFC_POPUPMENU:
            UNIMPLEMENTED;
            break;
#endif
        case DFC_SCROLL:
            return CD_DrawFrameScroll(hDC, rc, uState);
    }
    WARN("DrawFrameControl: unsupported type %u\n", uType);
    return FALSE;
}

