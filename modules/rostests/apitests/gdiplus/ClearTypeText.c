/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the color and alpha that ClearType strings leave in 32 bpp device contexts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <objidl.h>
#include <gdiplus.h>

#define WIDTH 96
#define HEIGHT 32
#define BACKGROUND 0xE5

static void DrawString(HDC Dc, ARGB Text, BOOL OpaqueBackground)
{
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    RectF Layout = { 4.0f, 0.0f, WIDTH - 8.0f, HEIGHT };
    GpStringFormat *Format = NULL;
    GpGraphics *Graphics = NULL;
    GpSolidFill *Brush = NULL;
    GpFont *Font = NULL;
    GpStatus Status;

    Status = GdipCreateFromHDC(Dc, &Graphics);
    ok(Status == Ok, "GdipCreateFromHDC returned %d\n", Status);
    if (Status != Ok)
        return;

    GdipSetCompositingMode(Graphics, CompositingModeSourceCopy);
    GdipSetCompositingQuality(Graphics, CompositingQualityHighQuality);
    GdipSetTextRenderingHint(Graphics, TextRenderingHintClearTypeGridFit);
    GdipSetPageUnit(Graphics, UnitPixel);
    if (OpaqueBackground)
    {
        GdipSetSmoothingMode(Graphics, SmoothingModeAntiAlias);
        GdipSetPixelOffsetMode(Graphics, PixelOffsetModeHalf);
    }

    GdipCreateSolidFill(0xFF000000 | (BACKGROUND << 16) | (BACKGROUND << 8) | BACKGROUND, &Brush);
    Status = GdipFillRectangleI(Graphics, (GpBrush *)Brush, 0, 0, WIDTH, HEIGHT);
    ok(Status == Ok, "GdipFillRectangleI returned %d\n", Status);

    GdipSetPixelOffsetMode(Graphics, PixelOffsetModeDefault);
    GdipSetSmoothingMode(Graphics, SmoothingModeHighQuality);
    GdipSetCompositingMode(Graphics, CompositingModeSourceOver);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    Status = GdipCreateFontFromLogfontW(Dc, &Metrics.lfMessageFont, &Font);
    ok(Status == Ok, "GdipCreateFontFromLogfontW returned %d\n", Status);
    GdipStringFormatGetGenericDefault(&Format);
    GdipSetStringFormatFlags(Format, StringFormatFlagsNoWrap);
    GdipSetStringFormatLineAlign(Format, StringAlignmentCenter);
    GdipSetSolidFillColor(Brush, Text);
    Status = GdipDrawString(Graphics, L"Home", -1, Font, &Layout, Format, (GpBrush *)Brush);
    ok(Status == Ok, "GdipDrawString returned %d\n", Status);

    GdipDeleteStringFormat(Format);
    GdipDeleteFont(Font);
    GdipDeleteBrush((GpBrush *)Brush);
    GdipDeleteGraphics(Graphics);
    GdiFlush();
}

static void Check(const char *Target, HDC Dc, HBITMAP Bitmap, ARGB Text, BOOL OpaqueBackground)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32, BI_RGB } };
    static DWORD Bits[WIDTH * HEIGHT];
    INT Brighter = 0, Covered = 0, TextClear = 0, TextPartial = 0, TextOpaque = 0, BackgroundClear = 0, i;
    DWORD First = 0, FirstClear = 0;
    INT Lines;

    Lines = GetDIBits(Dc, Bitmap, 0, HEIGHT, Bits, &Info, DIB_RGB_COLORS);
    ok(Lines == HEIGHT, "%s: GetDIBits returned %d\n", Target, Lines);
    if (Lines != HEIGHT)
        return;
    for (i = 0; i < WIDTH * HEIGHT; i++)
    {
        BYTE Red = (Bits[i] >> 16) & 0xFF, Green = (Bits[i] >> 8) & 0xFF, Blue = Bits[i] & 0xFF;
        BYTE Alpha = Bits[i] >> 24;

        if (Red > BACKGROUND || Green > BACKGROUND || Blue > BACKGROUND)
        {
            if (!Brighter)
                First = Bits[i] & 0xFFFFFF;
            Brighter++;
        }
        if (Red < 0x40 && Green < 0x40 && Blue < 0x40)
            Covered++;
        if (Red == BACKGROUND && Green == BACKGROUND && Blue == BACKGROUND)
        {
            if (Alpha != 0xFF)
                BackgroundClear++;
            continue;
        }
        if (Alpha == 0xFF)
            TextOpaque++;
        else if (Alpha == 0)
        {
            if (!TextClear)
                FirstClear = Bits[i];
            TextClear++;
        }
        else
            TextPartial++;
    }

    ok(Covered != 0, "%s, text 0x%08lx: no pixel took the text color\n", Target, Text);
    ok(Brighter == 0, "%s, text 0x%08lx: %d pixels are brighter than the background, the first 0x%06lx\n",
       Target, Text, Brighter, First);
    ok(TextClear == 0, "%s, text 0x%08lx: %d text pixels are transparent, the first 0x%08lx; %d opaque, %d partial\n",
       Target, Text, TextClear, FirstClear, TextOpaque, TextPartial);
    ok(TextPartial == 0, "%s, text 0x%08lx: %d text pixels have a partial alpha; %d opaque, %d transparent\n",
       Target, Text, TextPartial, TextOpaque, TextClear);
    if (OpaqueBackground)
    {
        ok(BackgroundClear == 0, "%s, text 0x%08lx: %d background pixels lost their alpha\n",
           Target, Text, BackgroundClear);
    }
}

static void DrawGlyphPair(HDC Dc, BOOL Reverse)
{
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    PointF Positions[2] = { { 12.0f, 24.0f }, { 60.0f, 24.0f } };
    GpGraphics *Graphics = NULL;
    GpSolidFill *Brush = NULL;
    GpFont *Font = NULL;
    GpStatus Status;

    if (Reverse)
    {
        Positions[0].X = 60.0f;
        Positions[1].X = 12.0f;
    }

    Status = GdipCreateFromHDC(Dc, &Graphics);
    ok(Status == Ok, "GdipCreateFromHDC returned %d\n", Status);
    if (Status != Ok)
        return;

    GdipSetTextRenderingHint(Graphics, TextRenderingHintClearTypeGridFit);
    GdipSetPageUnit(Graphics, UnitPixel);
    GdipCreateSolidFill(0xFF000000 | (BACKGROUND << 16) | (BACKGROUND << 8) | BACKGROUND, &Brush);
    Status = GdipFillRectangleI(Graphics, (GpBrush *)Brush, 0, 0, WIDTH, HEIGHT);
    ok(Status == Ok, "GdipFillRectangleI returned %d\n", Status);

    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    Status = GdipCreateFontFromLogfontW(Dc, &Metrics.lfMessageFont, &Font);
    ok(Status == Ok, "GdipCreateFontFromLogfontW returned %d\n", Status);
    GdipSetSolidFillColor(Brush, 0xFF000000);
    Status = GdipDrawDriverString(Graphics, L"HH", 2, Font, (GpBrush *)Brush, Positions,
                                  DriverStringOptionsCmapLookup, NULL);
    ok(Status == Ok, "GdipDrawDriverString returned %d\n", Status);

    GdipDeleteFont(Font);
    GdipDeleteBrush((GpBrush *)Brush);
    GdipDeleteGraphics(Graphics);
    GdiFlush();
}

static void CheckGlyphPair(const char *Target, HDC Dc, HBITMAP Bitmap, BOOL Reverse)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32, BI_RGB } };
    static DWORD Bits[WIDTH * HEIGHT];
    INT Left = 0, Right = 0, Lines, x, y;

    Lines = GetDIBits(Dc, Bitmap, 0, HEIGHT, Bits, &Info, DIB_RGB_COLORS);
    ok(Lines == HEIGHT, "%s: GetDIBits returned %d\n", Target, Lines);
    if (Lines != HEIGHT)
        return;
    for (y = 0; y < HEIGHT; y++)
    {
        for (x = 0; x < WIDTH; x++)
        {
            DWORD Pixel = Bits[y * WIDTH + x];

            if (((Pixel >> 16) & 0xFF) < 0x40 && ((Pixel >> 8) & 0xFF) < 0x40 && (Pixel & 0xFF) < 0x40)
            {
                if (x < WIDTH / 2)
                    Left++;
                else
                    Right++;
            }
        }
    }

    ok(Left != 0, "%s, %s positions: the left glyph is missing, %d pixels on the right\n",
       Target, Reverse ? "reverse" : "forward", Right);
    ok(Right != 0, "%s, %s positions: the right glyph is missing, %d pixels on the left\n",
       Target, Reverse ? "reverse" : "forward", Left);
}

static void TestGlyphPair(BOOL Dib, BOOL Reverse)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32, BI_RGB } };
    HDC Screen = GetDC(NULL);
    HDC Dc = CreateCompatibleDC(Screen);
    HBITMAP Bitmap;
    PVOID Bits = NULL;
    HGDIOBJ Old;

    if (Dib)
        Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    else
        Bitmap = CreateCompatibleBitmap(Screen, WIDTH, HEIGHT);
    ok(Bitmap != NULL, "creating the %s failed\n", Dib ? "DIB section" : "screen bitmap");
    if (Bitmap)
    {
        Old = SelectObject(Dc, Bitmap);
        DrawGlyphPair(Dc, Reverse);
        SelectObject(Dc, Old);
        CheckGlyphPair(Dib ? "DIB section" : "screen bitmap", Dc, Bitmap, Reverse);
        DeleteObject(Bitmap);
    }
    DeleteDC(Dc);
    ReleaseDC(NULL, Screen);
}

static void TestCompatibleBitmap(HWND Window, ARGB Text, BOOL OpaqueBackground)
{
    HDC Canvas = GetDC(Window);
    HDC Dc = CreateCompatibleDC(Canvas);
    HBITMAP Bitmap = CreateCompatibleBitmap(Canvas, WIDTH, HEIGHT);
    HGDIOBJ Old;

    ok(Bitmap != NULL, "CreateCompatibleBitmap failed\n");
    if (Bitmap)
    {
        Old = SelectObject(Dc, Bitmap);
        DrawString(Dc, Text, OpaqueBackground);
        SelectObject(Dc, Old);
        Check(Window ? "window bitmap" : "screen bitmap", Dc, Bitmap, Text, OpaqueBackground);
        DeleteObject(Bitmap);
    }
    DeleteDC(Dc);
    ReleaseDC(Window, Canvas);
}

static void TestDibSection(ARGB Text, BOOL OpaqueBackground)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32, BI_RGB } };
    PVOID Bits = NULL;
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    HGDIOBJ Old;

    ok(Bitmap != NULL && Bits != NULL, "CreateDIBSection failed\n");
    if (Bitmap && Bits)
    {
        Old = SelectObject(Dc, Bitmap);
        DrawString(Dc, Text, OpaqueBackground);
        SelectObject(Dc, Old);
        Check("DIB section", Dc, Bitmap, Text, OpaqueBackground);
        DeleteObject(Bitmap);
    }
    DeleteDC(Dc);
}

START_TEST(ClearTypeText)
{
    struct GdiplusStartupInput Input = { 1, NULL, FALSE, FALSE };
    static const ARGB Colors[] = { 0xFF000000, 0xFF202020 };
    ULONG_PTR Token;
    GpStatus Status;
    HWND Window;
    INT i, Opaque;

    Status = GdiplusStartup(&Token, &Input, NULL);
    ok(Status == Ok, "GdiplusStartup returned %d\n", Status);
    if (Status != Ok)
        return;

    Window = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             0, 0, 200, 100, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed\n");
    for (Opaque = 0; Opaque < 2; Opaque++)
    {
        for (i = 0; i < ARRAYSIZE(Colors); i++)
        {
            TestCompatibleBitmap(NULL, Colors[i], Opaque);
            if (Window)
                TestCompatibleBitmap(Window, Colors[i], Opaque);
            TestDibSection(Colors[i], Opaque);
        }
    }
    if (Window)
        DestroyWindow(Window);
    for (i = 0; i < 4; i++)
        TestGlyphPair(i & 1, i >> 1);

    GdiplusShutdown(Token);
}
