/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The pointer the engine draws reaches the display at once and leaves the pixels drawn under it alone
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/gdi/draw.c"
#include <hostrt.h>
#include <stdlib.h>
#include <string.h>

enum { Width = 64, Height = 48, Side = 8, Desktop = 0x00224466, Arrow = 0x00FFFFFF, Window = 0x00101010 };

static W32K_DRIVER Driver;
static W32K_PDEV Pdev;
static W32K_SURFACE Screen;
static W32K_DC Dc;
static W32K_RGN Region;
static W32K_PALETTE Palette;
static RECT Clip;
static ULONG Bits[Width * Height];
/* What the monitor shows: it takes an area only when the device is told to */
static ULONG Shown[Width * Height];
static ULONG Flushes, Composed;
static LONG DeviceLocks;

static VOID Fill(PULONG Pixels, LONG Left, LONG Top, LONG Right, LONG Bottom, ULONG Color)
{
    LONG X, Y;

    for (Y = max(Top, 0); Y < min(Bottom, Height); Y++)
        for (X = max(Left, 0); X < min(Right, Width); X++)
            Pixels[Y * Width + X] = Color;
}

VOID NTAPI W32kEngFlushSurface(SURFOBJ *Surface, RECTL *Bounds)
{
    LONG Y;

    HOST_CHECK(Surface == &Screen.SurfObj && Bounds != NULL);
    HOST_CHECK_MSG(Bounds->left >= 0 && Bounds->top >= 0 && Bounds->right <= Width && Bounds->bottom <= Height,
                   "an area outside the screen is flushed");
    for (Y = Bounds->top; Y < Bounds->bottom; Y++)
        memcpy(&Shown[Y * Width + Bounds->left], &Bits[Y * Width + Bounds->left],
               (size_t)(Bounds->right - Bounds->left) * sizeof(ULONG));
    Flushes++;
}

BOOL NTAPI W32kEngSurfaceBitBlt(SURFOBJ *Target, SURFOBJ *Source, SURFOBJ *Mask, CLIPOBJ *Clipped, XLATEOBJ *Xlate,
                                RECTL *Rect, POINTL *Point, POINTL *MaskPoint, BRUSHOBJ *Brush, POINTL *Origin, ROP4 Rop4)
{
    return EngBitBlt(Target, Source, Mask, Clipped, Xlate, Rect, Point, MaskPoint, Brush, Origin, Rop4);
}

PVOID NTAPI W32kCreateGdiObject(W32K_GDI_TYPE Type, SIZE_T Size, ULONG Flags, PHANDLE Handle)
{
    PVOID Object = calloc(1, Size);

    HOST_CHECK(Object != NULL && Type == W32kGdiTypeSurface && Flags != 0);
    *Handle = Object;
    return Object;
}

PVOID NTAPI W32kReferenceGdiHandle(HANDLE Handle, W32K_GDI_TYPE Type)
{
    HOST_CHECK(Type == (Handle == &Palette ? W32kGdiTypePalette : W32kGdiTypeSurface));
    return Handle;
}

BOOL NTAPI W32kDeleteEngineObject(HANDLE Handle, W32K_GDI_TYPE Type)
{
    HOST_CHECK(Handle != NULL && Type == W32kGdiTypeSurface);
    ExFreePoolWithTag(((PW32K_SURFACE)Handle)->OwnedBits, 0);
    free(Handle);
    return TRUE;
}

VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE Semaphore) { HOST_CHECK(Semaphore == Pdev.Lock); DeviceLocks++; }
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE Semaphore) { HOST_CHECK(Semaphore == Pdev.Lock && DeviceLocks > 0); DeviceLocks--; }
BOOLEAN W32kDcReadAttr(PW32K_DC Read, PW32K_DC_ATTR Attr) { HOST_CHECK(Read == &Dc); memset(Attr, 0, sizeof(*Attr)); return TRUE; }
const W32K_RGN *W32kDcClipRegion(PW32K_DC Clipped) { HOST_CHECK(Clipped == &Dc); return &Region; }
const RECT *NTAPI W32kRgnRects(const W32K_RGN *Listed) { HOST_CHECK(Listed == &Region); return &Clip; }
VOID NTAPI W32kDereferenceGdiObject(PVOID Object) { HOST_CHECK(Object != NULL); }

VOID W32kFreeScratchPatterns(PW32K_DRAW Draw) { HOST_CHECK(Draw->Scratch == NULL); }

VOID W32kCompositionSurfaceDrawn(SURFOBJ *Surface, const RECTL *Drawn)
{
    HOST_CHECK(Surface == &Screen.SurfObj && Drawn->left < Drawn->right);
    Composed++;
}

static VOID ShowArrow(LONG X, LONG Y)
{
    static ULONG Mask[Side * 2], Color[Side * Side];
    SURFOBJ MaskSurface, ColorSurface;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Color); Index++)
        Color[Index] = Arrow;
    memset(&MaskSurface, 0, sizeof(MaskSurface));
    MaskSurface.sizlBitmap.cx = Side;
    MaskSurface.sizlBitmap.cy = Side * 2;
    MaskSurface.iBitmapFormat = BMF_1BPP;
    MaskSurface.pvScan0 = Mask;
    MaskSurface.lDelta = sizeof(ULONG);
    memset(&ColorSurface, 0, sizeof(ColorSurface));
    ColorSurface.sizlBitmap.cx = Side;
    ColorSurface.sizlBitmap.cy = Side;
    ColorSurface.iBitmapFormat = BMF_32BPP;
    ColorSurface.pvScan0 = Color;
    ColorSurface.lDelta = Side * sizeof(ULONG);
    HOST_CHECK(EngSetPointerShape(&Screen.SurfObj, &MaskSurface, &ColorSurface, NULL, 0, 0, X, Y, NULL, SPS_CHANGE) ==
               SPS_ACCEPT_NOEXCLUDE);
}

static VOID Begin(PW32K_DRAW Draw, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    Clip.left = Region.Extents.left = Left;
    Clip.top = Region.Extents.top = Top;
    Clip.right = Region.Extents.right = Right;
    Clip.bottom = Region.Extents.bottom = Bottom;
    Region.Count = 1;
    HOST_CHECK(W32kDrawBegin(&Dc, Draw, NULL));
}

static VOID Paint(PW32K_DRAW Draw, ULONG Color)
{
    Fill(Bits, Clip.left, Clip.top, Clip.right, Clip.bottom, Color);
    Draw->Drawn.left = Clip.left;
    Draw->Drawn.top = Clip.top;
    Draw->Drawn.right = Clip.right;
    Draw->Drawn.bottom = Clip.bottom;
}

static ULONG Differences(const ULONG *Pixels, const ULONG *Wanted)
{
    ULONG Index, Wrong = 0;

    for (Index = 0; Index < Width * Height; Index++)
        Wrong += (Pixels[Index] & 0x00FFFFFF) != Wanted[Index];
    return Wrong;
}

static VOID CheckShown(const char *Case, const ULONG *Background, LONG X, LONG Y)
{
    static ULONG Wanted[Width * Height];

    memcpy(Wanted, Background, sizeof(Wanted));
    if (X != -1)
        Fill(Wanted, X, Y, X + Side, Y + Side, Arrow);
    HOST_CHECK_MSG(Differences(Bits, Wanted) == 0, "%s: %u pixels of the screen differ", Case, Differences(Bits, Wanted));
    HOST_CHECK_MSG(Differences(Shown, Wanted) == 0, "%s: %u pixels of the display differ", Case, Differences(Shown, Wanted));
    HOST_CHECK(DeviceLocks == 0);
}

int main(void)
{
    static ULONG Background[Width * Height];
    W32K_DRAW Draw, Other;
    ULONG Before;

    Driver.Functions[INDEX_DrvSynchronizeSurface] = (PFN)1;
    Pdev.Driver = &Driver;
    Pdev.Lock = (HSEMAPHORE)(ULONG_PTR)0x1000;
    Pdev.Palette = (HPALETTE)&Palette;
    Pdev.PrimarySurface = &Screen;
    Pdev.Enabled = TRUE;
    Screen.Pdev = &Pdev;
    Screen.Display = TRUE;
    Screen.SurfObj.sizlBitmap.cx = Width;
    Screen.SurfObj.sizlBitmap.cy = Height;
    Screen.SurfObj.iBitmapFormat = BMF_32BPP;
    Screen.SurfObj.pvScan0 = Bits;
    Screen.SurfObj.lDelta = Width * sizeof(ULONG);
    Palette.Mode = PAL_BGR;
    Dc.Surface = &Screen;
    Dc.Kind = W32kDcDisplay;
    Dc.Lock = 1;
    Fill(Bits, 0, 0, Width, Height, Desktop);
    memcpy(Shown, Bits, sizeof(Shown));
    memcpy(Background, Bits, sizeof(Background));

    ShowArrow(10, 10);
    CheckShown("a new shape", Background, 10, 10);
    EngMovePointer(&Screen.SurfObj, 30, 20, NULL);
    CheckShown("a move", Background, 30, 20);
    EngMovePointer(&Screen.SurfObj, 34, 22, NULL);
    CheckShown("a move over its old place", Background, 34, 22);
    EngMovePointer(&Screen.SurfObj, Width - 3, Height - 2, NULL);
    CheckShown("a move to the corner", Background, Width - 3, Height - 2);
    EngMovePointer(&Screen.SurfObj, -1, -1, NULL);
    CheckShown("a hidden pointer", Background, -1, -1);

    /* A window drawn under the pointer stays whole when the pointer leaves */
    EngMovePointer(&Screen.SurfObj, 20, 20, NULL);
    Begin(&Draw, 5, 5, 40, 40);
    Paint(&Draw, Window);
    Before = Flushes;
    W32kDrawEnd(&Draw);
    HOST_CHECK_MSG(Flushes == Before + 1, "a drawing under the pointer is flushed %u times", Flushes - Before);
    Fill(Background, 5, 5, 40, 40, Window);
    CheckShown("a drawing under the pointer", Background, 20, 20);
    EngMovePointer(&Screen.SurfObj, 50, 5, NULL);
    CheckShown("a move off the drawing", Background, 50, 5);

    /* A drawing elsewhere leaves the pointer on the screen */
    Begin(&Draw, 0, 40, 20, Height);
    HOST_CHECK((Bits[5 * Width + 50] & 0x00FFFFFF) == Arrow);
    Paint(&Draw, Window);
    W32kDrawEnd(&Draw);
    Fill(Background, 0, 40, 20, Height, Window);
    CheckShown("a drawing beside the pointer", Background, 50, 5);

    /* The pointer moves into a drawing that is not finished */
    Begin(&Draw, 10, 10, 30, 30);
    Begin(&Other, 0, 0, 4, 4);
    Clip.left = Clip.top = 10;
    Clip.right = Clip.bottom = 30;
    EngMovePointer(&Screen.SurfObj, 15, 15, NULL);
    EngMovePointer(&Screen.SurfObj, 16, 15, NULL);
    Paint(&Draw, Arrow - Desktop);
    W32kDrawEnd(&Draw);
    W32kDrawEnd(&Other);
    Fill(Background, 10, 10, 30, 30, Arrow - Desktop);
    CheckShown("a move during a drawing", Background, 16, 15);
    EngMovePointer(&Screen.SurfObj, 50, 30, NULL);
    CheckShown("a move after it", Background, 50, 30);

    /* A reader of the screen does not get the pointer, and the display keeps it */
    Before = Composed;
    HOST_CHECK(W32kDrawBeginSource(&Dc, &Draw));
    HOST_CHECK_MSG(Differences(Bits, Background) == 0, "a reader gets the pointer");
    W32kDrawEnd(&Draw);
    HOST_CHECK(Composed == Before);
    CheckShown("a read", Background, 50, 30);

    /* Hidden during a drawing, it stays hidden after it */
    Begin(&Draw, 45, 25, 60, 40);
    EngMovePointer(&Screen.SurfObj, -1, -1, NULL);
    Paint(&Draw, Window);
    W32kDrawEnd(&Draw);
    Fill(Background, 45, 25, 60, 40, Window);
    CheckShown("hidden during a drawing", Background, -1, -1);
    HOST_CHECK(EngSetPointerShape(&Screen.SurfObj, NULL, NULL, NULL, 0, 0, 3, 3, NULL, SPS_CHANGE) == SPS_ACCEPT_NOEXCLUDE);
    CheckShown("no shape", Background, -1, -1);
    return HOST_CHECK_DONE();
}
