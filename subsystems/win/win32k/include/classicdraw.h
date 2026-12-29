/*
 * PROJECT:     LiberNT Win32k / User32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DPI-aware pure-GDI hard-edge geometry drawing for Classic edges and controls
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 * COPYRIGHT:   Copyright 2026 Earzu Chan
 */

#pragma once

#ifndef CD_MIN
#define CD_MIN(a, b) (((a) < (b)) ? (a) : (b))
#endif
#ifndef CD_MAX
#define CD_MAX(a, b) (((a) > (b)) ? (a) : (b))
#endif

#ifdef _WIN32K_
#define CD_GetSysColor(idx)            IntGetSysColor(idx)
#define CD_GetSysColorBrush(idx)       IntGetSysColorBrush(idx)
#define CD_GetGrayBrush()              (gpsi->hbrGray)
#define CD_FillRect(hdc, lprc, hbr)    FillRect(hdc, lprc, hbr)
#define CD_PatBlt(hdc, x, y, w, h, r)  NtGdiPatBlt(hdc, x, y, w, h, r)
#define CD_SelectBrush(hdc, hbr)       ((HBRUSH)NtGdiSelectBrush(hdc, hbr))
#define CD_GetStockBrush(id)           ((HBRUSH)NtGdiGetStockObject(id))
#define CD_GetBkColor(hdc)             GreGetBkColor(hdc)
#define CD_SetBkColor(hdc, clr)        IntGdiSetBkColor(hdc, clr)
#define CD_GetBkMode(hdc)              GreGetBkMode(hdc)
#define CD_SetBkMode(hdc, mode)        IntGdiSetBkMode(hdc, mode)
#define CD_IsClassicMode()             IS_CLASSIC_MODE()
#else
#define CD_GetSysColor(idx)            GetSysColor(idx)
#define CD_GetSysColorBrush(idx)       GetSysColorBrush(idx)
#define CD_GetGrayBrush()              UserGetGrayBrush()
#define CD_FillRect(hdc, lprc, hbr)    FillRect(hdc, lprc, hbr)
#define CD_PatBlt(hdc, x, y, w, h, r)  PatBlt(hdc, x, y, w, h, r)
#define CD_SelectBrush(hdc, hbr)       ((HBRUSH)SelectObject(hdc, hbr))
#define CD_GetStockBrush(id)           ((HBRUSH)GetStockObject(id))
#define CD_GetBkColor(hdc)             GetBkColor(hdc)
#define CD_SetBkColor(hdc, clr)        SetBkColor(hdc, clr)
#define CD_GetBkMode(hdc)              GetBkMode(hdc)
#define CD_SetBkMode(hdc, mode)        SetBkMode(hdc, mode)
#define CD_IsClassicMode()             User32IsClassicMode()
#endif

static const signed char cd_LTInnerNormal[] = {
    -1, -1,                 -1,                 -1,
    -1, COLOR_BTNHIGHLIGHT, COLOR_BTNHIGHLIGHT, -1,
    -1, COLOR_3DDKSHADOW,   COLOR_3DDKSHADOW,   -1,
    -1, -1,                 -1,                 -1
};

static const signed char cd_LTOuterNormal[] = {
    -1,                 COLOR_3DLIGHT, COLOR_BTNSHADOW, -1,
    COLOR_BTNHIGHLIGHT, COLOR_3DLIGHT, COLOR_BTNSHADOW, -1,
    COLOR_3DDKSHADOW,   COLOR_3DLIGHT, COLOR_BTNSHADOW, -1,
    -1,                 COLOR_3DLIGHT, COLOR_BTNSHADOW, -1
};

static const signed char cd_RBInnerNormal[] = {
    -1, -1,              -1,              -1,
    -1, COLOR_BTNSHADOW, COLOR_BTNSHADOW, -1,
    -1, COLOR_3DLIGHT,   COLOR_3DLIGHT,   -1,
    -1, -1,              -1,              -1
};

static const signed char cd_RBOuterNormal[] = {
    -1,              COLOR_3DDKSHADOW, COLOR_BTNHIGHLIGHT, -1,
    COLOR_BTNSHADOW, COLOR_3DDKSHADOW, COLOR_BTNHIGHLIGHT, -1,
    COLOR_3DLIGHT,   COLOR_3DDKSHADOW, COLOR_BTNHIGHLIGHT, -1,
    -1,              COLOR_3DDKSHADOW, COLOR_BTNHIGHLIGHT, -1
};

static const signed char cd_LTInnerSoft[] = {
    -1,              -1,            -1,              -1,
    -1,              COLOR_3DLIGHT, COLOR_3DLIGHT,   -1,
    -1,              COLOR_BTNSHADOW, COLOR_BTNSHADOW, -1,
    -1,              -1,            -1,              -1
};

static const signed char cd_LTOuterSoft[] = {
    -1,              COLOR_BTNHIGHLIGHT, COLOR_3DDKSHADOW, -1,
    COLOR_3DLIGHT,   COLOR_BTNHIGHLIGHT, COLOR_3DDKSHADOW, -1,
    COLOR_BTNSHADOW, COLOR_BTNHIGHLIGHT, COLOR_3DDKSHADOW, -1,
    -1,              COLOR_BTNHIGHLIGHT, COLOR_3DDKSHADOW, -1
};

#define cd_RBInnerSoft cd_RBInnerNormal
#define cd_RBOuterSoft cd_RBOuterNormal

static const signed char cd_LTRBOuterMono[] = {
    -1,           COLOR_WINDOWFRAME, COLOR_WINDOWFRAME, COLOR_WINDOWFRAME,
    COLOR_WINDOW, COLOR_WINDOWFRAME, COLOR_WINDOWFRAME, COLOR_WINDOWFRAME,
    COLOR_WINDOW, COLOR_WINDOWFRAME, COLOR_WINDOWFRAME, COLOR_WINDOWFRAME,
    COLOR_WINDOW, COLOR_WINDOWFRAME, COLOR_WINDOWFRAME, COLOR_WINDOWFRAME
};

static const signed char cd_LTRBInnerMono[] = {
    -1, -1,           -1,           -1,
    -1, COLOR_WINDOW, COLOR_WINDOW, COLOR_WINDOW,
    -1, COLOR_WINDOW, COLOR_WINDOW, COLOR_WINDOW,
    -1, COLOR_WINDOW, COLOR_WINDOW, COLOR_WINDOW
};

static const signed char cd_LTRBOuterFlat[] = {
    -1,            COLOR_BTNSHADOW, COLOR_BTNSHADOW, COLOR_BTNSHADOW,
    COLOR_BTNFACE, COLOR_BTNSHADOW, COLOR_BTNSHADOW, COLOR_BTNSHADOW,
    COLOR_BTNFACE, COLOR_BTNSHADOW, COLOR_BTNSHADOW, COLOR_BTNSHADOW,
    COLOR_BTNFACE, COLOR_BTNSHADOW, COLOR_BTNSHADOW, COLOR_BTNSHADOW
};

static const signed char cd_LTRBInnerFlat[] = {
    -1, -1,            -1,            -1,
    -1, COLOR_BTNFACE, COLOR_BTNFACE, COLOR_BTNFACE,
    -1, COLOR_BTNFACE, COLOR_BTNFACE, COLOR_BTNFACE,
    -1, COLOR_BTNFACE, COLOR_BTNFACE, COLOR_BTNFACE
};

static UINT
CD_GetDCDpi(HDC hdc)
{
#ifdef _WIN32K_
    HWND hWnd;
    PWND Wnd;

    if (UserDpiIsPhysicalDC(hdc) || GreGetMapMode(hdc) == MM_ANISOTROPIC)
        return UserGetSystemDpi();
    hWnd = IntWindowFromDC(hdc);
    Wnd = hWnd ? ValidateHwndNoErr(hWnd) : NULL;
    if (Wnd)
        return UserDpiIsVirtualWindow(Wnd) ? USER_SYSTEM_DPI_DEFAULT : UserGetSystemDpi();
    if (UserDpiIsVirtualThread(PsGetCurrentThreadWin32Thread()))
        return USER_SYSTEM_DPI_DEFAULT;
    return UserGetSystemDpi();
#else
    HWND hWnd = WindowFromDC(hdc);
    UINT Dpi = hWnd ? GetDpiForWindow(hWnd) : GetDpiForSystem();

    return Dpi ? Dpi : USER_DEFAULT_SCREEN_DPI;
#endif
}

static INT
CD_ScaleFromDpi(UINT Dpi)
{
    INT Scale = (INT)((Dpi + 48) / 96);

    return CD_MAX(1, Scale);
}

static INT
CD_GetEdgeWidth(HDC hdc)
{
    if (!CD_IsClassicMode())
        return 1;
    return CD_ScaleFromDpi(CD_GetDCDpi(hdc));
}

static __inline INT
CD_GetControlScale(HDC hdc, const RECT *rc, INT BaseSize)
{
    INT DpiScale = CD_ScaleFromDpi(CD_GetDCDpi(hdc));
    INT RectScale = 1;

    if (rc && BaseSize > 0)
    {
        INT Width = rc->right - rc->left;
        INT Height = rc->bottom - rc->top;
        INT MinDim = CD_MIN(Width, Height);

        if (MinDim > 0)
            RectScale = CD_MAX(1, (MinDim + BaseSize / 2) / BaseSize);
    }
    return CD_MAX(DpiScale, RectScale);
}

static VOID
CD_FillSolidRect(HDC hdc, INT x, INT y, INT w, INT h, HBRUSH hbr)
{
    HBRUSH OldBrush;

    if (w <= 0 || h <= 0 || !hbr)
        return;
    OldBrush = CD_SelectBrush(hdc, hbr);
    CD_PatBlt(hdc, x, y, w, h, PATCOPY);
    if (OldBrush)
        CD_SelectBrush(hdc, OldBrush);
}

static BOOL
CD_DrawDiagEdge(HDC hdc, LPRECT rc, UINT uType, UINT uFlags, UINT width)
{
    signed char InnerI, OuterI;
    HBRUSH InnerBrush, OuterBrush;
    INT Width = rc->right - rc->left;
    INT Height = rc->bottom - rc->top;
    INT SmallDiam = CD_MIN(Width, Height);
    INT px, py, i, step;
    INT add;
    BOOL retval = !(((uType & BDR_INNER) == BDR_INNER || (uType & BDR_OUTER) == BDR_OUTER) &&
                    !(uFlags & (BF_FLAT | BF_MONO)));

    if (SmallDiam <= 0)
        return retval;
    if (width < 1)
        width = 1;

    add = (cd_LTRBInnerMono[uType & (BDR_INNER | BDR_OUTER)] != -1 ? (INT)width : 0) +
          (cd_LTRBOuterMono[uType & (BDR_INNER | BDR_OUTER)] != -1 ? (INT)width : 0);

    if (uFlags & BF_MONO)
    {
        InnerI = cd_LTRBInnerMono[uType & (BDR_INNER | BDR_OUTER)];
        OuterI = cd_LTRBOuterMono[uType & (BDR_INNER | BDR_OUTER)];
    }
    else if (uFlags & BF_FLAT)
    {
        InnerI = cd_LTRBInnerFlat[uType & (BDR_INNER | BDR_OUTER)];
        OuterI = cd_LTRBOuterFlat[uType & (BDR_INNER | BDR_OUTER)];
    }
    else if (uFlags & BF_SOFT)
    {
        if (uFlags & BF_BOTTOM)
        {
            InnerI = cd_RBInnerSoft[uType & (BDR_INNER | BDR_OUTER)];
            OuterI = cd_RBOuterSoft[uType & (BDR_INNER | BDR_OUTER)];
        }
        else
        {
            InnerI = cd_LTInnerSoft[uType & (BDR_INNER | BDR_OUTER)];
            OuterI = cd_LTOuterSoft[uType & (BDR_INNER | BDR_OUTER)];
        }
    }
    else
    {
        if (uFlags & BF_BOTTOM)
        {
            InnerI = cd_RBInnerNormal[uType & (BDR_INNER | BDR_OUTER)];
            OuterI = cd_RBOuterNormal[uType & (BDR_INNER | BDR_OUTER)];
        }
        else
        {
            InnerI = cd_LTInnerNormal[uType & (BDR_INNER | BDR_OUTER)];
            OuterI = cd_LTOuterNormal[uType & (BDR_INNER | BDR_OUTER)];
        }
    }

    OuterBrush = OuterI != -1 ? CD_GetSysColorBrush(OuterI) : NULL;
    InnerBrush = InnerI != -1 ? CD_GetSysColorBrush(InnerI) : NULL;

    if (uFlags & BF_MIDDLE)
    {
        HBRUSH MidBrush = CD_GetSysColorBrush((uFlags & BF_MONO) ? COLOR_WINDOW : COLOR_BTNFACE);

        for (i = 0; i < SmallDiam; i++)
        {
            INT x0, x1, y0;

            switch (uFlags & BF_RECT)
            {
                case BF_TOPRIGHT:
                    x0 = rc->left + i;
                    x1 = rc->right;
                    y0 = rc->top + i;
                    break;
                case BF_BOTTOMLEFT:
                    x0 = rc->left;
                    x1 = rc->left + i + 1;
                    y0 = rc->top + i;
                    break;
                case BF_BOTTOMRIGHT:
                    x0 = rc->right - 1 - i;
                    x1 = rc->right;
                    y0 = rc->top + i;
                    break;
                default: /* BF_TOPLEFT */
                    x0 = rc->left;
                    x1 = rc->right - i;
                    y0 = rc->top + i;
                    break;
            }
            CD_FillSolidRect(hdc, x0, y0, x1 - x0, 1, MidBrush);
        }
    }

    for (step = 0; step < 2; step++)
    {
        HBRUSH CurBrush = step == 0 ? OuterBrush : InnerBrush;
        INT inset = step == 0 ? 0 : (INT)width;
        INT span = SmallDiam - 2 * inset;

        if (!CurBrush || span <= 0)
            continue;
        for (i = 0; i < span; i++)
        {
            switch (uFlags & BF_RECT)
            {
                case BF_TOPRIGHT:
                case BF_BOTTOMLEFT:
                    px = rc->left + inset + i;
                    py = rc->top + inset + i;
                    break;
                default: /* BF_TOPLEFT / BF_BOTTOMRIGHT */
                    px = rc->right - 1 - inset - i;
                    py = rc->top + inset + i;
                    break;
            }
            CD_FillSolidRect(hdc, px, py, (INT)width, 1, CurBrush);
        }
    }

    if (retval && (uFlags & BF_ADJUST))
    {
        for (i = 0; i < add && Width > 0 && Height > 0; ++i)
        {
            INT dx = CD_MAX(1, Width / Height);
            INT dy = CD_MAX(1, Height / Width);

            if (uFlags & BF_TOP)
                rc->left += dx;
            else
                rc->right -= dx;
            if (uFlags & BF_RIGHT)
                rc->top += dy;
            else
                rc->bottom -= dy;
            Width -= dx;
            Height -= dy;
        }
    }

    return retval;
}

static BOOL
CD_DrawRectEdge(HDC hdc, LPRECT rc, UINT uType, UINT uFlags, UINT width)
{
    signed char LTInnerI, LTOuterI;
    signed char RBInnerI, RBOuterI;
    HBRUSH lti_brush, lto_brush, rbi_brush, rbo_brush;
    RECT InnerRect = *rc, fill_rect;
    int lbi_offset = 0, lti_offset = 0, rti_offset = 0, rbi_offset = 0;
    BOOL retval = !(((uType & BDR_INNER) == BDR_INNER || (uType & BDR_OUTER) == BDR_OUTER) &&
                    !(uFlags & (BF_FLAT | BF_MONO)));

    if (width < 1)
        width = 1;

    lti_brush = lto_brush = rbi_brush = rbo_brush = CD_GetStockBrush(NULL_BRUSH);

    if (uFlags & BF_MONO)
    {
        LTInnerI = RBInnerI = cd_LTRBInnerMono[uType & (BDR_INNER | BDR_OUTER)];
        LTOuterI = RBOuterI = cd_LTRBOuterMono[uType & (BDR_INNER | BDR_OUTER)];
    }
    else if (uFlags & BF_FLAT)
    {
        LTInnerI = RBInnerI = cd_LTRBInnerFlat[uType & (BDR_INNER | BDR_OUTER)];
        LTOuterI = RBOuterI = cd_LTRBOuterFlat[uType & (BDR_INNER | BDR_OUTER)];
        if (LTInnerI != -1)
            LTInnerI = RBInnerI = COLOR_BTNFACE;
    }
    else if (uFlags & BF_SOFT)
    {
        LTInnerI = cd_LTInnerSoft[uType & (BDR_INNER | BDR_OUTER)];
        LTOuterI = cd_LTOuterSoft[uType & (BDR_INNER | BDR_OUTER)];
        RBInnerI = cd_RBInnerNormal[uType & (BDR_INNER | BDR_OUTER)];
        RBOuterI = cd_RBOuterNormal[uType & (BDR_INNER | BDR_OUTER)];
    }
    else
    {
        LTInnerI = cd_LTInnerNormal[uType & (BDR_INNER | BDR_OUTER)];
        LTOuterI = cd_LTOuterNormal[uType & (BDR_INNER | BDR_OUTER)];
        RBInnerI = cd_RBInnerNormal[uType & (BDR_INNER | BDR_OUTER)];
        RBOuterI = cd_RBOuterNormal[uType & (BDR_INNER | BDR_OUTER)];
    }

    if ((uFlags & BF_BOTTOMLEFT) == BF_BOTTOMLEFT)   lbi_offset = (int)width;
    if ((uFlags & BF_TOPRIGHT) == BF_TOPRIGHT)       rti_offset = (int)width;
    if ((uFlags & BF_BOTTOMRIGHT) == BF_BOTTOMRIGHT) rbi_offset = (int)width;
    if ((uFlags & BF_TOPLEFT) == BF_TOPLEFT)         lti_offset = (int)width;

    if (LTInnerI != -1) lti_brush = CD_GetSysColorBrush(LTInnerI);
    if (LTOuterI != -1) lto_brush = CD_GetSysColorBrush(LTOuterI);
    if (RBInnerI != -1) rbi_brush = CD_GetSysColorBrush(RBInnerI);
    if (RBOuterI != -1) rbo_brush = CD_GetSysColorBrush(RBOuterI);

    if (uFlags & BF_TOP)
    {
        fill_rect = InnerRect;
        fill_rect.bottom = fill_rect.top + (LONG)width;
        CD_FillRect(hdc, &fill_rect, lto_brush);
    }
    if (uFlags & BF_LEFT)
    {
        fill_rect = InnerRect;
        fill_rect.right = fill_rect.left + (LONG)width;
        CD_FillRect(hdc, &fill_rect, lto_brush);
    }
    if (uFlags & BF_BOTTOM)
    {
        fill_rect = InnerRect;
        fill_rect.top = fill_rect.bottom - (LONG)width;
        CD_FillRect(hdc, &fill_rect, rbo_brush);
    }
    if (uFlags & BF_RIGHT)
    {
        fill_rect = InnerRect;
        fill_rect.left = fill_rect.right - (LONG)width;
        CD_FillRect(hdc, &fill_rect, rbo_brush);
    }

    if (uFlags & BF_TOP)
    {
        fill_rect.left = InnerRect.left + lti_offset;
        fill_rect.top = InnerRect.top + (LONG)width;
        fill_rect.right = InnerRect.right - rti_offset;
        fill_rect.bottom = InnerRect.top + 2 * (LONG)width;
        CD_FillRect(hdc, &fill_rect, lti_brush);
    }
    if (uFlags & BF_LEFT)
    {
        fill_rect.left = InnerRect.left + (LONG)width;
        fill_rect.top = InnerRect.top + lti_offset;
        fill_rect.right = InnerRect.left + 2 * (LONG)width;
        fill_rect.bottom = InnerRect.bottom - lbi_offset;
        CD_FillRect(hdc, &fill_rect, lti_brush);
    }
    if (uFlags & BF_BOTTOM)
    {
        fill_rect.left = InnerRect.left + lbi_offset;
        fill_rect.top = InnerRect.bottom - 2 * (LONG)width;
        fill_rect.right = InnerRect.right - rbi_offset;
        fill_rect.bottom = InnerRect.bottom - (LONG)width;
        CD_FillRect(hdc, &fill_rect, rbi_brush);
    }
    if (uFlags & BF_RIGHT)
    {
        fill_rect.left = InnerRect.right - 2 * (LONG)width;
        fill_rect.top = InnerRect.top + rti_offset;
        fill_rect.right = InnerRect.right - (LONG)width;
        fill_rect.bottom = InnerRect.bottom - rbi_offset;
        CD_FillRect(hdc, &fill_rect, rbi_brush);
    }

    if (((uFlags & BF_MIDDLE) && retval) || (uFlags & BF_ADJUST))
    {
        int add = (cd_LTRBInnerMono[uType & (BDR_INNER | BDR_OUTER)] != -1 ? (int)width : 0) +
                  (cd_LTRBOuterMono[uType & (BDR_INNER | BDR_OUTER)] != -1 ? (int)width : 0);

        if (uFlags & BF_LEFT)   InnerRect.left += add;
        if (uFlags & BF_RIGHT)  InnerRect.right -= add;
        if (uFlags & BF_TOP)    InnerRect.top += add;
        if (uFlags & BF_BOTTOM) InnerRect.bottom -= add;

        if ((uFlags & BF_MIDDLE) && retval)
            CD_FillRect(hdc, &InnerRect, CD_GetSysColorBrush((uFlags & BF_MONO) ? COLOR_WINDOW : COLOR_BTNFACE));

        if (uFlags & BF_ADJUST)
            *rc = InnerRect;
    }

    return retval;
}

static int
CD_MakeSquareRect(const RECT *src, LPRECT dst)
{
    int Width = src->right - src->left;
    int Height = src->bottom - src->top;
    int SmallDiam = Width > Height ? Height : Width;

    *dst = *src;
    if (Width < Height)
    {
        dst->top += (Height - Width) / 2;
        dst->bottom = dst->top + SmallDiam;
    }
    else if (Width > Height)
    {
        dst->left += (Width - Height) / 2;
        dst->right = dst->left + SmallDiam;
    }
    return SmallDiam;
}

static void
CD_DrawCheckedRect(HDC dc, LPRECT rect)
{
    if (CD_GetSysColor(COLOR_BTNHIGHLIGHT) == RGB(255, 255, 255))
    {
        HBRUSH hbsave;
        COLORREF bg;

        CD_FillRect(dc, rect, CD_GetSysColorBrush(COLOR_BTNFACE));
        bg = CD_SetBkColor(dc, RGB(255, 255, 255));
        hbsave = CD_SelectBrush(dc, CD_GetGrayBrush());
        CD_PatBlt(dc, rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top, 0x00FA0089);
        CD_SelectBrush(dc, hbsave);
        CD_SetBkColor(dc, bg);
    }
    else
    {
        CD_FillRect(dc, rect, CD_GetSysColorBrush(COLOR_BTNHIGHLIGHT));
    }
}

static BOOL
CD_DrawFrameButtonPush(HDC dc, LPRECT r, UINT uFlags)
{
    UINT edge = (uFlags & (DFCS_PUSHED | DFCS_CHECKED | DFCS_FLAT)) ? EDGE_SUNKEN : EDGE_RAISED;
    INT width = CD_ScaleFromDpi(CD_GetDCDpi(dc));
    INT MinDim = CD_MIN(r->right - r->left, r->bottom - r->top);
    RECT myr = *r;

    if (MinDim > 0 && width * 4 > MinDim)
        width = CD_MAX(1, MinDim / 4);

    if (uFlags & DFCS_CHECKED)
    {
        if (uFlags & DFCS_MONO)
            CD_DrawRectEdge(dc, &myr, edge, BF_MONO | BF_RECT | BF_ADJUST, (UINT)width);
        else
            CD_DrawRectEdge(dc, &myr, edge, (uFlags & DFCS_FLAT) | BF_RECT | BF_SOFT | BF_ADJUST, (UINT)width);
        CD_DrawCheckedRect(dc, &myr);
    }
    else
    {
        if (uFlags & DFCS_MONO)
        {
            CD_DrawRectEdge(dc, &myr, edge, BF_MONO | BF_RECT | BF_ADJUST, (UINT)width);
            CD_FillRect(dc, &myr, CD_GetSysColorBrush(COLOR_BTNFACE));
        }
        else
        {
            CD_DrawRectEdge(dc, r, edge, (uFlags & DFCS_FLAT) | BF_MIDDLE | BF_RECT | BF_SOFT, (UINT)width);
        }
    }

    if (uFlags & DFCS_ADJUSTRECT)
    {
        INT adj = 2 * width;
        r->left += adj;
        r->right -= adj;
        r->top += adj;
        r->bottom -= adj;
    }

    return TRUE;
}

static VOID
CD_DrawCheckMark(HDC dc, const RECT *Interior, HBRUSH Brush)
{
    INT w = Interior->right - Interior->left;
    INT h = Interior->bottom - Interior->top;
    INT pad, gw, gh, vx, strokeH, baseY, col;

    if (w < 3 || h < 3)
        return;
    pad = CD_MAX(1, CD_MIN(w, h) / 9);
    gw = w - 2 * pad;
    gh = h - 2 * pad;
    if (gw < 3 || gh < 3)
    {
        pad = 0;
        gw = w;
        gh = h;
    }
    vx = CD_MAX(1, (gw * 2) / 7);
    strokeH = CD_MAX(1, (gh * 3 + 3) / 7);
    if (strokeH >= gh)
        strokeH = CD_MAX(1, gh / 2);
    baseY = gh - strokeH;

    for (col = 0; col < gw; col++)
    {
        INT yOff;

        if (col <= vx)
            yOff = baseY - (vx - col) * (baseY / 2) / vx;
        else
            yOff = baseY - (col - vx) * baseY / CD_MAX(1, gw - 1 - vx);
        CD_FillSolidRect(dc, Interior->left + pad + col, Interior->top + pad + yOff, 1, strokeH, Brush);
    }
}

static BOOL
CD_DrawFrameCheckBox(HDC dc, LPRECT r, UINT uFlags)
{
    RECT myr, Interior;
    INT cxy = CD_MakeSquareRect(r, &myr);
    INT bevel, centerIdx;
    HBRUSH CenterBrush;

    if (cxy <= 0)
        return TRUE;

    bevel = CD_MAX(1, (cxy + 6) / 12);
    if (4 * bevel >= cxy)
        bevel = CD_MAX(1, cxy / 5);

    Interior = myr;
    if (uFlags & (DFCS_FLAT | DFCS_MONO))
    {
        HBRUSH FrameBrush = CD_GetSysColorBrush(COLOR_WINDOWFRAME);

        CD_FillSolidRect(dc, myr.left, myr.top, cxy, bevel, FrameBrush);
        CD_FillSolidRect(dc, myr.left, myr.bottom - bevel, cxy, bevel, FrameBrush);
        CD_FillSolidRect(dc, myr.left, myr.top + bevel, bevel, cxy - 2 * bevel, FrameBrush);
        CD_FillSolidRect(dc, myr.right - bevel, myr.top + bevel, bevel, cxy - 2 * bevel, FrameBrush);
        Interior.left += bevel;
        Interior.top += bevel;
        Interior.right -= bevel;
        Interior.bottom -= bevel;
    }
    else
    {
        CD_DrawRectEdge(dc, &Interior, EDGE_SUNKEN, BF_RECT | BF_ADJUST, (UINT)bevel);
    }

    if ((uFlags & 0x1f) == DFCS_BUTTON3STATE && (uFlags & DFCS_CHECKED))
    {
        CD_DrawCheckedRect(dc, &Interior);
    }
    else
    {
        centerIdx = (uFlags & (DFCS_INACTIVE | DFCS_PUSHED)) ? COLOR_BTNFACE : COLOR_WINDOW;
        CenterBrush = CD_GetSysColorBrush(centerIdx);
        CD_FillRect(dc, &Interior, CenterBrush);
    }

    if (uFlags & DFCS_CHECKED)
    {
        INT checkIdx = ((uFlags & DFCS_INACTIVE) || ((uFlags & 0x1f) == DFCS_BUTTON3STATE)) ?
                       COLOR_BTNSHADOW : COLOR_WINDOWTEXT;
        CD_DrawCheckMark(dc, &Interior, CD_GetSysColorBrush(checkIdx));
    }

    return TRUE;
}

static BOOL
CD_DrawFrameRadio(HDC dc, LPRECT r, UINT uFlags)
{
    RECT myr;
    INT cxy = CD_MakeSquareRect(r, &myr);
    INT bevel, rOuter, rMid, rInner, rDot, py;
    BOOL MaskOnly = ((uFlags & 0xFF) == DFCS_BUTTONRADIOMASK);
    HBRUSH hbrTopOuter, hbrBotOuter, hbrTopInner, hbrBotInner, hbrCenter, hbrDot;

    if (cxy <= 0)
        return TRUE;

    bevel = CD_MAX(1, (cxy + 6) / 12);
    if (4 * bevel >= cxy)
        bevel = CD_MAX(1, cxy / 5);

    rOuter = cxy;
    rMid = CD_MAX(0, cxy - 2 * bevel);
    rInner = CD_MAX(0, cxy - 4 * bevel);
    rDot = CD_MAX(2, (cxy * 2 + 2) / 5);

    if (MaskOnly)
    {
        HBRUSH hbrMask = CD_GetStockBrush(BLACK_BRUSH);

        for (py = 0; py < cxy; py++)
        {
            INT dy = 2 * py + 1 - cxy;
            INT dx, start = -1;

            for (dx = 0; dx < cxy; dx++)
            {
                INT vx = 2 * dx + 1 - cxy;
                if (vx * vx + dy * dy <= rOuter * rOuter)
                {
                    if (start < 0)
                        start = dx;
                }
                else if (start >= 0)
                {
                    CD_FillSolidRect(dc, myr.left + start, myr.top + py, dx - start, 1, hbrMask);
                    start = -1;
                }
            }
            if (start >= 0)
                CD_FillSolidRect(dc, myr.left + start, myr.top + py, cxy - start, 1, hbrMask);
        }
        return TRUE;
    }

    if (uFlags & (DFCS_FLAT | DFCS_MONO))
    {
        hbrTopOuter = hbrBotOuter = hbrTopInner = hbrBotInner = CD_GetSysColorBrush(COLOR_WINDOWFRAME);
    }
    else
    {
        hbrTopOuter = CD_GetSysColorBrush(COLOR_BTNSHADOW);
        hbrBotOuter = CD_GetSysColorBrush(COLOR_BTNHIGHLIGHT);
        hbrTopInner = CD_GetSysColorBrush(COLOR_3DDKSHADOW);
        hbrBotInner = CD_GetSysColorBrush(COLOR_3DLIGHT);
    }
    hbrCenter = CD_GetSysColorBrush((uFlags & (DFCS_INACTIVE | DFCS_PUSHED)) ? COLOR_BTNFACE : COLOR_WINDOW);
    hbrDot = CD_GetSysColorBrush((uFlags & DFCS_INACTIVE) ? COLOR_BTNSHADOW : COLOR_WINDOWTEXT);

    for (py = 0; py < cxy; py++)
    {
        INT dy = 2 * py + 1 - cxy;
        INT dx = 0;

        while (dx < cxy)
        {
            INT vx = 2 * dx + 1 - cxy;
            INT dist2 = vx * vx + dy * dy;
            HBRUSH hbr = NULL;
            INT start = dx;

            if (dist2 <= rOuter * rOuter)
            {
                BOOL UpperLeft = (vx + dy) < 0;

                if (dist2 <= rDot * rDot && (uFlags & DFCS_CHECKED))
                    hbr = hbrDot;
                else if (dist2 <= rInner * rInner)
                    hbr = hbrCenter;
                else if (dist2 <= rMid * rMid)
                    hbr = UpperLeft ? hbrTopInner : hbrBotInner;
                else
                    hbr = UpperLeft ? hbrTopOuter : hbrBotOuter;
            }
            dx++;
            while (dx < cxy)
            {
                INT nvx = 2 * dx + 1 - cxy;
                INT ndist2 = nvx * nvx + dy * dy;
                HBRUSH nhbr = NULL;

                if (ndist2 <= rOuter * rOuter)
                {
                    BOOL UpperLeft = (nvx + dy) < 0;

                    if (ndist2 <= rDot * rDot && (uFlags & DFCS_CHECKED))
                        nhbr = hbrDot;
                    else if (ndist2 <= rInner * rInner)
                        nhbr = hbrCenter;
                    else if (ndist2 <= rMid * rMid)
                        nhbr = UpperLeft ? hbrTopInner : hbrBotInner;
                    else
                        nhbr = UpperLeft ? hbrTopOuter : hbrBotOuter;
                }
                if (nhbr != hbr)
                    break;
                dx++;
            }
            if (hbr)
                CD_FillSolidRect(dc, myr.left + start, myr.top + py, dx - start, 1, hbr);
        }
    }

    return TRUE;
}

static BOOL
CD_DrawFrameButton(HDC hdc, LPRECT rc, UINT uState)
{
    switch (uState & 0x1f)
    {
        case DFCS_BUTTONPUSH:
            return CD_DrawFrameButtonPush(hdc, rc, uState);
        case DFCS_BUTTONCHECK:
        case DFCS_BUTTON3STATE:
            return CD_DrawFrameCheckBox(hdc, rc, uState);
        case DFCS_BUTTONRADIOIMAGE:
        case DFCS_BUTTONRADIOMASK:
            CD_FillRect(hdc, rc, CD_GetStockBrush((uState & DFCS_BUTTONRADIOIMAGE) ? BLACK_BRUSH : WHITE_BRUSH));
            return CD_DrawFrameRadio(hdc, rc, uState);
        case DFCS_BUTTONRADIO:
            return CD_DrawFrameRadio(hdc, rc, uState);
        default:
            return FALSE;
    }
}

static VOID
CD_DrawTriangle(HDC dc, const RECT *Box, INT Dir, HBRUSH Brush)
{
    INT w = Box->right - Box->left;
    INT h = Box->bottom - Box->top;
    INT g = CD_MIN(w, h);
    INT triH, triW, ox, oy, k;

    if (g < 3)
        return;
    triH = CD_MAX(2, (g * 4 + 4) / 9);
    triW = 2 * triH - 1;
    while (triW > g && triH > 2)
    {
        triH--;
        triW = 2 * triH - 1;
    }
    ox = Box->left + (w - triW) / 2;
    oy = Box->top + (h - triH) / 2;

    if (Dir == 0 || Dir == 1) /* UP / DOWN */
    {
        for (k = 0; k < triH; k++)
        {
            INT span = (Dir == 0) ? (2 * k + 1) : (2 * (triH - 1 - k) + 1);
            CD_FillSolidRect(dc, ox + (triW - span) / 2, oy + k, span, 1, Brush);
        }
    }
    else /* LEFT (2) / RIGHT (3) */
    {
        ox = Box->left + (w - triH) / 2;
        oy = Box->top + (h - triW) / 2;
        for (k = 0; k < triH; k++)
        {
            INT span = (Dir == 2) ? (2 * k + 1) : (2 * (triH - 1 - k) + 1);
            CD_FillSolidRect(dc, ox + k, oy + (triW - span) / 2, 1, span, Brush);
        }
    }
}

static VOID
CD_DrawHelpGlyph(HDC dc, INT ox, INT oy, INT s, HBRUSH Brush)
{
    /* Canonical 5x7 pixel grid scaled cleanly to integer blocks */
    static const BYTE Rows[7] = {
        0x0E, /* 01110 */
        0x11, /* 10001 */
        0x01, /* 00001 */
        0x06, /* 00110 */
        0x04, /* 00100 */
        0x00, /* 00000 */
        0x04  /* 00100 */
    };
    INT u = CD_MAX(1, s / 7);
    INT gw = 5 * u;
    INT gh = 7 * u;
    INT sx = ox + (s - gw) / 2;
    INT sy = oy + (s - gh) / 2;
    INT r, c;

    for (r = 0; r < 7; r++)
    {
        for (c = 0; c < 5; c++)
        {
            if (Rows[r] & (1 << (4 - c)))
                CD_FillSolidRect(dc, sx + c * u, sy + r * u, u, u, Brush);
        }
    }
}

static VOID
CD_DrawCaptionGlyph(HDC dc, const RECT *Box, UINT Kind, INT Scale, HBRUSH Brush, HBRUSH FaceBrush)
{
    INT w = Box->right - Box->left;
    INT h = Box->bottom - Box->top;
    INT g = CD_MIN(w, h);
    INT t, s, ox, oy, i;

    if (g < 4)
        return;
    t = CD_MAX(1, (g + 3) / 7);

    switch (Kind)
    {
        case DFCS_CAPTIONCLOSE:
        {
            INT sh;

            t = (g >= 10) ? CD_MAX(2, (g + 2) / 5) : 1;
            s = CD_MAX(5, (g * 8 + 4) / 10);
            sh = (s >= 8) ? (s - 1) : s;
            if (s <= t)
                s = t + 1;
            ox = Box->left + (w - s) / 2;
            oy = Box->top + (h - sh) / 2;
            for (i = 0; i < sh; i++)
            {
                INT dx = (i * (s - t)) / CD_MAX(1, sh - 1);
                CD_FillSolidRect(dc, ox + dx, oy + i, t, 1, Brush);
                CD_FillSolidRect(dc, ox + (s - t) - dx, oy + i, t, 1, Brush);
            }
            break;
        }
        case DFCS_CAPTIONMIN:
        {
            INT bw = CD_MAX(4, (g * 6 + 3) / 10);
            INT bh = CD_MAX(Scale, (g + 2) / 6);
            ox = Box->left + (w - bw) / 2;
            oy = Box->top + h - CD_MAX(1, g / 8) - bh;
            CD_FillSolidRect(dc, ox, oy, bw, bh, Brush);
            break;
        }
        case DFCS_CAPTIONMAX:
        {
            INT te = CD_MAX(1, (g + 3) / 10);

            s = CD_MAX(5, (g * 8 + 4) / 10);
            ox = Box->left + (w - s) / 2;
            oy = Box->top + (h - s) / 2;
            CD_FillSolidRect(dc, ox, oy, s, 2 * te, Brush);
            CD_FillSolidRect(dc, ox, oy + s - te, s, te, Brush);
            CD_FillSolidRect(dc, ox, oy + 2 * te, te, s - 3 * te, Brush);
            CD_FillSolidRect(dc, ox + s - te, oy + 2 * te, te, s - 3 * te, Brush);
            break;
        }
        case DFCS_CAPTIONRESTORE:
        {
            INT te = CD_MAX(1, (g + 3) / 10);
            INT sub = CD_MAX(4, (g * 6) / 10);
            INT shift = CD_MAX(2, (g - sub) / 2);
            INT bx, by, fx, fy;

            s = sub + shift;
            ox = Box->left + (w - s) / 2;
            oy = Box->top + (h - s) / 2;
            bx = ox + shift;
            by = oy;
            fx = ox;
            fy = oy + shift;

            CD_FillSolidRect(dc, bx, by, sub, 2 * te, Brush);
            CD_FillSolidRect(dc, bx, by + sub - te, sub, te, Brush);
            CD_FillSolidRect(dc, bx, by + 2 * te, te, sub - 3 * te, Brush);
            CD_FillSolidRect(dc, bx + sub - te, by + 2 * te, te, sub - 3 * te, Brush);

            if (FaceBrush)
                CD_FillSolidRect(dc, fx, fy, sub, sub, FaceBrush);
            CD_FillSolidRect(dc, fx, fy, sub, 2 * te, Brush);
            CD_FillSolidRect(dc, fx, fy + sub - te, sub, te, Brush);
            CD_FillSolidRect(dc, fx, fy + 2 * te, te, sub - 3 * te, Brush);
            CD_FillSolidRect(dc, fx + sub - te, fy + 2 * te, te, sub - 3 * te, Brush);
            break;
        }
        case DFCS_CAPTIONHELP:
        {
            s = CD_MAX(5, (g * 8) / 10);
            ox = Box->left + (w - s) / 2;
            oy = Box->top + (h - s) / 2;
            CD_DrawHelpGlyph(dc, ox, oy, s, Brush);
            break;
        }
    }
}

static BOOL
CD_DrawFrameCaption(HDC dc, LPRECT r, UINT uFlags)
{
    UINT Kind = uFlags & 0xf;
    INT Scale = CD_ScaleFromDpi(CD_GetDCDpi(dc));
    INT MinDim = CD_MIN(r->right - r->left, r->bottom - r->top);
    RECT myr;
    INT pad;

    if (Kind != DFCS_CAPTIONCLOSE && Kind != DFCS_CAPTIONHELP && Kind != DFCS_CAPTIONMIN &&
        Kind != DFCS_CAPTIONMAX && Kind != DFCS_CAPTIONRESTORE)
    {
        return FALSE;
    }

    if (MinDim > 0 && Scale * 4 > MinDim)
        Scale = CD_MAX(1, MinDim / 4);

    CD_DrawRectEdge(dc, r, (uFlags & DFCS_PUSHED) ? EDGE_SUNKEN : EDGE_RAISED,
                    BF_RECT | BF_MIDDLE | BF_SOFT, (UINT)Scale);

    CD_MakeSquareRect(r, &myr);
    pad = 2 * Scale;
    myr.left += pad;
    myr.top += pad;
    myr.right -= pad;
    myr.bottom -= pad;
    if (uFlags & DFCS_PUSHED)
    {
        myr.left += Scale;
        myr.top += Scale;
        myr.right += Scale;
        myr.bottom += Scale;
    }

    if (uFlags & DFCS_INACTIVE)
    {
        RECT ShadowRect = myr;
        ShadowRect.left += Scale;
        ShadowRect.top += Scale;
        ShadowRect.right += Scale;
        ShadowRect.bottom += Scale;
        CD_DrawCaptionGlyph(dc, &ShadowRect, Kind, Scale, CD_GetSysColorBrush(COLOR_BTNHIGHLIGHT), NULL);
    }
    CD_DrawCaptionGlyph(dc, &myr, Kind, Scale,
                        CD_GetSysColorBrush((uFlags & DFCS_INACTIVE) ? COLOR_BTNSHADOW : COLOR_BTNTEXT),
                        CD_GetSysColorBrush(COLOR_BTNFACE));
    return TRUE;
}

static BOOL
CD_DrawFrameScroll(HDC dc, LPRECT r, UINT uFlags)
{
    INT Scale = CD_ScaleFromDpi(CD_GetDCDpi(dc));
    INT MinDim = CD_MIN(r->right - r->left, r->bottom - r->top);
    RECT myr;
    INT Dir = 0;

    if (MinDim > 0 && Scale * 4 > MinDim)
        Scale = CD_MAX(1, MinDim / 4);

    switch (uFlags & 0x1f)
    {
        case DFCS_SCROLLCOMBOBOX:
        case DFCS_SCROLLDOWN:
            Dir = 1;
            break;
        case DFCS_SCROLLUP:
            Dir = 0;
            break;
        case DFCS_SCROLLLEFT:
            Dir = 2;
            break;
        case DFCS_SCROLLRIGHT:
            Dir = 3;
            break;
        case DFCS_SCROLLSIZEGRIP:
        case DFCS_SCROLLSIZEGRIPRIGHT:
        {
            INT cxy = CD_MakeSquareRect(r, &myr);
            BOOL Right = ((uFlags & 0xff) == DFCS_SCROLLSIZEGRIPRIGHT);
            INT step = CD_MAX(3, cxy / 4);
            INT k, i;
            HBRUSH hbrHi = (uFlags & (DFCS_MONO | DFCS_FLAT)) ? NULL : CD_GetSysColorBrush(COLOR_BTNHIGHLIGHT);
            HBRUSH hbrSh = CD_GetSysColorBrush((uFlags & (DFCS_MONO | DFCS_FLAT)) ? COLOR_WINDOWFRAME : COLOR_BTNSHADOW);

            for (k = 0; k < 3; k++)
            {
                INT len = cxy - k * step - Scale;
                if (len <= 1)
                    break;
                for (i = 0; i < len; i++)
                {
                    INT y = myr.bottom - 1 - i;
                    INT x = Right ? (myr.left + len - 1 - i) : (myr.right - len + i);
                    if (hbrHi && y - Scale >= myr.top)
                        CD_FillSolidRect(dc, x, y - Scale, Scale, Scale, hbrHi);
                    CD_FillSolidRect(dc, x, y, Scale, Scale, hbrSh);
                }
            }
            return TRUE;
        }
        default:
            return FALSE;
    }

    CD_DrawRectEdge(dc, r, (uFlags & DFCS_PUSHED) ? EDGE_SUNKEN : EDGE_RAISED,
                    (uFlags & DFCS_FLAT) | BF_MIDDLE | BF_RECT, (UINT)Scale);

    CD_MakeSquareRect(r, &myr);
    myr.left += Scale;
    myr.top += Scale;
    myr.right -= Scale;
    myr.bottom -= Scale;
    if (uFlags & DFCS_PUSHED)
    {
        myr.left += Scale;
        myr.top += Scale;
        myr.right += Scale;
        myr.bottom += Scale;
    }

    if (uFlags & DFCS_INACTIVE)
    {
        RECT ShadowRect = myr;
        ShadowRect.left += Scale;
        ShadowRect.top += Scale;
        ShadowRect.right += Scale;
        ShadowRect.bottom += Scale;
        CD_DrawTriangle(dc, &ShadowRect, Dir, CD_GetSysColorBrush(COLOR_BTNHIGHLIGHT));
    }
    CD_DrawTriangle(dc, &myr, Dir, CD_GetSysColorBrush((uFlags & DFCS_INACTIVE) ? COLOR_BTNSHADOW : COLOR_BTNTEXT));
    return TRUE;
}

static BOOL
CD_DrawFrameMenuGlyph(HDC dc, LPRECT r, UINT uFlags, HBRUSH Brush)
{
    RECT myr;
    INT cxy = CD_MakeSquareRect(r, &myr);

    if (cxy <= 0)
        return TRUE;

    switch (uFlags & 0x1f)
    {
        case DFCS_MENUARROWUP:
            CD_DrawTriangle(dc, &myr, 0, Brush);
            return TRUE;
        case DFCS_MENUARROWDOWN:
            CD_DrawTriangle(dc, &myr, 1, Brush);
            return TRUE;
        case DFCS_MENUARROW:
            CD_DrawTriangle(dc, &myr, 3, Brush);
            return TRUE;
        case DFCS_MENUARROWRIGHT:
            CD_DrawTriangle(dc, &myr, 2, Brush);
            return TRUE;
        case DFCS_MENUBULLET:
        {
            INT diam = CD_MAX(4, (cxy * 4) / 9);
            INT ox = myr.left + (cxy - diam) / 2;
            INT oy = myr.top + (cxy - diam) / 2;
            INT py;

            for (py = 0; py < diam; py++)
            {
                INT dy = 2 * py + 1 - diam;
                INT dx, start = -1;

                for (dx = 0; dx < diam; dx++)
                {
                    INT vx = 2 * dx + 1 - diam;
                    if (vx * vx + dy * dy <= diam * diam)
                    {
                        if (start < 0)
                            start = dx;
                    }
                    else if (start >= 0)
                    {
                        CD_FillSolidRect(dc, ox + start, oy + py, dx - start, 1, Brush);
                        start = -1;
                    }
                }
                if (start >= 0)
                    CD_FillSolidRect(dc, ox + start, oy + py, diam - start, 1, Brush);
            }
            return TRUE;
        }
        case DFCS_MENUCHECK:
        case DFCS_MENUCHECK | DFCS_MENUBULLET:
            CD_DrawCheckMark(dc, &myr, Brush);
            return TRUE;
        default:
            return FALSE;
    }
}
