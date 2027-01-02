/*
 * GDI palette objects
 *
 * Copyright 1993,1994 Alexandre Julliard
 * Copyright 1996 Alex Korobka
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "dibinfo.h"

#define W32K_DO_PALETTE_ANIMATE 0
#define W32K_DO_PALETTE_SET_ENTRIES 1
#define W32K_DO_PALETTE_GET_ENTRIES 2
#define W32K_DO_PALETTE_GET_SYSTEM_ENTRIES 3
#define W32K_DO_PALETTE_GET_COLOR_TABLE 4
#define W32K_DO_PALETTE_SET_COLOR_TABLE 5

static ULONG_PTR W32kPaletteLock;

VOID
W32kAcquirePaletteLock(
    _In_ BOOLEAN Exclusive)
{
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    KeEnterCriticalRegion();
    if (Exclusive)
        ExAcquirePushLockExclusiveEx(&W32kPaletteLock, 0);
    else
        ExAcquirePushLockSharedEx(&W32kPaletteLock, 0);
}

VOID
W32kReleasePaletteLock(
    _In_ BOOLEAN Exclusive)
{
    ASSERT(W32kPaletteLock != 0);
    if (Exclusive)
        ExReleasePushLockExclusiveEx(&W32kPaletteLock, 0);
    else
        ExReleasePushLockSharedEx(&W32kPaletteLock, 0);
    KeLeaveCriticalRegion();
}

VOID
NTAPI
W32kCleanupPalette(
    _Inout_ PW32K_GDI_OBJECT Object)
{
    PW32K_PALETTE Palette = CONTAINING_RECORD(Object, W32K_PALETTE, Header);

    PAGED_CODE();
    ASSERT(Palette->Entries == NULL || Palette->Entries == Palette->Storage || (Palette->Flags & W32K_PALETTE_LOGICAL));
    if (Palette->Entries != NULL && Palette->Entries != Palette->Storage)
        ExFreePoolWithTag(Palette->Entries, W32K_TAG_GDIFULL);
    Palette->Entries = NULL;
}

static
PW32K_PALETTE
W32kReferenceLogicalPalette(
    _In_opt_ HPALETTE Handle)
{
    PW32K_PALETTE Palette = W32kEngReferencePalette(Handle);

    if (Palette != NULL && !(Palette->Flags & W32K_PALETTE_LOGICAL))
    {
        W32kDereferenceGdiObject(Palette);
        return NULL;
    }
    return Palette;
}

static
BOOLEAN
W32kIsStockPalette(
    _In_ PW32K_PALETTE Palette)
{
    PW32K_PALETTE Stock = W32kGetStockGdiObject(DEFAULT_PALETTE);
    BOOLEAN Result = Stock == Palette;

    if (Stock != NULL)
        W32kDereferenceGdiObject(Stock);
    return Result;
}

ULONG
W32kCopyLogicalPalette(
    _In_ PW32K_PALETTE Palette,
    _In_ ULONG Start,
    _In_ ULONG Count,
    _Out_writes_(Count) PULONG Entries)
{
    ULONG Copied = 0;

    ASSERT(Palette->Flags & W32K_PALETTE_LOGICAL);
    W32kAcquirePaletteLock(FALSE);
    if (Start < Palette->Count)
    {
        Copied = min(Count, Palette->Count - Start);
        RtlCopyMemory(Entries, &Palette->Entries[Start], Copied * sizeof(ULONG));
    }
    W32kReleasePaletteLock(FALSE);
    return Copied;
}

ULONG
W32kLogicalPaletteCount(
    _In_ PW32K_PALETTE Palette)
{
    ULONG Count;

    W32kAcquirePaletteLock(FALSE);
    Count = Palette->Count;
    W32kReleasePaletteLock(FALSE);
    return Count;
}

PW32K_PALETTE
W32kReferenceDcPalette(
    _In_opt_ HDC Handle)
{
    PW32K_PALETTE Palette;
    PW32K_DC Dc;

    if (Handle == NULL)
        return W32kGetStockGdiObject(DEFAULT_PALETTE);
    Dc = W32kLockDcQuiet(Handle);
    if (Dc == NULL)
        return NULL;
    Palette = Dc->Palette;
    ASSERT(Palette != NULL);
    InterlockedIncrement(&Palette->Header.References);
    W32kUnlockDc(Dc);
    return Palette;
}

static
HPALETTE
W32kCreateLogicalPalette(
    _In_reads_(Count) const ULONG *Entries,
    _In_ ULONG Count)
{
    PW32K_PALETTE Palette;
    HANDLE Handle;
    PULONG Block = NULL;

    PAGED_CODE();
    Palette = W32kCreateGdiObject(W32kGdiTypePalette, sizeof(W32K_PALETTE), 0, &Handle);
    if (Palette == NULL)
        return NULL;
    if (Count > RTL_NUMBER_OF(Palette->Storage))
    {
        Block = ExAllocatePoolWithTag(PagedPool, (SIZE_T)Count * sizeof(ULONG), W32K_TAG_GDIFULL);
        if (Block == NULL)
        {
            W32kDeleteGdiHandle(Handle, W32kGdiTypePalette);
            W32kDereferenceGdiObject(Palette);
            return NULL;
        }
    }
    W32kAcquirePaletteLock(TRUE);
    Palette->Mode = PAL_INDEXED;
    Palette->Flags = W32K_PALETTE_LOGICAL;
    Palette->Entries = Block != NULL ? Block : Palette->Storage;
    if (Count != 0)
        RtlCopyMemory(Palette->Entries, Entries, (SIZE_T)Count * sizeof(ULONG));
    Palette->Count = Count;
    W32kReleasePaletteLock(TRUE);
    W32kDereferenceGdiObject(Palette);
    return (HPALETTE)Handle;
}

HPALETTE
APIENTRY
NtGdiCreatePaletteInternal(
    _In_reads_bytes_(cEntries * 4 + 4) LPLOGPALETTE pLogPal,
    _In_ UINT cEntries)
{
    PULONG Entries;
    HPALETTE Result;
    BOOL Copied = TRUE;

    if (pLogPal == NULL || cEntries > MAXUSHORT)
        return NULL;
    Entries = ExAllocatePoolWithTag(PagedPool, (SIZE_T)max(cEntries, 1) * sizeof(ULONG), W32K_TAG_GDIFULL);
    if (Entries == NULL)
        return NULL;
    _SEH2_TRY
    {
        ProbeForRead(pLogPal, FIELD_OFFSET(LOGPALETTE, palPalEntry) + (SIZE_T)cEntries * sizeof(PALETTEENTRY), 1);
        RtlCopyMemory(Entries, pLogPal->palPalEntry, (SIZE_T)cEntries * sizeof(PALETTEENTRY));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Copied = FALSE;
    }
    _SEH2_END;
    Result = Copied ? W32kCreateLogicalPalette(Entries, cEntries) : NULL;
    ExFreePoolWithTag(Entries, W32K_TAG_GDIFULL);
    return Result;
}

HPALETTE
APIENTRY
NtGdiCreateHalftonePalette(
    _In_ HDC hdc)
{
    const RGBQUAD *Table = W32kDefaultColorTable(8);
    ULONG Entries[256];
    ULONG Index;

    UNREFERENCED_PARAMETER(hdc);
    /* TODO: the halftone palette of a palette-managed (8 bpp) device */
    for (Index = 0; Index < RTL_NUMBER_OF(Entries); Index++)
        Entries[Index] = RGB(Table[Index].rgbRed, Table[Index].rgbGreen, Table[Index].rgbBlue);
    return W32kCreateLogicalPalette(Entries, RTL_NUMBER_OF(Entries));
}

BOOL
APIENTRY
NtGdiResizePalette(
    _In_ HPALETTE hpal,
    _In_ UINT cEntry)
{
    PW32K_PALETTE Palette;
    PULONG Block, Previous = NULL;

    if (cEntry == 0 || cEntry > MAXUSHORT)
        return FALSE;
    Palette = W32kReferenceLogicalPalette(hpal);
    if (Palette == NULL)
        return FALSE;
    Block = ExAllocatePoolWithTag(PagedPool, (SIZE_T)cEntry * sizeof(ULONG), W32K_TAG_GDIFULL);
    if (Block == NULL)
    {
        W32kDereferenceGdiObject(Palette);
        return FALSE;
    }
    W32kAcquirePaletteLock(TRUE);
    RtlZeroMemory(Block, (SIZE_T)cEntry * sizeof(ULONG));
    RtlCopyMemory(Block, Palette->Entries, (SIZE_T)min(cEntry, Palette->Count) * sizeof(ULONG));
    if (Palette->Entries != Palette->Storage)
        Previous = Palette->Entries;
    Palette->Entries = Block;
    Palette->Count = cEntry;
    W32kReleasePaletteLock(TRUE);
    if (Previous != NULL)
        ExFreePoolWithTag(Previous, W32K_TAG_GDIFULL);
    W32kDereferenceGdiObject(Palette);
    /* TODO: unrealize the palette on a palette-managed device */
    return TRUE;
}

UINT
APIENTRY
NtGdiGetNearestPaletteIndex(
    _In_ HPALETTE hpal,
    _In_ COLORREF crColor)
{
    PW32K_PALETTE Palette = W32kReferenceLogicalPalette(hpal);
    ULONG Index, Best = 0, Diff = MAXULONG, Distance, Entry;
    LONG Red, Green, Blue;

    if (Palette == NULL)
        return 0;
    W32kAcquirePaletteLock(FALSE);
    for (Index = 0; Index < Palette->Count && Diff != 0; Index++)
    {
        Entry = Palette->Entries[Index];
        Red = (LONG)GetRValue(Entry) - (LONG)GetRValue(crColor);
        Green = (LONG)GetGValue(Entry) - (LONG)GetGValue(crColor);
        Blue = (LONG)GetBValue(Entry) - (LONG)GetBValue(crColor);
        Distance = (ULONG)(Red * Red + Green * Green + Blue * Blue);
        if (Distance < Diff)
        {
            Best = Index;
            Diff = Distance;
        }
    }
    W32kReleasePaletteLock(FALSE);
    W32kDereferenceGdiObject(Palette);
    return Best;
}

UINT
APIENTRY
NtGdiGetSystemPaletteUse(
    _In_ HDC hdc)
{
    PW32K_DC Dc = W32kReferenceDc(hdc);

    if (Dc == NULL)
        return SYSPAL_ERROR;
    W32kDereferenceGdiObject(Dc);
    /* TODO: the static color use of a palette-managed (8 bpp) device */
    return SYSPAL_STATIC;
}

UINT
APIENTRY
NtGdiSetSystemPaletteUse(
    _In_ HDC hdc,
    _In_ UINT ui)
{
    UNREFERENCED_PARAMETER(hdc);
    UNREFERENCED_PARAMETER(ui);
    /* TODO: palette-managed (8 bpp) devices; no display device has RC_PALETTE */
    return SYSPAL_ERROR;
}

static
LONG
W32kGetPaletteEntries(
    _In_ HPALETTE Handle,
    _In_ ULONG Start,
    _In_ ULONG Count,
    _Out_writes_opt_(Count) PVOID User)
{
    PW32K_PALETTE Palette = W32kReferenceLogicalPalette(Handle);
    PULONG Buffer = NULL;
    ULONG Copied = 0, Total;
    BOOL Written = TRUE;

    if (Palette == NULL)
        return 0;
    if (User != NULL && Count != 0)
        Buffer = ExAllocatePoolWithTag(PagedPool, (SIZE_T)Count * sizeof(ULONG), W32K_TAG_GDIFULL);
    W32kAcquirePaletteLock(FALSE);
    Total = Palette->Count;
    if (Buffer != NULL && Start < Total)
    {
        Copied = min(Count, Total - Start);
        RtlCopyMemory(Buffer, &Palette->Entries[Start], Copied * sizeof(ULONG));
    }
    W32kReleasePaletteLock(FALSE);
    W32kDereferenceGdiObject(Palette);
    if (User == NULL || Count == 0)
        return (LONG)Total;
    if (Buffer == NULL)
        return 0;
    if (Copied != 0)
    {
        _SEH2_TRY
        {
            ProbeForWrite(User, (SIZE_T)Copied * sizeof(PALETTEENTRY), 1);
            RtlCopyMemory(User, Buffer, (SIZE_T)Copied * sizeof(PALETTEENTRY));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Written = FALSE;
        }
        _SEH2_END;
    }
    ExFreePoolWithTag(Buffer, W32K_TAG_GDIFULL);
    return Written ? (LONG)Copied : 0;
}

static
PULONG
W32kCaptureEntries(
    _In_reads_(Count) const VOID *User,
    _In_ ULONG Count)
{
    PULONG Buffer;
    BOOL Copied = TRUE;

    if (User == NULL || Count == 0)
        return NULL;
    Buffer = ExAllocatePoolWithTag(PagedPool, (SIZE_T)Count * sizeof(ULONG), W32K_TAG_GDIFULL);
    if (Buffer == NULL)
        return NULL;
    _SEH2_TRY
    {
        ProbeForRead(User, (SIZE_T)Count * sizeof(ULONG), 1);
        RtlCopyMemory(Buffer, User, (SIZE_T)Count * sizeof(ULONG));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Copied = FALSE;
    }
    _SEH2_END;
    if (!Copied)
    {
        ExFreePoolWithTag(Buffer, W32K_TAG_GDIFULL);
        return NULL;
    }
    return Buffer;
}

static
LONG
W32kChangePaletteEntries(
    _In_ HPALETTE Handle,
    _In_ ULONG Start,
    _In_ ULONG Count,
    _In_reads_opt_(Count) const VOID *User,
    _In_ BOOLEAN Animate)
{
    PW32K_PALETTE Palette;
    PULONG Buffer;
    ULONG Index, Changed = 0;

    Palette = W32kReferenceLogicalPalette(Handle);
    if (Palette == NULL)
        return 0;
    if (W32kIsStockPalette(Palette))
    {
        W32kDereferenceGdiObject(Palette);
        return 0;
    }
    Buffer = W32kCaptureEntries(User, Count);
    if (Buffer == NULL)
    {
        W32kDereferenceGdiObject(Palette);
        return 0;
    }
    W32kAcquirePaletteLock(TRUE);
    if (Start < Palette->Count)
    {
        Count = min(Count, Palette->Count - Start);
        for (Index = 0; Index < Count; Index++)
        {
            if (Animate && !((Palette->Entries[Start + Index] >> 24) & PC_RESERVED))
                continue;
            Palette->Entries[Start + Index] = Buffer[Index];
            Changed++;
        }
    }
    W32kReleasePaletteLock(TRUE);
    ExFreePoolWithTag(Buffer, W32K_TAG_GDIFULL);
    W32kDereferenceGdiObject(Palette);
    /* TODO: unrealize the palette, and redraw the windows of an animated palette, on a palette-managed device */
    return (LONG)Changed;
}

static
PW32K_BITMAP
W32kReferenceDcBitmap(
    _In_ HDC Handle)
{
    PW32K_BITMAP Bitmap = NULL;
    PW32K_DC Dc = W32kLockDc(Handle);

    if (Dc == NULL)
        return NULL;
    if (Dc->Bitmap != NULL)
    {
        Bitmap = Dc->Bitmap;
        InterlockedIncrement(&Bitmap->Surface.Header.References);
    }
    W32kUnlockDc(Dc);
    return Bitmap;
}

static
LONG
W32kGetDibColorTable(
    _In_ HDC Handle,
    _In_ ULONG Start,
    _In_ ULONG Count,
    _Out_writes_opt_(Count) RGBQUAD *User)
{
    RGBQUAD Table[256];
    PW32K_BITMAP Bitmap;
    PW32K_PALETTE Palette = NULL;
    ULONG Total = 0, Copied = 0, Index, Entry;
    BOOL Written = TRUE;

    Bitmap = W32kReferenceDcBitmap(Handle);
    if (Bitmap == NULL)
        return 0;
    if (Bitmap->Dib.Present && Bitmap->Info.bmBitsPixel <= 8)
        Palette = W32kEngReferencePalette(Bitmap->Palette);
    if (Palette != NULL)
    {
        W32kAcquirePaletteLock(FALSE);
        Total = min(Palette->Count, RTL_NUMBER_OF(Table));
        for (Index = 0; Index < Total; Index++)
        {
            Entry = Palette->Entries[Index];
            Table[Index].rgbRed = GetRValue(Entry);
            Table[Index].rgbGreen = GetGValue(Entry);
            Table[Index].rgbBlue = GetBValue(Entry);
            Table[Index].rgbReserved = 0;
        }
        W32kReleasePaletteLock(FALSE);
        W32kDereferenceGdiObject(Palette);
    }
    else if (!Bitmap->Dib.Present && Bitmap->Info.bmBitsPixel == 1)
    {
        Total = 2;
        RtlCopyMemory(Table, W32kDefaultColorTable(1), 2 * sizeof(RGBQUAD));
    }
    /* TODO: the color table of a 4 or 8 bpp DDB */
    W32kDereferenceGdiObject(Bitmap);
    if (Start < Total)
        Copied = min(Count, Total - Start);
    if (Copied == 0 || User == NULL)
        return (LONG)Copied;
    _SEH2_TRY
    {
        ProbeForWrite(User, (SIZE_T)Copied * sizeof(RGBQUAD), 1);
        RtlCopyMemory(User, &Table[Start], (SIZE_T)Copied * sizeof(RGBQUAD));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Written = FALSE;
    }
    _SEH2_END;
    return Written ? (LONG)Copied : 0;
}

static
LONG
W32kSetDibColorTable(
    _In_ HDC Handle,
    _In_ ULONG Start,
    _In_ ULONG Count,
    _In_reads_opt_(Count) const RGBQUAD *User)
{
    PW32K_BITMAP Bitmap;
    PW32K_PALETTE Palette = NULL;
    PULONG Buffer;
    RGBQUAD Color;
    ULONG Index, Changed = 0;

    Bitmap = W32kReferenceDcBitmap(Handle);
    if (Bitmap == NULL)
        return 0;
    if (Bitmap->Dib.Present && Bitmap->Info.bmBitsPixel <= 8)
        Palette = W32kEngReferencePalette(Bitmap->Palette);
    if (Palette != NULL && Start < Palette->Count)
        Changed = min(Count, Palette->Count - Start);
    Buffer = W32kCaptureEntries(User, Changed);
    if (Buffer == NULL)
        Changed = 0;
    if (Buffer != NULL)
    {
        ASSERT(Palette != NULL);
        ASSERT(Start + Changed <= Palette->Count);
        W32kAcquirePaletteLock(TRUE);
        for (Index = 0; Index < Changed; Index++)
        {
            RtlCopyMemory(&Color, &Buffer[Index], sizeof(Color));
            Palette->Entries[Start + Index] = RGB(Color.rgbRed, Color.rgbGreen, Color.rgbBlue);
        }
        W32kReleasePaletteLock(TRUE);
        Bitmap->Surface.SurfObj.iUniq++;
        ExFreePoolWithTag(Buffer, W32K_TAG_GDIFULL);
    }
    if (Palette != NULL)
        W32kDereferenceGdiObject(Palette);
    W32kDereferenceGdiObject(Bitmap);
    return (LONG)Changed;
}

LONG
APIENTRY
NtGdiDoPalette(
    _In_ HGDIOBJ hObj,
    _In_ WORD iStart,
    _In_ WORD cEntries,
    _When_(bInbound != 0, _In_reads_bytes_(cEntries * sizeof(PALETTEENTRY)))
    _When_(bInbound == 0, _Out_writes_bytes_(cEntries * sizeof(PALETTEENTRY))) LPVOID pEntries,
    _In_ DWORD iFunc,
    _In_ BOOL bInbound)
{
    UNREFERENCED_PARAMETER(bInbound);

    switch (iFunc)
    {
        case W32K_DO_PALETTE_ANIMATE:
            return W32kChangePaletteEntries((HPALETTE)hObj, iStart, cEntries, pEntries, TRUE);
        case W32K_DO_PALETTE_SET_ENTRIES:
            return W32kChangePaletteEntries((HPALETTE)hObj, iStart, cEntries, pEntries, FALSE);
        case W32K_DO_PALETTE_GET_ENTRIES:
            return W32kGetPaletteEntries((HPALETTE)hObj, iStart, cEntries, pEntries);
        case W32K_DO_PALETTE_GET_SYSTEM_ENTRIES:
            /* TODO: the system palette of a palette-managed (8 bpp) device */
            return 0;
        case W32K_DO_PALETTE_GET_COLOR_TABLE:
            return W32kGetDibColorTable((HDC)hObj, iStart, cEntries, pEntries);
        case W32K_DO_PALETTE_SET_COLOR_TABLE:
            return W32kSetDibColorTable((HDC)hObj, iStart, cEntries, pEntries);
        default:
            return 0;
    }
}

HPALETTE
APIENTRY
NtUserSelectPalette(
    _In_ HDC hDC,
    _In_ HPALETTE hpal,
    _In_ BOOL ForceBackground)
{
    PW32K_PALETTE Palette, Previous;
    HPALETTE Result;
    PW32K_DC Dc;

    UNREFERENCED_PARAMETER(ForceBackground);
    /* TODO: the foreground (primary) palette of a palette-managed device */
    Palette = W32kReferenceLogicalPalette(hpal);
    if (Palette == NULL)
        return NULL;
    Dc = W32kLockDcQuiet(hDC);
    if (Dc == NULL)
    {
        W32kDereferenceGdiObject(Palette);
        return NULL;
    }
    ASSERT(Dc->Palette != NULL);
    Previous = Dc->Palette;
    W32kSelectGdiObject(Palette);
    Dc->Palette = Palette;
    Result = (HPALETTE)W32kStockAwareHandle(&Previous->Header);
    W32kUnlockDc(Dc);
    W32kUnselectGdiObject(Previous);
    return Result;
}

UINT
APIENTRY
NtUserRealizePalette(
    _In_ HDC hDC)
{
    PW32K_DC Dc = W32kLockDc(hDC);

    if (Dc == NULL)
        return 0;
    ASSERT(Dc->Palette != NULL);
    W32kUnlockDc(Dc);
    /* TODO: realize into the system palette and send WM_PALETTECHANGED on a palette-managed (8 bpp) device */
    return 0;
}

BOOL
APIENTRY
NtGdiUpdateColors(
    _In_ HDC Handle)
{
    PW32K_DC Dc;
    INT Size;

    Dc = W32kLockDcQuiet(Handle);
    if (Dc == NULL)
        return FALSE;
    Size = W32kDcGetDeviceCaps(Dc, SIZEPALETTE);
    W32kUnlockDc(Dc);
    if (Size == 0)
        return FALSE;
    /* TODO: remap the pixels of the DC's window to the realized palette on a palette-managed (8 bpp) device */
    return TRUE;
}

BOOL
APIENTRY
NtGdiSetMagicColors(
    _In_ HDC Handle,
    _In_ PALETTEENTRY Color,
    _In_ ULONG Index)
{
    PW32K_DC Dc;

    UNREFERENCED_PARAMETER(Color);
    UNREFERENCED_PARAMETER(Index);
    Dc = W32kReferenceDc(Handle);
    if (Dc == NULL)
        return FALSE;
    W32kDereferenceGdiObject(Dc);
    /* TODO: store the magic colors in the system palette of a palette-managed (8 bpp) device */
    return TRUE;
}
