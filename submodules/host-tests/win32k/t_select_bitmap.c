/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The stock bitmap counts every memory DC that holds it; any other bitmap goes into one DC at a time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/gdi/dc.c"
#include <hostrt.h>
#include <stdlib.h>
#include <string.h>

#define MAX_OBJECTS 16

static PW32K_GDI_OBJECT Objects[MAX_OBJECTS];
static ULONG ObjectCount;
static W32K_BITMAP StockBitmap;
static UCHAR StockStorage[STOCK_LAST + 1][4096];

PVOID NTAPI W32kCreateGdiObject(W32K_GDI_TYPE Type, SIZE_T Size, ULONG Flags, PHANDLE Handle)
{
    PW32K_GDI_OBJECT Object = calloc(1, Size);
    ULONG Index = ObjectCount++;

    (VOID)Flags;
    HOST_CHECK(Index < MAX_OBJECTS);
    Object->Handle = W32K_MAKE_GDI_HANDLE(0x100 + Index, Type, 1);
    Object->References = 1;
    Objects[Index] = Object;
    *Handle = Object->Handle;
    return Object;
}

PVOID NTAPI W32kReferenceGdiHandle(HANDLE Handle, W32K_GDI_TYPE Type)
{
    ULONG Index;

    if ((HANDLE)((ULONG_PTR)Handle & ~(ULONG_PTR)W32K_GDI_HANDLE_STOCK) == StockBitmap.Surface.Header.Handle &&
        Type == W32kGdiTypeBitmap)
        return &StockBitmap.Surface.Header;
    for (Index = 0; Index < ObjectCount; Index++)
    {
        if (Objects[Index] != NULL && Objects[Index]->Handle == Handle &&
            W32K_GDI_HANDLE_TYPE(Handle) == (ULONG)Type)
        {
            Objects[Index]->References++;
            return Objects[Index];
        }
    }
    return NULL;
}

VOID NTAPI W32kDereferenceGdiObject(PVOID Object)
{
    PW32K_GDI_OBJECT Header = Object;

    if (Header == &StockBitmap.Surface.Header ||
        ((PUCHAR)Header >= StockStorage[0] && (PUCHAR)Header < StockStorage[RTL_NUMBER_OF(StockStorage)]))
        return;
    HOST_CHECK(Header->References > 0);
    Header->References--;
}

VOID NTAPI W32kSelectGdiObject(PVOID Object)
{
    HOST_CHECK(InterlockedIncrement(&((PW32K_GDI_OBJECT)Object)->Selections) > 0);
}

VOID NTAPI W32kUnselectGdiObject(PVOID Object)
{
    HOST_CHECK(InterlockedDecrement(&((PW32K_GDI_OBJECT)Object)->Selections) >= 0);
    W32kDereferenceGdiObject(Object);
}

PVOID NTAPI W32kGetStockGdiObject(ULONG Index)
{
    if (Index == W32K_DEFAULT_BITMAP)
        return &StockBitmap.Surface.Header;
    return Index < RTL_NUMBER_OF(StockStorage) ? StockStorage[Index] : NULL;
}

PVOID W32kReferenceStock(ULONG Index)
{
    return W32kGetStockGdiObject(Index);
}

PW32K_BITMAP W32kReferenceBitmap(HBITMAP Handle)
{
    PW32K_GDI_OBJECT Object = W32kReferenceGdiHandle(Handle, W32kGdiTypeBitmap);

    return Object != NULL ? CONTAINING_RECORD(Object, W32K_BITMAP, Surface.Header) : NULL;
}

VOID FASTCALL ExAcquirePushLockExclusiveEx(PULONG_PTR Lock, ULONG Flags)
{
    (VOID)Flags;
    HOST_CHECK(*Lock == 0);
    *Lock = 1;
}

VOID FASTCALL ExReleasePushLockExclusiveEx(PULONG_PTR Lock, ULONG Flags)
{
    (VOID)Flags;
    HOST_CHECK(*Lock == 1);
    *Lock = 0;
}

VOID W32kFontReleaseDc(PW32K_DC Dc) { (VOID)Dc; }
KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return KernelMode; }
VOID NTAPI W32kSetLastError(ULONG Error) { (VOID)Error; }
VOID W32kResetDcBounds(PRECT Bounds) { RtlZeroMemory(Bounds, sizeof(*Bounds)); }
VOID W32kFreeGdiPath(struct _W32K_GDI_PATH *Path) { HOST_CHECK_MSG(Path == NULL, "a DC of this test owns a path"); }

static
PW32K_BITMAP
NewBitmap(
    _Out_ HBITMAP *Handle)
{
    PW32K_BITMAP Bitmap = W32kCreateGdiObject(W32kGdiTypeBitmap, sizeof(W32K_BITMAP), 0, (PHANDLE)Handle);

    Bitmap->Surface.SurfObj.sizlBitmap.cx = 4;
    Bitmap->Surface.SurfObj.sizlBitmap.cy = 4;
    Bitmap->Info.bmBitsPixel = 1;
    return Bitmap;
}

static
VOID
TestStockBitmapIsCountedPerDc(VOID)
{
    PW32K_DC First, Second;
    HDC FirstHandle, SecondHandle;
    PW32K_BITMAP Bitmap;
    HBITMAP BitmapHandle;
    HGDIOBJ Previous;

    First = W32kCreateDc(W32kDcMemory, NULL, 0, TRUE, &FirstHandle);
    Second = W32kCreateDc(W32kDcMemory, NULL, 0, TRUE, &SecondHandle);
    HOST_CHECK(First != NULL && Second != NULL);
    HOST_CHECK(StockBitmap.Surface.Header.Selections == 2);
    Bitmap = NewBitmap(&BitmapHandle);

    Previous = NtGdiSelectBitmap(SecondHandle, BitmapHandle);
    HOST_CHECK(Previous == (HGDIOBJ)((ULONG_PTR)StockBitmap.Surface.Header.Handle | W32K_GDI_HANDLE_STOCK));
    HOST_CHECK(Bitmap->Surface.Header.Selections == 1);
    HOST_CHECK(StockBitmap.Surface.Header.Selections == 1);
    HOST_CHECK_MSG(NtGdiSelectBitmap(FirstHandle, BitmapHandle) == NULL, "a bitmap went into two DCs");

    HOST_CHECK(NtGdiSelectBitmap(SecondHandle, Previous) == BitmapHandle);
    HOST_CHECK(Bitmap->Surface.Header.Selections == 0);
    HOST_CHECK_MSG(StockBitmap.Surface.Header.Selections == 2,
                   "the stock bitmap held by one other DC is counted %d times after going back into a second one",
                   (int)StockBitmap.Surface.Header.Selections);

    W32kCleanupDc(&Second->Header);
    HOST_CHECK(StockBitmap.Surface.Header.Selections == 1);
    W32kCleanupDc(&First->Header);
    HOST_CHECK(StockBitmap.Surface.Header.Selections == 0);
}

static
VOID
TestStockBitmapFromNoOtherDc(VOID)
{
    PW32K_DC Dc;
    HDC Handle;
    HBITMAP BitmapHandle;
    HGDIOBJ Previous;

    Dc = W32kCreateDc(W32kDcMemory, NULL, 0, TRUE, &Handle);
    HOST_CHECK(StockBitmap.Surface.Header.Selections == 1);
    NewBitmap(&BitmapHandle);
    Previous = NtGdiSelectBitmap(Handle, BitmapHandle);
    HOST_CHECK(StockBitmap.Surface.Header.Selections == 0);
    HOST_CHECK(NtGdiSelectBitmap(Handle, Previous) == BitmapHandle);
    HOST_CHECK(StockBitmap.Surface.Header.Selections == 1);
    W32kCleanupDc(&Dc->Header);
    HOST_CHECK(StockBitmap.Surface.Header.Selections == 0);
}

int main(void)
{
    StockBitmap.Surface.Header.Handle = W32K_MAKE_GDI_HANDLE(W32K_GDI_FIRST_STOCK_HANDLE + W32K_DEFAULT_BITMAP,
                                                             W32kGdiTypeBitmap, 1);
    StockBitmap.Surface.SurfObj.sizlBitmap.cx = 1;
    StockBitmap.Surface.SurfObj.sizlBitmap.cy = 1;
    StockBitmap.Info.bmBitsPixel = 1;
    TestStockBitmapIsCountedPerDc();
    TestStockBitmapFromNoOtherDc();
    return HOST_CHECK_DONE();
}
