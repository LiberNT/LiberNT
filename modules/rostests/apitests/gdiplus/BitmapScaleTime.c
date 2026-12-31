/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test that scaled and turned bitmaps are drawn in a reasonable time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <objbase.h>
#include <gdiplus.h>

#define SIZE 256
#define ROUNDS 5
#define LIMIT 40

static ARGB Source[SIZE * SIZE], Target[SIZE * SIZE];
static volatile ARGB Reference[SIZE * SIZE];

static ULONG Blend(ULONG First, ULONG Second, ULONG Position)
{
    ULONG Shift, Result = 0;

    for (Shift = 0; Shift < 32; Shift += 8)
        Result |= ((((First >> Shift) & 0xff) * (256 - Position) + ((Second >> Shift) & 0xff) * Position) >> 8) << Shift;
    return Result;
}

static VOID DrawReference(VOID)
{
    ULONG x, y, SourceX, SourceY;
    const ARGB *Pixel;

    for (y = 0; y < SIZE; y++)
    {
        SourceY = y * 0xe000;
        for (x = 0; x < SIZE; x++)
        {
            SourceX = x * 0xe000;
            Pixel = Source + (SourceY >> 16) * SIZE + (SourceX >> 16);
            Reference[y * SIZE + x] = Blend(Blend(Pixel[0], Pixel[1], (SourceX >> 8) & 0xff),
                                            Blend(Pixel[SIZE], Pixel[SIZE + 1], (SourceX >> 8) & 0xff),
                                            (SourceY >> 8) & 0xff);
        }
    }
}

static GpStatus DrawScaled(GpGraphics *Graphics, GpImage *Image, GpBrush *Brush)
{
    return GdipDrawImageRectRect(Graphics, Image, 0.0f, 0.0f, 290.5f, 290.5f, 0.0f, 0.0f, SIZE, SIZE,
                                 UnitPixel, NULL, NULL, NULL);
}

static GpStatus FillTurned(GpGraphics *Graphics, GpImage *Image, GpBrush *Brush)
{
    return GdipFillRectangle(Graphics, Brush, 0.0f, 0.0f, SIZE, SIZE);
}

static LONGLONG Measure(GpStatus (*Draw)(GpGraphics *, GpImage *, GpBrush *), GpGraphics *Graphics,
                        GpImage *Image, GpBrush *Brush, GpStatus *Status)
{
    LARGE_INTEGER Start, End;
    LONGLONG Best = MAXLONGLONG;
    ULONG i;

    *Status = Ok;
    for (i = 0; i < ROUNDS && *Status == Ok; i++)
    {
        QueryPerformanceCounter(&Start);
        if (Draw)
            *Status = Draw(Graphics, Image, Brush);
        else
            DrawReference();
        QueryPerformanceCounter(&End);
        Best = min(Best, End.QuadPart - Start.QuadPart);
    }
    return max(Best, 1);
}

START_TEST(BitmapScaleTime)
{
    static const struct
    {
        PCSTR Name;
        GpStatus (*Draw)(GpGraphics *, GpImage *, GpBrush *);
        WrapMode Wrap;
    } Tests[] =
    {
        { "Scaled image", DrawScaled, WrapModeTile },
        { "Turned texture, tiled", FillTurned, WrapModeTile },
        { "Turned texture, mirrored", FillTurned, WrapModeTileFlipXY },
        { "Turned texture, once", FillTurned, WrapModeClamp },
    };
    struct GdiplusStartupInput Input = { 1, NULL, FALSE, FALSE };
    ULONG_PTR Token;
    GpBitmap *Image, *Bitmap;
    GpGraphics *Graphics;
    GpTexture *Texture;
    GpStatus Status;
    LONGLONG Time, Simple;
    ULONG i;

    for (i = 0; i < SIZE * SIZE; i++)
        Source[i] = 0xff000000 | (i * 2654435761u) >> 8;

    Status = GdiplusStartup(&Token, &Input, NULL);
    ok(Status == Ok, "GdiplusStartup: %d\n", Status);
    Status = GdipCreateBitmapFromScan0(SIZE, SIZE, SIZE * sizeof(ARGB), PixelFormat32bppARGB, (BYTE *)Source, &Image);
    ok(Status == Ok, "GdipCreateBitmapFromScan0: %d\n", Status);
    Status = GdipCreateBitmapFromScan0(SIZE, SIZE, SIZE * sizeof(ARGB), PixelFormat32bppARGB, (BYTE *)Target, &Bitmap);
    ok(Status == Ok, "GdipCreateBitmapFromScan0: %d\n", Status);
    Status = GdipGetImageGraphicsContext((GpImage *)Bitmap, &Graphics);
    ok(Status == Ok, "GdipGetImageGraphicsContext: %d\n", Status);
    Status = GdipSetInterpolationMode(Graphics, InterpolationModeBilinear);
    ok(Status == Ok, "GdipSetInterpolationMode: %d\n", Status);

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        Status = GdipCreateTexture((GpImage *)Image, Tests[i].Wrap, &Texture);
        ok(Status == Ok, "%s: GdipCreateTexture: %d\n", Tests[i].Name, Status);
        Status = GdipRotateTextureTransform(Texture, 17.0f, MatrixOrderPrepend);
        ok(Status == Ok, "%s: GdipRotateTextureTransform: %d\n", Tests[i].Name, Status);

        Simple = Measure(NULL, NULL, NULL, NULL, &Status);
        Time = Measure(Tests[i].Draw, Graphics, (GpImage *)Image, (GpBrush *)Texture, &Status);
        ok(Status == Ok, "%s: drawing failed: %d\n", Tests[i].Name, Status);
        trace("%s: %lu.%lu times a simple loop\n", Tests[i].Name, (ULONG)(Time / Simple), (ULONG)(Time * 10 / Simple % 10));
        ok(Time < Simple * LIMIT, "%s: takes %lu times as long as a simple loop\n", Tests[i].Name, (ULONG)(Time / Simple));
        GdipDeleteBrush((GpBrush *)Texture);
    }

    GdipDeleteGraphics(Graphics);
    GdipDisposeImage((GpImage *)Bitmap);
    GdipDisposeImage((GpImage *)Image);
    GdiplusShutdown(Token);
}
