/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that ClearType text keeps every channel between the background and the text color
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define WIDTH 96
#define HEIGHT 32
#define BACKGROUND 0xE5

static HFONT CreateClearTypeFont(VOID)
{
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };

    if (!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0))
        return NULL;
    Metrics.lfMessageFont.lfQuality = CLEARTYPE_QUALITY;
    return CreateFontIndirectW(&Metrics.lfMessageFont);
}

static void Draw(const char *Target, HDC Dc, COLORREF Text)
{
    RECT Rect = { 0, 0, WIDTH, HEIGHT };
    HBRUSH Brush = CreateSolidBrush(RGB(BACKGROUND, BACKGROUND, BACKGROUND));
    HFONT Font = CreateClearTypeFont(), OldFont;

    ok(Font != NULL, "%s: no ClearType font\n", Target);
    FillRect(Dc, &Rect, Brush);
    DeleteObject(Brush);
    SetBkMode(Dc, TRANSPARENT);
    SetTextColor(Dc, Text);
    OldFont = SelectObject(Dc, Font);
    TextOutW(Dc, 4, 4, L"Home", 4);
    SelectObject(Dc, OldFont);
    DeleteObject(Font);
    GdiFlush();
}

static void Check(const char *Target, HDC Dc, HBITMAP Bitmap, COLORREF Text)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32, BI_RGB } };
    static DWORD Bits[WIDTH * HEIGHT];
    INT Brighter = 0, Covered = 0, Lines, i;
    DWORD First = 0;

    Lines = GetDIBits(Dc, Bitmap, 0, HEIGHT, Bits, &Info, DIB_RGB_COLORS);
    ok(Lines == HEIGHT, "%s: GetDIBits returned %d\n", Target, Lines);
    if (Lines != HEIGHT)
        return;
    for (i = 0; i < WIDTH * HEIGHT; i++)
    {
        BYTE Red = (Bits[i] >> 16) & 0xFF, Green = (Bits[i] >> 8) & 0xFF, Blue = Bits[i] & 0xFF;

        if (Red > BACKGROUND || Green > BACKGROUND || Blue > BACKGROUND)
        {
            if (!Brighter)
                First = Bits[i] & 0xFFFFFF;
            Brighter++;
        }
        if (Red < 0x40 && Green < 0x40 && Blue < 0x40)
            Covered++;
    }

    ok(Covered != 0, "%s, text 0x%06lx: no pixel took the text color\n", Target, Text);
    ok(Brighter == 0, "%s, text 0x%06lx: %d pixels are brighter than the background, the first 0x%06lx\n",
       Target, Text, Brighter, First);
}

static void TestDibSection(COLORREF Text)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32, BI_RGB } };
    PVOID Bits = NULL;
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    HGDIOBJ Old;

    ok(Bitmap != NULL, "CreateDIBSection failed\n");
    if (!Bitmap)
    {
        DeleteDC(Dc);
        return;
    }
    Old = SelectObject(Dc, Bitmap);
    Draw("DIB section", Dc, Text);
    SelectObject(Dc, Old);
    Check("DIB section", Dc, Bitmap, Text);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
}

static void TestCompatibleBitmap(COLORREF Text)
{
    HDC Screen = GetDC(NULL);
    HDC Dc = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, WIDTH, HEIGHT);
    HGDIOBJ Old;

    ok(Bitmap != NULL, "CreateCompatibleBitmap failed\n");
    if (Bitmap)
    {
        Old = SelectObject(Dc, Bitmap);
        Draw("compatible bitmap", Dc, Text);
        SelectObject(Dc, Old);
        Check("compatible bitmap", Dc, Bitmap, Text);
        DeleteObject(Bitmap);
    }
    DeleteDC(Dc);
    ReleaseDC(NULL, Screen);
}

static void TestOpaqueDibAlpha(COLORREF Text)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32, BI_RGB } };
    PDWORD Bits = NULL;
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    HFONT Font = CreateClearTypeFont(), OldFont;
    INT Opaque = 0, Clear = 0, Other = 0, Kept = 0, i;
    HGDIOBJ Old;

    ok(Bitmap != NULL && Bits != NULL, "CreateDIBSection failed\n");
    if (!Bitmap || !Bits)
    {
        DeleteDC(Dc);
        return;
    }
    Old = SelectObject(Dc, Bitmap);
    for (i = 0; i < WIDTH * HEIGHT; i++)
        Bits[i] = 0xFF000000 | (BACKGROUND << 16) | (BACKGROUND << 8) | BACKGROUND;
    SetBkMode(Dc, TRANSPARENT);
    SetTextColor(Dc, Text);
    OldFont = SelectObject(Dc, Font);
    TextOutW(Dc, 4, 4, L"Home", 4);
    SelectObject(Dc, OldFont);
    DeleteObject(Font);
    GdiFlush();

    for (i = 0; i < WIDTH * HEIGHT; i++)
    {
        BYTE Alpha = Bits[i] >> 24;

        if ((Bits[i] & 0xFFFFFF) == ((BACKGROUND << 16) | (BACKGROUND << 8) | BACKGROUND))
        {
            if (Alpha == 0xFF)
                Kept++;
            continue;
        }
        if (Alpha == 0xFF)
            Opaque++;
        else if (Alpha == 0)
            Clear++;
        else
            Other++;
    }

    ok(Opaque + Clear + Other != 0, "text 0x%06lx: no pixel changed\n", Text);
    ok(Kept == WIDTH * HEIGHT - (Opaque + Clear + Other), "text 0x%06lx: %d untouched pixels lost their alpha\n",
       Text, WIDTH * HEIGHT - (Opaque + Clear + Other) - Kept);
    ok(Opaque == 0, "text 0x%06lx: %d text pixels are opaque, %d clear, %d in between\n", Text, Opaque, Clear, Other);
    ok(Other == 0, "text 0x%06lx: %d text pixels have a partial alpha, %d opaque, %d clear\n", Text, Other, Opaque, Clear);

    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
}

START_TEST(ClearTypeBlend)
{
    TestDibSection(RGB(0, 0, 0));
    TestDibSection(RGB(0x20, 0x20, 0x20));
    TestCompatibleBitmap(RGB(0, 0, 0));
    TestCompatibleBitmap(RGB(0x20, 0x20, 0x20));
    TestOpaqueDibAlpha(RGB(0, 0, 0));
    TestOpaqueDibAlpha(RGB(0x20, 0x20, 0x20));
}
