/*
 * PROJECT:     LiberNT Radeon WDDM miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Internal WDDM/softgpu_engine structures for radeon.sys
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#pragma once

#include <libernt/radeon_umd.h>
#include "glue/radeon_glue.h"

#define RADEON_TAG                  'ndaR'
#define RADEON_DEVICE_MAGIC         0x52414444UL
#define RADEON_WORKING_SURFACE_CNT  16
#define RADEON_CURSOR_VRAM_BYTES    0x10000ULL /* 64 KiB (2x 16 KiB ping-pong 64x64x32 slots) */
#define RADEON_CURSOR_SLOT_BYTES    0x4000ULL  /* 16 KiB per 64x64x32 ARGB cursor */
#define RADEON_SCANOUT_MAX_SLOTS    3UL
#define RADEON_SHARED_BO_MAX_REFS   1024UL

typedef struct _RADEON_SHARED_BO_REF
{
    PVOID ClientFile;
    ULONG FlinkName;
    ULONG RefCount;
} RADEON_SHARED_BO_REF, *PRADEON_SHARED_BO_REF;

typedef struct _RADEON_KMD_FILE
{
    ULONG Magic;
    PVOID File;
    EX_RUNDOWN_REF Rundown;
} RADEON_KMD_FILE, *PRADEON_KMD_FILE;

typedef struct _RADEON_CONTEXT
{
    PSOFTGPU_DEVICE Device;
    DXGK_INTERFACE Dxgk;
    FAST_MUTEX GpuMutex;
    KSPIN_LOCK ScanoutStateLock;
    EX_RUNDOWN_REF ScanoutRundown;
    EX_RUNDOWN_REF EscapeRundown;
    PVOID GpuCore;
    BOOLEAN DriverInitialized;
    USHORT VendorId;
    USHORT DeviceId;
    USHORT SubsysVendorId;
    USHORT SubsysDeviceId;
    UCHAR RevisionId;
    UCHAR BusNumber;
    UCHAR DeviceNumber;
    UCHAR FunctionNumber;
    ULONG DomainNumber;
    ULONGLONG Bar2CpuOffset;
    BOOLEAN HasBar2CpuOffset;
    ULONGLONG Bar2RawBase;
    ULONGLONG Bar2Length;
    PHYSICAL_ADDRESS Bar0Physical;
    ULONGLONG Bar0Length;
    ULONGLONG ScanoutVramReserve;
    BOOLEAN HwModesetActive;
    PVOID MappedRomCopy;
    SIZE_T MappedRomSize;
    PHYSICAL_ADDRESS GopPhysical;
    ULONG GopPitch;
    ULONG GopWidth;
    ULONG GopHeight;
    ULONG GopBytesPerPixel;
    BOOLEAN GopDirect32;
    ULONG GopChannel[3][256];
    ULONGLONG GopSize;
    PUCHAR GopVa;
    PULONG ScanoutShadow;
    PULONG ScanoutCommitted;
    BOOLEAN ScanoutCommittedValid;
    ULONG ScanoutCommittedGen;
    SIZE_T ScanoutShadowSize;
    ULONG ModeWidth;
    ULONG ModeHeight;
    BOOLEAN DirectScanoutActive;
    PVOID DirectScanoutOwnerFile;
    ULONG DirectScanoutSlotCount;
    ULONG DirectScanoutNextSlot;
    ULONG DirectScanoutModeGen;
    ULONGLONG DirectScanoutSlotStride;
    ULONGLONG CursorVramOffset;
    ULONG CursorSlot;
    ULONG CursorUploadedGen;
    KSPIN_LOCK SharedBoLock;
    RADEON_SHARED_BO_REF SharedBoRefs[RADEON_SHARED_BO_MAX_REFS];
} RADEON_CONTEXT, *PRADEON_CONTEXT;

static inline VOID
RadeonFastCopy64(
    _Out_writes_bytes_(Bytes) VOID *Dst,
    _In_reads_bytes_(Bytes) const VOID *Src,
    _In_ SIZE_T Bytes)
{
    PUCHAR D = (PUCHAR)Dst;
    const UCHAR *S = (const UCHAR *)Src;

    if (Bytes >= 16 && (((ULONG_PTR)D & 7U) == ((ULONG_PTR)S & 7U)))
    {
        SIZE_T Lead = (8U - ((ULONG_PTR)D & 7U)) & 7U;
        while (Lead--)
        {
            *D++ = *S++;
            --Bytes;
        }
        {
            PULONGLONG D64 = (PULONGLONG)D;
            const ULONGLONG *S64 = (const ULONGLONG *)S;
            while (Bytes >= 64)
            {
                ULONGLONG v0 = S64[0], v1 = S64[1], v2 = S64[2], v3 = S64[3];
                ULONGLONG v4 = S64[4], v5 = S64[5], v6 = S64[6], v7 = S64[7];
                D64[0] = v0; D64[1] = v1; D64[2] = v2; D64[3] = v3;
                D64[4] = v4; D64[5] = v5; D64[6] = v6; D64[7] = v7;
                D64 += 8;
                S64 += 8;
                Bytes -= 64;
            }
            while (Bytes >= 8)
            {
                *D64++ = *S64++;
                Bytes -= 8;
            }
            D = (PUCHAR)D64;
            S = (const UCHAR *)S64;
        }
    }
    else if (Bytes >= 8 && (((ULONG_PTR)D & 3U) == 0) && (((ULONG_PTR)S & 3U) == 0))
    {
        if (((ULONG_PTR)D & 7U) != 0 && Bytes >= 4)
        {
            *(PULONG)D = *(const ULONG *)S;
            D += 4;
            S += 4;
            Bytes -= 4;
        }
        {
            PULONGLONG D64 = (PULONGLONG)D;
            const ULONG *S32 = (const ULONG *)S;
            while (Bytes >= 64)
            {
                ULONGLONG v0 = (ULONGLONG)S32[0]  | ((ULONGLONG)S32[1]  << 32);
                ULONGLONG v1 = (ULONGLONG)S32[2]  | ((ULONGLONG)S32[3]  << 32);
                ULONGLONG v2 = (ULONGLONG)S32[4]  | ((ULONGLONG)S32[5]  << 32);
                ULONGLONG v3 = (ULONGLONG)S32[6]  | ((ULONGLONG)S32[7]  << 32);
                ULONGLONG v4 = (ULONGLONG)S32[8]  | ((ULONGLONG)S32[9]  << 32);
                ULONGLONG v5 = (ULONGLONG)S32[10] | ((ULONGLONG)S32[11] << 32);
                ULONGLONG v6 = (ULONGLONG)S32[12] | ((ULONGLONG)S32[13] << 32);
                ULONGLONG v7 = (ULONGLONG)S32[14] | ((ULONGLONG)S32[15] << 32);
                D64[0] = v0; D64[1] = v1; D64[2] = v2; D64[3] = v3;
                D64[4] = v4; D64[5] = v5; D64[6] = v6; D64[7] = v7;
                D64 += 8;
                S32 += 16;
                Bytes -= 64;
            }
            while (Bytes >= 8)
            {
                *D64++ = (ULONGLONG)S32[0] | ((ULONGLONG)S32[1] << 32);
                S32 += 2;
                Bytes -= 8;
            }
            D = (PUCHAR)D64;
            S = (const UCHAR *)S32;
        }
    }

    while (Bytes >= 4 && ((((ULONG_PTR)D | (ULONG_PTR)S) & 3U) == 0))
    {
        *(PULONG)D = *(const ULONG *)S;
        D += 4;
        S += 4;
        Bytes -= 4;
    }
    while (Bytes--)
        *D++ = *S++;
}

static inline ULONG
RadeonAlignedScanoutPitch(
    _In_ ULONG Width)
{
    return ((Width + 63UL) & ~63UL) * 4UL;
}

static inline VOID
RadeonComputeDirectScanoutLayout(
    _In_ ULONGLONG ReserveSize,
    _In_ ULONG HwPitch,
    _In_ ULONG Height,
    _Out_ PULONGLONG OutCursorOffset,
    _Out_ PULONGLONG OutSlotStride,
    _Out_ PULONG OutSlotCount)
{
    ULONGLONG Usable;
    ULONGLONG VisibleBytes;
    ULONGLONG Stride;
    ULONG Slots;

    *OutCursorOffset = 0;
    *OutSlotStride = 0;
    *OutSlotCount = 0;

    if (ReserveSize <= RADEON_CURSOR_VRAM_BYTES || HwPitch == 0 || Height == 0)
        return;

    Usable = (ReserveSize - RADEON_CURSOR_VRAM_BYTES) & ~0xFFFULL;
    VisibleBytes = (ULONGLONG)HwPitch * (ULONGLONG)Height;
    if (VisibleBytes == 0 || VisibleBytes > Usable)
        return;

    Stride = (VisibleBytes + 0xFFFFULL) & ~0xFFFFULL;
    if (Stride == 0 || Stride > Usable)
        Stride = (VisibleBytes + 0xFFFULL) & ~0xFFFULL;
    if (Stride == 0 || Stride > Usable)
        return;

    Slots = (ULONG)(Usable / Stride);
    if (Slots > RADEON_SCANOUT_MAX_SLOTS)
        Slots = RADEON_SCANOUT_MAX_SLOTS;

    *OutCursorOffset = Usable;
    *OutSlotStride = Stride;
    *OutSlotCount = Slots;
}

NTSTATUS
RadeonStart(
    _Inout_ PRADEON_CONTEXT Context,
    _In_ const DXGK_DEVICE_INFO *Information);

VOID
RadeonStop(
    _Inout_ PRADEON_CONTEXT Context);

NTSTATUS
RadeonHandleEscape(
    _Inout_ PRADEON_CONTEXT Context,
    _In_ CONST DXGKARG_ESCAPE *Escape);

VOID
RadeonSharedBoCleanupClient(
    _Inout_ PRADEON_CONTEXT Context,
    _In_ PVOID ClientFile);
