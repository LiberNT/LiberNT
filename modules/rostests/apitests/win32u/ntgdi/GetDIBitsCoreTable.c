/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Get the color table of a bitmap with a core header
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../win32nt.h"

START_TEST(GetDIBitsCoreTable)
{
    static const WORD BitCounts[] = { 8, 4, 1 };
    struct
    {
        BITMAPCOREHEADER Header;
        WORD Table[600];
    } Info;
    HBITMAP Bitmap = CreateBitmap(4, 4, 1, 1, NULL);
    HDC Dc = GetDC(NULL);
    UINT i, j, Colors;
    int Ret;

    for (i = 0; i < _countof(BitCounts); i++)
    {
        Colors = 1 << BitCounts[i];
        memset(&Info, 0xA5, sizeof(Info));
        Info.Header.bcSize = sizeof(Info.Header);
        Info.Header.bcWidth = 4;
        Info.Header.bcHeight = 4;
        Info.Header.bcPlanes = 1;
        Info.Header.bcBitCount = BitCounts[i];
        SetLastError(0xdeadbeef);
        Ret = NtGdiGetDIBitsInternal(Dc, Bitmap, 0, 0, NULL, (PBITMAPINFO)&Info, DIB_PAL_COLORS, 0,
                                     sizeof(Info.Header) + Colors * sizeof(WORD));
        ok(Ret == 1, "%u bpp: returned %d\n", BitCounts[i], Ret);
        ok(GetLastError() == 0xdeadbeef, "%u bpp: error %lu\n", BitCounts[i], GetLastError());
        for (j = 0; j < Colors && Info.Table[j] == j; j++);
        ok(j == Colors, "%u bpp: index %u is %x\n", BitCounts[i], j, Info.Table[j]);
        ok(Info.Table[Colors] == 0xA5A5, "%u bpp: %x after the table\n", BitCounts[i], Info.Table[Colors]);
    }
    ReleaseDC(NULL, Dc);
    DeleteObject(Bitmap);
}
