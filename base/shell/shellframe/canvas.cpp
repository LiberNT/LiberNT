/*
 * PROJECT:     LiberNT Shell Frame
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Double-buffered premultiplied ARGB drawing surface
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shellframe.h"
#include <uxtheme.h>
#include <libernt/dwmframe.h>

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

/* A DIB section reports a positive height either way: find whether its first stored row is the top one */
static BOOL
DibTopDown(HDC hdc, const DIBSECTION &section)
{
    PBYTE first = (PBYTE)section.dsBm.bmBits;
    PBYTE last = first + (SIZE_T)(section.dsBm.bmHeight - 1) * section.dsBm.bmWidthBytes;
    POINT origin = { 0, 0 };
    BYTE savedFirst[4], savedLast[4];
    BOOL topDown;

    if (section.dsBm.bmHeight <= 1)
        return TRUE;
    memcpy(savedFirst, first, sizeof(savedFirst));
    memcpy(savedLast, last, sizeof(savedLast));
    DPtoLP(hdc, &origin, 1);
    if (!SetPixelV(hdc, origin.x, origin.y, RGB(savedFirst[2] ^ 0xFF, savedFirst[1], savedFirst[0])))
        return TRUE;
    GdiFlush();
    topDown = first[2] != savedFirst[2];
    memcpy(first, savedFirst, sizeof(savedFirst));
    memcpy(last, savedLast, sizeof(savedLast));
    return topDown;
}

static void
ClearAlpha(HDC hdc, const RECT &rc, BOOL keepOpaque)
{
    DIBSECTION section;
    RECT area = rc;
    BOOL topDown;

    if (GetObjectW(GetCurrentObject(hdc, OBJ_BITMAP), sizeof(section), &section) != sizeof(section) ||
        section.dsBm.bmBitsPixel != 32 || !section.dsBm.bmBits)
        return;
    GdiFlush();
    topDown = DibTopDown(hdc, section);
    LPtoDP(hdc, (POINT *)&area, 2);
    if (area.left < 0)
        area.left = 0;
    if (area.top < 0)
        area.top = 0;
    if (area.right > section.dsBm.bmWidth)
        area.right = section.dsBm.bmWidth;
    if (area.bottom > section.dsBm.bmHeight)
        area.bottom = section.dsBm.bmHeight;
    for (LONG y = area.top; y < area.bottom; y++)
    {
        LONG line = topDown ? y : section.dsBm.bmHeight - 1 - y;
        PBYTE row = (PBYTE)section.dsBm.bmBits + (SIZE_T)line * section.dsBm.bmWidthBytes;

        for (LONG x = area.left; x < area.right; x++)
        {
            if (!keepOpaque || row[x * 4 + 3] != 255)
                row[x * 4 + 3] = 0;
        }
    }
}

static void
SettleAlpha(HDC hdc, const RECT &rc)
{
    ClearAlpha(hdc, rc, TRUE);
}

static void ComposeGlassIcon(HDC hdc, HIMAGELIST list, int index, int x, int y);

Canvas::Canvas(HDC target, const RECT &bounds) :
    m_Target(target),
    m_Bounds(bounds),
    m_Dc(NULL),
    m_Bitmap(NULL),
    m_OldBitmap(NULL),
    m_Bits(NULL),
    m_Width(max(1, (int)(bounds.right - bounds.left))),
    m_Height(max(1, (int)(bounds.bottom - bounds.top))),
    m_Transparent(false),
    m_Graphics(NULL),
    m_GlassText(),
    m_GlassTextCount(0),
    m_GlassIcon(),
    m_GlassIconCount(0)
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
    m_Graphics = new Gdiplus::Graphics(m_Dc);
    m_Graphics->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    m_Graphics->SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
}

void
Canvas::ClearGlassKey()
{
    HWND window = WindowFromDC(m_Target), root = window ? GetAncestor(window, GA_ROOT) : NULL;
    ULONG_PTR key = root ? (ULONG_PTR)GetPropW(root, DWM_PROP_BACKDROP_COLOR) : 0;
    ULONG_PTR top, left, right, bottom;
    POINT origin = { 0, 0 };
    RECT client, bands[4];
    HIGHCONTRASTW contrast = { sizeof(contrast) };

    if (!key || !GetPropW(root, DWM_PROP_FRAME_ALPHA) || !IsAppThemed() ||
        (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
         (contrast.dwFlags & HCF_HIGHCONTRASTON)) ||
        !GetClientRect(root, &client) ||
        !ClientToScreen(root, &origin) || !ScreenToClient(window, &origin))
        return;
    top = (ULONG_PTR)GetPropW(root, DWM_PROP_BACKDROP_NC_EXTEND);
    left = (ULONG_PTR)GetPropW(root, DWM_PROP_BACKDROP_NC_EXTEND_LEFT);
    right = (ULONG_PTR)GetPropW(root, DWM_PROP_BACKDROP_NC_EXTEND_RIGHT);
    bottom = (ULONG_PTR)GetPropW(root, DWM_PROP_BACKDROP_NC_EXTEND_BOTTOM);
    SetRect(&bands[0], 0, 0, client.right, top > 1 ? (LONG)(top - 1) : 0);
    SetRect(&bands[1], 0, 0, left > 1 ? (LONG)(left - 1) : 0, client.bottom);
    SetRect(&bands[2], right > 1 ? client.right - (LONG)(right - 1) : client.right, 0, client.right, client.bottom);
    SetRect(&bands[3], 0, bottom > 1 ? client.bottom - (LONG)(bottom - 1) : client.bottom, client.right, client.bottom);
    for (RECT &band : bands)
    {
        OffsetRect(&band, origin.x, origin.y);
        if (IntersectRect(&band, &band, &m_Bounds))
            ReplaceColor(band, (COLORREF)(key - 1), RGB(0, 0, 0));
    }
}

Canvas::~Canvas()
{
    RECT area = m_Bounds, clip;
    int complexity;

    m_Graphics->Flush(Gdiplus::FlushIntentionSync);
    if (!m_Transparent)
        ClearGlassKey();
    delete m_Graphics;
    GdiFlush();

    complexity = GetClipBox(m_Target, &clip);
    if (complexity == NULLREGION || (complexity > NULLREGION && !IntersectRect(&area, &area, &clip)))
        SetRectEmpty(&area);
    if (!IsRectEmpty(&area))
    {
        RECT local = area;

        OffsetRect(&local, -m_Bounds.left, -m_Bounds.top);
        if (!m_Transparent)
            SettleAlpha(m_Dc, local);
        UINT contrast = m_GlassTextCount ? ThemeGlassTextContrast() : 0;

        for (UINT i = 0; i < m_GlassIconCount; i++)
            ComposeGlassIcon(m_Dc, m_GlassIcon[i].List, m_GlassIcon[i].Index, m_GlassIcon[i].X, m_GlassIcon[i].Y);

        for (UINT i = 0; i < m_GlassTextCount; i++)
            ComposeGlassText(m_Dc, m_GlassText[i].Text, m_GlassText[i].Rc, m_GlassText[i].Font, m_GlassText[i].Color,
                             m_GlassText[i].Format, contrast);
        BitBlt(m_Target, area.left, area.top, area.right - area.left, area.bottom - area.top, m_Dc, local.left,
               local.top, SRCCOPY);
    }
    for (UINT i = 0; i < m_GlassTextCount; i++)
        HeapFree(GetProcessHeap(), 0, m_GlassText[i].Text);
    SelectObject(m_Dc, m_OldBitmap);
    DeleteObject(m_Bitmap);
    DeleteDC(m_Dc);
}

void
Canvas::ReplaceColor(const RECT &rc, COLORREF from, COLORREF to)
{
    DIBSECTION section;
    RECT area = rc;
    BOOL topDown;

    m_Graphics->Flush(Gdiplus::FlushIntentionSync);
    if (GetObjectW(m_Bitmap, sizeof(section), &section) != sizeof(section) || section.dsBm.bmBitsPixel != 32 ||
        !section.dsBm.bmBits)
        return;
    GdiFlush();
    topDown = DibTopDown(m_Dc, section);
    OffsetRect(&area, -m_Bounds.left, -m_Bounds.top);
    area.left = max(area.left, 0L);
    area.top = max(area.top, 0L);
    area.right = min(area.right, (LONG)section.dsBm.bmWidth);
    area.bottom = min(area.bottom, (LONG)section.dsBm.bmHeight);
    for (LONG y = area.top; y < area.bottom; y++)
    {
        LONG line = topDown ? y : section.dsBm.bmHeight - 1 - y;
        PBYTE row = (PBYTE)section.dsBm.bmBits + (SIZE_T)line * section.dsBm.bmWidthBytes;

        for (LONG x = area.left; x < area.right; x++)
        {
            PBYTE pixel = row + x * 4;

            if (pixel[0] == GetBValue(from) && pixel[1] == GetGValue(from) && pixel[2] == GetRValue(from))
            {
                pixel[0] = GetBValue(to);
                pixel[1] = GetGValue(to);
                pixel[2] = GetRValue(to);
                pixel[3] = 0;
            }
        }
    }
}

void
Canvas::Fill(const RECT &rc, COLORREF color)
{
    m_Graphics->Flush(Gdiplus::FlushIntentionSync);
    if (color == SHELLFRAME_TRANSPARENT)
    {
        if (FillRect(m_Dc, &rc, (HBRUSH)GetStockObject(BLACK_BRUSH)))
            m_Transparent = true;
        return;
    }
    if (m_Transparent && m_Bits)
    {
        RECT area, clip, surface = { 0, 0, m_Width, m_Height };
        int region = GetClipBox(m_Dc, &clip);

        if (region <= NULLREGION || !IntersectRect(&area, &rc, &clip))
            return;
        if (region == COMPLEXREGION || GetMapMode(m_Dc) != MM_TEXT)
        {
            Gdiplus::Graphics graphics(m_Dc);
            Gdiplus::SolidBrush brush(ToColor(color));

            graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
            graphics.FillRectangle(&brush, Gdiplus::Rect(area.left, area.top, area.right - area.left,
                                                         area.bottom - area.top));
            return;
        }
        if (!LPtoDP(m_Dc, (POINT *)&area, 2) || !IntersectRect(&area, &area, &surface))
            return;
        ULONG pixel = ToColor(color).GetValue();
        GdiFlush();
        for (LONG y = area.top; y < area.bottom; y++)
        {
            ULONG *row = m_Bits + (SIZE_T)y * m_Width;
            for (LONG x = area.left; x < area.right; x++)
                row[x] = pixel;
        }
        return;
    }
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(m_Dc, &rc, brush);
    DeleteObject(brush);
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
    {
        Gdiplus::Graphics graphics(hdc);
        Gdiplus::GraphicsPath path(Gdiplus::FillModeAlternate);
        Gdiplus::SolidBrush brush(ToColor(color));

        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        AddRoundRect(path, Gdiplus::RectF((float)rc.left, (float)rc.top, (float)(rc.right - rc.left),
                                          (float)(rc.bottom - rc.top)), radius);
        graphics.FillPath(&brush, &path);
    }
    SettleAlpha(hdc, rc);
}

void
MarkGlassContent(HDC hdc, const RECT &rc)
{
    ClearAlpha(hdc, rc, FALSE);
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
Canvas::GlassFill(const RECT &rc, float radius, COLORREF color, BYTE opacity, float border)
{
    float width = (float)(rc.right - rc.left), height = (float)(rc.bottom - rc.top);
    if (width <= 0.0f || height <= 0.0f || !opacity)
        return;

    Gdiplus::GraphicsPath path(Gdiplus::FillModeAlternate);
    Gdiplus::SolidBrush brush(Gdiplus::Color(opacity, GetRValue(color), GetGValue(color), GetBValue(color)));
    Gdiplus::RectF box((float)rc.left, (float)rc.top, width, height);

    AddRoundRect(path, box, radius);
    if (border > 0.0f && width > 2.0f * border && height > 2.0f * border)
    {
        box.Inflate(-border, -border);
        AddRoundRect(path, box, radius - border);
    }
    if (m_Graphics->FillPath(&brush, &path) == Gdiplus::Ok)
        m_Transparent = true;
}

void
Canvas::GlassIcon(HIMAGELIST list, int index, int x, int y)
{
    if (m_GlassIconCount >= _countof(m_GlassIcon))
    {
        ImageList_Draw(list, index, m_Dc, x, y, ILD_TRANSPARENT);
        return;
    }
    m_GlassIcon[m_GlassIconCount].List = list;
    m_GlassIcon[m_GlassIconCount].Index = index;
    m_GlassIcon[m_GlassIconCount].X = x;
    m_GlassIcon[m_GlassIconCount].Y = y;
    m_GlassIconCount++;
}

/* An anti-aliased icon edge keeps its coverage as alpha over the glass, as glass text does */
static void
ComposeGlassIcon(HDC hdc, HIMAGELIST list, int index, int x, int y)
{
    BITMAPINFO info = { };
    DIBSECTION section;
    POINT at = { x, y };
    PBYTE icon = NULL;
    HBITMAP bitmap;
    HDC memory;
    HGDIOBJ old;
    int cx, cy;
    BOOL topDown;

    if (!ImageList_GetIconSize(list, &cx, &cy) || cx <= 0 || cy <= 0 ||
        GetObjectW(GetCurrentObject(hdc, OBJ_BITMAP), sizeof(section), &section) != sizeof(section) ||
        section.dsBm.bmBitsPixel != 32 || !section.dsBm.bmBits)
    {
        ImageList_Draw(list, index, hdc, x, y, ILD_TRANSPARENT);
        return;
    }
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = cx;
    info.bmiHeader.biHeight = -cy;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    memory = CreateCompatibleDC(hdc);
    bitmap = memory ? CreateDIBSection(memory, &info, DIB_RGB_COLORS, (void **)&icon, NULL, 0) : NULL;
    if (!bitmap || !icon)
    {
        if (memory)
            DeleteDC(memory);
        ImageList_Draw(list, index, hdc, x, y, ILD_TRANSPARENT);
        return;
    }
    old = SelectObject(memory, bitmap);
    ZeroMemory(icon, (SIZE_T)cx * cy * 4);
    ImageList_Draw(list, index, memory, 0, 0, ILD_NORMAL);
    GdiFlush();
    topDown = DibTopDown(hdc, section);
    LPtoDP(hdc, &at, 1);
    for (int row = 0; row < cy; row++)
    {
        int ty = at.y + row;
        PBYTE target;

        if (ty < 0 || ty >= section.dsBm.bmHeight)
            continue;
        target = (PBYTE)section.dsBm.bmBits + (SIZE_T)(topDown ? ty : section.dsBm.bmHeight - 1 - ty) * section.dsBm.bmWidthBytes;
        for (int col = 0; col < cx; col++)
        {
            const BYTE *source = icon + ((SIZE_T)row * cx + col) * 4;
            int tx = at.x + col;
            PBYTE pixel;
            UINT keep;

            if (source[3] == 0 || tx < 0 || tx >= section.dsBm.bmWidth)
                continue;
            pixel = target + tx * 4;
            keep = 255 - source[3];
            for (int channel = 0; channel < 4; channel++)
                pixel[channel] = (BYTE)min(255u, source[channel] + (pixel[channel] * keep + 127) / 255);
        }
    }
    SelectObject(memory, old);
    DeleteObject(bitmap);
    DeleteDC(memory);
}

void
Canvas::GlassText(LPCWSTR text, const RECT &rc, HFONT font, COLORREF color, UINT format)
{
    SIZE_T size = ((SIZE_T)lstrlenW(text) + 1) * sizeof(WCHAR);
    GlassTextOp &op = m_GlassText[m_GlassTextCount];

    if (m_GlassTextCount >= _countof(m_GlassText) || !(op.Text = (LPWSTR)HeapAlloc(GetProcessHeap(), 0, size)))
    {
        Text(text, rc, font, color, format);
        return;
    }
    CopyMemory(op.Text, text, size);
    op.Rc = rc;
    op.Font = font;
    op.Color = color;
    op.Format = format;
    m_GlassTextCount++;
}

static const UINT DarkInkGlassTextContrast = 3;

static BOOL
CopyClip(HDC from, HDC to, const RECT &area)
{
    HRGN clip = CreateRectRgn(0, 0, 0, 0);
    BOOL copied = clip && GetClipRgn(from, clip) == 1 && OffsetRgn(clip, -area.left, -area.top) != ERROR &&
                  SelectClipRgn(to, clip) != ERROR;

    if (clip)
        DeleteObject(clip);
    return copied;
}

static void
NeutralInk(PBYTE pixel, const BYTE *inked, COLORREF color)
{
    const BYTE ink[3] = { GetBValue(color), GetGValue(color), GetRValue(color) };
    LONG moved = 0, span = 0;

    for (int k = 0; k < 3; k++)
    {
        LONG range = (LONG)ink[k] - pixel[k];

        moved += range < 0 ? (LONG)pixel[k] - inked[k] : (LONG)inked[k] - pixel[k];
        span += labs(range);
    }
    if (!span)
    {
        pixel[0] = inked[0];
        pixel[1] = inked[1];
        pixel[2] = inked[2];
        return;
    }
    moved = max(0L, min(moved, span));
    for (int k = 0; k < 3; k++)
    {
        LONG step = ((LONG)ink[k] - pixel[k]) * moved;

        pixel[k] = (BYTE)(pixel[k] + (step >= 0 ? (step + span / 2) / span : -((span / 2 - step) / span)));
    }
}

static void
ComposeText(HDC hdc, LPCWSTR text, RECT box, HFONT font, COLORREF color, UINT format, UINT contrast,
            const BITMAP &bitmap, BOOL topDown, BOOL native, BOOL opaque)
{
    BYTE boost[256];
    BITMAPINFO info = { };
    RECT area, surface = { 0, 0, bitmap.bmWidth, bitmap.bmHeight };
    LOGFONTW face;
    HFONT smooth = NULL, clear = NULL;
    HDC memory, inkDc = NULL;
    HBITMAP mask, ink = NULL;
    HGDIOBJ oldMask, oldFont, oldInk = NULL;
    PBYTE coverage = NULL, drawn = NULL;
    LONG width;
    BOOL dark = GetRValue(color) * 299 + GetGValue(color) * 587 + GetBValue(color) * 114 < 128000;
    int region = GetClipBox(hdc, &area);

    if (region <= NULLREGION || (!(format & DT_NOCLIP) && !IntersectRect(&area, &area, &box)) ||
        !LPtoDP(hdc, (POINT *)&area, 2) || !IntersectRect(&area, &area, &surface) || !LPtoDP(hdc, (POINT *)&box, 2))
        return;
    width = area.right - area.left;
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -(area.bottom - area.top);
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    memory = CreateCompatibleDC(hdc);
    mask = memory ? CreateDIBSection(memory, &info, DIB_RGB_COLORS, (void **)&coverage, NULL, 0) : NULL;
    if (!mask || !coverage)
    {
        if (mask)
            DeleteObject(mask);
        if (memory)
            DeleteDC(memory);
        return;
    }
    oldMask = SelectObject(memory, mask);
    SetViewportOrgEx(memory, -area.left, -area.top, NULL);
    FillRect(memory, &area, (HBRUSH)GetStockObject(WHITE_BRUSH));
    if (region == COMPLEXREGION)
    {
        if (!CopyClip(hdc, memory, area))
        {
            SelectObject(memory, oldMask);
            DeleteObject(mask);
            DeleteDC(memory);
            return;
        }
    }
    if (GetObjectW(font, sizeof(face), &face) == sizeof(face) && face.lfQuality != ANTIALIASED_QUALITY)
    {
        face.lfQuality = ANTIALIASED_QUALITY;
        smooth = CreateFontIndirectW(&face);
    }
    if (native && dark && GetObjectW(font, sizeof(face), &face) == sizeof(face))
    {
        face.lfQuality = CLEARTYPE_QUALITY;
        clear = CreateFontIndirectW(&face);
    }
    oldFont = SelectObject(memory, smooth ? smooth : font);
    SetBkMode(memory, TRANSPARENT);
    SetTextColor(memory, RGB(0, 0, 0));
    DrawTextW(memory, text, -1, &box, format | DT_NOPREFIX);
    SelectObject(memory, oldFont);
    if (native)
    {
        inkDc = CreateCompatibleDC(hdc);
        ink = inkDc ? CreateDIBSection(inkDc, &info, DIB_RGB_COLORS, (void **)&drawn, NULL, 0) : NULL;
        if (ink && drawn)
        {
            oldInk = SelectObject(inkDc, ink);
            GdiFlush();
            for (LONG y = area.top; y < area.bottom; y++)
            {
                LONG line = topDown ? y : bitmap.bmHeight - 1 - y;

                CopyMemory(drawn + (SIZE_T)(y - area.top) * width * 4,
                           (const BYTE *)bitmap.bmBits + (SIZE_T)line * bitmap.bmWidthBytes + (SIZE_T)area.left * 4,
                           (SIZE_T)width * 4);
            }
            SetViewportOrgEx(inkDc, -area.left, -area.top, NULL);
            if (region == COMPLEXREGION && !CopyClip(hdc, inkDc, area))
                drawn = NULL;
        }
        else
            drawn = NULL;
        if (drawn)
        {
            HGDIOBJ oldInkFont = SelectObject(inkDc, clear ? clear : smooth ? smooth : font);

            SetBkMode(inkDc, TRANSPARENT);
            SetTextColor(inkDc, color);
            DrawTextW(inkDc, text, -1, &box, format | DT_NOPREFIX);
            SelectObject(inkDc, oldInkFont);
        }
    }
    GdiFlush();
    if (dark)
        contrast = min(contrast, DarkInkGlassTextContrast);
    if (contrast)
    {
        for (UINT i = 0; i < 256; i++)
            boost[i] = (BYTE)((i * (contrast + 1) * 255 + (i * contrast + 255) / 2) / (i * contrast + 255));
    }
    for (LONG y = area.top; y < area.bottom; y++)
    {
        const BYTE *source = coverage + (SIZE_T)(y - area.top) * width * 4;
        const BYTE *inkRow = drawn ? drawn + (SIZE_T)(y - area.top) * width * 4 : NULL;
        LONG line = topDown ? y : bitmap.bmHeight - 1 - y;
        PBYTE pixel = (PBYTE)bitmap.bmBits + (SIZE_T)line * bitmap.bmWidthBytes + (SIZE_T)area.left * 4;

        for (LONG x = 0; x < width; x++, source += 4, pixel += 4)
        {
            UINT c = 255 - min(source[0], min(source[1], source[2]));
            UINT alpha = opaque ? 255 : pixel[3];

            if (!alpha && (pixel[0] | pixel[1] | pixel[2]))
                alpha = 255;
            if (inkRow && alpha == 255)
            {
                const BYTE *inked = inkRow + x * 4;

                if (c || inked[0] != pixel[0] || inked[1] != pixel[1] || inked[2] != pixel[2])
                {
                    if (clear)
                        NeutralInk(pixel, inked, color);
                    else
                    {
                        pixel[0] = inked[0];
                        pixel[1] = inked[1];
                        pixel[2] = inked[2];
                    }
                    pixel[3] = 255;
                }
                continue;
            }
            if (!c)
                continue;
            if (contrast)
                c = boost[c];
            pixel[0] = (BYTE)((GetBValue(color) * c + pixel[0] * (255 - c) + 127) / 255);
            pixel[1] = (BYTE)((GetGValue(color) * c + pixel[1] * (255 - c) + 127) / 255);
            pixel[2] = (BYTE)((GetRValue(color) * c + pixel[2] * (255 - c) + 127) / 255);
            pixel[3] = (BYTE)(c + (alpha * (255 - c) + 127) / 255);
        }
    }
    if (oldInk)
        SelectObject(inkDc, oldInk);
    if (ink)
        DeleteObject(ink);
    if (inkDc)
        DeleteDC(inkDc);
    SelectObject(memory, oldMask);
    DeleteObject(mask);
    DeleteDC(memory);
    if (smooth)
        DeleteObject(smooth);
    if (clear)
        DeleteObject(clear);
}

void
Canvas::Text(LPCWSTR text, const RECT &rc, HFONT font, COLORREF color, UINT format)
{
    if (!text || !text[0] || !m_Bits)
        return;

    BITMAP bitmap = { 0, m_Width, m_Height, m_Width * 4, 1, 32, m_Bits };

    m_Graphics->Flush(Gdiplus::FlushIntentionSync);
    ComposeText(m_Dc, text, rc, font, color, format, 0, bitmap, TRUE, TRUE, !m_Transparent);
}

void
ComposeGlassText(HDC hdc, LPCWSTR text, const RECT &rc, HFONT font, COLORREF color, UINT format, UINT contrast)
{
    DIBSECTION section;

    if (GetObjectW(GetCurrentObject(hdc, OBJ_BITMAP), sizeof(section), &section) != sizeof(section) ||
        section.dsBm.bmBitsPixel != 32 || !section.dsBm.bmBits)
    {
        RECT box = rc;
        COLORREF oldColor = SetTextColor(hdc, color);
        HGDIOBJ oldFont = SelectObject(hdc, font);

        DrawTextW(hdc, text, -1, &box, format | DT_NOPREFIX);
        SelectObject(hdc, oldFont);
        SetTextColor(hdc, oldColor);
        return;
    }
    GdiFlush();
    ComposeText(hdc, text, rc, font, color, format, contrast, section.dsBm, DibTopDown(hdc, section), FALSE, FALSE);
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
