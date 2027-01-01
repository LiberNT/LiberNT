/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Logical colour spaces and their selection into DCs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "gdip.h"

PW32K_COLORSPACE
W32kReferenceColorSpace(
    _In_opt_ HANDLE Handle)
{
    PW32K_GDI_OBJECT Object = W32kReferenceGdiHandle(Handle, W32kGdiTypeColorSpace);

    return Object != NULL ? CONTAINING_RECORD(Object, W32K_COLORSPACE, Header) : NULL;
}

HANDLE
APIENTRY
NtGdiCreateColorSpace(
    _In_ PLOGCOLORSPACEEXW Logical)
{
    LOGCOLORSPACEEXW Captured;
    PW32K_COLORSPACE ColorSpace;
    HANDLE Handle;

    _SEH2_TRY
    {
        ProbeForRead(Logical, sizeof(*Logical), sizeof(ULONG));
        Captured = *Logical;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        _SEH2_YIELD(return NULL);
    }
    _SEH2_END;

    /* FIXME: the checks on the version, size and colour space type and their last errors stand in until measured */
    if (Captured.lcsColorSpace.lcsSignature != LCS_SIGNATURE)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    Captured.lcsColorSpace.lcsFilename[MAX_PATH - 1] = UNICODE_NULL;

    ColorSpace = W32kCreateGdiObject(W32kGdiTypeColorSpace, sizeof(*ColorSpace), 0, &Handle);
    if (ColorSpace == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    ColorSpace->Logical = Captured;
    W32kDereferenceGdiObject(ColorSpace);
    return Handle;
}

BOOL
APIENTRY
NtGdiDeleteColorSpace(
    _In_ HANDLE Handle)
{
    if (!W32kDeleteGdiHandle(Handle, W32kGdiTypeColorSpace))
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    return TRUE;
}

BOOL
APIENTRY
NtGdiSetColorSpace(
    _In_ HDC Handle,
    _In_ HCOLORSPACE ColorSpaceHandle)
{
    PW32K_COLORSPACE ColorSpace, Previous;
    W32K_DC_ATTR Attr;
    PW32K_DC Dc;

    ColorSpace = W32kReferenceColorSpace(ColorSpaceHandle);
    if (ColorSpace == NULL)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
    {
        W32kDereferenceGdiObject(ColorSpace);
        return FALSE;
    }
    Previous = Dc->ColorSpace;
    Dc->ColorSpace = ColorSpace;
    W32kDcReadAttr(Dc, &Attr);
    Attr.ColorSpace = HandleToUlong(ColorSpace->Header.Handle);
    W32kDcWriteAttr(Dc, &Attr);
    W32kUnlockDc(Dc);
    if (Previous != NULL)
        W32kDereferenceGdiObject(Previous);
    return TRUE;
}

ULONG_PTR
APIENTRY
NtGdiGetColorSpaceforBitmap(
    _In_ HBITMAP Handle)
{
    PW32K_BITMAP Bitmap;

    Bitmap = W32kReferenceBitmapInfo(Handle);
    if (Bitmap == NULL)
        return 0;
    /* TODO: the colour space a BITMAPV4HEADER or BITMAPV5HEADER gives a DIB; until then no bitmap has one */
    W32kDereferenceGdiObject(Bitmap);
    return 0;
}

#define W32K_ICM_SET_MODE 1
#define W32K_ICM_SET_CALIBRATE_MODE 2
#define W32K_ICM_SET_COLOR_MODE 3
#define W32K_ICM_CHECK_COLOR_MODE 4

/* FIXME: ICM_ON is recorded but no colour transform is applied, which matches only an sRGB display */
BOOL
APIENTRY
NtGdiSetIcmMode(
    _In_ HDC Handle,
    _In_ ULONG Command,
    _In_ ULONG Mode)
{
    W32K_DC_ATTR Attr;
    PW32K_DC Dc;

    if (Command != W32K_ICM_SET_MODE)
    {
        /* TODO: ICM_SET_CALIBRATE_MODE, ICM_SET_COLOR_MODE and ICM_CHECK_COLOR_MODE, once colour transforms exist */
        W32kSetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }
    if (Mode != ICM_ON && Mode != ICM_OFF && Mode != ICM_DONE_OUTSIDEDC)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    W32kDcReadAttr(Dc, &Attr);
    Attr.IcmMode = Mode;
    W32kDcWriteAttr(Dc, &Attr);
    W32kUnlockDc(Dc);
    return TRUE;
}

/* TODO: device colour management; LiberNT has no kernel colour transform, so the services below fail as with ICM off */
HANDLE
APIENTRY
NtGdiCreateColorTransform(
    _In_ HDC Handle,
    _In_ LPLOGCOLORSPACEW ColorSpace,
    _In_reads_bytes_opt_(SourceSize) PVOID SourceProfile,
    _In_ ULONG SourceSize,
    _In_reads_bytes_opt_(DestinationSize) PVOID DestinationProfile,
    _In_ ULONG DestinationSize,
    _In_reads_bytes_opt_(TargetSize) PVOID TargetProfile,
    _In_ ULONG TargetSize)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(ColorSpace);
    UNREFERENCED_PARAMETER(SourceProfile);
    UNREFERENCED_PARAMETER(SourceSize);
    UNREFERENCED_PARAMETER(DestinationProfile);
    UNREFERENCED_PARAMETER(DestinationSize);
    UNREFERENCED_PARAMETER(TargetProfile);
    UNREFERENCED_PARAMETER(TargetSize);
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return NULL;
}

BOOL
APIENTRY
NtGdiDeleteColorTransform(
    _In_ HDC Handle,
    _In_ HANDLE Transform)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Transform);
    W32kSetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

BOOL
APIENTRY
NtGdiCheckBitmapBits(
    _In_ HDC Handle,
    _In_ HANDLE Transform,
    _In_ PVOID Bits,
    _In_ ULONG Format,
    _In_ DWORD Width,
    _In_ DWORD Height,
    _In_ DWORD Stride,
    _Out_writes_bytes_(Width * Height) PBYTE Results)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Transform);
    UNREFERENCED_PARAMETER(Bits);
    UNREFERENCED_PARAMETER(Format);
    UNREFERENCED_PARAMETER(Width);
    UNREFERENCED_PARAMETER(Height);
    UNREFERENCED_PARAMETER(Stride);
    UNREFERENCED_PARAMETER(Results);
    W32kSetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

ULONG
APIENTRY
NtGdiColorCorrectPalette(
    _In_ HDC Handle,
    _In_ HPALETTE Palette,
    _In_ ULONG First,
    _In_ ULONG Count,
    _Inout_updates_(Count) PALETTEENTRY *Entries,
    _In_ ULONG Command)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Palette);
    UNREFERENCED_PARAMETER(First);
    UNREFERENCED_PARAMETER(Count);
    UNREFERENCED_PARAMETER(Entries);
    UNREFERENCED_PARAMETER(Command);
    return 0;
}
