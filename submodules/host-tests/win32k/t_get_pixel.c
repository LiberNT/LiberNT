/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A pixel of a bitmap in memory is read where it is, and only one a driver keeps is copied out first
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/gdi/blt.c"
#include <hostrt.h>
#include <stdlib.h>
#include <string.h>

#define FAKE_DC ((HDC)(ULONG_PTR)0x00010040)

static W32K_DC Dc;
static W32K_RGN ClipRegion;
static W32K_SURFACE Source;
static W32K_PALETTE Palette;
static ULONG Entries[256];
static ULONG Bits[4];
static ULONG Created, Blits, Begun, Ended, Locked, Captures;
static BOOLEAN PixelHidden;

PVOID NTAPI W32kCreateGdiObject(W32K_GDI_TYPE Type, SIZE_T Size, ULONG Flags, PHANDLE Handle)
{
    (VOID)Type;
    (VOID)Size;
    (VOID)Flags;
    Created++;
    *Handle = NULL;
    return NULL;
}

PVOID NTAPI W32kReferenceGdiHandle(HANDLE Handle, W32K_GDI_TYPE Type)
{
    (VOID)Handle;
    (VOID)Type;
    return NULL;
}

VOID W32kBeginWindowCapture(PW32K_CAPTURE Capture, HDC Handle, const POINT *Pixel)
{
    HOST_CHECK(Handle == FAKE_DC);
    HOST_CHECK(Pixel != NULL);
    memset(Capture, 0, sizeof(*Capture));
    Captures++;
}

VOID W32kEndCapture(PW32K_CAPTURE Capture) { (VOID)Capture; Captures--; }
BOOLEAN W32kIsPictureOf(const W32K_CAPTURE *Capture, const SURFOBJ *Surface) { (VOID)Capture; (VOID)Surface; return FALSE; }
PW32K_DC W32kLockDcQuiet(HDC Handle) { HOST_CHECK(Handle == FAKE_DC); Locked++; return &Dc; }
VOID W32kUnlockDc(PW32K_DC Unlocked) { HOST_CHECK(Unlocked == &Dc); Locked--; }
const W32K_RGN *W32kDcClipRegion(PW32K_DC Clipped) { HOST_CHECK(Clipped == &Dc); return &ClipRegion; }

BOOLEAN NTAPI W32kRgnPtIn(const W32K_RGN *Region, LONG X, LONG Y)
{
    (VOID)X;
    (VOID)Y;
    return Region == &ClipRegion || PixelHidden;
}

BOOLEAN W32kDrawBegin(PW32K_DC Drawn, PW32K_DRAW Draw, const RECTL *Bounds)
{
    (VOID)Bounds;
    memset(Draw, 0, sizeof(*Draw));
    Draw->Dc = Drawn;
    Draw->Surface = &Source.SurfObj;
    Draw->Palette = &Palette;
    Draw->Active = TRUE;
    Begun++;
    return TRUE;
}

VOID W32kDrawEnd(PW32K_DRAW Draw) { HOST_CHECK(Draw->Active); Draw->Active = FALSE; Ended++; }
VOID W32kDrawLogicalToSurface(PW32K_DRAW Draw, PPOINT Points, ULONG Count) { (VOID)Draw; (VOID)Points; HOST_CHECK(Count == 1); }

BOOL NTAPI W32kEngSurfaceBitBlt(SURFOBJ *Target, SURFOBJ *From, SURFOBJ *Mask, CLIPOBJ *Clip, XLATEOBJ *Xlate, RECTL *Rect,
                                POINTL *Point, POINTL *MaskPoint, BRUSHOBJ *Brush, POINTL *Origin, ROP4 Rop4)
{
    (VOID)Target; (VOID)From; (VOID)Mask; (VOID)Clip; (VOID)Xlate; (VOID)Rect;
    (VOID)Point; (VOID)MaskPoint; (VOID)Brush; (VOID)Origin; (VOID)Rop4;
    Blits++;
    return FALSE;
}

static VOID Prepare(ULONG Format, FLONG Mode)
{
    memset(&Source, 0, sizeof(Source));
    memset(&Palette, 0, sizeof(Palette));
    Source.SurfObj.iType = STYPE_BITMAP;
    Source.SurfObj.iBitmapFormat = Format;
    Source.SurfObj.sizlBitmap.cx = 4;
    Source.SurfObj.sizlBitmap.cy = 1;
    Source.SurfObj.pvBits = Bits;
    Source.SurfObj.pvScan0 = Bits;
    Source.SurfObj.cjBits = sizeof(Bits);
    Source.SurfObj.lDelta = sizeof(Bits);
    Palette.Mode = Mode;
    Palette.Entries = Entries;
    Palette.Count = Mode == PAL_INDEXED ? 256 : 0;
    Palette.Red = 0xF800;
    Palette.Green = 0x07E0;
    Palette.Blue = 0x001F;
}

static VOID Check(LONG X, COLORREF Expected)
{
    COLORREF Color;

    Created = Blits = 0;
    Color = NtGdiGetPixel(FAKE_DC, X, 0);
    if (Color != Expected)
        printf("format %u pixel %d: %08x, expected %08x\n", (unsigned)Source.SurfObj.iBitmapFormat, (int)X,
               (unsigned)Color, (unsigned)Expected);
    HOST_CHECK(Color == Expected);
    HOST_CHECK(Created == 0);
    HOST_CHECK(Blits == 0);
    HOST_CHECK(Begun == Ended);
    HOST_CHECK(Locked == 0);
    HOST_CHECK(Captures == 0);
}

int main(void)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Entries); Index++)
        Entries[Index] = 0x05000000 | RGB(Index, 255 - Index, Index / 2);

    Prepare(BMF_1BPP, PAL_INDEXED);
    Bits[0] = 0x00000040;
    Check(0, Entries[0] & 0x00FFFFFF);
    Check(1, Entries[1] & 0x00FFFFFF);

    Prepare(BMF_4BPP, PAL_INDEXED);
    Bits[0] = 0x0000009C;
    Check(0, Entries[9] & 0x00FFFFFF);
    Check(1, Entries[12] & 0x00FFFFFF);

    Prepare(BMF_8BPP, PAL_INDEXED);
    Bits[0] = 0x0000C801;
    Check(0, Entries[1] & 0x00FFFFFF);
    Check(1, Entries[200] & 0x00FFFFFF);
    Palette.Count = 2;
    Check(1, 0);

    Prepare(BMF_16BPP, PAL_BITFIELDS);
    Bits[0] = 0x07E0F800;
    Check(0, RGB(255, 0, 0));
    Check(1, RGB(0, 255, 0));

    Prepare(BMF_24BPP, PAL_BGR);
    Bits[0] = 0x44332211;
    Bits[1] = 0x00006655;
    Check(0, RGB(0x33, 0x22, 0x11));
    Check(1, RGB(0x66, 0x55, 0x44));

    Prepare(BMF_32BPP, PAL_BGR);
    Bits[1] = 0xFF123456;
    Check(1, RGB(0x12, 0x34, 0x56));
    Palette.Mode = PAL_RGB;
    Check(1, 0x00123456);

    Check(-1, CLR_INVALID);
    Check(4, CLR_INVALID);
    PixelHidden = TRUE;
    Check(1, RGB(0, 0, 0));
    PixelHidden = FALSE;

    /* What a driver keeps, or draws itself, is not read behind its back */
    Prepare(BMF_32BPP, PAL_BGR);
    Source.SurfObj.pvScan0 = NULL;
    Created = 0;
    HOST_CHECK(NtGdiGetPixel(FAKE_DC, 1, 0) == CLR_INVALID);
    HOST_CHECK(Created != 0);
    Prepare(BMF_32BPP, PAL_BGR);
    Source.Hooks = HOOK_BITBLT;
    Source.Pdev = (PW32K_PDEV)&Dc;
    Created = 0;
    HOST_CHECK(NtGdiGetPixel(FAKE_DC, 1, 0) == CLR_INVALID);
    HOST_CHECK(Created != 0);
    HOST_CHECK(Begun == Ended);
    HOST_CHECK(Locked == 0);
    HOST_CHECK(Captures == 0);
    return HOST_CHECK_DONE();
}
