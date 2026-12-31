/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DC services hold their own reference to the DC, and a display DC follows the mode of its display
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/gdi/dc.c"
#include <hostrt.h>
#include "unscaled.h"
#include <stdlib.h>
#include <string.h>

#define FAKE_DC_HANDLE ((HANDLE)(ULONG_PTR)0x00010040)

static PW32K_GDI_OBJECT FakeObject;
static BOOLEAN FakeDeleted;
static BOOLEAN DeleteWhileLocked;
static ULONG Frees;
static W32K_GDI_OBJECT StockObjects[STOCK_LAST + 2];

PVOID NTAPI W32kCreateGdiObject(W32K_GDI_TYPE Type, SIZE_T Size, ULONG Flags, PHANDLE Handle)
{
    PW32K_GDI_OBJECT Object = calloc(1, Size);

    (VOID)Flags;
    HOST_CHECK(FakeObject == NULL);
    Object->Handle = (HANDLE)((ULONG_PTR)FAKE_DC_HANDLE | ((ULONG_PTR)Type << 16));
    Object->References = 1;
    FakeObject = Object;
    *Handle = Object->Handle;
    return Object;
}

PVOID NTAPI W32kReferenceGdiHandle(HANDLE Handle, W32K_GDI_TYPE Type)
{
    (VOID)Type;
    if (FakeObject == NULL || FakeDeleted || Handle != FakeObject->Handle)
        return NULL;
    FakeObject->References++;
    return FakeObject;
}

VOID NTAPI W32kDereferenceGdiObject(PVOID Object)
{
    PW32K_GDI_OBJECT Header = Object;

    if (Header >= &StockObjects[0] && Header < &StockObjects[RTL_NUMBER_OF(StockObjects)])
        return;
    HOST_CHECK(Header == FakeObject);
    HOST_CHECK(Header->References > 0);
    if (--Header->References != 0)
        return;
    memset(Header, 0xDD, sizeof(W32K_DC));
    Frees++;
}

VOID FASTCALL ExAcquirePushLockExclusiveEx(PULONG_PTR Lock, ULONG Flags)
{
    (VOID)Flags;
    HOST_CHECK(*Lock == 0);
    *Lock = 1;
    if (DeleteWhileLocked && FakeObject != NULL && Lock == &CONTAINING_RECORD(FakeObject, W32K_DC, Header)->Lock)
    {
        DeleteWhileLocked = FALSE;
        FakeDeleted = TRUE;
        HOST_CHECK(FakeObject->References == 2);
        FakeObject->References--;
    }
}

VOID FASTCALL ExReleasePushLockExclusiveEx(PULONG_PTR Lock, ULONG Flags)
{
    (VOID)Flags;
    HOST_CHECK(*Lock == 1);
    *Lock = 0;
}

PVOID W32kReferenceStock(ULONG Index)
{
    HOST_CHECK(Index < RTL_NUMBER_OF(StockObjects));
    return &StockObjects[Index];
}

VOID NTAPI W32kRgnInitialize(PW32K_RGN Rgn)
{
    memset(Rgn, 0, sizeof(*Rgn));
    Rgn->Capacity = 1;
    Rgn->Rects = &Rgn->Inline;
}

VOID NTAPI W32kRgnFree(PW32K_RGN Rgn) { (VOID)Rgn; }

VOID NTAPI W32kRgnSetRect(PW32K_RGN Rgn, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    W32kRgnInitialize(Rgn);
    if (Left >= Right || Top >= Bottom)
        return;
    Rgn->Count = 1;
    Rgn->Extents.left = Left;
    Rgn->Extents.top = Top;
    Rgn->Extents.right = Right;
    Rgn->Extents.bottom = Bottom;
    Rgn->Inline = Rgn->Extents;
}

BOOLEAN NTAPI W32kRgnCopy(PW32K_RGN Dst, const W32K_RGN *Src)
{
    W32kRgnSetRect(Dst, Src->Extents.left, Src->Extents.top, Src->Extents.right, Src->Extents.bottom);
    return TRUE;
}

BOOLEAN NTAPI W32kRgnCombine(PW32K_RGN Dst, const W32K_RGN *A, const W32K_RGN *B, INT Mode)
{
    HOST_CHECK(Mode == RGN_AND);
    W32kRgnSetRect(Dst, max(A->Extents.left, B->Extents.left), max(A->Extents.top, B->Extents.top),
                   min(A->Extents.right, B->Extents.right), min(A->Extents.bottom, B->Extents.bottom));
    return TRUE;
}

VOID NTAPI W32kRgnOffset(PW32K_RGN Rgn, LONG X, LONG Y)
{
    if (Rgn->Count != 0)
        W32kRgnSetRect(Rgn, Rgn->Extents.left + X, Rgn->Extents.top + Y, Rgn->Extents.right + X, Rgn->Extents.bottom + Y);
}

INT NTAPI W32kRgnComplexity(const W32K_RGN *Rgn)
{
    return Rgn->Count == 0 ? NULLREGION : SIMPLEREGION;
}

KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return KernelMode; }
VOID NTAPI W32kSetLastError(ULONG Error) { (VOID)Error; }
VOID NTAPI W32kSelectGdiObject(PVOID Object) { (VOID)Object; }
VOID NTAPI W32kUnselectGdiObject(PVOID Object) { (VOID)Object; }
VOID W32kFontReleaseDc(PW32K_DC Dc) { (VOID)Dc; }
VOID W32kResetDcBounds(PRECT Bounds) { RtlZeroMemory(Bounds, sizeof(*Bounds)); }

static W32K_SURFACE Primary;
static W32K_PDEV Display;
static ULONG ModeLocks;

VOID NTAPI W32kAcquireDynamicModeChangeLockShared(VOID) { ModeLocks++; }
VOID NTAPI W32kReleaseDynamicModeChangeLockShared(VOID)
{
    HOST_CHECK(ModeLocks != 0);
    ModeLocks--;
}
PW32K_PDEV NTAPI W32kGetPrimaryPdev(VOID) { return &Display; }
VOID NTAPI W32kReferencePdev(PW32K_PDEV Pdev) { HOST_CHECK(Pdev == &Display); }
VOID NTAPI W32kDereferencePdev(PW32K_PDEV Pdev) { HOST_CHECK(Pdev == &Display); }

BOOLEAN NTAPI W32kRgnCombineRect(PW32K_RGN Dst, const W32K_RGN *A, const RECT *B, INT Mode)
{
    W32K_RGN Other;

    W32kRgnSetRect(&Other, B->left, B->top, B->right, B->bottom);
    return W32kRgnCombine(Dst, A, &Other, Mode);
}

static VOID SetMode(LONG Width, LONG Height)
{
    Primary.SurfObj.sizlBitmap.cx = Width;
    Primary.SurfObj.sizlBitmap.cy = Height;
    Display.PrimarySurface = Width != 0 ? &Primary : NULL;
    Display.Enabled = Width != 0;
    Display.ModeGeneration++;
}

static VOID CheckClipBoxAt(int Line, HDC Handle, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    INT Complexity;
    RECT Box;

    Complexity = NtGdiGetAppClipBox(Handle, &Box);
    HOST_CHECK_MSG(Complexity == (Left < Right ? SIMPLEREGION : NULLREGION), "line %d: complexity %d", Line, Complexity);
    HOST_CHECK_MSG(Box.left == Left && Box.top == Top && Box.right == Right && Box.bottom == Bottom,
                   "line %d: box %ld,%ld-%ld,%ld, wanted %ld,%ld-%ld,%ld", Line, (long)Box.left, (long)Box.top,
                   (long)Box.right, (long)Box.bottom, (long)Left, (long)Top, (long)Right, (long)Bottom);
    HOST_CHECK(ModeLocks == 0);
}
#define CheckClipBox(...) CheckClipBoxAt(__LINE__, __VA_ARGS__)

static HDC CreateDisplayDc(VOID)
{
    W32K_RGN Vis;
    PW32K_DC Dc;
    HDC Handle;

    static const RECT Device = { 100, 50, 300, 250 };

    FakeObject = NULL;
    FakeDeleted = FALSE;
    Dc = W32kCreateDc(W32kDcDisplay, NULL, 0, TRUE, &Handle);
    HOST_CHECK(Dc != NULL);
    W32kRgnSetRect(&Vis, 100, 50, 300, 250);
    W32kSetDcVisibleRegion(Dc, &Vis, &Device);
    return Handle;
}

static VOID TestAppClipBox(VOID)
{
    HDC Handle = CreateDisplayDc();
    RECT Box;
    INT Complexity;

    Complexity = NtGdiGetAppClipBox(Handle, &Box);
    HOST_CHECK(Complexity == SIMPLEREGION);
    HOST_CHECK_MSG(Box.left == 0 && Box.top == 0 && Box.right == 200 && Box.bottom == 200,
                   "box %ld,%ld-%ld,%ld", (long)Box.left, (long)Box.top, (long)Box.right, (long)Box.bottom);
    HOST_CHECK(FakeObject->References == 1);

    Frees = 0;
    DeleteWhileLocked = TRUE;
    memset(&Box, 0, sizeof(Box));
    Complexity = NtGdiGetAppClipBox(Handle, &Box);
    HOST_CHECK(!DeleteWhileLocked);
    HOST_CHECK(Frees == 1);
    HOST_CHECK(Complexity == SIMPLEREGION);
    HOST_CHECK_MSG(Box.left == 0 && Box.top == 0 && Box.right == 200 && Box.bottom == 200,
                   "a DC deleted while the call holds it gives box %ld,%ld-%ld,%ld from freed memory",
                   (long)Box.left, (long)Box.top, (long)Box.right, (long)Box.bottom);
    HOST_CHECK(NtGdiGetAppClipBox(Handle, &Box) == ERROR);
}

static VOID TestDisabledDc(VOID)
{
    HDC Handle = CreateDisplayDc();
    PW32K_DC Dc = (PW32K_DC)FakeObject;
    W32K_DC_ATTR Attr;
    RECT Box;
    POINT Origin;

    HOST_CHECK(W32kGetDcEnumClip(Handle, &Origin, &Box));
    HOST_CHECK_MSG(Origin.x == 100 && Origin.y == 50, "the DC origin %ld,%ld is not the device rect", (long)Origin.x,
                   (long)Origin.y);
    W32kEnableDc(Dc, FALSE);
    ExAcquirePushLockExclusiveEx(&Dc->Lock, 0);
    W32kDcReadAttr(Dc, &Attr);
    ExReleasePushLockExclusiveEx(&Dc->Lock, 0);
    HOST_CHECK(Attr.Disabled == 1);
    HOST_CHECK_MSG(NtGdiGetAppClipBox(Handle, &Box) == ERROR, "a disabled DC answers GetClipBox");
    HOST_CHECK_MSG(NtGdiGetDeviceCaps(Handle, HORZRES) == 0, "a disabled DC answers GetDeviceCaps");
    HOST_CHECK(FakeObject->References == 1);
    W32kEnableDc(Dc, TRUE);
    ExAcquirePushLockExclusiveEx(&Dc->Lock, 0);
    W32kDcReadAttr(Dc, &Attr);
    ExReleasePushLockExclusiveEx(&Dc->Lock, 0);
    HOST_CHECK(Attr.Disabled == 0);
    HOST_CHECK(NtGdiGetAppClipBox(Handle, &Box) == SIMPLEREGION);
}

static VOID TestModeChange(VOID)
{
    static const RECT Window = { 100, 50, 1300, 850 };
    W32K_RGN Vis;
    PW32K_DC Dc;
    HDC Handle;

    SetMode(1280, 800);
    FakeObject = NULL;
    FakeDeleted = FALSE;
    Dc = W32kCreateDc(W32kDcDisplay, &Display, 0, TRUE, &Handle);
    HOST_CHECK(Dc != NULL);
    CheckClipBox(Handle, 0, 0, 1280, 800);
    SetMode(1024, 768);
    CheckClipBox(Handle, 0, 0, 1024, 768);
    SetMode(1920, 1080);
    CheckClipBox(Handle, 0, 0, 1920, 1080);
    HOST_CHECK(NtGdiGetDeviceWidth(Handle) == 1920);
    SetMode(1080, 1920);
    CheckClipBox(Handle, 0, 0, 1080, 1920);
    HOST_CHECK(NtGdiGetDeviceWidth(Handle) == 1080);
    SetMode(0, 0);
    CheckClipBox(Handle, 0, 0, 0, 0);
    SetMode(1280, 800);
    CheckClipBox(Handle, 0, 0, 1280, 800);

    /* The window manager gives the DC of a window its new region */
    Dc->Dce = (struct _W32K_DCE *)&Window;
    W32kRgnSetRect(&Vis, Window.left, Window.top, 1280, 800);
    W32kSetDcVisibleRegion(Dc, &Vis, &Window);
    CheckClipBox(Handle, 0, 0, 1180, 750);
    SetMode(1024, 768);
    CheckClipBox(Handle, 0, 0, 924, 718);
    SetMode(1920, 1080);
    CheckClipBox(Handle, 0, 0, 924, 718);
    W32kRgnSetRect(&Vis, Window.left, Window.top, Window.right, Window.bottom);
    W32kSetDcVisibleRegion(Dc, &Vis, &Window);
    CheckClipBox(Handle, 0, 0, 1200, 800);
}

int main(void)
{
    TestAppClipBox();
    TestModeChange();
    TestDisabledDc();
    return HOST_CHECK_DONE();
}
