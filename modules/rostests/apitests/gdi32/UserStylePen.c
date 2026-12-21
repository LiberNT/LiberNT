/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the dashes and gaps a cosmetic PS_USERSTYLE pen draws on a DIB section
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define LINE_WIDTH 64

static ULONG *Bits;

static void
DrawUserStyleLine(HDC hdc, int BkMode)
{
    static const DWORD Style[] = { 2, 1 };
    LOGBRUSH Brush = { BS_SOLID, RGB(0, 0, 0), 0 };
    HGDIOBJ Old;
    HPEN Pen;
    ULONG Index;

    for (Index = 0; Index < LINE_WIDTH * 3; Index++)
        Bits[Index] = 0x00FFFFFF;
    Pen = ExtCreatePen(PS_COSMETIC | PS_USERSTYLE, 1, &Brush, ARRAYSIZE(Style), Style);
    ok(Pen != NULL, "ExtCreatePen failed: %lu\n", GetLastError());
    if (Pen == NULL)
        return;
    Old = SelectObject(hdc, Pen);
    SetBkMode(hdc, BkMode);
    SetBkColor(hdc, RGB(0xFF, 0, 0));
    MoveToEx(hdc, 0, 1, NULL);
    LineTo(hdc, LINE_WIDTH, 1);
    SelectObject(hdc, Old);
    DeleteObject(Pen);
}

START_TEST(UserStylePen)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), LINE_WIDTH, -3, 1, 32, BI_RGB } };
    HBITMAP hbm;
    HGDIOBJ Old;
    HDC hdc;

    hdc = CreateCompatibleDC(NULL);
    hbm = CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    ok(hdc != NULL && hbm != NULL, "Creating the DIB section failed: %lu\n", GetLastError());
    if (hdc == NULL || hbm == NULL)
        return;
    Old = SelectObject(hdc, hbm);

    DrawUserStyleLine(hdc, TRANSPARENT);
    GdiFlush();
    ok(Bits[LINE_WIDTH + 0] == 0, "The first pixel of the dash is 0x%06lx\n", Bits[LINE_WIDTH + 0]);
    ok(Bits[LINE_WIDTH + 5] == 0, "The last pixel of the dash is 0x%06lx\n", Bits[LINE_WIDTH + 5]);
    ok(Bits[LINE_WIDTH + 6] == 0x00FFFFFF, "The first pixel of the gap is 0x%06lx\n", Bits[LINE_WIDTH + 6]);
    ok(Bits[LINE_WIDTH + 8] == 0x00FFFFFF, "The last pixel of the gap is 0x%06lx\n", Bits[LINE_WIDTH + 8]);
    ok(Bits[LINE_WIDTH + 9] == 0, "The first pixel of the second dash is 0x%06lx\n", Bits[LINE_WIDTH + 9]);
    ok(Bits[1] == 0x00FFFFFF && Bits[2 * LINE_WIDTH + 1] == 0x00FFFFFF, "The line is wider than one pixel\n");

    DrawUserStyleLine(hdc, OPAQUE);
    GdiFlush();
    ok(Bits[LINE_WIDTH + 2] == 0, "With an opaque background the dash is 0x%06lx\n", Bits[LINE_WIDTH + 2]);
    ok(Bits[LINE_WIDTH + 7] == 0x00FFFFFF, "With an opaque background the gap of an extended pen is 0x%06lx\n",
       Bits[LINE_WIDTH + 7]);

    SelectObject(hdc, Old);
    DeleteObject(hbm);
    DeleteDC(hdc);
}
