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

/* GDI's RoundRect has no smoothing and GDI+ paths are not mirror symmetric, so the corners are blended here */
static __inline VOID
ShellFillRoundRect(HDC hdc, const RECT *prc, int radius, COLORREF fill, COLORREF edge)
{
    int cx = prc->right - prc->left, cy = prc->bottom - prc->top;
    int corner, x, y;
    BITMAPINFO info;
    HBITMAP bitmap;
    HGDIOBJ old;
    HBRUSH brush;
    DWORD *bits;
    HDC memory;
    RECT rc;

    if (cx <= 0 || cy <= 0)
        return;
    if (radius * 2 > cx)
        radius = cx / 2;
    if (radius * 2 > cy)
        radius = cy / 2;
    if (radius < 0)
        radius = 0;

    brush = CreateSolidBrush(edge);
    SetRect(&rc, prc->left + radius, prc->top, prc->right - radius, prc->bottom);
    FillRect(hdc, &rc, brush);
    SetRect(&rc, prc->left, prc->top + radius, prc->right, prc->bottom - radius);
    FillRect(hdc, &rc, brush);
    DeleteObject(brush);
    if (cx > 2 && cy > 2)
    {
        brush = CreateSolidBrush(fill);
        SetRect(&rc, prc->left + radius, prc->top + 1, prc->right - radius, prc->bottom - 1);
        FillRect(hdc, &rc, brush);
        SetRect(&rc, prc->left + 1, prc->top + radius, prc->right - 1, prc->bottom - radius);
        FillRect(hdc, &rc, brush);
        DeleteObject(brush);
    }
    if (radius == 0)
        return;

    ZeroMemory(&info, sizeof(info));
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = radius;
    info.bmiHeader.biHeight = -radius;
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
    for (corner = 0; corner < 4; ++corner)
    {
        int left = (corner & 1) ? prc->right - radius : prc->left;
        int top = (corner & 2) ? prc->bottom - radius : prc->top;

        BitBlt(memory, 0, 0, radius, radius, hdc, left, top, SRCCOPY);
        GdiFlush();
        for (y = 0; y < radius; ++y)
        {
            for (x = 0; x < radius; ++x)
            {
                int px = left - prc->left + x, py = top - prc->top + y;
                ULONG outer = ShellRoundCoverage(px, py, cx, cy, radius);
                ULONG inner = ShellRoundCoverage(px - 1, py - 1, cx - 2, cy - 2, radius - 1);
                DWORD under = bits[y * radius + x];
                ULONG red, green, blue;

                if (inner > outer)
                    inner = outer;
                red = (((under >> 16) & 0xFF) * (255 - outer) + GetRValue(edge) * (outer - inner) +
                       GetRValue(fill) * inner + 127) / 255;
                green = (((under >> 8) & 0xFF) * (255 - outer) + GetGValue(edge) * (outer - inner) +
                         GetGValue(fill) * inner + 127) / 255;
                blue = ((under & 0xFF) * (255 - outer) + GetBValue(edge) * (outer - inner) +
                        GetBValue(fill) * inner + 127) / 255;
                bits[y * radius + x] = (red << 16) | (green << 8) | blue;
            }
        }
        BitBlt(hdc, left, top, radius, radius, memory, 0, 0, SRCCOPY);
    }
    SelectObject(memory, old);
    DeleteObject(bitmap);
    DeleteDC(memory);
}
