/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GDI engine surfaces: bitmaps, device surfaces and their pixels
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "engp.h"

#define W32K_SURFACE_BITMAP_FLAGS (BMF_TOPDOWN | BMF_NOZEROINIT | BMF_DONTCACHE | BMF_USERMEM | BMF_KMSECTION | \
                                   BMF_NOTSYSMEM | BMF_WINDOW_BLT)

ULONG
NTAPI
W32kEngBitsPerPixel(
    _In_ ULONG Format)
{
    switch (Format)
    {
        case BMF_1BPP:
            return 1;
        case BMF_4BPP:
            return 4;
        case BMF_8BPP:
            return 8;
        case BMF_16BPP:
            return 16;
        case BMF_24BPP:
            return 24;
        case BMF_32BPP:
            return 32;
        default:
            return 0;
    }
}

ULONG
NTAPI
W32kEngStride(
    _In_ ULONG Format,
    _In_ LONG Width)
{
    ULONGLONG Bits;

    ASSERT(Width >= 0);
    Bits = (ULONGLONG)(ULONG)Width * W32kEngBitsPerPixel(Format);
    Bits = (Bits + 31) & ~(ULONGLONG)31;
    if (Bits / 8 > MAXLONG)
        return 0;
    return (ULONG)(Bits / 8);
}

static
PUCHAR
W32kEngScanline(
    _In_ SURFOBJ *Surface,
    _In_ LONG Y)
{
    ASSERT(Surface->pvScan0 != NULL);
    ASSERT(Y >= 0 && Y < Surface->sizlBitmap.cy);
    return (PUCHAR)Surface->pvScan0 + (LONG_PTR)Y * Surface->lDelta;
}

ULONG
NTAPI
W32kEngGetPixel(
    _In_ SURFOBJ *Surface,
    _In_ LONG X,
    _In_ LONG Y)
{
    PUCHAR Line = W32kEngScanline(Surface, Y);

    ASSERT(X >= 0 && X < Surface->sizlBitmap.cx);
    switch (Surface->iBitmapFormat)
    {
        case BMF_1BPP:
            return (Line[X >> 3] >> (7 - (X & 7))) & 1;
        case BMF_4BPP:
            return (X & 1) ? (Line[X >> 1] & 0x0F) : (Line[X >> 1] >> 4);
        case BMF_8BPP:
            return Line[X];
        case BMF_16BPP:
            return ((PUSHORT)Line)[X];
        case BMF_24BPP:
            Line += X * 3;
            return Line[0] | ((ULONG)Line[1] << 8) | ((ULONG)Line[2] << 16);
        case BMF_32BPP:
            return ((PULONG)Line)[X];
        default:
            ASSERT(FALSE);
            return 0;
    }
}

VOID
NTAPI
W32kEngPutPixel(
    _In_ SURFOBJ *Surface,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ ULONG Color)
{
    PUCHAR Line = W32kEngScanline(Surface, Y);
    UCHAR Shift;

    ASSERT(X >= 0 && X < Surface->sizlBitmap.cx);
    switch (Surface->iBitmapFormat)
    {
        case BMF_1BPP:
            Shift = (UCHAR)(7 - (X & 7));
            Line[X >> 3] = (UCHAR)((Line[X >> 3] & ~(1 << Shift)) | ((Color & 1) << Shift));
            break;
        case BMF_4BPP:
            if (X & 1)
                Line[X >> 1] = (UCHAR)((Line[X >> 1] & 0xF0) | (Color & 0x0F));
            else
                Line[X >> 1] = (UCHAR)((Line[X >> 1] & 0x0F) | ((Color & 0x0F) << 4));
            break;
        case BMF_8BPP:
            Line[X] = (UCHAR)Color;
            break;
        case BMF_16BPP:
            ((PUSHORT)Line)[X] = (USHORT)Color;
            break;
        case BMF_24BPP:
            Line += X * 3;
            Line[0] = (UCHAR)Color;
            Line[1] = (UCHAR)(Color >> 8);
            Line[2] = (UCHAR)(Color >> 16);
            break;
        case BMF_32BPP:
            ((PULONG)Line)[X] = Color;
            break;
        default:
            ASSERT(FALSE);
            break;
    }
}

W32K_PIXEL_LOOP
VOID
NTAPI
W32kEngReadRun(
    _In_ SURFOBJ *Surface,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ LONG Count,
    _Out_writes_(Count) PULONG Colors)
{
    const UCHAR *Line = W32kEngScanline(Surface, Y);
    LONG Index;

    ASSERT(Count > 0);
    ASSERT(X >= 0 && X <= Surface->sizlBitmap.cx - Count);
    switch (Surface->iBitmapFormat)
    {
        case BMF_1BPP:
            for (Index = 0; Index < Count && ((X + Index) & 7) != 0; Index++)
                Colors[Index] = (Line[(X + Index) >> 3] >> (7 - ((X + Index) & 7))) & 1;
            for (; Index <= Count - 8; Index += 8)
            {
                ULONG Bits = Line[(X + Index) >> 3], Bit;

                for (Bit = 0; Bit < 8; Bit++)
                    Colors[Index + Bit] = (Bits >> (7 - Bit)) & 1;
            }
            for (; Index < Count; Index++)
                Colors[Index] = (Line[(X + Index) >> 3] >> (7 - ((X + Index) & 7))) & 1;
            break;
        case BMF_4BPP:
            for (Index = 0; Index < Count; Index++)
                Colors[Index] = (Line[(X + Index) >> 1] >> (((X + Index) & 1) ? 0 : 4)) & 0x0F;
            break;
        case BMF_8BPP:
            for (Index = 0; Index < Count; Index++)
                Colors[Index] = Line[X + Index];
            break;
        case BMF_16BPP:
            for (Index = 0; Index < Count; Index++)
                Colors[Index] = ((const USHORT *)Line)[X + Index];
            break;
        case BMF_24BPP:
            Line += (SIZE_T)X * 3;
            for (Index = 0; Index < Count; Index++)
                Colors[Index] = Line[Index * 3] | ((ULONG)Line[Index * 3 + 1] << 8) | ((ULONG)Line[Index * 3 + 2] << 16);
            break;
        case BMF_32BPP:
            RtlCopyMemory(Colors, (const ULONG *)Line + X, (SIZE_T)Count * sizeof(ULONG));
            break;
        default:
            ASSERT(FALSE);
            RtlZeroMemory(Colors, (SIZE_T)Count * sizeof(ULONG));
            break;
    }
}

W32K_PIXEL_LOOP
VOID
NTAPI
W32kEngWriteRun(
    _In_ SURFOBJ *Surface,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ LONG Count,
    _In_reads_(Count) const ULONG *Colors)
{
    PUCHAR Line = W32kEngScanline(Surface, Y);
    LONG Index;

    ASSERT(Count > 0);
    ASSERT(X >= 0 && X <= Surface->sizlBitmap.cx - Count);
    switch (Surface->iBitmapFormat)
    {
        case BMF_8BPP:
            for (Index = 0; Index < Count; Index++)
                Line[X + Index] = (UCHAR)Colors[Index];
            break;
        case BMF_16BPP:
            for (Index = 0; Index < Count; Index++)
                ((PUSHORT)Line)[X + Index] = (USHORT)Colors[Index];
            break;
        case BMF_24BPP:
            Line += (SIZE_T)X * 3;
            for (Index = 0; Index < Count; Index++)
            {
                Line[Index * 3] = (UCHAR)Colors[Index];
                Line[Index * 3 + 1] = (UCHAR)(Colors[Index] >> 8);
                Line[Index * 3 + 2] = (UCHAR)(Colors[Index] >> 16);
            }
            break;
        case BMF_32BPP:
            RtlCopyMemory((PULONG)Line + X, Colors, (SIZE_T)Count * sizeof(ULONG));
            break;
        default:
            for (Index = 0; Index < Count; Index++)
                W32kEngPutPixel(Surface, X + Index, Y, Colors[Index]);
            break;
    }
}

static
PVOID
W32kEngAllocateUserBits(
    _In_ SIZE_T Size)
{
    PVOID Base = NULL;
    SIZE_T RegionSize = Size;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Size != 0);

    if (PsGetCurrentProcess() == PsInitialSystemProcess)
        return NULL;
    Status = ZwAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &RegionSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
        return NULL;
    ASSERT(Base != NULL);
    ASSERT(RegionSize >= Size);
    return Base;
}

static
VOID
W32kEngFreeUserBits(
    _In_ PEPROCESS Process,
    _In_ PVOID Bits)
{
    KAPC_STATE ApcState;
    SIZE_T RegionSize = 0;
    PVOID Base = Bits;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Bits != NULL);

    KeStackAttachProcess(&Process->Pcb, &ApcState);
    Status = ZwFreeVirtualMemory(NtCurrentProcess(), &Base, &RegionSize, MEM_RELEASE);
    KeUnstackDetachProcess(&ApcState);
    if (!NT_SUCCESS(Status))
        DPRINT("Freeing the user bits %p of an exited process: 0x%lx\n", Bits, Status);
    ObDereferenceObject(Process);
}

static
VOID
NTAPI
W32kEngCleanupSurface(
    _Inout_ PW32K_GDI_OBJECT Object)
{
    PW32K_SURFACE Surface = CONTAINING_RECORD(Object, W32K_SURFACE, Header);

    PAGED_CODE();

    if (Surface->BitmapCleanup != NULL)
    {
        Surface->BitmapCleanup(Object);
        return;
    }
    if (Surface->OwnedBits != NULL && Surface->UserBitsProcess != NULL)
    {
        W32kEngFreeUserBits(Surface->UserBitsProcess, Surface->OwnedBits);
        Surface->OwnedBits = NULL;
        Surface->UserBitsProcess = NULL;
        return;
    }
    if (Surface->OwnedBits != NULL)
    {
        ExFreePoolWithTag(Surface->OwnedBits, W32K_TAG_SURFACE);
        Surface->OwnedBits = NULL;
    }
}

VOID
W32kEngInitializeSurfaces(VOID)
{
    PAGED_CODE();
    W32kRegisterGdiCleanup(W32kGdiTypeSurface, W32kEngCleanupSurface);
}

static
VOID
W32kEngSetSurfaceBits(
    _Inout_ SURFOBJ *SurfObj,
    _In_opt_ PVOID Scan0,
    _In_ LONG Delta)
{
    ULONG Stride = (ULONG)(Delta < 0 ? -(LONGLONG)Delta : Delta);

    SurfObj->pvScan0 = Scan0;
    SurfObj->lDelta = Delta;
    if (Scan0 == NULL)
    {
        SurfObj->pvBits = NULL;
        SurfObj->cjBits = 0;
        return;
    }

    SurfObj->cjBits = Stride * (ULONG)SurfObj->sizlBitmap.cy;
    if (Delta < 0 && SurfObj->sizlBitmap.cy != 0)
        SurfObj->pvBits = (PUCHAR)Scan0 + (LONG_PTR)(SurfObj->sizlBitmap.cy - 1) * Delta;
    else
        SurfObj->pvBits = Scan0;
}

static
HSURF
W32kEngCreateSurface(
    _In_ USHORT Type,
    _In_ DHSURF DeviceSurface,
    _In_ SIZEL Size,
    _In_ ULONG Format,
    _In_ FLONG Flags,
    _In_opt_ PVOID Bits,
    _In_ LONG Width)
{
    PW32K_SURFACE Surface;
    PW32K_BITMAP Bitmap;
    PVOID Owned = NULL;
    SIZE_T OwnedSize = 0;
    PEPROCESS UserProcess = NULL;
    HANDLE Handle;
    ULONG Stride;
    LONG Delta;

    PAGED_CODE();

    if (Size.cx < 0 || Size.cy < 0 || (Type == STYPE_BITMAP && W32kEngBitsPerPixel(Format) == 0))
        return NULL;

    if (Type == STYPE_BITMAP)
    {
        if (Bits == NULL)
        {
            Stride = W32kEngStride(Format, Size.cx);
            OwnedSize = (SIZE_T)Stride * (SIZE_T)Size.cy;
            if (Stride == 0 && Size.cx != 0)
                return NULL;
            if ((Size.cy != 0 && OwnedSize / (SIZE_T)Size.cy != Stride) || OwnedSize > MAXULONG)
                return NULL;
            if (OwnedSize != 0 && (Flags & BMF_USERMEM))
            {
                Owned = W32kEngAllocateUserBits(OwnedSize);
                if (Owned == NULL)
                    return NULL;
                UserProcess = PsGetCurrentProcess();
                ObReferenceObject(UserProcess);
            }
            else if (OwnedSize != 0)
            {
                Owned = ExAllocatePoolWithTag(PagedPool, OwnedSize, W32K_TAG_SURFACE);
                if (Owned == NULL)
                    return NULL;
                if (!(Flags & BMF_NOZEROINIT))
                    RtlZeroMemory(Owned, OwnedSize);
            }
            Bits = Owned;
        }
        else
        {
            Stride = (ULONG)(Width < 0 ? -(LONGLONG)Width : Width);
            if ((ULONGLONG)Stride * 8 < (ULONGLONG)(ULONG)Size.cx * W32kEngBitsPerPixel(Format) || Stride > MAXLONG ||
                (ULONGLONG)Stride * (ULONG)Size.cy > MAXULONG)
                return NULL;
        }
        Delta = (LONG)Stride;
    }
    else
    {
        Delta = 0;
    }

    Bitmap = W32kCreateGdiObject(W32kGdiTypeSurface, sizeof(*Bitmap), W32K_GDI_CREATE_PUBLIC | W32K_GDI_CREATE_ENGINE, &Handle);
    if (Bitmap == NULL)
    {
        if (UserProcess != NULL)
            W32kEngFreeUserBits(UserProcess, Owned);
        else if (Owned != NULL)
            ExFreePoolWithTag(Owned, W32K_TAG_SURFACE);
        return NULL;
    }

    Bitmap->Info.bmWidth = Size.cx;
    Bitmap->Info.bmHeight = Size.cy;
    Bitmap->Info.bmPlanes = 1;
    Bitmap->Info.bmBitsPixel = (WORD)W32kEngBitsPerPixel(Format);
    Bitmap->Info.bmWidthBytes = (LONG)((((ULONGLONG)(ULONG)Size.cx * Bitmap->Info.bmBitsPixel + 15) / 16) * 2);
    Surface = &Bitmap->Surface;
    Surface->OwnedBits = Owned;
    Surface->OwnedSize = OwnedSize;
    Surface->UserBitsProcess = UserProcess;
    Surface->SurfObj.dhsurf = DeviceSurface;
    Surface->SurfObj.hsurf = (HSURF)Handle;
    Surface->SurfObj.sizlBitmap = Size;
    Surface->SurfObj.iUniq = 1;
    Surface->SurfObj.iBitmapFormat = Format;
    Surface->SurfObj.iType = Type;
    Surface->SurfObj.fjBitmap = (USHORT)(Flags & W32K_SURFACE_BITMAP_FLAGS);
    if (Type == STYPE_BITMAP && Bits != NULL)
    {
        if (Flags & BMF_TOPDOWN)
            W32kEngSetSurfaceBits(&Surface->SurfObj, Bits, Delta);
        else
            W32kEngSetSurfaceBits(&Surface->SurfObj, (PUCHAR)Bits + (LONG_PTR)(Size.cy ? Size.cy - 1 : 0) * Delta,
                                  -Delta);
        ASSERT(Surface->SurfObj.pvBits == Bits);
    }

    W32kDereferenceGdiObject(Surface);
    return (HSURF)Handle;
}

ENGAPI
HBITMAP
APIENTRY
EngCreateBitmap(
    _In_ SIZEL Size,
    _In_ LONG Width,
    _In_ ULONG Format,
    _In_ FLONG Flags,
    _In_opt_ PVOID Bits)
{
    return (HBITMAP)W32kEngCreateSurface(STYPE_BITMAP, NULL, Size, Format, Flags, Bits, Width);
}

ENGAPI
HSURF
APIENTRY
EngCreateDeviceSurface(
    _In_ DHSURF DeviceSurface,
    _In_ SIZEL Size,
    _In_ ULONG FormatCompatible)
{
    return W32kEngCreateSurface(STYPE_DEVICE, DeviceSurface, Size, FormatCompatible, 0, NULL, 0);
}

ENGAPI
HBITMAP
APIENTRY
EngCreateDeviceBitmap(
    _In_ DHSURF DeviceSurface,
    _In_ SIZEL Size,
    _In_ ULONG FormatCompatible)
{
    return (HBITMAP)W32kEngCreateSurface(STYPE_DEVBITMAP, DeviceSurface, Size, FormatCompatible, 0, NULL, 0);
}

ENGAPI
HBITMAP
APIENTRY
EngCreateRedirectionDeviceBitmap(
    _In_ DHSURF DeviceSurface,
    _In_ SIZEL Size,
    _In_ ULONG FormatCompatible)
{
    return (HBITMAP)W32kEngCreateSurface(STYPE_DEVBITMAP, DeviceSurface, Size, FormatCompatible, 0, NULL, 0);
}

ENGAPI
BOOL
APIENTRY
EngDeleteSurface(
    _In_ _Post_ptr_invalid_ HSURF Surface)
{
    PAGED_CODE();
    return W32kDeleteEngineObject((HANDLE)Surface, W32kGdiTypeSurface);
}

ENGAPI
SURFOBJ *
APIENTRY
EngLockSurface(
    _In_ HSURF Handle)
{
    PW32K_SURFACE Surface;

    PAGED_CODE();
    Surface = W32kReferenceGdiHandle((HANDLE)Handle, W32kGdiTypeSurface);
    return Surface != NULL ? &Surface->SurfObj : NULL;
}

ENGAPI
VOID
APIENTRY
EngUnlockSurface(
    _In_ _Post_ptr_invalid_ SURFOBJ *SurfObj)
{
    PAGED_CODE();
    if (SurfObj != NULL)
        W32kDereferenceGdiObject(W32K_SURFACE_OF(SurfObj));
}

ENGAPI
BOOL
APIENTRY
EngAssociateSurface(
    _In_ HSURF Handle,
    _In_ HDEV Device,
    _In_ FLONG Hooks)
{
    PW32K_SURFACE Surface;
    PW32K_PDEV Pdev = (PW32K_PDEV)Device;

    PAGED_CODE();

    if (Pdev == NULL)
        return FALSE;
    Surface = W32kReferenceGdiHandle((HANDLE)Handle, W32kGdiTypeSurface);
    if (Surface == NULL)
        return FALSE;

    Surface->Pdev = Pdev;
    Surface->Hooks = Hooks & HOOK_FLAGS;
    Surface->SurfObj.hdev = Device;
    Surface->SurfObj.dhpdev = Pdev->DriverPdev;
    Surface->SurfObj.iUniq++;
    W32kDereferenceGdiObject(Surface);
    return TRUE;
}

ENGAPI
BOOL
APIENTRY
EngModifySurface(
    _In_ HSURF Handle,
    _In_ HDEV Device,
    _In_ FLONG Hooks,
    _In_ FLONG SurfaceFlags,
    _In_ DHSURF DeviceSurface,
    _In_ PVOID Scan0,
    _In_ LONG Delta,
    _Reserved_ PVOID Reserved)
{
    PW32K_SURFACE Surface;
    PW32K_PDEV Pdev = (PW32K_PDEV)Device;
    PVOID Owned;

    PAGED_CODE();

    if (Reserved != NULL || Pdev == NULL ||
        (SurfaceFlags & ~(MS_NOTSYSTEMMEMORY | MS_SHAREDACCESS | MS_CDDDEVICEBITMAP)) != 0)
        return FALSE;

    Surface = W32kReferenceGdiHandle((HANDLE)Handle, W32kGdiTypeSurface);
    if (Surface == NULL)
        return FALSE;

    if (Scan0 != NULL && (W32kEngBitsPerPixel(Surface->SurfObj.iBitmapFormat) == 0 || Delta == 0 ||
                          (ULONGLONG)(Delta < 0 ? -(LONGLONG)Delta : Delta) * (ULONG)Surface->SurfObj.sizlBitmap.cy > MAXULONG))
    {
        W32kDereferenceGdiObject(Surface);
        return FALSE;
    }

    Owned = Surface->OwnedBits;
    Surface->OwnedBits = NULL;
    Surface->OwnedSize = 0;
    Surface->Pdev = Pdev;
    Surface->Hooks = Hooks & HOOK_FLAGS;
    Surface->SurfaceFlags = SurfaceFlags;
    Surface->SurfObj.hdev = Device;
    Surface->SurfObj.dhpdev = Pdev->DriverPdev;
    Surface->SurfObj.dhsurf = DeviceSurface;
    if (SurfaceFlags & MS_NOTSYSTEMMEMORY)
        Surface->SurfObj.fjBitmap |= BMF_NOTSYSMEM;
    else
        Surface->SurfObj.fjBitmap &= ~BMF_NOTSYSMEM;
    if (Scan0 != NULL)
    {
        Surface->SurfObj.iType = STYPE_BITMAP;
        W32kEngSetSurfaceBits(&Surface->SurfObj, Scan0, Delta);
    }
    else
    {
        Surface->SurfObj.iType = Surface->SurfObj.iType == STYPE_DEVICE ? STYPE_DEVICE : STYPE_DEVBITMAP;
        W32kEngSetSurfaceBits(&Surface->SurfObj, NULL, 0);
    }
    Surface->SurfObj.iUniq++;
    W32kDereferenceGdiObject(Surface);

    if (Owned != NULL)
        ExFreePoolWithTag(Owned, W32K_TAG_SURFACE);
    return TRUE;
}
