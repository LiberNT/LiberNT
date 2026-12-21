/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the dashes and gaps a styled geometric pen draws on a DIB section and leaves in a widened path
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define LINE_WIDTH 64
#define LINE_ROWS 7
#define LINE_ROW 3
#define WHITE 0x00FFFFFF

static ULONG *Bits;

static ULONG
LinePixel(int X)
{
    return Bits[LINE_ROW * LINE_WIDTH + X];
}

static BOOL
DrawLine(HDC hdc, HPEN Pen)
{
    HGDIOBJ Old;
    ULONG Index;

    ok(Pen != NULL, "Creating the pen failed: %lu\n", GetLastError());
    if (Pen == NULL)
        return FALSE;
    for (Index = 0; Index < LINE_WIDTH * LINE_ROWS; Index++)
        Bits[Index] = WHITE;
    Old = SelectObject(hdc, Pen);
    SetBkMode(hdc, OPAQUE);
    SetBkColor(hdc, RGB(0xFF, 0, 0));
    MoveToEx(hdc, 0, LINE_ROW, NULL);
    LineTo(hdc, LINE_WIDTH, LINE_ROW);
    SelectObject(hdc, Old);
    DeleteObject(Pen);
    GdiFlush();
    return TRUE;
}

static HPEN
CreateGeometricPen(DWORD Style, DWORD Width)
{
    LOGBRUSH Brush = { BS_SOLID, RGB(0, 0, 0), 0 };

    return ExtCreatePen(PS_GEOMETRIC | PS_ENDCAP_FLAT | PS_JOIN_BEVEL | Style, Width, &Brush, 0, NULL);
}

static void
TestOnePixelDash(HDC hdc)
{
    if (!DrawLine(hdc, CreateGeometricPen(PS_DASH, 1)))
        return;
    ok(LinePixel(0) == 0 && LinePixel(2) == 0, "The first dash is 0x%06lx 0x%06lx\n", LinePixel(0), LinePixel(2));
    ok(LinePixel(3) == WHITE, "The first gap is 0x%06lx\n", LinePixel(3));
    ok(LinePixel(4) == 0 && LinePixel(6) == 0, "The second dash is 0x%06lx 0x%06lx\n", LinePixel(4), LinePixel(6));
    ok(LinePixel(7) == WHITE, "The second gap is 0x%06lx\n", LinePixel(7));
    ok(Bits[(LINE_ROW - 1) * LINE_WIDTH + 1] == WHITE && Bits[(LINE_ROW + 1) * LINE_WIDTH + 1] == WHITE,
       "The line is wider than one pixel\n");
}

static void
TestOnePixelDot(HDC hdc)
{
    if (!DrawLine(hdc, CreateGeometricPen(PS_DOT, 1)))
        return;
    ok(LinePixel(0) == 0, "The first dot is 0x%06lx\n", LinePixel(0));
    ok(LinePixel(1) == WHITE, "The first gap is 0x%06lx\n", LinePixel(1));
    ok(LinePixel(2) == 0, "The second dot is 0x%06lx\n", LinePixel(2));
}

static void
TestWideDash(HDC hdc)
{
    if (!DrawLine(hdc, CreateGeometricPen(PS_DASH, 3)))
        return;
    ok(LinePixel(4) == 0, "The first dash is 0x%06lx\n", LinePixel(4));
    ok(LinePixel(10) == WHITE, "The first gap is 0x%06lx\n", LinePixel(10));
    ok(LinePixel(16) == 0, "The second dash is 0x%06lx\n", LinePixel(16));
    ok(LinePixel(22) == WHITE, "The second gap is 0x%06lx\n", LinePixel(22));
}

static void
TestWideOldStylePen(HDC hdc)
{
    if (!DrawLine(hdc, CreatePen(PS_DASH, 3, RGB(0, 0, 0))))
        return;
    ok(LinePixel(10) == 0 && LinePixel(22) == 0, "A wide pen of CreatePen is dashed: 0x%06lx 0x%06lx\n",
       LinePixel(10), LinePixel(22));
}

static void
TestWidenPath(HDC hdc)
{
    BYTE Types[256];
    POINT Points[256];
    HGDIOBJ Old;
    HPEN Pen;
    int Count;
    int Figures;
    int Index;

    Pen = CreateGeometricPen(PS_DASH, 4);
    ok(Pen != NULL, "Creating the pen failed: %lu\n", GetLastError());
    if (Pen == NULL)
        return;
    Old = SelectObject(hdc, Pen);
    ok(BeginPath(hdc), "BeginPath failed: %lu\n", GetLastError());
    MoveToEx(hdc, 0, 10, NULL);
    LineTo(hdc, 40, 10);
    ok(EndPath(hdc), "EndPath failed: %lu\n", GetLastError());
    ok(WidenPath(hdc), "WidenPath failed: %lu\n", GetLastError());
    Count = GetPath(hdc, Points, Types, ARRAYSIZE(Types));
    ok(Count > 0, "GetPath returned %d: %lu\n", Count, GetLastError());
    Figures = 0;
    for (Index = 0; Index < Count; Index++)
    {
        if ((Types[Index] & ~PT_CLOSEFIGURE) == PT_MOVETO)
            Figures++;
    }
    ok(Figures == 3, "The widened path of the dashes [0,12) [16,28) [32,40) has %d figures\n", Figures);
    AbortPath(hdc);
    SelectObject(hdc, Old);
    DeleteObject(Pen);
}

START_TEST(GeometricDashPen)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), LINE_WIDTH, -LINE_ROWS, 1, 32, BI_RGB } };
    HBITMAP hbm;
    HGDIOBJ Old;
    HDC hdc;

    hdc = CreateCompatibleDC(NULL);
    hbm = CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    ok(hdc != NULL && hbm != NULL, "Creating the DIB section failed: %lu\n", GetLastError());
    if (hdc == NULL || hbm == NULL)
        return;
    Old = SelectObject(hdc, hbm);

    TestOnePixelDash(hdc);
    TestOnePixelDot(hdc);
    TestWideDash(hdc);
    TestWideOldStylePen(hdc);
    TestWidenPath(hdc);

    SelectObject(hdc, Old);
    DeleteObject(hbm);
    DeleteDC(hdc);
}
