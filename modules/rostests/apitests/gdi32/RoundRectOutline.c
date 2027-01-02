/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests that the outline of a rounded rectangle has no gaps
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define SIDE  80
#define PEN   0x0000ff
#define BRUSH 0xff0000

static ULONG *s_Bits;

static
ULONG
FirstColor(
    _In_ LONG X,
    _In_ LONG Y,
    _In_ LONG StepX,
    _In_ LONG StepY)
{
    for (; X >= 0 && X < SIDE && Y >= 0 && Y < SIDE; X += StepX, Y += StepY)
    {
        if (s_Bits[Y * SIDE + X] & 0xffffff)
            return s_Bits[Y * SIDE + X] & 0xffffff;
    }
    return 0;
}

static
void
TestOutline(
    _In_ HDC Dc,
    _In_ LONG Width,
    _In_ LONG Height,
    _In_ LONG EllipseWidth,
    _In_ LONG EllipseHeight)
{
    LONG i, Left = 0, Top = 0, Right = 0, Bottom = 0;
    BOOL Result;

    GdiFlush();
    ZeroMemory(s_Bits, SIDE * SIDE * sizeof(*s_Bits));
    Result = RoundRect(Dc, 5, 6, 5 + Width, 6 + Height, EllipseWidth, EllipseHeight);
    ok(Result, "RoundRect failed\n");
    GdiFlush();
    for (i = 6; i < 6 + Height; i++)
    {
        Left += FirstColor(0, i, 1, 0) != PEN;
        Right += FirstColor(SIDE - 1, i, -1, 0) != PEN;
    }
    for (i = 5; i < 5 + Width; i++)
    {
        Top += FirstColor(i, 0, 0, 1) != PEN;
        Bottom += FirstColor(i, SIDE - 1, 0, -1) != PEN;
    }
    ok(!Left && !Right && !Top && !Bottom, "%ld x %ld, ellipse %ld x %ld: gaps left %ld, right %ld, top %ld, bottom %ld\n",
       Width, Height, EllipseWidth, EllipseHeight, Left, Right, Top, Bottom);
}

static
void
TestSmall(
    _In_ HDC Dc,
    _In_ LONG Width,
    _In_ LONG Height)
{
    LONG i, Rows = 0;

    GdiFlush();
    ZeroMemory(s_Bits, SIDE * SIDE * sizeof(*s_Bits));
    ok(RoundRect(Dc, 5, 6, 5 + Width, 6 + Height, Width, Height), "RoundRect failed\n");
    GdiFlush();
    for (i = 0; i < SIDE; i++)
        Rows += FirstColor(0, i, 1, 0) == PEN && FirstColor(SIDE - 1, i, -1, 0) == PEN;
    /* Windows 11 leaves one row of the 4 x 8 shape empty */
    ok(Rows == Height || Rows == Height - 1, "%ld x %ld: %ld rows have an outline\n", Width, Height, Rows);
}

START_TEST(RoundRectOutline)
{
    static const SIZE Sizes[] = { { 24, 40 }, { 41, 25 }, { 60, 60 } };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), SIDE, -SIDE, 1, 32, BI_RGB } };
    HBITMAP Bitmap, OldBitmap;
    HBRUSH Brush, OldBrush;
    HPEN Pen, OldPen;
    LONG Width, Height;
    ULONG i;
    HDC Dc;

    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&s_Bits, NULL, 0);
    ok(Bitmap != NULL, "CreateDIBSection failed\n");
    OldBitmap = SelectObject(Dc, Bitmap);
    Pen = CreatePen(PS_SOLID, 1, RGB(0, 0, 0xff));
    OldPen = SelectObject(Dc, Pen);
    Brush = CreateSolidBrush(RGB(0xff, 0, 0));
    OldBrush = SelectObject(Dc, Brush);
    for (i = 0; i < ARRAYSIZE(Sizes); i++)
    {
        for (Width = 0; Width <= 24; Width++)
        {
            for (Height = 0; Height <= 24; Height++)
                TestOutline(Dc, Sizes[i].cx, Sizes[i].cy, Width, Height);
        }
    }
    for (Width = 2; Width <= 12; Width++)
    {
        for (Height = 2; Height <= 12; Height++)
            TestSmall(Dc, Width, Height);
    }
    DeleteObject(SelectObject(Dc, OldBrush));
    DeleteObject(SelectObject(Dc, OldPen));
    DeleteObject(SelectObject(Dc, OldBitmap));
    DeleteDC(Dc);
}
