/*
 * Copyright 2025 Elizabeth Figura for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <stdlib.h>
#include <windef.h>
#include <wingdi.h>
#include <vfw.h>
#include "wine/test.h"

static void test_formats(void)
{
    char in_buffer[offsetof(BITMAPINFO, bmiColors[111])] = {0};
    char buffer[offsetof(BITMAPINFO, bmiColors[111])];
    BITMAPINFOHEADER *in = (BITMAPINFOHEADER *)in_buffer;
    BITMAPINFO *out = (BITMAPINFO *)buffer;
    LRESULT ret;
    ICINFO info;
    HIC hic;

    in->biSize = sizeof(BITMAPINFOHEADER);
    in->biCompression = mmioFOURCC('c','v','i','d');

    hic = ICLocate(ICTYPE_VIDEO, mmioFOURCC('c','v','i','d'), in, NULL, ICMODE_DECOMPRESS);
    ok(!!hic, "Failed to open codec.\n");

    ret = ICGetInfo(hic, &info, sizeof(info));
    ok(ret == sizeof(info), "Got %Id.\n", (ptrdiff_t)ret);
    ok(info.dwSize == sizeof(info), "Got size %lu.\n", info.dwSize);
    ok(info.fccType == ICTYPE_VIDEO, "Got type %#lx.\n", info.fccType);
    ok(info.fccHandler == mmioFOURCC('c','v','i','d'), "Got handler %#lx.\n", info.fccHandler);
    todo_wine ok(info.dwFlags == (VIDCF_QUALITY | VIDCF_CRUNCH | VIDCF_TEMPORAL | VIDCF_COMPRESSFRAMES | VIDCF_FASTTEMPORALC),
            "Got flags %#lx.\n", info.dwFlags);
    todo_wine ok(info.dwVersion == 0x10000, "Got version %#lx.\n", info.dwVersion);
    ok(info.dwVersionICM == ICVERSION, "Got ICM version %#lx.\n", info.dwVersionICM);

    ret = ICDecompressQuery(hic, in, NULL);
    ok(ret == ICERR_OK, "Got %Id.\n", (ptrdiff_t)ret);

    ret = ICDecompressGetFormat(hic, in, NULL);
    ok(ret == sizeof(BITMAPINFOHEADER), "Got %Id.\n", (ptrdiff_t)ret);

    in->biWidth = 320;
    in->biHeight = 240;
    in->biXPelsPerMeter = 12;
    in->biYPelsPerMeter = 34;
    in->biClrUsed = 111;
    in->biClrImportant = 111;

    memset(buffer, 0xcc, sizeof(buffer));
    ret = ICDecompressGetFormat(hic, in, out);
    ok(ret == ICERR_OK, "Got %Id.\n", (ptrdiff_t)ret);
    ok(out->bmiHeader.biSize == sizeof(BITMAPINFOHEADER), "Got size %lu.\n", out->bmiHeader.biSize);
    ok(out->bmiHeader.biWidth == 320, "Got width %ld.\n", out->bmiHeader.biWidth);
    ok(out->bmiHeader.biHeight == 240, "Got height %ld.\n", out->bmiHeader.biHeight);
    todo_wine ok(out->bmiHeader.biPlanes == 1, "Got %u planes.\n", out->bmiHeader.biPlanes);
    ok(out->bmiHeader.biBitCount == 24, "Got depth %u.\n", out->bmiHeader.biBitCount);
    ok(out->bmiHeader.biCompression == BI_RGB, "Got compression %#lx.\n", out->bmiHeader.biCompression);
    ok(out->bmiHeader.biSizeImage == 320 * 240 * 3, "Got image size %lu.\n", out->bmiHeader.biSizeImage);
    todo_wine ok(!out->bmiHeader.biXPelsPerMeter, "Got horizontal resolution %ld.\n", out->bmiHeader.biXPelsPerMeter);
    todo_wine ok(!out->bmiHeader.biYPelsPerMeter, "Got vertical resolution %ld.\n", out->bmiHeader.biYPelsPerMeter);
    todo_wine ok(!out->bmiHeader.biClrUsed, "Got %lu used colours.\n", out->bmiHeader.biClrUsed);
    todo_wine ok(!out->bmiHeader.biClrImportant, "Got %lu important colours.\n", out->bmiHeader.biClrImportant);
    todo_wine ok(out->bmiColors[0].rgbRed == 0xcc, "Expected colours to be unmodified.\n");

    ret = ICDecompressQuery(hic, in, out);
    ok(ret == ICERR_OK, "Got %Id.\n", (ptrdiff_t)ret);

    out->bmiHeader.biHeight = -240;
    out->bmiHeader.biSizeImage = 0;
    ret = ICDecompressQuery(hic, in, out);
    ok(ret == ICERR_OK, "Got %Id.\n", (ptrdiff_t)ret);

    out->bmiHeader.biPlanes = 0;
    ret = ICDecompressQuery(hic, in, out);
    todo_wine ok(ret == ICERR_BADFORMAT, "Got %Id.\n", (ptrdiff_t)ret);
    out->bmiHeader.biPlanes = 1;

    out->bmiHeader.biHeight = -480;
    ret = ICDecompressQuery(hic, in, out);
    ok(ret == ICERR_BADFORMAT, "Got %Id.\n", (ptrdiff_t)ret);
    out->bmiHeader.biHeight = -240;

    out->bmiHeader.biWidth = 640;
    out->bmiHeader.biHeight = 480;
    ret = ICDecompressQuery(hic, in, out);
    ok(ret == ICERR_BADFORMAT, "Got %Id.\n", (ptrdiff_t)ret);
    out->bmiHeader.biWidth = 160;
    out->bmiHeader.biHeight = 120;
    ret = ICDecompressQuery(hic, in, out);
    ok(ret == ICERR_BADFORMAT, "Got %Id.\n", (ptrdiff_t)ret);
    out->bmiHeader.biWidth = 320;
    out->bmiHeader.biHeight = 240;

    out->bmiHeader.biBitCount = 8;
    ret = ICDecompressQuery(hic, in, out);
    todo_wine ok(ret == ICERR_OK, "Got %Id.\n", (ptrdiff_t)ret);
    out->bmiHeader.biBitCount = 16;
    ret = ICDecompressQuery(hic, in, out);
    ok(ret == ICERR_OK, "Got %Id.\n", (ptrdiff_t)ret);
    out->bmiHeader.biBitCount = 32;
    ret = ICDecompressQuery(hic, in, out);
    ok(ret == ICERR_OK, "Got %Id.\n", (ptrdiff_t)ret);

    out->bmiHeader.biBitCount = 16;
    out->bmiHeader.biCompression = BI_BITFIELDS;
    ret = ICDecompressQuery(hic, in, out);
    ok(ret == ICERR_BADFORMAT, "Got %Id.\n", (ptrdiff_t)ret);
    ((DWORD *)&out->bmiColors[0])[0] = 0xf800;
    ((DWORD *)&out->bmiColors[0])[1] = 0x07e0;
    ((DWORD *)&out->bmiColors[0])[2] = 0x001f;
    ret = ICDecompressQuery(hic, in, out);
    ok(ret == ICERR_OK, "Got %Id.\n", (ptrdiff_t)ret);

    out->bmiHeader.biCompression = mmioFOURCC('C','L','J','R');
    out->bmiHeader.biBitCount = 8;
    ret = ICDecompressQuery(hic, in, out);
    ok(ret == ICERR_BADFORMAT, "Got %Id.\n", (ptrdiff_t)ret);
    out->bmiHeader.biBitCount = 16;
    out->bmiHeader.biCompression = mmioFOURCC('U','Y','V','Y');
    ret = ICDecompressQuery(hic, in, out);
    ok(ret == ICERR_BADFORMAT, "Got %Id.\n", (ptrdiff_t)ret);
    out->bmiHeader.biCompression = mmioFOURCC('Y','U','Y','2');
    ret = ICDecompressQuery(hic, in, out);
    ok(ret == ICERR_BADFORMAT, "Got %Id.\n", (ptrdiff_t)ret);

    ret = ICDecompressEnd(hic);
    ok(ret == ICERR_OK, "Got %Id.\n", (ptrdiff_t)ret);

    out->bmiHeader.biCompression = BI_RGB;
    out->bmiHeader.biBitCount = 24;
    ret = ICDecompressBegin(hic, in, out);
    ok(ret == ICERR_OK, "Got %Id.\n", (ptrdiff_t)ret);

    ret = ICDecompressEnd(hic);
    ok(ret == ICERR_OK, "Got %Id.\n", (ptrdiff_t)ret);

    ret = ICDecompressExQuery(hic, 0, in, NULL, 0, 0, 320, 240, NULL, NULL, 0, 0, 0, 0);
    ok(ret == ICERR_OK, "Got %Id.\n", (ptrdiff_t)ret);
    ret = ICDecompressExQuery(hic, 0, in, NULL, 0, 0, 32, 24, NULL, NULL, 0, 0, 0, 0);
    ok(ret == ICERR_BADPARAM, "Got %Id.\n", (ptrdiff_t)ret);
    ret = ICDecompressExQuery(hic, 0, in, NULL, 0, 0, 0, 0, NULL, NULL, 0, 0, 0, 0);
    ok(ret == ICERR_BADPARAM, "Got %Id.\n", (ptrdiff_t)ret);
    ret = ICDecompressExQuery(hic, 0, in, NULL, 20, 0, 320, 240, NULL, NULL, 0, 0, 0, 0);
    ok(ret == ICERR_BADPARAM, "Got %Id.\n", (ptrdiff_t)ret);
    ret = ICDecompressExQuery(hic, 0, in, NULL, 0, 20, 320, 240, NULL, NULL, 0, 0, 0, 0);
    ok(ret == ICERR_BADPARAM, "Got %Id.\n", (ptrdiff_t)ret);
    ret = ICDecompressExQuery(hic, 0, in, NULL, 0, 0, 320, 240, &out->bmiHeader, NULL, 0, 0, 0, 0);
    ok(ret == ICERR_BADFORMAT, "Got %Id.\n", (ptrdiff_t)ret);
    ret = ICDecompressExQuery(hic, 0, in, NULL, 0, 0, 320, 240, &out->bmiHeader, NULL, 0, 0, 320, 240);
    ok(ret == ICERR_OK, "Got %Id.\n", (ptrdiff_t)ret);
    ret = ICDecompressExQuery(hic, 0, in, NULL, 0, 0, 320, 240, &out->bmiHeader, NULL, 0, 0, 160, 120);
    ok(ret == ICERR_BADFORMAT, "Got %Id.\n", (ptrdiff_t)ret);

    out->bmiHeader.biWidth = 640;
    ret = ICDecompressExQuery(hic, 0, in, NULL, 0, 0, 320, 240, &out->bmiHeader, NULL, 0, 0, 640, 240);
    ok(ret == ICERR_BADFORMAT, "Got %Id.\n", (ptrdiff_t)ret);
    out->bmiHeader.biHeight = 480;
    ret = ICDecompressExQuery(hic, 0, in, NULL, 0, 0, 320, 240, &out->bmiHeader, NULL, 0, 0, 640, 480);
    ok(ret == ICERR_BADFORMAT, "Got %Id.\n", (ptrdiff_t)ret);
    ret = ICDecompressExQuery(hic, 0, in, NULL, 0, 0, 320, 240, &out->bmiHeader, NULL, 20, 20, 320, 240);
    ok(ret == ICERR_OK, "Got %Id.\n", (ptrdiff_t)ret);

    ret = ICDecompressExBegin(hic, 0, in, NULL, 0, 0, 320, 240, &out->bmiHeader, NULL, 20, 20, 320, 240);
    ok(ret == ICERR_OK, "Got %Id.\n", (ptrdiff_t)ret);
    ret = ICDecompressExEnd(hic);
    ok(ret == ICERR_OK, "Got %Id.\n", (ptrdiff_t)ret);

    ret = ICClose(hic);
    ok(!ret, "Got %Id.\n", (ptrdiff_t)ret);
}

#ifdef __REACTOS__
/* One 8 x 4 key frame: two V1 codebook entries (gray 0x20 and 0xc0) and one V1 index per 4 x 4 block. */
static const BYTE cvid_gray_frame[] =
{
    0x00, 0x00, 0x00, 0x2c, 0x00, 0x08, 0x00, 0x04, 0x00, 0x01,
    0x10, 0x00, 0x00, 0x22, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x08,
    0x22, 0x00, 0x00, 0x10,
    0x20, 0x20, 0x20, 0x20, 0x00, 0x00,
    0xc0, 0xc0, 0xc0, 0xc0, 0x00, 0x00,
    0x32, 0x00, 0x00, 0x06, 0x00, 0x01,
};

static const BYTE cvid_gray_rgb8[4][8] =
{
    { 11,  11,  19,  11, 212, 196, 212, 196},
    { 19,  11,  11,  11, 212, 196, 212, 196},
    { 11,  19,  11,  11, 196, 212, 196, 212},
    { 11,  11,  11,  19, 196, 212, 196, 212},
};

/* One 8 x 8 key frame: four colour V4 and two colour V1 codebook entries, blocks V4, V1, V4, V1. */
static const BYTE cvid_colour_frame[] =
{
    0x00, 0x00, 0x00, 0x54, 0x00, 0x08, 0x00, 0x08, 0x00, 0x01,
    0x10, 0x00, 0x00, 0x4a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x00, 0x08,
    0x20, 0x00, 0x00, 0x1c,
    10, 60, 110, 160, 0xc4, 40,
    200, 150, 100, 50, 30, 0xba,
    240, 20, 128, 90, 100, 90,
    5, 250, 75, 180, 0x88, 0x88,
    0x22, 0x00, 0x00, 0x10,
    30, 90, 150, 210, 10, 0xf6,
    128, 128, 64, 192, 0xa6, 110,
    0x30, 0x00, 0x00, 0x12,
    0xa0, 0x00, 0x00, 0x00,
    0, 1, 2, 3, 0, 3, 2, 1, 0, 1,
};

static const BYTE cvid_colour_rgb8[8][8] =
{
    { 10,  17, 214, 160,  11,  13,  53,  57},
    { 94, 148,  80,  21,  19,  13,  53,  57},
    {229,  12,  10, 230, 131, 157, 222, 223},
    {114,  64,  28, 184, 161, 157, 222, 223},
    { 10, 230, 230,  12,  94,  94, 119,  94},
    { 47, 184, 114,  64, 119,  94,  94,  94},
    {214, 160,  10,  31,  32,  32, 186, 203},
    { 85,  21,  69, 167,  32,  32, 186, 203},
};

static void test_decompress_rgb24(void)
{
    BITMAPINFOHEADER in = {sizeof(BITMAPINFOHEADER), 8, 4, 1, 24, mmioFOURCC('c','v','i','d'), sizeof(cvid_gray_frame)};
    BITMAPINFOHEADER out = {sizeof(BITMAPINFOHEADER), 8, 4, 1, 24, BI_RGB, 8 * 4 * 3};
    BYTE pixels[8 * 4 * 3];
    LRESULT ret;
    HIC hic;
    UINT i;

    hic = ICOpen(ICTYPE_VIDEO, mmioFOURCC('c','v','i','d'), ICMODE_DECOMPRESS);
    ok(!!hic, "Failed to open codec.\n");
    if (!hic) return;
    ret = ICDecompressBegin(hic, &in, &out);
    ok(ret == ICERR_OK, "Begin got %Id.\n", (ptrdiff_t)ret);
    memset(pixels, 0xcc, sizeof(pixels));
    ret = ICDecompress(hic, 0, &in, (void *)cvid_gray_frame, &out, pixels);
    ok(ret == ICERR_OK, "Decompress got %Id.\n", (ptrdiff_t)ret);
    for (i = 0; i < sizeof(pixels); ++i)
        ok(pixels[i] == ((i / 3) % 8 < 4 ? 0x20 : 0xc0), "RGB24 byte %u is %#x.\n", i, pixels[i]);
    ICDecompressEnd(hic);
    ICClose(hic);
}

static void test_decompress_rgb8_frame(const BYTE *frame, DWORD size, LONG width, LONG height,
        const BYTE *expect, BOOL reversed)
{
    BITMAPINFOHEADER in = {sizeof(BITMAPINFOHEADER), width, labs(height), 1, 24, mmioFOURCC('c','v','i','d'), size};
    char out_buffer[offsetof(BITMAPINFO, bmiColors[256])];
    BITMAPINFO *out = (BITMAPINFO *)out_buffer;
    BYTE pixels[8 * 8];
    LONG x, y, row;
    LRESULT ret;
    HIC hic;
    UINT i;

    winetest_push_context("%ldx%ld %s palette", width, height, reversed ? "reversed" : "gray");
    memset(out_buffer, 0, sizeof(out_buffer));
    out->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    out->bmiHeader.biWidth = width;
    out->bmiHeader.biHeight = height;
    out->bmiHeader.biPlanes = 1;
    out->bmiHeader.biBitCount = 8;
    out->bmiHeader.biCompression = BI_RGB;
    out->bmiHeader.biSizeImage = width * labs(height);
    out->bmiHeader.biClrUsed = 256;
    for (i = 0; i < 256; ++i)
    {
        BYTE level = reversed ? 255 - i : i;
        out->bmiColors[i].rgbRed = out->bmiColors[i].rgbGreen = out->bmiColors[i].rgbBlue = level;
    }

    hic = ICOpen(ICTYPE_VIDEO, mmioFOURCC('c','v','i','d'), ICMODE_DECOMPRESS);
    ok(!!hic, "Failed to open codec.\n");
    if (!hic)
    {
        winetest_pop_context();
        return;
    }
    ret = ICDecompressQuery(hic, &in, out);
    ok(ret == ICERR_OK, "Query got %Id.\n", (ptrdiff_t)ret);
    ret = ICDecompressBegin(hic, &in, out);
    ok(ret == ICERR_OK, "Begin got %Id.\n", (ptrdiff_t)ret);
    if (ret == ICERR_OK)
    {
        memset(pixels, 0xcc, sizeof(pixels));
        ret = ICDecompress(hic, 0, &in, (void *)frame, &out->bmiHeader, pixels);
        ok(ret == ICERR_OK, "Decompress got %Id.\n", (ptrdiff_t)ret);
        for (y = 0; y < labs(height); ++y)
        {
            row = height < 0 ? y : labs(height) - 1 - y;
            for (x = 0; x < width; ++x)
                ok(pixels[row * width + x] == expect[y * width + x], "Pixel (%ld,%ld) is %u, expected %u.\n",
                        x, y, pixels[row * width + x], expect[y * width + x]);
        }
        ret = ICDecompressEnd(hic);
        ok(ret == ICERR_OK, "End got %Id.\n", (ptrdiff_t)ret);
    }
    ICClose(hic);
    winetest_pop_context();
}

static void test_decompress_get_palette(void)
{
    static const struct
    {
        UINT index;
        BYTE red, green, blue;
    }
    colours[] =
    {
        {  0, 0x00, 0x00, 0x00}, {  1, 0x80, 0x00, 0x00}, {  7, 0xc0, 0xc0, 0xc0}, {  9, 0xa6, 0xca, 0xf0},
        { 10, 0x02, 0x02, 0x02}, { 11, 0x19, 0x19, 0x19}, { 12, 0x47, 0x02, 0x19}, { 19, 0x2e, 0x2e, 0x2e},
        { 65, 0x03, 0xb5, 0x09}, {127, 0x8c, 0x8c, 0x8c}, {196, 0xba, 0xba, 0xba}, {212, 0xc8, 0xc8, 0xc8},
        {230, 0xf8, 0xf8, 0xf8}, {231, 0x00, 0x00, 0x01}, {245, 0x00, 0x00, 0x0f}, {246, 0xff, 0xfb, 0xf0},
        {247, 0xa0, 0xa0, 0xa4}, {248, 0x80, 0x80, 0x80}, {255, 0xff, 0xff, 0xff},
    };
    BITMAPINFOHEADER in = {sizeof(BITMAPINFOHEADER), 8, 4, 1, 24, mmioFOURCC('c','v','i','d'), sizeof(cvid_gray_frame)};
    char out_buffer[offsetof(BITMAPINFO, bmiColors[256])];
    BITMAPINFO *out = (BITMAPINFO *)out_buffer;
    LRESULT ret;
    HIC hic;
    UINT i;

    memset(out_buffer, 0, sizeof(out_buffer));
    out->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    out->bmiHeader.biWidth = 8;
    out->bmiHeader.biHeight = 4;
    out->bmiHeader.biPlanes = 1;
    out->bmiHeader.biBitCount = 8;
    out->bmiHeader.biCompression = BI_RGB;
    hic = ICOpen(ICTYPE_VIDEO, mmioFOURCC('c','v','i','d'), ICMODE_DECOMPRESS);
    ok(!!hic, "Failed to open codec.\n");
    if (!hic) return;
    ret = ICDecompressGetPalette(hic, &in, out);
    ok(ret == ICERR_OK, "GetPalette got %Id.\n", (ptrdiff_t)ret);
    ok(out->bmiHeader.biClrUsed == 256, "Got %lu colours.\n", out->bmiHeader.biClrUsed);
    ok(out->bmiHeader.biClrImportant == 0, "Got %lu important colours.\n", out->bmiHeader.biClrImportant);
    ok(out->bmiHeader.biBitCount == 8, "Got bit count %u.\n", out->bmiHeader.biBitCount);
    for (i = 0; i < ARRAY_SIZE(colours); ++i)
    {
        const RGBQUAD *c = &out->bmiColors[colours[i].index];

        ok(c->rgbRed == colours[i].red && c->rgbGreen == colours[i].green && c->rgbBlue == colours[i].blue,
                "Colour %u is %02x%02x%02x.\n", colours[i].index, c->rgbRed, c->rgbGreen, c->rgbBlue);
    }
    ICClose(hic);
}

static void test_decompress_rgb8(void)
{
    test_decompress_rgb24();
    test_decompress_rgb8_frame(cvid_gray_frame, sizeof(cvid_gray_frame), 8, 4, &cvid_gray_rgb8[0][0], FALSE);
    test_decompress_rgb8_frame(cvid_gray_frame, sizeof(cvid_gray_frame), 8, 4, &cvid_gray_rgb8[0][0], TRUE);
    test_decompress_rgb8_frame(cvid_gray_frame, sizeof(cvid_gray_frame), 8, -4, &cvid_gray_rgb8[0][0], FALSE);
    test_decompress_rgb8_frame(cvid_colour_frame, sizeof(cvid_colour_frame), 8, 8, &cvid_colour_rgb8[0][0], FALSE);
    test_decompress_rgb8_frame(cvid_colour_frame, sizeof(cvid_colour_frame), 8, -8, &cvid_colour_rgb8[0][0], FALSE);
    test_decompress_get_palette();
}
#endif

START_TEST(iccvid)
{
    BITMAPINFOHEADER in = {.biSize = sizeof(BITMAPINFOHEADER), .biCompression = mmioFOURCC('c','v','i','d')};
    HIC hic = ICLocate(ICTYPE_VIDEO, mmioFOURCC('C','v','I','d'), &in, NULL, ICMODE_DECOMPRESS);
    if (!hic)
    {
        /* Cinepak codecs are simply nonfunctional on Windows 10. */
        todo_wine win_skip("Failed to open codec.\n");
        return;
    }
    ICClose(hic);

    test_formats();
#ifdef __REACTOS__
    test_decompress_rgb8();
#endif
}
