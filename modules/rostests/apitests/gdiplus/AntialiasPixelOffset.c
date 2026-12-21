/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check where antialiased fills put pixel centers in each pixel offset mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <objidl.h>
#include <gdiplus.h>

#define SIZE 16

static BYTE AlphaAt(GpBitmap *Bitmap, INT X, INT Y)
{
    ARGB Color = 0;

    GdipBitmapGetPixel(Bitmap, X, Y, &Color);
    return (Color >> 24) & 0xFF;
}

static BOOL IsHalf(BYTE Alpha)
{
    return Alpha >= 0x60 && Alpha <= 0xA0;
}

static GpBitmap *FillSquare(PixelOffsetMode Offset)
{
    GpGraphics *Graphics = NULL;
    GpBitmap *Bitmap = NULL;
    GpSolidFill *Brush = NULL;
    GpStatus Status;

    Status = GdipCreateBitmapFromScan0(SIZE, SIZE, 0, PixelFormat32bppARGB, NULL, &Bitmap);
    ok(Status == Ok, "GdipCreateBitmapFromScan0 returned %d\n", Status);
    if (Status != Ok)
        return NULL;

    Status = GdipGetImageGraphicsContext((GpImage *)Bitmap, &Graphics);
    ok(Status == Ok, "GdipGetImageGraphicsContext returned %d\n", Status);
    if (Status != Ok)
    {
        GdipDisposeImage((GpImage *)Bitmap);
        return NULL;
    }

    GdipSetSmoothingMode(Graphics, SmoothingModeAntiAlias);
    Status = GdipSetPixelOffsetMode(Graphics, Offset);
    ok(Status == Ok, "GdipSetPixelOffsetMode(%d) returned %d\n", Offset, Status);
    Status = GdipCreateSolidFill(0xFF000000, &Brush);
    ok(Status == Ok, "GdipCreateSolidFill returned %d\n", Status);
    Status = GdipFillRectangleI(Graphics, (GpBrush *)Brush, 2, 2, 4, 4);
    ok(Status == Ok, "GdipFillRectangleI returned %d\n", Status);

    GdipDeleteBrush((GpBrush *)Brush);
    GdipDeleteGraphics(Graphics);
    return Bitmap;
}

static void TestIntegerCenters(PixelOffsetMode Offset)
{
    GpBitmap *Bitmap = FillSquare(Offset);
    BYTE Alpha;

    if (!Bitmap)
        return;

    Alpha = AlphaAt(Bitmap, 4, 4);
    ok(Alpha == 0xFF, "mode %d: the inside of the square has alpha 0x%02x\n", Offset, Alpha);
    Alpha = AlphaAt(Bitmap, 2, 4);
    ok(IsHalf(Alpha), "mode %d: the pixel centered on the left edge has alpha 0x%02x\n", Offset, Alpha);
    Alpha = AlphaAt(Bitmap, 6, 4);
    ok(IsHalf(Alpha), "mode %d: the pixel centered on the right edge has alpha 0x%02x\n", Offset, Alpha);
    Alpha = AlphaAt(Bitmap, 4, 2);
    ok(IsHalf(Alpha), "mode %d: the pixel centered on the top edge has alpha 0x%02x\n", Offset, Alpha);
    Alpha = AlphaAt(Bitmap, 4, 6);
    ok(IsHalf(Alpha), "mode %d: the pixel centered on the bottom edge has alpha 0x%02x\n", Offset, Alpha);
    Alpha = AlphaAt(Bitmap, 1, 4);
    ok(Alpha == 0, "mode %d: the pixel left of the square has alpha 0x%02x\n", Offset, Alpha);
    Alpha = AlphaAt(Bitmap, 7, 4);
    ok(Alpha == 0, "mode %d: the pixel right of the square has alpha 0x%02x\n", Offset, Alpha);

    GdipDisposeImage((GpImage *)Bitmap);
}

static void TestHalfCenters(PixelOffsetMode Offset)
{
    GpBitmap *Bitmap = FillSquare(Offset);
    BYTE Alpha;

    if (!Bitmap)
        return;

    Alpha = AlphaAt(Bitmap, 2, 2);
    ok(Alpha == 0xFF, "mode %d: the top left pixel of the square has alpha 0x%02x\n", Offset, Alpha);
    Alpha = AlphaAt(Bitmap, 5, 5);
    ok(Alpha == 0xFF, "mode %d: the bottom right pixel of the square has alpha 0x%02x\n", Offset, Alpha);
    Alpha = AlphaAt(Bitmap, 1, 4);
    ok(Alpha == 0, "mode %d: the pixel left of the square has alpha 0x%02x\n", Offset, Alpha);
    Alpha = AlphaAt(Bitmap, 6, 4);
    ok(Alpha == 0, "mode %d: the pixel right of the square has alpha 0x%02x\n", Offset, Alpha);
    Alpha = AlphaAt(Bitmap, 4, 6);
    ok(Alpha == 0, "mode %d: the pixel below the square has alpha 0x%02x\n", Offset, Alpha);

    GdipDisposeImage((GpImage *)Bitmap);
}

START_TEST(AntialiasPixelOffset)
{
    struct GdiplusStartupInput Input = { 1, NULL, FALSE, FALSE };
    ULONG_PTR Token;
    GpStatus Status;

    Status = GdiplusStartup(&Token, &Input, NULL);
    ok(Status == Ok, "GdiplusStartup returned %d\n", Status);
    if (Status != Ok)
        return;

    TestIntegerCenters(PixelOffsetModeDefault);
    TestIntegerCenters(PixelOffsetModeNone);
    TestIntegerCenters(PixelOffsetModeHighSpeed);
    TestHalfCenters(PixelOffsetModeHalf);
    TestHalfCenters(PixelOffsetModeHighQuality);

    GdiplusShutdown(Token);
}
