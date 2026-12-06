/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests StretchDIBits of RLE8 bits into a 1 bpp destination
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static void Test_Rle8IntoMonochrome(HDC hdc, BYTE *pjBits, BYTE jFill, DWORD dwRop, const char *pszRow0, const char *pszRow1)
{
    static const BYTE ajRle[] = { 3, 2, 2, 0, 3, 5, 0, 4, 0, 2, 4, 6, 0, 0, 1, 0, 0, 1 };
    struct
    {
        BITMAPINFOHEADER bmiHeader;
        RGBQUAD bmiColors[256];
    } bmiSource;
    char szRow[17];
    int i, y, ret;

    ZeroMemory(&bmiSource, sizeof(bmiSource));
    bmiSource.bmiHeader.biSize = sizeof(bmiSource.bmiHeader);
    bmiSource.bmiHeader.biWidth = 16;
    bmiSource.bmiHeader.biHeight = 2;
    bmiSource.bmiHeader.biPlanes = 1;
    bmiSource.bmiHeader.biBitCount = 8;
    bmiSource.bmiHeader.biCompression = BI_RLE8;
    bmiSource.bmiHeader.biSizeImage = sizeof(ajRle);
    for (i = 0; i < 256; i++)
        bmiSource.bmiColors[i].rgbRed = 0xff;

    memset(pjBits, jFill, 4 * 2);
    ret = StretchDIBits(hdc, 0, 0, 16, 2, 0, 0, 16, 2, ajRle, (BITMAPINFO *)&bmiSource, DIB_RGB_COLORS, dwRop);
    ok(ret == 2, "%08lx/%02x: StretchDIBits returned %d\n", dwRop, jFill, ret);
    GdiFlush();

    for (y = 0; y < 2; y++)
    {
        /* The destination is bottom-up: its last row is the top one */
        const BYTE *pjRow = pjBits + (1 - y) * 4;

        for (i = 0; i < 16; i++)
            szRow[i] = ((pjRow[i >> 3] >> (7 - (i & 7))) & 1) ? '1' : '0';
        szRow[16] = 0;
        ok(!strcmp(szRow, y ? pszRow1 : pszRow0), "%08lx/%02x: row %d is %s, expected %s\n",
           dwRop, jFill, y, szRow, y ? pszRow1 : pszRow0);
    }
}

START_TEST(StretchDIBitsRle)
{
    struct
    {
        BITMAPINFOHEADER bmiHeader;
        RGBQUAD bmiColors[2];
    } bmi;
    HBITMAP hbm, hbmOld;
    BYTE *pjBits;
    HDC hdc;

    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = 16;
    bmi.bmiHeader.biHeight = 2;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 1;
    bmi.bmiColors[0].rgbGreen = 0x01;
    bmi.bmiColors[0].rgbBlue = 0xff;
    bmi.bmiColors[1].rgbRed = 0xff;

    hdc = CreateCompatibleDC(NULL);
    hbm = CreateDIBSection(hdc, (BITMAPINFO *)&bmi, DIB_RGB_COLORS, (void **)&pjBits, NULL, 0);
    ok(hbm != NULL, "CreateDIBSection failed\n");
    hbmOld = SelectObject(hdc, hbm);

    /* Every source index maps to entry 1, yet only index 0 is translated: other indices keep their low bit */
    Test_Rle8IntoMonochrome(hdc, pjBits, 0x00, SRCCOPY, "1000000000000000", "0001111110000000");
    /* SRCCOPY leaves the pixels the RLE bits skip untouched */
    Test_Rle8IntoMonochrome(hdc, pjBits, 0xff, SRCCOPY, "1111111111111111", "0001111110001111");
    /* Other raster operations combine the skipped pixels as zero bits */
    Test_Rle8IntoMonochrome(hdc, pjBits, 0xff, SRCAND, "1000000000000000", "0001111110000000");

    SelectObject(hdc, hbmOld);
    DeleteObject(hbm);
    DeleteDC(hdc);
}
