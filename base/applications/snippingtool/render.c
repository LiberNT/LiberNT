/*
 * PROJECT:     LiberNT Snipping Tool
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Double buffering and GDI/GDI+ flat C drawing helpers
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include "app.h"

/* ------------------------------------------------------------------ */
/*  Double buffer                                                      */
/* ------------------------------------------------------------------ */

HDC BufPaint_Begin(BufPaint *bp, HDC hdcTarget, const RECT *rcPaint)
{
    int w, h;

    bp->target = hdcTarget;
    bp->rc = *rcPaint;
    bp->bmp = NULL;
    bp->bmpOld = NULL;

    w = bp->rc.right - bp->rc.left;
    h = bp->rc.bottom - bp->rc.top;
    if (w < 1) w = 1;
    if (h < 1) h = 1;

    /* Bound transient paint storage to avoid excessive memory spikes. */
    if ((ULONGLONG)(UINT)w * (ULONGLONG)(UINT)h > 4u * 1024u * 1024u)
    {
        bp->dc = bp->target;
        return bp->dc;
    }

    bp->dc = CreateCompatibleDC(bp->target);
    if (bp->dc)
        bp->bmp = CreateCompatibleBitmap(bp->target, w, h);
    if (!bp->dc || !bp->bmp)
    {
        if (bp->bmp) DeleteObject(bp->bmp);
        if (bp->dc) DeleteDC(bp->dc);
        bp->bmp = NULL;
        bp->dc = bp->target;
        return bp->dc;
    }

    bp->bmpOld = (HBITMAP)SelectObject(bp->dc, bp->bmp);
    if (!bp->bmpOld || bp->bmpOld == (HBITMAP)HGDI_ERROR)
    {
        DeleteObject(bp->bmp);
        DeleteDC(bp->dc);
        bp->bmp = NULL;
        bp->bmpOld = NULL;
        bp->dc = bp->target;
        return bp->dc;
    }

    SetViewportOrgEx(bp->dc, -bp->rc.left, -bp->rc.top, NULL);
    return bp->dc;
}

void BufPaint_End(BufPaint *bp)
{
    if (!bp->dc)
        return;

    if (bp->dc == bp->target)
    {
        bp->dc = NULL;
        bp->target = NULL;
        return;
    }

    SetViewportOrgEx(bp->dc, 0, 0, NULL);
    BitBlt(bp->target, bp->rc.left, bp->rc.top,
           bp->rc.right - bp->rc.left, bp->rc.bottom - bp->rc.top,
           bp->dc, 0, 0, SRCCOPY);
    SelectObject(bp->dc, bp->bmpOld);
    DeleteObject(bp->bmp);
    DeleteDC(bp->dc);
    bp->dc = NULL;
    bp->bmp = NULL;
    bp->bmpOld = NULL;
    bp->target = NULL;
}

/* ------------------------------------------------------------------ */
/*  Primitives                                                         */
/* ------------------------------------------------------------------ */

ARGB GP_ARGB(COLORREF c, BYTE a)
{
    return ((ARGB)a << 24) |
           ((ARGB)GetRValue(c) << 16) |
           ((ARGB)GetGValue(c) << 8) |
           ((ARGB)GetBValue(c));
}

void FillRect32(HDC dc, const RECT *r, COLORREF c)
{
    COLORREF old = SetBkColor(dc, c);
    ExtTextOutW(dc, 0, 0, ETO_OPAQUE, r, L"", 0, NULL);
    SetBkColor(dc, old);
}

static void AddRoundPath(GpPath *path, REAL x, REAL y, REAL w, REAL h, REAL rad)
{
    REAL d = rad * 2.0f;
    if (d > w) d = w;
    if (d > h) d = h;
    if (d < 0.0f) d = 0.0f;

    GdipAddPathArc(path, x, y, d, d, 180.0f, 90.0f);
    GdipAddPathArc(path, x + w - d, y, d, d, 270.0f, 90.0f);
    GdipAddPathArc(path, x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    GdipAddPathArc(path, x, y + h - d, d, d, 90.0f, 90.0f);
    GdipClosePathFigure(path);
}

void FillRoundRect(HDC dc, const RECT *r, COLORREF fill, COLORREF border, int radius)
{
    GpGraphics *g = NULL;
    GpPath *path = NULL;
    REAL w = (REAL)(r->right - r->left);
    REAL h = (REAL)(r->bottom - r->top);

    if (w <= 0.0f || h <= 0.0f)
        return;

    if (GdipCreateFromHDC(dc, &g) != Ok || !g)
        return;

    GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
    GdipSetPixelOffsetMode(g, PixelOffsetModeHalf);

    if (GdipCreatePath(FillModeAlternate, &path) == Ok && path)
    {
        REAL rw = w > 1.0f ? w - 1.0f : w;
        REAL rh = h > 1.0f ? h - 1.0f : h;

        if (radius > 0)
            AddRoundPath(path, (REAL)r->left, (REAL)r->top, rw, rh, (REAL)radius);
        else
            GdipAddPathRectangle(path, (REAL)r->left, (REAL)r->top, rw, rh);

        if (fill != CLR_NONE)
        {
            GpSolidFill *br = NULL;
            if (GdipCreateSolidFill(GP_ARGB(fill, 255), &br) == Ok && br)
            {
                GdipFillPath(g, (GpBrush *)br, path);
                GdipDeleteBrush((GpBrush *)br);
            }
        }

        if (border != CLR_NONE)
        {
            GpPen *pen = NULL;
            if (GdipCreatePen1(GP_ARGB(border, 255), 1.0f, UnitPixel, &pen) == Ok && pen)
            {
                GdipDrawPath(g, pen, path);
                GdipDeletePen(pen);
            }
        }

        GdipDeletePath(path);
    }

    GdipDeleteGraphics(g);
}

void DrawTextClip(HDC dc, const WCHAR *txt, const RECT *r, HFONT f, COLORREF c, UINT dtFlags)
{
    HGDIOBJ old;
    RECT rc;

    if (!txt || !*txt || !r)
        return;

    old = SelectObject(dc, f);
    SetTextColor(dc, c);
    SetBkMode(dc, TRANSPARENT);
    rc = *r;
    DrawTextW(dc, txt, -1, &rc, dtFlags | DT_NOPREFIX);
    SelectObject(dc, old);
}

void DrawVLine(HDC dc, int x, int y0, int y1, COLORREF c)
{
    RECT r = { x, y0, x + 1, y1 };
    FillRect32(dc, &r, c);
}

void DrawHLine(HDC dc, int y, int x0, int x1, COLORREF c)
{
    RECT r = { x0, y, x1, y + 1 };
    FillRect32(dc, &r, c);
}
