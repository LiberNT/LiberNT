/*
 * PROJECT:     LiberNT host tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Check the pixels and the work of the bilinear bitmap sampler in GDI+
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <fenv.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>

#define __LIBERNT__
#define GDIPCONST const
#define ERR(...) printf(__VA_ARGS__)
#define FIXME(...) printf(__VA_ARGS__)
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min(a, b) ((a) < (b) ? (a) : (b))

typedef int INT, BOOL;
typedef unsigned UINT, DWORD, ARGB;
typedef unsigned char *LPBYTE;
typedef float REAL, FLOAT;
typedef double DOUBLE;
typedef struct { INT X, Y, Width, Height; } GpRect;
typedef struct { REAL X, Y; } GpPointF;
typedef enum { WrapModeTile, WrapModeTileFlipX, WrapModeTileFlipY, WrapModeTileFlipXY, WrapModeClamp } WrapMode;
typedef struct { WrapMode wrap; ARGB outside_color; } GpImageAttributes;
typedef enum
{
    InterpolationModeBilinear = 3, InterpolationModeBicubic, InterpolationModeNearestNeighbor,
    InterpolationModeHighQualityBilinear, InterpolationModeHighQualityBicubic
} InterpolationMode;
typedef enum
{
    PixelOffsetModeDefault, PixelOffsetModeHighSpeed, PixelOffsetModeHighQuality, PixelOffsetModeNone, PixelOffsetModeHalf
} PixelOffsetMode;

static int samples, divisions, checks, failures;

static double count_fmod(double x, double y)
{
    divisions++;
    return fmod(x, y);
}

static int count_isfinite(double x)
{
    samples++;
    return isfinite(x);
}

#undef isfinite
#define isfinite(x) count_isfinite(x)
#define fmod(x, y) count_fmod(x, y)
#include "bitmap_round.h"
#include "bitmap_sample.h"
#undef fmod

#define SIZE 8
#define OUTSIDE 0x80123456

static ARGB image[SIZE * SIZE];
static const GpRect whole = { 0, 0, SIZE, SIZE };

static void check(int good, const char *text, int wrap, double x, double y)
{
    checks++;
    if (good)
        return;
    failures++;
    fprintf(stderr, "wrap %d at %g, %g: %s\n", wrap, x, y, text);
}

static int wrap_index(int i, int flip)
{
    int tile = (i - (i & (SIZE - 1))) / SIZE;

    i &= SIZE - 1;
    return flip && (tile & 1) ? SIZE - 1 - i : i;
}

static ARGB expected_sample(int x, int y, int wrap)
{
    if (wrap == WrapModeClamp)
        return x < 0 || y < 0 || x >= SIZE || y >= SIZE ? OUTSIDE : image[y * SIZE + x];
    return image[wrap_index(y, wrap & WrapModeTileFlipY) * SIZE + wrap_index(x, wrap & WrapModeTileFlipX)];
}

static unsigned expected_channel(const ARGB *colors, int part_x, int part_y, int shift)
{
    unsigned value[4], i;

    for (i = 0; i < 4; i++)
        value[i] = shift == 24 ? colors[i] >> 24 : ((colors[i] >> shift & 255) * (colors[i] >> 24) + 127) / 255;
    for (i = 0; i < 2; i++)
        value[i] = (value[2 * i] * (256 - part_x) + value[2 * i + 1] * part_x + 128) / 256;
    return (value[0] * (256 - part_y) + value[1] * part_y + 128) / 256;
}

static ARGB expected_blend(const ARGB *colors, int part_x, int part_y)
{
    unsigned alpha = expected_channel(colors, part_x, part_y, 24), value;
    ARGB color = alpha << 24;
    int shift;

    if (!alpha)
        return 0;
    for (shift = 0; shift < 24; shift += 8)
    {
        value = expected_channel(colors, part_x, part_y, shift) * (255 * 65536 / alpha) / 65536;
        color |= min(value, 255) << shift;
    }
    return color;
}

static ARGB expected_pixel(float x, float y, int wrap)
{
    int left = floorf(x), right = ceilf(x), top = floorf(y), bottom = ceilf(y);
    ARGB colors[4];

    colors[0] = expected_sample(left, top, wrap);
    colors[1] = expected_sample(right, top, wrap);
    colors[2] = expected_sample(left, bottom, wrap);
    colors[3] = expected_sample(right, bottom, wrap);
    return expected_blend(colors, (x - left) * 256, (y - top) * 256);
}

static ARGB sample(float x, float y, int wrap)
{
    GpImageAttributes attributes = { wrap, OUTSIDE };
    GpPointF point = { x, y };

    samples = divisions = 0;
    return resample_bitmap_pixel(&whole, (LPBYTE)image, SIZE, SIZE, &point, &attributes,
                                 InterpolationModeBilinear, PixelOffsetModeDefault);
}

static void check_pixels(int wrap)
{
    float x, y;
    int wrong = 0;

    for (y = -20; y <= 28; y += 0.21875f)
        for (x = -20; x <= 28; x += 0.21875f)
            wrong += sample(x, y, wrap) != expected_pixel(x, y, wrap);
    check(!wrong, "wrong pixels", wrap, wrong, 0);
}

int main(void)
{
    static const float limits[][2] = { { INFINITY, 1 }, { -INFINITY, 1 }, { 1, INFINITY }, { 1, -INFINITY } };
    int i, wrap, opaque;

    for (opaque = 0; opaque < 2; opaque++)
    {
        for (i = 0; i < SIZE * SIZE; i++)
            image[i] = (i + 1) * 2654435761u | (opaque ? 0xff000000 : 0);
        for (wrap = WrapModeTile; wrap <= WrapModeClamp; wrap++)
            check_pixels(wrap);
    }

    for (wrap = WrapModeTile; wrap <= WrapModeClamp; wrap++)
    {
        sample(2.25f, 3.5f, wrap);
        check(!samples, "reads neighbours inside the bitmap one by one", wrap, 2.25, 3.5);
        check(!divisions, "divides inside the bitmap", wrap, 2.25, 3.5);
        sample(7.75f, -0.5f, wrap);
        check(samples, "skips the wrap mode at the edge", wrap, 7.75, -0.5);
        check(!divisions, "divides at the edge", wrap, 7.75, -0.5);
        for (i = 0; i < 4; i++)
        {
            feclearexcept(FE_ALL_EXCEPT);
            check(sample(limits[i][0], limits[i][1], wrap) == expected_pixel(-1, -1, WrapModeClamp), "wrong color", wrap, limits[i][0], limits[i][1]);
            check(!fetestexcept(FE_INVALID), "invalid operation", wrap, limits[i][0], limits[i][1]);
        }
    }
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
