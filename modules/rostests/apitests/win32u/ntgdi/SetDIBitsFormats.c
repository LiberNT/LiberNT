/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Draw device independent bitmaps of every number of bits per pixel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../win32nt.h"

#define SIDE 64

static BYTE *Memory;
static SYSTEM_INFO System;

static int
Draw(HDC Dc, WORD BitCount, ULONG SizeImage, PVOID Bits, ULONG Size)
{
    struct
    {
        BITMAPINFOHEADER Header;
        RGBQUAD Colors[256];
    } Info;

    memset(&Info, 0x40, sizeof(Info));
    ZeroMemory(&Info.Header, sizeof(Info.Header));
    Info.Header.biSize = sizeof(Info.Header);
    Info.Header.biWidth = SIDE;
    Info.Header.biHeight = SIDE;
    Info.Header.biPlanes = 1;
    Info.Header.biBitCount = BitCount;
    Info.Header.biSizeImage = SizeImage;
    PatBlt(Dc, 0, 0, SIDE, SIDE, BLACKNESS);
    SetLastError(0xdeadbeef);
    return NtGdiSetDIBitsToDeviceInternal(Dc, 0, 0, SIDE, SIDE, 0, 0, 0, SIDE, Bits, (PBITMAPINFO)&Info, DIB_RGB_COLORS, Size,
                                          sizeof(Info.Header) + (BitCount <= 8 ? sizeof(RGBQUAD) << BitCount : 0), FALSE, NULL);
}

START_TEST(SetDIBitsFormats)
{
    static const WORD BitCounts[] = { 1, 2, 3, 4, 5, 8, 9, 15, 16, 17, 24, 25, 31, 32, 33 };
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateBitmap(SIDE, SIDE, 1, 32, NULL);
    HGDIOBJ Old = SelectObject(Dc, Bitmap);
    ULONG Size, Usable = 0x10000;
    COLORREF Color;
    BOOL Good;
    int Ret;
    UINT i, Pass;

    GetSystemInfo(&System);
    Memory = VirtualAlloc(NULL, 2 * Usable, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok(Memory != NULL, "no memory\n");
    memset(Memory, 0xFF, 2 * Usable);

    for (Pass = 0; Pass < 2; Pass++)
    {
        if (Pass == 1)
            VirtualFree(Memory + Usable, Usable, MEM_DECOMMIT);
        for (i = 0; i < _countof(BitCounts); i++)
        {
            Size = (SIDE * BitCounts[i] + 31) / 32 * 4 * SIDE;
            Good = BitCounts[i] == 1 || BitCounts[i] == 4 || BitCounts[i] == 8 || BitCounts[i] == 16 || BitCounts[i] == 24 || BitCounts[i] == 32;
            Ret = Draw(Dc, BitCounts[i], 0, Pass ? Memory + Usable - Size : Memory, Size);
            ok(Ret == (Good ? SIDE : 0), "pass %u, %u bpp: returned %d\n", Pass, BitCounts[i], Ret);
            ok(GetLastError() == 0xdeadbeef, "pass %u, %u bpp: error %lu\n", Pass, BitCounts[i], GetLastError());
            Color = GetPixel(Dc, SIDE - 1, 0);
            ok((Color != 0) == Good, "pass %u, %u bpp: color %lx\n", Pass, BitCounts[i], Color);
        }
    }

    Size = SIDE * 4 * SIDE;
    ok(Draw(Dc, 32, 4, Memory, Size) == SIDE, "a small image size: failed\n");
    ok(Draw(Dc, 32, Size * 2, Memory, Size) == SIDE, "a large image size: failed\n");
    ok(Draw(Dc, 32, 0, Memory, Size - 1) == 0, "too few bytes: drawn\n");

    VirtualFree(Memory, 0, MEM_RELEASE);
    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
}
