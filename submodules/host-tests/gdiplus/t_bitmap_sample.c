/*
 * PROJECT:     LiberNT host tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Check the pixels and the work of the bilinear bitmap sampler in GDI+
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* The library maps these to min and max, which the C library headers cannot declare */
#undef fmin
#undef fmax
#include <fenv.h>
#include <math.h>

static int samples, divisions;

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
#include "dll/win32/gdiplus/graphics.c"
#include <hostwine.h>
#undef fmod

#define SIZE 8
#define OUTSIDE 0x80123456

static ARGB image[SIZE * SIZE];
static const GpRect whole = { 0, 0, SIZE, SIZE };

#define CHECK(good, wrap, x, y) HOST_CHECK_MSG(good, "wrap %d at %g, %g", wrap, x, y)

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
    GpImageAttributes attributes = { .wrap = wrap, .outside_color = OUTSIDE };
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
    HOST_CHECK_MSG(!wrong, "wrap %d: %d wrong pixels", wrap, wrong);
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
        /* Inside the bitmap the neighbours are read directly */
        CHECK(!samples, wrap, 2.25, 3.5);
        CHECK(!divisions, wrap, 2.25, 3.5);
        sample(7.75f, -0.5f, wrap);
        /* At the edge the wrap mode decides */
        CHECK(samples, wrap, 7.75, -0.5);
        CHECK(!divisions, wrap, 7.75, -0.5);
        for (i = 0; i < 4; i++)
        {
            feclearexcept(FE_ALL_EXCEPT);
            CHECK(sample(limits[i][0], limits[i][1], wrap) == expected_pixel(-1, -1, WrapModeClamp), wrap, limits[i][0], limits[i][1]);
            CHECK(!fetestexcept(FE_INVALID), wrap, limits[i][0], limits[i][1]);
        }
    }
    return HOST_CHECK_DONE();
}
