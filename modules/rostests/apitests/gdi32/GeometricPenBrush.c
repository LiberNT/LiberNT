/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a one-pixel geometric pen paints its line with the pattern of its brush
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define LINE_WIDTH 32
#define LINE_ROWS 5
#define LINE_ROW 2
#define WHITE 0x00FFFFFF
#define RED 0x00FF0000
#define BLUE 0x000000FF

typedef struct _PACKED_PATTERN
{
    BITMAPINFOHEADER Header;
    ULONG Bits[8 * 8];
} PACKED_PATTERN;

START_TEST(GeometricPenBrush)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), LINE_WIDTH, -LINE_ROWS, 1, 32, BI_RGB } };
    PACKED_PATTERN Pattern = { { sizeof(BITMAPINFOHEADER), 8, 8, 1, 32, BI_RGB } };
    LOGBRUSH Brush;
    HGDIOBJ OldBitmap, OldPen;
    HBITMAP hbm;
    ULONG *Bits;
    ULONG Index;
    HPEN Pen;
    HDC hdc;

    for (Index = 0; Index < ARRAYSIZE(Pattern.Bits); Index++)
        Pattern.Bits[Index] = (Index % 8) < 4 ? RED : BLUE;
    Brush.lbStyle = BS_DIBPATTERNPT;
    Brush.lbColor = DIB_RGB_COLORS;
    Brush.lbHatch = (ULONG_PTR)&Pattern;
    Pen = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_FLAT, 1, &Brush, 0, NULL);
    ok(Pen != NULL, "ExtCreatePen failed: %lu\n", GetLastError());
    if (Pen == NULL)
        return;

    hdc = CreateCompatibleDC(NULL);
    hbm = CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    ok(hdc != NULL && hbm != NULL, "Creating the DIB section failed: %lu\n", GetLastError());
    if (hdc == NULL || hbm == NULL)
    {
        DeleteObject(Pen);
        return;
    }
    OldBitmap = SelectObject(hdc, hbm);
    for (Index = 0; Index < LINE_WIDTH * LINE_ROWS; Index++)
        Bits[Index] = WHITE;
    OldPen = SelectObject(hdc, Pen);
    MoveToEx(hdc, 0, LINE_ROW, NULL);
    LineTo(hdc, LINE_WIDTH, LINE_ROW);
    GdiFlush();

    ok(Bits[LINE_ROW * LINE_WIDTH + 1] == RED, "Pixel 1 of the line is 0x%06lx\n", Bits[LINE_ROW * LINE_WIDTH + 1]);
    ok(Bits[LINE_ROW * LINE_WIDTH + 5] == BLUE, "Pixel 5 of the line is 0x%06lx\n", Bits[LINE_ROW * LINE_WIDTH + 5]);
    ok(Bits[LINE_ROW * LINE_WIDTH + 9] == RED, "Pixel 9 of the line is 0x%06lx\n", Bits[LINE_ROW * LINE_WIDTH + 9]);
    ok(Bits[(LINE_ROW - 1) * LINE_WIDTH + 1] == WHITE && Bits[(LINE_ROW + 1) * LINE_WIDTH + 1] == WHITE,
       "The line is wider than one pixel\n");

    SelectObject(hdc, OldPen);
    SelectObject(hdc, OldBitmap);
    DeleteObject(Pen);
    DeleteObject(hbm);
    DeleteDC(hdc);
}
