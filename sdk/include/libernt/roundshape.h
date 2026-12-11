/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Rounded rectangles, pills and circles drawn by the shell
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <math.h>

static __inline ULONG
ShellRoundCoverage(int x, int y, int cx, int cy, int radius)
{
    double dx = 0.0, dy = 0.0, coverage;

    if (x < 0 || y < 0 || x >= cx || y >= cy)
        return 0;
    if (radius * 2 > cx)
        radius = cx / 2;
    if (radius * 2 > cy)
        radius = cy / 2;
    if (radius <= 0)
        return 255;
    if (x < radius)
        dx = radius - (x + 0.5);
    else if (x >= cx - radius)
        dx = (x + 0.5) - (cx - radius);
    if (y < radius)
        dy = radius - (y + 0.5);
    else if (y >= cy - radius)
        dy = (y + 0.5) - (cy - radius);
    if (dx <= 0.0 || dy <= 0.0)
        return 255;
    coverage = 0.5 - (sqrt(dx * dx + dy * dy) - radius);
    if (coverage <= 0.0)
        return 0;
    if (coverage >= 1.0)
        return 255;
    return (ULONG)(coverage * 255.0 + 0.5);
}

/* GDI's RoundRect has no smoothing and GDI+ paths are not mirror symmetric, so the shape is blended here; the alpha
   channel is composed too, so the shape stays opaque on per-pixel alpha surfaces */
static __inline VOID
ShellFillRoundRect(HDC hdc, const RECT *prc, int radius, COLORREF fill, COLORREF edge)
{
    int cx = prc->right - prc->left, cy = prc->bottom - prc->top;
    int x, y;
    BITMAPINFO info;
    HBITMAP bitmap;
    HGDIOBJ old;
    DWORD *bits;
    HDC memory;

    if (cx <= 0 || cy <= 0)
        return;
    if (radius * 2 > cx)
        radius = cx / 2;
    if (radius * 2 > cy)
        radius = cy / 2;
    if (radius < 0)
        radius = 0;

    ZeroMemory(&info, sizeof(info));
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = cx;
    info.bmiHeader.biHeight = -cy;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    memory = CreateCompatibleDC(hdc);
    if (memory == NULL)
        return;
    bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    if (bitmap == NULL)
    {
        DeleteDC(memory);
        return;
    }
    old = SelectObject(memory, bitmap);
    BitBlt(memory, 0, 0, cx, cy, hdc, prc->left, prc->top, SRCCOPY);
    GdiFlush();
    for (y = 0; y < cy; ++y)
    {
        for (x = 0; x < cx; ++x)
        {
            ULONG outer = ShellRoundCoverage(x, y, cx, cy, radius);
            ULONG inner = cx > 2 && cy > 2 ? ShellRoundCoverage(x - 1, y - 1, cx - 2, cy - 2, radius > 0 ? radius - 1 : 0) : 0;
            DWORD under = bits[y * cx + x];
            ULONG red, green, blue, alpha;

            if (inner > outer)
                inner = outer;
            if (outer == 0)
                continue;
            red = (((under >> 16) & 0xFF) * (255 - outer) + GetRValue(edge) * (outer - inner) +
                   GetRValue(fill) * inner + 127) / 255;
            green = (((under >> 8) & 0xFF) * (255 - outer) + GetGValue(edge) * (outer - inner) +
                     GetGValue(fill) * inner + 127) / 255;
            blue = ((under & 0xFF) * (255 - outer) + GetBValue(edge) * (outer - inner) + GetBValue(fill) * inner + 127) /
                   255;
            alpha = ((under >> 24) * (255 - outer) + 255 * outer + 127) / 255;
            bits[y * cx + x] = (alpha << 24) | (red << 16) | (green << 8) | blue;
        }
    }
    BitBlt(hdc, prc->left, prc->top, cx, cy, memory, 0, 0, SRCCOPY);
    SelectObject(memory, old);
    DeleteObject(bitmap);
    DeleteDC(memory);
}
