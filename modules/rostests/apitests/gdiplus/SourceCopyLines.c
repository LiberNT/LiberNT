/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that a line drawn in source-copy mode leaves the pixels it does not cover
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <objidl.h>
#include <gdiplus.h>

#define SIZE 16
#define GREY 0xFFC0C0C0
#define CLIP_RIGHT 8

static ARGB ReadDib(const DWORD *Bits, INT X, INT Y)
{
    return Bits[Y * SIZE + X] | 0xFF000000;
}

static ARGB ReadBitmap(GpBitmap *Bitmap, INT X, INT Y)
{
    ARGB Color = 0;

    GdipBitmapGetPixel(Bitmap, X, Y, &Color);
    return Color;
}

static BOOL IsCopiedEdge(ARGB Color, BOOL HasAlpha)
{
    BYTE Alpha = (Color >> 24) & 0xFF;

    if ((Color & 0x00FFFFFF) != 0)
        return FALSE;
    return !HasAlpha || (Alpha != 0 && Alpha != 0xFF);
}

static BOOL IsDark(ARGB Color)
{
    return ((Color >> 24) & 0xFF) >= 0x80 &&
           ((Color >> 16) & 0xFF) < 0x80 &&
           ((Color >> 8) & 0xFF) < 0x80 &&
           (Color & 0xFF) < 0x80;
}

static void DrawCross(GpGraphics *Graphics, REAL Width, SmoothingMode Smoothing, BOOL Clipped)
{
    GpSolidFill *Brush = NULL;
    GpPen *Pen = NULL;
    GpStatus Status;

    Status = GdipCreateSolidFill(GREY, &Brush);
    ok(Status == Ok, "GdipCreateSolidFill returned %d\n", Status);
    Status = GdipFillRectangleI(Graphics, (GpBrush *)Brush, 0, 0, SIZE, SIZE);
    ok(Status == Ok, "GdipFillRectangleI returned %d\n", Status);
    if (Clipped)
    {
        Status = GdipSetClipRectI(Graphics, 0, 0, CLIP_RIGHT, SIZE, CombineModeReplace);
        ok(Status == Ok, "GdipSetClipRectI returned %d\n", Status);
    }

    GdipSetCompositingMode(Graphics, CompositingModeSourceCopy);
    GdipSetCompositingQuality(Graphics, CompositingQualityHighQuality);
    GdipSetSmoothingMode(Graphics, Smoothing);

    Status = GdipCreatePen1(0xFF000000, Width, UnitPixel, &Pen);
    ok(Status == Ok, "GdipCreatePen1 returned %d\n", Status);
    Status = GdipDrawLineI(Graphics, Pen, 2, 2, 12, 12);
    ok(Status == Ok, "first GdipDrawLineI returned %d\n", Status);
    Status = GdipDrawLineI(Graphics, Pen, 12, 2, 2, 12);
    ok(Status == Ok, "second GdipDrawLineI returned %d\n", Status);
    GdipFlush(Graphics, FlushIntentionSync);

    GdipDeletePen(Pen);
    GdipDeleteBrush((GpBrush *)Brush);
}

static void CheckCross(const char *Target, BOOL HasAlpha, REAL Width, SmoothingMode Smoothing, BOOL Clipped,
                       const ARGB *Pixels)
{
    ok(IsDark(Pixels[0]), "%s, width %.0f, smoothing %d: the first line was erased, 0x%08lx left on it\n",
       Target, Width, Smoothing, Pixels[0]);
    if (Clipped)
        ok(Pixels[1] == GREY, "%s, width %.0f, smoothing %d: a covered pixel outside the clip became 0x%08lx\n",
           Target, Width, Smoothing, Pixels[1]);
    else
        ok(IsDark(Pixels[1]), "%s, width %.0f, smoothing %d: the second line is missing, 0x%08lx on it\n",
           Target, Width, Smoothing, Pixels[1]);
    ok(Pixels[2] == GREY, "%s, width %.0f, smoothing %d: a pixel neither line covers became 0x%08lx\n",
       Target, Width, Smoothing, Pixels[2]);
    if (Smoothing == SmoothingModeHighQuality)
    {
        ok(IsCopiedEdge(Pixels[3], HasAlpha),
           "%s, width %.0f: a partly covered pixel became 0x%08lx instead of the pen color at partial alpha\n",
           Target, Width, Pixels[3]);
    }
}

static void TestDib(REAL Width, SmoothingMode Smoothing, BOOL Clipped)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), SIZE, -SIZE, 1, 32, BI_RGB } };
    GpGraphics *Graphics = NULL;
    HBITMAP Dib, Old;
    DWORD *Bits = NULL;
    GpStatus Status;
    HDC Dc;

    Dc = CreateCompatibleDC(NULL);
    Dib = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Dib != NULL && Bits != NULL, "CreateDIBSection failed\n");
    if (!Dib || !Bits)
    {
        DeleteDC(Dc);
        return;
    }
    Old = SelectObject(Dc, Dib);

    Status = GdipCreateFromHDC(Dc, &Graphics);
    ok(Status == Ok, "GdipCreateFromHDC returned %d\n", Status);
    if (Status == Ok)
    {
        ARGB Pixels[4];

        DrawCross(Graphics, Width, Smoothing, Clipped);
        GdipDeleteGraphics(Graphics);
        GdiFlush();
        Pixels[0] = ReadDib(Bits, 4, 4);
        Pixels[1] = ReadDib(Bits, 10, 4);
        Pixels[2] = ReadDib(Bits, 2, 7);
        Pixels[3] = ReadDib(Bits, 5, 4);
        CheckCross(Clipped ? "clipped DIB" : "DIB", FALSE, Width, Smoothing, Clipped, Pixels);
    }

    SelectObject(Dc, Old);
    DeleteObject(Dib);
    DeleteDC(Dc);
}

static void TestBitmap(REAL Width, SmoothingMode Smoothing, BOOL Clipped)
{
    GpGraphics *Graphics = NULL;
    GpBitmap *Bitmap = NULL;
    GpStatus Status;

    Status = GdipCreateBitmapFromScan0(SIZE, SIZE, 0, PixelFormat32bppARGB, NULL, &Bitmap);
    ok(Status == Ok, "GdipCreateBitmapFromScan0 returned %d\n", Status);
    if (Status != Ok)
        return;

    Status = GdipGetImageGraphicsContext((GpImage *)Bitmap, &Graphics);
    ok(Status == Ok, "GdipGetImageGraphicsContext returned %d\n", Status);
    if (Status == Ok)
    {
        ARGB Pixels[4];

        DrawCross(Graphics, Width, Smoothing, Clipped);
        GdipDeleteGraphics(Graphics);
        Pixels[0] = ReadBitmap(Bitmap, 4, 4);
        Pixels[1] = ReadBitmap(Bitmap, 10, 4);
        Pixels[2] = ReadBitmap(Bitmap, 2, 7);
        Pixels[3] = ReadBitmap(Bitmap, 5, 4);
        CheckCross(Clipped ? "clipped bitmap" : "bitmap", TRUE, Width, Smoothing, Clipped, Pixels);
    }

    GdipDisposeImage((GpImage *)Bitmap);
}

START_TEST(SourceCopyLines)
{
    struct GdiplusStartupInput Input = { 1, NULL, FALSE, FALSE };
    ULONG_PTR Token;
    GpStatus Status;
    BOOL Clipped;

    Status = GdiplusStartup(&Token, &Input, NULL);
    ok(Status == Ok, "GdiplusStartup returned %d\n", Status);
    if (Status != Ok)
        return;

    for (Clipped = 0; Clipped < 2; Clipped++)
    {
        TestDib(1.0f, SmoothingModeHighQuality, Clipped);
        TestDib(2.0f, SmoothingModeHighQuality, Clipped);
        TestBitmap(1.0f, SmoothingModeHighQuality, Clipped);
        TestBitmap(2.0f, SmoothingModeHighQuality, Clipped);
        TestDib(1.0f, SmoothingModeNone, Clipped);
        TestDib(2.0f, SmoothingModeNone, Clipped);
        TestBitmap(1.0f, SmoothingModeNone, Clipped);
        TestBitmap(2.0f, SmoothingModeNone, Clipped);
    }

    GdiplusShutdown(Token);
}
