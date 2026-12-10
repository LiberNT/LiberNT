/*
 * PROJECT:     LiberNT Shell Frame
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Double-buffered premultiplied ARGB drawing surface
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shellframe.h"

namespace ShellFrame
{

static Gdiplus::Color
ToColor(COLORREF color)
{
    if (color == SHELLFRAME_TRANSPARENT)
        return Gdiplus::Color(0, 0, 0, 0);
    return Gdiplus::Color(255, GetRValue(color), GetGValue(color), GetBValue(color));
}

static void
AddRoundRect(Gdiplus::GraphicsPath &path, const Gdiplus::RectF &rc, float radius)
{
    float d = radius * 2.0f;

    if (radius <= 0.0f)
    {
        path.AddRectangle(rc);
        return;
    }
    path.AddArc(rc.X, rc.Y, d, d, 180.0f, 90.0f);
    path.AddArc(rc.X + rc.Width - d, rc.Y, d, d, 270.0f, 90.0f);
    path.AddArc(rc.X + rc.Width - d, rc.Y + rc.Height - d, d, d, 0.0f, 90.0f);
    path.AddArc(rc.X, rc.Y + rc.Height - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

Canvas::Canvas(HDC target, const RECT &bounds) :
    m_Target(target),
    m_Bounds(bounds),
    m_Dc(NULL),
    m_Bitmap(NULL),
    m_OldBitmap(NULL),
    m_Bits(NULL),
    m_Width(max(1, (int)(bounds.right - bounds.left))),
    m_Height(max(1, (int)(bounds.bottom - bounds.top))),
    m_Surface(NULL),
    m_Graphics(NULL)
{
    BITMAPINFO info = { };
    void *bits = NULL;

    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = m_Width;
    info.bmiHeader.biHeight = -m_Height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    m_Dc = CreateCompatibleDC(target);
    m_Bitmap = CreateDIBSection(target, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    m_Bits = (ULONG *)bits;
    m_OldBitmap = SelectObject(m_Dc, m_Bitmap);
    SetBkMode(m_Dc, TRANSPARENT);
    if (m_Bits)
    {
        m_Surface = new Gdiplus::Bitmap(m_Width, m_Height, m_Width * 4,
                                        PixelFormat32bppPARGB, (BYTE *)m_Bits);
        m_Graphics = new Gdiplus::Graphics(m_Surface);
    }
    else
    {
        m_Graphics = new Gdiplus::Graphics(m_Dc);
    }
    m_Graphics->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    m_Graphics->SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
}

Canvas::~Canvas()
{
    RECT area = m_Bounds, clip;
    int complexity;

    if (m_Graphics)
        m_Graphics->Flush(Gdiplus::FlushIntentionSync);
    delete m_Graphics;
    delete m_Surface;
    GdiFlush();

    complexity = GetClipBox(m_Target, &clip);
    if (complexity == NULLREGION || (complexity > NULLREGION && !IntersectRect(&area, &area, &clip)))
        SetRectEmpty(&area);
    if (!IsRectEmpty(&area))
    {
        RECT local = area;

        OffsetRect(&local, -m_Bounds.left, -m_Bounds.top);
        if (m_Bits)
        {
            int x0 = max(0, (int)local.left);
            int y0 = max(0, (int)local.top);
            int x1 = min(m_Width, (int)local.right);
            int y1 = min(m_Height, (int)local.bottom);
            for (int y = y0; y < y1; ++y)
            {
                ULONG *row = m_Bits + (SIZE_T)y * m_Width;
                for (int x = x0; x < x1; ++x)
                {
                    if ((row[x] >> 24) == 0 && (row[x] & 0x00FFFFFFu) != 0)
                        row[x] |= 0xFF000000u;
                }
            }
        }
        BitBlt(m_Target, area.left, area.top, area.right - area.left, area.bottom - area.top, m_Dc, local.left,
               local.top, SRCCOPY);
    }
    SelectObject(m_Dc, m_OldBitmap);
    DeleteObject(m_Bitmap);
    DeleteDC(m_Dc);
}

void
Canvas::Fill(const RECT &rc, COLORREF color)
{
    m_Graphics->Flush(Gdiplus::FlushIntentionSync);
    GdiFlush();
    if (!m_Bits)
    {
        HBRUSH brush = CreateSolidBrush(color & 0x00FFFFFFu);
        FillRect(m_Dc, &rc, brush);
        DeleteObject(brush);
        return;
    }

    int x0 = max(0, (int)rc.left);
    int y0 = max(0, (int)rc.top);
    int x1 = min(m_Width, (int)rc.right);
    int y1 = min(m_Height, (int)rc.bottom);
    if (x1 <= x0 || y1 <= y0)
        return;

    ULONG pixel = color == SHELLFRAME_TRANSPARENT ? 0u :
                  (0xFF000000u | ((ULONG)GetRValue(color) << 16) |
                   ((ULONG)GetGValue(color) << 8) | (ULONG)GetBValue(color));
    for (int y = y0; y < y1; ++y)
    {
        ULONG *row = m_Bits + (SIZE_T)y * m_Width;
        for (int x = x0; x < x1; ++x)
            row[x] = pixel;
    }
}

void
Canvas::FillRound(const RECT &rc, float radius, COLORREF color)
{
    Gdiplus::GraphicsPath path(Gdiplus::FillModeAlternate);
    Gdiplus::SolidBrush brush(ToColor(color));

    AddRoundRect(path, Gdiplus::RectF((float)rc.left, (float)rc.top, (float)(rc.right - rc.left),
                                      (float)(rc.bottom - rc.top)), radius);
    m_Graphics->FillPath(&brush, &path);
}

void
FillRoundSmooth(HDC hdc, const RECT &rc, float radius, COLORREF color)
{
    FillRoundGlass(hdc, rc, radius, color & 0x00FFFFFFu, 255);
}

void
FillRoundGlass(HDC hdc, const RECT &rc, float radius, COLORREF color, BYTE opacity)
{
    BITMAPINFO info = { };
    void *bits = NULL;
    int width = rc.right - rc.left, height = rc.bottom - rc.top;
    HDC memory;
    HBITMAP bitmap;
    HGDIOBJ old;

    if (width <= 0 || height <= 0)
        return;
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    memory = CreateCompatibleDC(hdc);
    bitmap = CreateDIBSection(hdc, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!memory || !bitmap || !bits)
    {
        if (bitmap)
            DeleteObject(bitmap);
        if (memory)
            DeleteDC(memory);
        return;
    }
    old = SelectObject(memory, bitmap);
    BitBlt(memory, 0, 0, width, height, hdc, rc.left, rc.top, SRCCOPY);
    GdiFlush();
    {
        Gdiplus::Bitmap surface(width, height, width * 4, PixelFormat32bppPARGB, (BYTE *)bits);
        Gdiplus::Graphics graphics(&surface);
        Gdiplus::GraphicsPath path(Gdiplus::FillModeAlternate);
        Gdiplus::SolidBrush brush(Gdiplus::Color(opacity, GetRValue(color), GetGValue(color), GetBValue(color)));

        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        AddRoundRect(path, Gdiplus::RectF(0.0f, 0.0f, (float)width, (float)height), radius);
        graphics.FillPath(&brush, &path);
    }
    BitBlt(hdc, rc.left, rc.top, width, height, memory, 0, 0, SRCCOPY);
    SelectObject(memory, old);
    DeleteObject(bitmap);
    DeleteDC(memory);
}

void
Canvas::FrameRound(const RECT &rc, float radius, COLORREF color, float width)
{
    Gdiplus::GraphicsPath path(Gdiplus::FillModeAlternate);
    Gdiplus::Pen pen(ToColor(color), width);
    float inset = width / 2.0f;

    AddRoundRect(path, Gdiplus::RectF(rc.left + inset, rc.top + inset, rc.right - rc.left - width,
                                      rc.bottom - rc.top - width), radius - inset);
    m_Graphics->DrawPath(&pen, &path);
}

void
Canvas::FillEllipse(const RECT &rc, COLORREF color)
{
    Gdiplus::SolidBrush brush(ToColor(color));
    m_Graphics->FillEllipse(&brush, (float)rc.left, (float)rc.top, (float)(rc.right - rc.left),
                            (float)(rc.bottom - rc.top));
}

void
Canvas::Line(int x1, int y1, int x2, int y2, COLORREF color)
{
    RECT rc;

    rc.left = min(x1, x2);
    rc.top = min(y1, y2);
    rc.right = max(x1, x2) + (x1 == x2 ? 1 : 0);
    rc.bottom = max(y1, y2) + (y1 == y2 ? 1 : 0);
    Fill(rc, color);
}

void
Canvas::Text(LPCWSTR text, const RECT &rc, HFONT font, COLORREF color, UINT format)
{
    if (!text || !text[0])
        return;

    m_Graphics->Flush(Gdiplus::FlushIntentionSync);
    GdiFlush();

    int x0 = max(0, (int)rc.left);
    int y0 = max(0, (int)rc.top);
    int x1 = min(m_Width, (int)rc.right);
    int y1 = min(m_Height, (int)rc.bottom);
    int bw = x1 - x0;
    int bh = y1 - y0;
    if (!m_Bits || bw <= 0 || bh <= 0)
        return;

    BITMAPINFO info = { };
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = bw;
    info.bmiHeader.biHeight = -bh;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    ULONG *scratch = NULL;
    HDC memDc = CreateCompatibleDC(m_Dc);
    HBITMAP dib = memDc ? CreateDIBSection(m_Dc, &info, DIB_RGB_COLORS, (void **)&scratch, NULL, 0) : NULL;
    ULONG *blackCopy = dib ? (ULONG *)HeapAlloc(GetProcessHeap(), 0, (SIZE_T)bw * bh * sizeof(ULONG)) : NULL;
    if (!memDc || !dib || !scratch || !blackCopy)
    {
        if (blackCopy) HeapFree(GetProcessHeap(), 0, blackCopy);
        if (dib) DeleteObject(dib);
        if (memDc) DeleteDC(memDc);
        return;
    }

    HGDIOBJ oldBmp = SelectObject(memDc, dib);
    HGDIOBJ oldFont = SelectObject(memDc, font);
    SetBkMode(memDc, TRANSPARENT);
    SetTextColor(memDc, color & 0x00FFFFFFu);

    RECT localBox = { rc.left - x0, rc.top - y0, rc.right - x0, rc.bottom - y0 };
    ZeroMemory(scratch, (SIZE_T)bw * bh * sizeof(ULONG));
    DrawTextW(memDc, text, -1, &localBox, format | DT_NOPREFIX);
    GdiFlush();
    CopyMemory(blackCopy, scratch, (SIZE_T)bw * bh * sizeof(ULONG));

    int count = bw * bh;
    for (int i = 0; i < count; ++i)
        scratch[i] = 0x00FFFFFFu;
    localBox.left = rc.left - x0;
    localBox.top = rc.top - y0;
    localBox.right = rc.right - x0;
    localBox.bottom = rc.bottom - y0;
    DrawTextW(memDc, text, -1, &localBox, format | DT_NOPREFIX);
    GdiFlush();

    for (int y = 0; y < bh; ++y)
    {
        ULONG *dstRow = m_Bits + (SIZE_T)(y0 + y) * m_Width + x0;
        const ULONG *blkRow = blackCopy + (SIZE_T)y * bw;
        const ULONG *whtRow = scratch + (SIZE_T)y * bw;
        for (int x = 0; x < bw; ++x)
        {
            ULONG blk = blkRow[x];
            ULONG wht = whtRow[x];
            int br = (int)((blk >> 16) & 0xFFu);
            int bg = (int)((blk >> 8) & 0xFFu);
            int bb = (int)(blk & 0xFFu);
            int wr = (int)((wht >> 16) & 0xFFu);
            int wg = (int)((wht >> 8) & 0xFFu);
            int wb = (int)(wht & 0xFFu);
            int diff = ((wr - br) + (wg - bg) + (wb - bb) + 1) / 3;
            int sa = 255 - diff;
            if (sa <= 0)
                continue;
            if (sa > 255)
                sa = 255;
            ULONG sr = (ULONG)max(0, min(sa, br));
            ULONG sg = (ULONG)max(0, min(sa, bg));
            ULONG sb = (ULONG)max(0, min(sa, bb));
            if (sa == 255)
            {
                dstRow[x] = 0xFF000000u | (sr << 16) | (sg << 8) | sb;
            }
            else
            {
                ULONG dst = dstRow[x];
                ULONG inv = 255u - (ULONG)sa;
                ULONG outA = (ULONG)sa + (((dst >> 24) * inv + 127u) / 255u);
                ULONG outR = sr + ((((dst >> 16) & 0xFFu) * inv + 127u) / 255u);
                ULONG outG = sg + ((((dst >> 8) & 0xFFu) * inv + 127u) / 255u);
                ULONG outB = sb + (((dst & 0xFFu) * inv + 127u) / 255u);
                dstRow[x] = (min(outA, 255u) << 24) | (min(outR, 255u) << 16) |
                            (min(outG, 255u) << 8) | min(outB, 255u);
            }
        }
    }

    SelectObject(memDc, oldFont);
    SelectObject(memDc, oldBmp);
    DeleteObject(dib);
    DeleteDC(memDc);
    HeapFree(GetProcessHeap(), 0, blackCopy);
}

SIZE
Canvas::MeasureText(LPCWSTR text, HFONT font)
{
    SIZE size = { 0, 0 };
    HGDIOBJ old = SelectObject(m_Dc, font);

    GetTextExtentPoint32W(m_Dc, text, lstrlenW(text), &size);
    SelectObject(m_Dc, old);
    return size;
}

void
Canvas::Icon(LPCWSTR name, const RECT &rc, COLORREF color)
{
    FillIcon(*m_Graphics, name, Gdiplus::RectF((float)rc.left, (float)rc.top, (float)(rc.right - rc.left),
                                                (float)(rc.bottom - rc.top)), color);
}

}
