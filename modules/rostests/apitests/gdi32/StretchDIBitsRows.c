/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the row order, scaling and color tables of StretchDIBits into a DIB section
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static
HDC
CreateTarget(
    HBITMAP *Bitmap,
    DWORD **Pixels)
{
    BITMAPINFO Info;
    HDC Dc = CreateCompatibleDC(NULL);

    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Info.bmiHeader.biWidth = 4;
    Info.bmiHeader.biHeight = -4;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    *Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)Pixels, NULL, 0);
    ok(*Bitmap != NULL, "the target section failed, error %lu\n", GetLastError());
    SelectObject(Dc, *Bitmap);
    memset(*Pixels, 0, 16 * sizeof(DWORD));
    return Dc;
}

static
void
TestBottomUpCopy(void)
{
    static const DWORD Source[4] = {0x000000AA, 0x000000BB, 0x00CC0000, 0x00DD0000};
    BITMAPINFO Info;
    HBITMAP Bitmap;
    DWORD *Pixels;
    HDC Dc = CreateTarget(&Bitmap, &Pixels);
    int Lines;

    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Info.bmiHeader.biWidth = 2;
    Info.bmiHeader.biHeight = 2;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Lines = StretchDIBits(Dc, 1, 1, 2, 2, 0, 0, 2, 2, Source, &Info, DIB_RGB_COLORS, SRCCOPY);
    ok(Lines == 2, "StretchDIBits returned %d, error %lu\n", Lines, GetLastError());
    GdiFlush();
    ok(Pixels[5] == 0x00CC0000 && Pixels[6] == 0x00DD0000, "the top row is %08lx %08lx\n", Pixels[5], Pixels[6]);
    ok(Pixels[9] == 0x000000AA && Pixels[10] == 0x000000BB, "the bottom row is %08lx %08lx\n", Pixels[9], Pixels[10]);
    ok(Pixels[0] == 0 && Pixels[15] == 0, "pixels outside the target changed: %08lx %08lx\n", Pixels[0], Pixels[15]);

    memset(Pixels, 0, 16 * sizeof(DWORD));
    Lines = StretchDIBits(Dc, 0, 0, 4, 4, 0, 0, 2, 2, Source, &Info, DIB_RGB_COLORS, SRCCOPY);
    ok(Lines == 2, "a stretched copy returned %d\n", Lines);
    GdiFlush();
    ok(Pixels[0] == 0x00CC0000 && Pixels[3] == 0x00DD0000, "the stretched top row is %08lx %08lx\n", Pixels[0],
       Pixels[3]);
    ok(Pixels[12] == 0x000000AA && Pixels[15] == 0x000000BB, "the stretched bottom row is %08lx %08lx\n", Pixels[12],
       Pixels[15]);

    ok(StretchDIBits(Dc, 0, 0, 2, 2, 0, 0, 2, 2, NULL, &Info, DIB_RGB_COLORS, SRCCOPY) == 0,
       "a copy without bits succeeded\n");
    DeleteDC(Dc);
    DeleteObject(Bitmap);
}

static
void
TestColorTable(void)
{
    struct
    {
        BITMAPINFOHEADER Header;
        RGBQUAD Colors[2];
    } Info;
    static const BYTE Rows[8] = {0x40, 0, 0, 0, 0x80, 0, 0, 0};
    HBITMAP Bitmap;
    DWORD *Pixels;
    HDC Dc = CreateTarget(&Bitmap, &Pixels);
    int Lines;

    ZeroMemory(&Info, sizeof(Info));
    Info.Header.biSize = sizeof(BITMAPINFOHEADER);
    Info.Header.biWidth = 2;
    Info.Header.biHeight = -2;
    Info.Header.biPlanes = 1;
    Info.Header.biBitCount = 1;
    Info.Header.biCompression = BI_RGB;
    Info.Colors[0].rgbRed = 0xFF;
    Info.Colors[1].rgbBlue = 0xFF;
    Lines = StretchDIBits(Dc, 0, 0, 2, 2, 0, 0, 2, 2, Rows, (BITMAPINFO *)&Info, DIB_RGB_COLORS, SRCCOPY);
    ok(Lines == 2, "a monochrome copy returned %d\n", Lines);
    GdiFlush();
    ok(Pixels[0] == 0x00FF0000 && Pixels[1] == 0x000000FF, "the first row is %08lx %08lx\n", Pixels[0], Pixels[1]);
    ok(Pixels[4] == 0x000000FF && Pixels[5] == 0x00FF0000, "the second row is %08lx %08lx\n", Pixels[4], Pixels[5]);
    DeleteDC(Dc);
    DeleteObject(Bitmap);
}

START_TEST(StretchDIBitsRows)
{
    TestBottomUpCopy();
    TestColorTable();
}
