/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Create DIB sections of every number of planes and bits per pixel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../win32nt.h"

#ifndef CBM_CREATDIB
#define CBM_CREATDIB 2
#endif

typedef struct _INFO
{
    BITMAPINFOHEADER Header;
    RGBQUAD Colors[256];
} INFO;

static BOOL
IsGood(WORD BitCount)
{
    return BitCount == 1 || BitCount == 4 || BitCount == 8 || BitCount == 16 || BitCount == 24 || BitCount == 32;
}

static void
CheckBitmap(PCSTR What, WORD Planes, WORD BitCount, HBITMAP Bitmap)
{
    BITMAP Object = { 0 };

    ok(GetObjectW(Bitmap, sizeof(Object), &Object) == sizeof(Object), "%s %u*%u: no object\n", What, Planes, BitCount);
    ok(Object.bmBitsPixel == BitCount, "%s %u*%u: %u bpp\n", What, Planes, BitCount, Object.bmBitsPixel);
    ok(Object.bmPlanes == 1, "%s %u*%u: %u planes\n", What, Planes, BitCount, Object.bmPlanes);
    ok(Object.bmWidthBytes == (32 * BitCount + 31) / 32 * 4, "%s %u*%u: rows of %ld bytes\n", What, Planes, BitCount, Object.bmWidthBytes);
}

static const WORD Planes[] = { 0, 1, 2, 3, 4, 32 };
static const WORD BitCounts[] = { 0, 1, 2, 3, 4, 5, 8, 9, 15, 16, 17, 24, 25, 31, 32, 33, 64 };

static void
CheckCreateBitmap(HDC Dc)
{
    HBITMAP Bitmap;
    UINT i, j, Size;
    INFO Info;

    ZeroMemory(&Info, sizeof(Info));
    Info.Header.biSize = sizeof(Info.Header);
    Info.Header.biWidth = 32;
    Info.Header.biHeight = 4;

    for (i = 0; i < _countof(Planes); i++)
    {
        for (j = 0; j < _countof(BitCounts); j++)
        {
            Info.Header.biPlanes = Planes[i];
            Info.Header.biBitCount = BitCounts[j];
            Size = sizeof(Info.Header) + (BitCounts[j] <= 8 ? sizeof(RGBQUAD) << BitCounts[j] : 0);
            Bitmap = NtGdiCreateDIBitmapInternal(Dc, 32, 4, CBM_CREATDIB, NULL, (PBITMAPINFO)&Info, DIB_RGB_COLORS, Size, 0, 0, NULL);
            ok((Bitmap != NULL) == IsGood(BitCounts[j]), "%u*%u: bitmap %p\n", Planes[i], BitCounts[j], Bitmap);
            if (Bitmap && IsGood(BitCounts[j]))
                CheckBitmap("bitmap", Planes[i], BitCounts[j], Bitmap);
            if (Bitmap)
                DeleteObject(Bitmap);
        }
    }
}

START_TEST(DibSectionFormats)
{
    HBITMAP Bitmap, Selected, Old;
    HDC Dc = CreateCompatibleDC(NULL);
    static BYTE Memory[1024];
    UINT i, j, Size;
    INFO Info;
    PVOID Bits;
    BOOL Good;

    ZeroMemory(&Info, sizeof(Info));
    Info.Header.biSize = sizeof(Info.Header);
    Info.Header.biWidth = 32;
    Info.Header.biHeight = 4;

    for (i = 0; i < _countof(Planes); i++)
    {
        for (j = 0; j < _countof(BitCounts); j++)
        {
            Info.Header.biPlanes = Planes[i];
            Info.Header.biBitCount = BitCounts[j];
            Size = sizeof(Info.Header) + (BitCounts[j] <= 8 ? sizeof(RGBQUAD) << BitCounts[j] : 0);
            Good = Planes[i] == 1 && IsGood(BitCounts[j]);
            SetLastError(0xdeadbeef);
            Bitmap = NtGdiCreateDIBSection(Dc, NULL, 0, (PBITMAPINFO)&Info, DIB_RGB_COLORS, Size, 0, 0, &Bits);
            ok((Bitmap != NULL) == Good, "%u*%u: bitmap %p\n", Planes[i], BitCounts[j], Bitmap);
            ok(GetLastError() == (Planes[i] > 1 && IsGood(BitCounts[j]) ? ERROR_INVALID_PARAMETER : 0xdeadbeef),
               "%u*%u: error %lu\n", Planes[i], BitCounts[j], GetLastError());
            if (Bitmap && Good)
                CheckBitmap("section", Planes[i], BitCounts[j], Bitmap);
            if (Bitmap)
                DeleteObject(Bitmap);
        }
    }

    Info.Header.biPlanes = 1;
    Info.Header.biBitCount = 32;
    Selected = CreateDIBSection(Dc, (PBITMAPINFO)&Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    ok(Selected != NULL, "no bitmap, error %lu\n", GetLastError());
    for (j = 0; j < _countof(BitCounts); j++)
    {
        Info.Header.biBitCount = BitCounts[j];
        Info.Header.biSizeImage = 0;
        i = GetDIBits(Dc, Selected, 0, 4, Memory, (PBITMAPINFO)&Info, DIB_RGB_COLORS);
        ok((i != 0) == IsGood(BitCounts[j]), "%u bpp: got %u rows\n", BitCounts[j], i);
    }
    CheckCreateBitmap(Dc);
    Old = SelectObject(Dc, Selected);
    CheckCreateBitmap(Dc);
    SelectObject(Dc, Old);
    DeleteObject(Selected);
    DeleteDC(Dc);
}
