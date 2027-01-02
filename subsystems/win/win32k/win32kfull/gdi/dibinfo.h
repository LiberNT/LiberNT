/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private declarations of the device-independent bitmap descriptions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "draw.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#ifndef CBM_CREATDIB
#define CBM_CREATDIB 2
#endif
#ifndef DIB_PAL_INDICES
#define DIB_PAL_INDICES 2
#endif

#define W32K_DIB_ALLOW_COMPRESSION 0x00000001UL
#define W32K_DIB_ANY_HEIGHT 0x00000002UL
#define W32K_DIB_ANY_RLE_SIZE 0x00000004UL
#define W32K_DIB_DEFAULT_PALETTE 0x00000008UL
#define W32K_DIB_SAME_FORMAT 0x00000010UL
#define W32K_DIB_INDEX_TABLE 0x00000020UL
#define W32K_DIB_ANY_PLANES 0x00000040UL

FORCEINLINE
UINT
W32kDibRows(
    _In_ LONG Height)
{
    return Height < 0 ? 0U - (UINT)Height : (UINT)Height;
}

typedef union _W32K_DIB_INFO
{
    BITMAPINFO Info;
    UCHAR Buffer[offsetof(BITMAPINFO, bmiColors) + 256 * sizeof(RGBQUAD)];
} W32K_DIB_INFO, *PW32K_DIB_INFO;

UINT W32kDibStride(_In_ LONG Width, _In_ UINT BitCount);
UINT W32kDibImageSize(_In_ const BITMAPINFOHEADER *Header);
BOOL W32kDibValidFormat(_In_ const BITMAPINFOHEADER *info, _In_ ULONG flags);
BOOL W32kDibHeaderFromUser(_Out_ BITMAPINFOHEADER *dst, _In_ const BITMAPINFOHEADER *info);
BOOL W32kDibInfoFromUser(_Out_ BITMAPINFO *dst, _In_ const BITMAPINFO *info, _In_ UINT coloruse,
                         _In_ ULONG flags);
BOOL W32kCaptureDibInfo(_Out_ PW32K_DIB_INFO Info, _In_ const BITMAPINFO *User, _In_ UINT ColorUse, _In_ UINT MaxInfo,
                        _In_ ULONG Flags);

typedef struct _W32K_DIB_SOURCE
{
    W32K_DIB_INFO Info;
    PVOID Bits;
    HSURF Handle;
    SURFOBJ *Surface;
    HPALETTE PaletteHandle;
    PW32K_PALETTE Palette;
    BOOLEAN Clipped;
    W32K_RGN Runs;
} W32K_DIB_SOURCE, *PW32K_DIB_SOURCE;

BOOL W32kOpenDibSource(_Out_ PW32K_DIB_SOURCE Source, _In_ const BITMAPINFO *User, _In_ UINT ColorUse,
                       _In_ UINT MaxInfo, _In_opt_ PW32K_PALETTE DcPalette, _In_ const VOID *Bits, _In_ UINT MaxBits,
                       _In_ ULONG Rows);
BOOL W32kOpenCapturedDibSource(_Inout_ PW32K_DIB_SOURCE Source, _In_ UINT ColorUse, _In_opt_ PW32K_PALETTE DcPalette,
                               _In_ const VOID *Bits, _In_ UINT MaxBits, _In_ ULONG Rows);
BOOL W32kDibColorsFromPalColors(_Inout_ PBITMAPINFO Info, _In_ PW32K_PALETTE Palette);
ULONG W32kDibFormat(_In_ UINT BitCount);
HPALETTE W32kCreateDibPalette(_In_ const BITMAPINFO *Info, _In_reads_opt_(3) const DWORD *Bitfields);
VOID W32kDibBitfields(_In_ const BITMAPINFO *Info, _Out_writes_(3) DWORD *Bitfields);
HBITMAP APIENTRY NtGdiCreateCompatibleBitmap(_In_ HDC hdc, _In_ INT cx, _In_ INT cy);
BOOL W32kBltRuns(_Inout_ PW32K_DRAW Draw, _In_ PW32K_DIB_SOURCE Dib, _In_ const RECT *DstVis, _In_ const RECT *SrcVis,
                 _In_ UINT First, _In_opt_ XLATEOBJ *Xlate);
INT W32kSetDIBitsToBitmap(_In_opt_ HDC Handle, _In_ PW32K_BITMAP Bitmap, _In_ UINT StartScan, _In_ UINT Lines,
                          _In_ const VOID *Bits, _In_ const BITMAPINFO *Info, _In_ UINT ColorUse, _In_ ULONG Flags);
VOID W32kCloseDibSource(_Inout_ PW32K_DIB_SOURCE Source);
BOOLEAN W32kDecodeRle(_In_ const BITMAPINFOHEADER *Header, _In_reads_bytes_(InputSize) const UCHAR *Input,
                      _In_ ULONG InputSize, _Out_writes_bytes_(OutputSize) PUCHAR Output, _In_ ULONG OutputSize,
                      _Inout_ PW32K_RGN Runs);
