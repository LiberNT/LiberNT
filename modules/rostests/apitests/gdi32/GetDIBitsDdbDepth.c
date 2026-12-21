/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which device-dependent bitmap depths GetDIBits reads through a display DC
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static
BOOL
DepthReadable(
    INT Depth,
    INT DisplayDepth)
{
    return Depth == 1 || Depth == 32 || (Depth == 8 && DisplayDepth == 8);
}

static
VOID
TestDepth(
    HDC Dc,
    INT Depth,
    INT DisplayDepth)
{
    UCHAR Buffer[sizeof(BITMAPINFOHEADER) + 256 * sizeof(RGBQUAD)];
    PBITMAPINFO Info = (PBITMAPINFO)Buffer;
    UCHAR Bits[64];
    HBITMAP Bitmap;
    INT Lines;
    INT Expected = DepthReadable(Depth, DisplayDepth) ? 1 : 0;

    Bitmap = CreateBitmap(1, 1, 1, Depth, NULL);
    ok(Bitmap != NULL, "depth %d: CreateBitmap failed %lu\n", Depth, GetLastError());
    if (Bitmap == NULL)
        return;

    ZeroMemory(Buffer, sizeof(Buffer));
    Info->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Lines = GetDIBits(Dc, Bitmap, 0, 0, NULL, Info, DIB_RGB_COLORS);
    ok(Lines == 1, "depth %d: the format query returned %d\n", Depth, Lines);

    Lines = GetDIBits(Dc, Bitmap, 0, 0, NULL, Info, DIB_RGB_COLORS);
    ok(Lines == Expected, "depth %d: the second query returned %d, expected %d\n", Depth, Lines, Expected);

    Lines = GetDIBits(Dc, Bitmap, 0, 1, NULL, Info, DIB_RGB_COLORS);
    ok((Lines != 0) == (Expected != 0), "depth %d: one line without bits returned %d\n", Depth, Lines);

    ZeroMemory(Buffer, sizeof(Buffer));
    Info->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Info->bmiHeader.biWidth = 1;
    Info->bmiHeader.biHeight = 1;
    Info->bmiHeader.biPlanes = 1;
    Info->bmiHeader.biBitCount = (WORD)Depth;
    Info->bmiHeader.biCompression = BI_RGB;
    Lines = GetDIBits(Dc, Bitmap, 0, 1, Bits, Info, DIB_RGB_COLORS);
    ok(Lines == Expected, "depth %d: reading the bits returned %d, expected %d\n", Depth, Lines, Expected);

    ZeroMemory(Buffer, sizeof(Buffer));
    Info->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Lines = GetDIBits(Dc, Bitmap, 0, 0, NULL, Info, DIB_RGB_COLORS);
    ok(Lines == 1, "depth %d: a new format query returned %d\n", Depth, Lines);

    DeleteObject(Bitmap);
}

START_TEST(GetDIBitsDdbDepth)
{
    static const INT Depths[] = { 1, 2, 4, 8, 15, 16, 24, 32 };
    HDC Screen;
    HDC Memory;
    INT DisplayDepth;
    ULONG Index;

    Screen = GetDC(NULL);
    ok(Screen != NULL, "GetDC failed\n");
    if (Screen == NULL)
        return;
    ok(GetDeviceCaps(Screen, TECHNOLOGY) == DT_RASDISPLAY, "TECHNOLOGY %d\n", GetDeviceCaps(Screen, TECHNOLOGY));
    DisplayDepth = GetDeviceCaps(Screen, BITSPIXEL);
    Memory = CreateCompatibleDC(Screen);
    ok(Memory != NULL, "CreateCompatibleDC failed %lu\n", GetLastError());

    for (Index = 0; Index < ARRAYSIZE(Depths); Index++)
    {
        TestDepth(Screen, Depths[Index], DisplayDepth);
        if (Memory != NULL)
            TestDepth(Memory, Depths[Index], DisplayDepth);
    }

    if (Memory != NULL)
        DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
}
