/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test the pixels of scaled and turned bitmaps
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <objbase.h>
#include <gdiplus.h>

#define SIZE 256
#define SCALED 290.5
#define COSINE 0.95630475596
#define SINE 0.29237170472
#define MARGIN 2
#define TOLERANCE 2

static ARGB Source[SIZE * SIZE], Target[SIZE * SIZE];

static BOOL Expect(DOUBLE Position, BOOL Flip, BOOL Once, INT *Value)
{
    INT Tile = 0;

    while (Position < 0)
    {
        Position += SIZE;
        Tile--;
    }
    while (Position >= SIZE)
    {
        Position -= SIZE;
        Tile++;
    }
    if (Position < MARGIN || Position > SIZE - 1 - MARGIN)
        return FALSE;
    *Value = Once && Tile ? -1 : (INT)(Flip && (Tile & 1) ? SIZE - 1 - Position : Position);
    return TRUE;
}

static VOID CheckPixels(PCSTR Name, BOOL Turned, WrapMode Wrap)
{
    ULONG x, y, Compared = 0, Wrong = 0;
    INT Red, Green, First[4] = { 0 };
    DOUBLE SourceX, SourceY;
    ARGB Color;

    for (y = 0; y < SIZE; y++)
    {
        for (x = 0; x < SIZE; x++)
        {
            SourceX = Turned ? x * COSINE + y * SINE : x * SIZE / SCALED;
            SourceY = Turned ? y * COSINE - x * SINE : y * SIZE / SCALED;
            if (!Expect(SourceX, Wrap == WrapModeTileFlipX || Wrap == WrapModeTileFlipXY, Wrap == WrapModeClamp, &Red) ||
                !Expect(SourceY, Wrap == WrapModeTileFlipY || Wrap == WrapModeTileFlipXY, Wrap == WrapModeClamp, &Green))
                continue;
            Compared++;
            Color = Target[y * SIZE + x];
            if (Red < 0 || Green < 0 ? Color == 0 :
                Color >> 24 == 0xff && abs((INT)(Color >> 16 & 0xff) - Red) <= TOLERANCE &&
                abs((INT)(Color >> 8 & 0xff) - Green) <= TOLERANCE && (Color & 0xff) == 0x80)
                continue;
            if (!Wrong++)
            {
                First[0] = x;
                First[1] = y;
                First[2] = Red;
                First[3] = Green;
            }
        }
    }
    ok(Compared > SIZE * SIZE / 2, "%s: only %lu pixels compared\n", Name, Compared);
    ok(Wrong == 0, "%s: %lu of %lu pixels are wrong, the first at %d,%d is %08lx instead of red %d green %d\n", Name, Wrong,
       Compared, First[0], First[1], Target[First[1] * SIZE + First[0]], First[2], First[3]);
}

#ifdef _M_IX86
static ULONG Blend(ULONG First, ULONG Second, ULONG Part)
{
    return (First * (256 - Part) + Second * Part + 128) >> 8;
}

static ULONG Channel(ULONG x, ULONG y, ULONG Shift)
{
    ARGB Color = Source[y * SIZE + x];

    return Shift == 24 ? Color >> 24 : ((Color >> Shift & 0xff) * (Color >> 24) + 127) / 255;
}

static ARGB ExpectedPixel(ULONG SourceX, ULONG SourceY)
{
    ULONG x = SourceX >> 16, y = SourceY >> 16, PartX = SourceX >> 8 & 0xff, PartY = SourceY >> 8 & 0xff;
    ULONG Shift = 24, Value, Alpha = 0;
    ARGB Color = 0;

    for (;;)
    {
        Value = Blend(Blend(Channel(x, y, Shift), Channel(x + 1, y, Shift), PartX),
                      Blend(Channel(x, y + 1, Shift), Channel(x + 1, y + 1, Shift), PartX), PartY);
        if (Shift == 24)
            Alpha = Value;
        else if (Alpha)
            Value = min(Value * (0xff0000 / Alpha) >> 16, 255);
        if (!Alpha)
            return 0;
        Color |= Value << Shift;
        if (!Shift)
            return Color;
        Shift -= 8;
    }
}

static VOID CheckExactPixels(PCSTR Name, ULONG Start, ULONG Step)
{
    ULONG x, y, SourceX, SourceY, Compared = 0, Wrong = 0, First = 0;
    ARGB Expected = 0, Color;

    for (y = 0; y < SIZE; y++)
    {
        for (x = 0; x < SIZE; x++)
        {
            SourceX = Start + x * Step;
            SourceY = Start + y * Step;
            if (SourceX >> 16 >= SIZE - 1 || SourceY >> 16 >= SIZE - 1)
                continue;
            Compared++;
            Color = ExpectedPixel(SourceX, SourceY);
            if (Target[y * SIZE + x] == Color)
                continue;
            if (!Wrong++)
            {
                First = y * SIZE + x;
                Expected = Color;
            }
        }
    }
    ok(Compared > SIZE * SIZE / 4, "%s: only %lu pixels compared\n", Name, Compared);
    ok(Wrong == 0, "%s: %lu of %lu pixels are wrong, the first at %lu,%lu is %08lx instead of %08lx\n", Name, Wrong,
       Compared, First % SIZE, First / SIZE, Target[First], Expected);
}

static VOID TestExactPixels(GpGraphics *Graphics, GpImage *Image)
{
    static const struct
    {
        PCSTR Name;
        REAL Move;
        REAL Size;
        ULONG Start;
        ULONG Step;
        BOOL Translucent;
        BOOL Texture;
    } Tests[] =
    {
        { "Enlarged image", 0.0f, 384.0f, 0, 43691, FALSE, FALSE },
        { "Enlarged translucent image", 0.0f, 384.0f, 0, 43691, TRUE, FALSE },
        { "Reduced image", 0.0f, 192.0f, 0, 87381, FALSE, FALSE },
        { "Moved image", -0.25f, 256.0f, 16384, 65536, FALSE, FALSE },
        { "Enlarged texture", 0.0f, 512.0f, 0, 32768, FALSE, TRUE },
        { "Enlarged translucent texture", 0.0f, 512.0f, 0, 32768, TRUE, TRUE },
    };
    GpTexture *Texture;
    GpStatus Status;
    ULONG i, j;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        for (j = 0; j < SIZE * SIZE; j++)
            Source[j] = (Tests[i].Translucent ? j * 2246822519u & 0xff000000 : 0xff000000) | (j * 2654435761u) >> 8;
        Status = GdipGraphicsClear(Graphics, 0);
        ok(Status == Ok, "%s: GdipGraphicsClear: %d\n", Tests[i].Name, Status);
        if (Tests[i].Texture)
        {
            Texture = NULL;
            Status = GdipCreateTexture(Image, WrapModeTile, &Texture);
            ok(Status == Ok, "%s: GdipCreateTexture: %d\n", Tests[i].Name, Status);
            Status = GdipScaleTextureTransform(Texture, Tests[i].Size / SIZE, Tests[i].Size / SIZE, MatrixOrderPrepend);
            ok(Status == Ok, "%s: GdipScaleTextureTransform: %d\n", Tests[i].Name, Status);
            Status = GdipFillRectangle(Graphics, (GpBrush *)Texture, 0.0f, 0.0f, SIZE, SIZE);
            GdipDeleteBrush((GpBrush *)Texture);
        }
        else
            Status = GdipDrawImageRectRect(Graphics, Image, Tests[i].Move, Tests[i].Move, Tests[i].Size, Tests[i].Size,
                                           0.0f, 0.0f, SIZE, SIZE, UnitPixel, NULL, NULL, NULL);
        ok(Status == Ok, "%s: drawing failed: %d\n", Tests[i].Name, Status);
        CheckExactPixels(Tests[i].Name, Tests[i].Start, Tests[i].Step);
    }
}
#endif

START_TEST(BitmapScale)
{
    static const struct
    {
        PCSTR Name;
        BOOL Turned;
        WrapMode Wrap;
    } Tests[] =
    {
        { "Scaled image", FALSE, WrapModeTile },
        { "Turned texture, tiled", TRUE, WrapModeTile },
        { "Turned texture, mirrored in x", TRUE, WrapModeTileFlipX },
        { "Turned texture, mirrored in y", TRUE, WrapModeTileFlipY },
        { "Turned texture, mirrored", TRUE, WrapModeTileFlipXY },
        { "Turned texture, once", TRUE, WrapModeClamp },
    };
    struct GdiplusStartupInput Input = { 1, NULL, FALSE, FALSE };
    LARGE_INTEGER Start, End, Frequency;
    ULONG_PTR Token;
    GpBitmap *Image = NULL, *Bitmap = NULL;
    GpGraphics *Graphics = NULL;
    GpTexture *Texture;
    GpStatus Status;
    ULONG i;

    for (i = 0; i < SIZE * SIZE; i++)
        Source[i] = 0xff000080 | (i % SIZE) << 16 | (i / SIZE) << 8;

    QueryPerformanceFrequency(&Frequency);
    Status = GdiplusStartup(&Token, &Input, NULL);
    ok(Status == Ok, "GdiplusStartup: %d\n", Status);
    if (Status != Ok)
        return;
    Status = GdipCreateBitmapFromScan0(SIZE, SIZE, SIZE * sizeof(ARGB), PixelFormat32bppARGB, (BYTE *)Source, &Image);
    ok(Status == Ok, "GdipCreateBitmapFromScan0: %d\n", Status);
    Status = GdipCreateBitmapFromScan0(SIZE, SIZE, SIZE * sizeof(ARGB), PixelFormat32bppARGB, (BYTE *)Target, &Bitmap);
    ok(Status == Ok, "GdipCreateBitmapFromScan0: %d\n", Status);
    Status = GdipGetImageGraphicsContext((GpImage *)Bitmap, &Graphics);
    ok(Status == Ok, "GdipGetImageGraphicsContext: %d\n", Status);
    Status = GdipSetInterpolationMode(Graphics, InterpolationModeBilinear);
    ok(Status == Ok, "GdipSetInterpolationMode: %d\n", Status);

    for (i = 0; i < RTL_NUMBER_OF(Tests) && Status == Ok; i++)
    {
        Texture = NULL;
        Status = GdipCreateTexture((GpImage *)Image, Tests[i].Wrap, &Texture);
        ok(Status == Ok, "%s: GdipCreateTexture: %d\n", Tests[i].Name, Status);
        Status = GdipRotateTextureTransform(Texture, 17.0f, MatrixOrderPrepend);
        ok(Status == Ok, "%s: GdipRotateTextureTransform: %d\n", Tests[i].Name, Status);
        Status = GdipGraphicsClear(Graphics, 0);
        ok(Status == Ok, "%s: GdipGraphicsClear: %d\n", Tests[i].Name, Status);

        QueryPerformanceCounter(&Start);
        if (Tests[i].Turned)
            Status = GdipFillRectangle(Graphics, (GpBrush *)Texture, 0.0f, 0.0f, SIZE, SIZE);
        else
            Status = GdipDrawImageRectRect(Graphics, (GpImage *)Image, 0.0f, 0.0f, SCALED, SCALED, 0.0f, 0.0f,
                                           SIZE, SIZE, UnitPixel, NULL, NULL, NULL);
        QueryPerformanceCounter(&End);
        ok(Status == Ok, "%s: drawing failed: %d\n", Tests[i].Name, Status);
        trace("%s: %lu microseconds\n", Tests[i].Name,
              (ULONG)((End.QuadPart - Start.QuadPart) * 1000000 / Frequency.QuadPart));
        CheckPixels(Tests[i].Name, Tests[i].Turned, Tests[i].Wrap);
        GdipDeleteBrush((GpBrush *)Texture);
    }

#ifdef _M_IX86
    if (Status == Ok)
        TestExactPixels(Graphics, (GpImage *)Image);
#endif

    GdipDeleteGraphics(Graphics);
    GdipDisposeImage((GpImage *)Bitmap);
    GdipDisposeImage((GpImage *)Image);
    GdiplusShutdown(Token);
}
