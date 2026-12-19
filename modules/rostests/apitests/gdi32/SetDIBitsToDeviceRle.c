/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests SetDIBitsToDevice with RLE4 and RLE8 bits
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define UNTOUCHED 0xAAAAAAAAUL

typedef struct
{
    BITMAPINFOHEADER Header;
    RGBQUAD Colors[256];
} RLE_INFO;

/* 3 x 0x11, absolute 0x21 0x22 0x23, end of line, delta (2, 1), 2 x 0x40, end of bitmap */
static const BYTE g_Rle8[] = { 0x03, 0x11, 0x00, 0x03, 0x21, 0x22, 0x23, 0x00, 0x00, 0x00,
                               0x00, 0x02, 0x02, 0x01, 0x02, 0x40, 0x00, 0x01 };
/* 5 x (1, 2), absolute 3 4 5, end of bitmap */
static const BYTE g_Rle4[] = { 0x05, 0x12, 0x00, 0x03, 0x34, 0x50, 0x00, 0x01 };

static DWORD *g_Pixels;

static void Fill(DWORD *Pixels, DWORD Value)
{
    UINT i;

    for (i = 0; i < 64; i++)
        Pixels[i] = Value;
}

static DWORD Gray(BYTE Index)
{
    return ((DWORD)Index << 16) | ((DWORD)Index << 8) | Index;
}

static void SetRle8Row0(DWORD *Pixels, UINT Row, INT Shift)
{
    static const BYTE Row0[6] = { 0x11, 0x11, 0x11, 0x21, 0x22, 0x23 };
    INT x;

    for (x = 0; x < 6; x++)
    {
        if (x + Shift >= 0 && x + Shift < 8)
            Pixels[Row * 8 + x + Shift] = Gray(Row0[x]);
    }
}

static void SetRle8Row2(DWORD *Pixels, UINT Row, INT Shift)
{
    INT x;

    for (x = 2; x < 4; x++)
    {
        if (x + Shift >= 0 && x + Shift < 8)
            Pixels[Row * 8 + x + Shift] = Gray(0x40);
    }
}

static void Expect(const DWORD *Wanted, const char *Case)
{
    UINT i;

    for (i = 0; i < 64; i++)
    {
        if (g_Pixels[i] != Wanted[i])
            break;
    }
    ok(i == 64, "%s: pixel %u is 0x%08lx, expected 0x%08lx\n", Case, i, i < 64 ? g_Pixels[i] : 0, i < 64 ? Wanted[i] : 0);
}

static INT Draw(HDC Dc, RLE_INFO *Info, INT x, INT y, DWORD cx, DWORD cy, INT xSrc, INT ySrc, UINT Start, UINT Lines, const BYTE *Bits)
{
    Fill(g_Pixels, UNTOUCHED);
    return SetDIBitsToDevice(Dc, x, y, cx, cy, xSrc, ySrc, Start, Lines, Bits, (BITMAPINFO *)Info, DIB_RGB_COLORS);
}

static void InitRle8(RLE_INFO *Info)
{
    UINT i;

    Info->Header.biSize = sizeof(Info->Header);
    Info->Header.biWidth = 8;
    Info->Header.biHeight = 8;
    Info->Header.biPlanes = 1;
    Info->Header.biBitCount = 8;
    Info->Header.biCompression = BI_RLE8;
    Info->Header.biSizeImage = sizeof(g_Rle8);
    Info->Header.biClrUsed = 0;
    for (i = 0; i < 256; i++)
    {
        Info->Colors[i].rgbRed = (BYTE)i;
        Info->Colors[i].rgbGreen = (BYTE)i;
        Info->Colors[i].rgbBlue = (BYTE)i;
        Info->Colors[i].rgbReserved = 0;
    }
}

START_TEST(SetDIBitsToDeviceRle)
{
    static RLE_INFO Info;
    DWORD Base[64], Wanted[64];
    BITMAPINFO Target = { { sizeof(BITMAPINFOHEADER), 8, 8, 1, 32, BI_RGB } };
    HBITMAP Bitmap;
    HDC Dc;
    UINT i;

    Dc = CreateCompatibleDC(NULL);
    ok(Dc != NULL, "CreateCompatibleDC failed\n");
    Bitmap = CreateDIBSection(NULL, &Target, DIB_RGB_COLORS, (void **)&g_Pixels, NULL, 0);
    ok(Bitmap != NULL, "CreateDIBSection failed\n");
    if (Dc == NULL || Bitmap == NULL)
        return;
    SelectObject(Dc, Bitmap);

    Fill(Base, UNTOUCHED);
    SetRle8Row0(Base, 0, 0);
    SetRle8Row2(Base, 2, 0);

    InitRle8(&Info);
    ok_int(Draw(Dc, &Info, 0, 0, 8, 8, 0, 0, 0, 8, g_Rle8), 8);
    Expect(Base, "rle8");

    ok_int(Draw(Dc, &Info, 0, 0, 8, 8, 0, 0, 1, 8, g_Rle8), 8);
    Expect(Base, "rle8 start 1");
    ok_int(Draw(Dc, &Info, 0, 0, 8, 8, 0, 0, 1, 1, g_Rle8), 8);
    Expect(Base, "rle8 start 1 lines 1");
    ok_int(Draw(Dc, &Info, 0, 0, 8, 8, 0, 0, 1, 0, g_Rle8), 0);
    Fill(Wanted, UNTOUCHED);
    Expect(Wanted, "rle8 lines 0");

    Info.Header.biWidth = 2;
    ok_int(Draw(Dc, &Info, 0, 0, 8, 8, 0, 0, 0, 8, g_Rle8), 8);
    Fill(Wanted, UNTOUCHED);
    Wanted[0] = Wanted[1] = Gray(0x11);
    Expect(Wanted, "rle8 width 2");
    Info.Header.biWidth = 8;

    Info.Header.biHeight = 2;
    ok_int(Draw(Dc, &Info, 0, 0, 8, 8, 0, 0, 0, 8, g_Rle8), 2);
    Fill(Wanted, UNTOUCHED);
    SetRle8Row0(Wanted, 0, 0);
    Expect(Wanted, "rle8 height 2");

    Info.Header.biHeight = 9;
    ok_int(Draw(Dc, &Info, 0, 0, 8, 8, 0, 0, 0, 8, g_Rle8), 9);
    Expect(Base, "rle8 height 9");

    Info.Header.biHeight = -8;
    ok_int(Draw(Dc, &Info, 0, 0, 8, 8, 0, 0, 0, 8, g_Rle8), 0);
    Fill(Wanted, UNTOUCHED);
    Expect(Wanted, "rle8 top-down");
    Info.Header.biHeight = 8;

    ok_int(Draw(Dc, &Info, 0, -2, 8, 8, 0, 0, 0, 8, g_Rle8), 8);
    Fill(Wanted, UNTOUCHED);
    SetRle8Row0(Wanted, 2, 0);
    SetRle8Row2(Wanted, 4, 0);
    Expect(Wanted, "rle8 y -2");

    ok_int(Draw(Dc, &Info, 0, 0, 4, 8, 2, 0, 0, 8, g_Rle8), 8);
    Fill(Wanted, UNTOUCHED);
    SetRle8Row0(Wanted, 0, -2);
    SetRle8Row2(Wanted, 2, -2);
    Expect(Wanted, "rle8 xSrc 2 cx 4");

    ok_int(Draw(Dc, &Info, 0, 0, 8, 2, 0, 1, 0, 8, g_Rle8), 8);
    Fill(Wanted, UNTOUCHED);
    SetRle8Row2(Wanted, 7, 0);
    Expect(Wanted, "rle8 ySrc 1 cy 2");

    Info.Header.biSizeImage = 0;
    ok_int(Draw(Dc, &Info, 0, 0, 8, 8, 0, 0, 0, 8, g_Rle8), 8);
    Fill(Wanted, UNTOUCHED);
    Expect(Wanted, "rle8 size 0");

    Info.Header.biBitCount = 4;
    Info.Header.biCompression = BI_RLE4;
    Info.Header.biSizeImage = sizeof(g_Rle4);
    for (i = 0; i < 16; i++)
    {
        Info.Colors[i].rgbRed = (BYTE)(i * 0x11);
        Info.Colors[i].rgbGreen = (BYTE)(i * 0x11);
        Info.Colors[i].rgbBlue = (BYTE)(i * 0x11);
    }
    ok_int(Draw(Dc, &Info, 0, 0, 8, 8, 0, 0, 0, 8, g_Rle4), 8);
    Fill(Wanted, UNTOUCHED);
    Wanted[0] = Wanted[2] = Wanted[4] = Gray(0x11);
    Wanted[1] = Wanted[3] = Gray(0x22);
    Wanted[5] = Gray(0x33);
    Wanted[6] = Gray(0x44);
    Wanted[7] = Gray(0x55);
    Expect(Wanted, "rle4");

    DeleteDC(Dc);
    DeleteObject(Bitmap);
}
