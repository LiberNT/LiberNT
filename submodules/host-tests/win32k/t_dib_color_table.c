/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A returned color table has as many entries as its bit count allows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/gdi/ntgdi/dibobj.c"
#include <hostrt.h>
#include <stdlib.h>

#define PALETTE_COLORS 1024

static DC Dc;
static PDEVOBJ Device;
static SURFACE Surface;
static TEXTOBJ Font;
static PPALETTE DcPalette;
PPALETTE appalSurfaceDefault[11];
UCHAR gajBitsPerFormat[11] = { 0, 1, 4, 8, 16, 24, 32, 4, 8, 0, 0 };

PGDIOBJ NTAPI GDIOBJ_LockObject(HGDIOBJ Handle, UCHAR Type)
{
    return (PGDIOBJ)&Dc;
}

PGDIOBJ NTAPI GDIOBJ_ShareLockObj(HGDIOBJ Handle, DWORD Type)
{
    return Type == GDI_OBJECT_TYPE_PALETTE ? (PGDIOBJ)DcPalette : (PGDIOBJ)&Surface;
}

VOID NTAPI GDIOBJ_vUnlockObject(POBJ Object)
{
}

VOID NTAPI GDIOBJ_vDereferenceObject(POBJ Object)
{
}

VOID APIENTRY EngSetLastError(ULONG Error)
{
}

static void Query(ULONG HeaderSize, WORD BitCount, UINT Usage)
{
    ULONG Colors = 1 << BitCount, Entry, i;
    ULONG TableSize = Colors * (Usage == DIB_PAL_COLORS ? sizeof(WORD) : HeaderSize == sizeof(BITMAPCOREHEADER) ? 3 : 4);
    BYTE *Info = calloc(1, sizeof(BITMAPV5HEADER) + 256 * sizeof(RGBQUAD));
    INT Result;

    if (HeaderSize == sizeof(BITMAPCOREHEADER))
    {
        BITMAPCOREHEADER *Core = (BITMAPCOREHEADER *)Info;

        Core->bcSize = HeaderSize;
        Core->bcWidth = Core->bcHeight = 4;
        Core->bcPlanes = 1;
        Core->bcBitCount = BitCount;
    }
    else
    {
        BITMAPINFOHEADER *Header = (BITMAPINFOHEADER *)Info;

        Header->biSize = HeaderSize;
        Header->biWidth = Header->biHeight = 4;
        Header->biPlanes = 1;
        Header->biBitCount = BitCount;
    }

    Surface.SurfObj.iBitmapFormat = BitCount == 1 ? BMF_1BPP : BitCount == 4 ? BMF_4BPP : BMF_8BPP;
    *(PPALETTE *)&Surface.ppal = appalSurfaceDefault[Surface.SurfObj.iBitmapFormat];
    Device.gdiinfo.cBitsPixel = BitCount;
    Result = GreGetDIBitsInternal((HDC)1, (HBITMAP)2, 0, 0, NULL, (BITMAPINFO *)Info, Usage, 0, HeaderSize + TableSize);
    HOST_CHECK_MSG(Result != 0, "header %u, %u bpp, usage %u: no result", HeaderSize, BitCount, Usage);

    for (i = 0; i < Colors; i++)
    {
        if (Usage == DIB_PAL_COLORS)
        {
            Entry = ((WORD *)(Info + HeaderSize))[i];
            HOST_CHECK_MSG(Entry == i, "header %u, %u bpp: index %u is %u", HeaderSize, BitCount, i, Entry);
        }
        else if (BitCount != 1)
        {
            Entry = Info[HeaderSize + i * TableSize / Colors + 2];
            HOST_CHECK_MSG(Entry == (BYTE)(i + 1), "header %u, %u bpp: color %u is %u", HeaderSize, BitCount, i, Entry);
        }
    }
    free(Info);
}

int main(void)
{
    static const WORD BitCounts[] = { 1, 4, 8 };
    static PALETTE Default;
    ULONG i;

    DcPalette = calloc(1, sizeof(PALETTE) + PALETTE_COLORS * sizeof(PALETTEENTRY));
    DcPalette->IndexedColors = (PALETTEENTRY *)(DcPalette + 1);
    DcPalette->NumColors = PALETTE_COLORS;
    for (i = 0; i < PALETTE_COLORS; i++)
        DcPalette->IndexedColors[i].peRed = (BYTE)(i + 1);
    for (i = 0; i < RTL_NUMBER_OF(appalSurfaceDefault); i++)
        appalSurfaceDefault[i] = &Default;
    Font.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_FONT_TYPE;
    Dc.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_DC_TYPE;
    Dc.dclevel.plfnt = (PVOID)&Font;
    Dc.ppdev = &Device;

    for (i = 0; i < RTL_NUMBER_OF(BitCounts); i++)
    {
        Query(sizeof(BITMAPINFOHEADER), BitCounts[i], DIB_RGB_COLORS);
        Query(sizeof(BITMAPCOREHEADER), BitCounts[i], DIB_RGB_COLORS);
        Query(sizeof(BITMAPCOREHEADER), BitCounts[i], DIB_PAL_COLORS);
        Query(sizeof(BITMAPINFOHEADER), BitCounts[i], DIB_PAL_COLORS);
    }
    return HOST_CHECK_DONE();
}
