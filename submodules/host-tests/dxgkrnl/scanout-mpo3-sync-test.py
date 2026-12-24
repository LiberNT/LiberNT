#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A scanout flip reaches the MPO3 DDI at interrupt level, or at PASSIVE_LEVEL only as the retry the miniport asked for
# COPYRIGHT:   Copyright 2026 LiberNT
#
# DXGKDDI_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY3 (Microsoft Learn): "This
# function is typically called at interrupt level"; a miniport asks to be
# called again at PASSIVE_LEVEL by returning STATUS_RETRY with PrePresentNeeded.
# DXGK_SETVIDPNSOURCEADDRESS_INPUT_FLAGS.RetryAtLowerIrql: "The scheduler sets
# this flag if the call is made at PASSIVE_LEVEL."
# DXGK_MULTIPLANE_OVERLAY_PLANE3.MaxImmediateFlipLine: -1 means the flip is
# never promoted and always waits for the next v-sync.
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'drivers/directx/dxgkrnl/present.c').read_text()

match = re.search(r'^DxgkpHasPrimaryScanout\(.*?^\}\n(.*?^DxgkpProgramScanoutViaMpo\(.*?^\}\n)', source, re.M | re.S)
if not match:
    raise RuntimeError('DxgkpProgramScanoutViaMpo not found in drivers/directx/dxgkrnl/present.c')
program = match.group(1)
retry_start = source.index('        if (Status == STATUS_RETRY && Mpo3Call.Args.OutputFlags.PrePresentNeeded)')
retry_end = source.index('\n        }', retry_start) + 10
retry = source[retry_start:retry_end]

fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char BOOLEAN, KIRQL;
typedef int LONG, NTSTATUS;
typedef unsigned int ULONG, UINT, D3DDDI_VIDEO_PRESENT_SOURCE_ID;
typedef unsigned short WORD;
typedef unsigned long long ULONG64;
typedef long long LONG64;
typedef void *PVOID, *HANDLE;
typedef union { struct { ULONG LowPart; LONG HighPart; } u; long long QuadPart; } LARGE_INTEGER, PHYSICAL_ADDRESS;
typedef struct { LONG left, top, right, bottom; } RECT;
#define VOID void
#define MAXULONG 0xFFFFFFFFU
#define TRUE 1
#define FALSE 0
#define NTAPI
#define _In_
#define _Inout_
#define _In_opt_
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_RETRY ((NTSTATUS)0x80000022)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_DELETE_PENDING ((NTSTATUS)0xC0000056)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define NT_SUCCESS(Status) ((NTSTATUS)(Status) >= 0)
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define DEVICE_LEVEL 10
#define DXGKDDI_INTERFACE_VERSION_WDDM2_1 0x7004
#define DXGKDDI_INTERFACE_VERSION 0xF003
#define ASSERT(Condition) do { if (!(Condition)) { printf("ASSERT %s\n", #Condition); abort(); } } while (0)
#define RtlZeroMemory(Destination, Length) memset((Destination), 0, (Length))
#define RTL_NUMBER_OF(Array) (sizeof(Array) / sizeof((Array)[0]))
#define DXGK_CB_FULL(Adapter, Name) ((Adapter)->Name)
#define _SEH2_TRY if (1)
#define _SEH2_EXCEPT(Filter) else
#define _SEH2_END
#define _SEH2_GetExceptionCode() STATUS_SUCCESS
typedef enum { D3DDDI_FLIPINTERVAL_IMMEDIATE = 0, D3DDDI_FLIPINTERVAL_ONE = 1 } D3DDDI_FLIPINTERVAL_TYPE;
#define D3DDDI_ROTATION_IDENTITY 1
#define DXGK_MULTIPLANE_OVERLAY_STRETCH_QUALITY_BILINEAR 1

typedef struct { HANDLE hAllocation; WORD SegmentId; PHYSICAL_ADDRESS SegmentAddress; } DXGK_PRIMARYCONTEXTDATA;
typedef struct { RECT SrcRect, DstRect, ClipRect; UINT Rotation; UINT StretchQuality; } DXGK_MULTIPLANE_OVERLAY_ATTRIBUTES3;
typedef struct { UINT Enabled : 1; UINT FlipImmediate : 1; UINT FlipOnNextVSync : 1; } DXGK_PLANE_SPECIFIC_INPUT_FLAGS;
typedef struct
{
    UINT LayerIndex;
    ULONG64 PresentId;
    DXGK_PLANE_SPECIFIC_INPUT_FLAGS InputFlags;
    struct { UINT Value; } OutputFlags;
    UINT MaxImmediateFlipLine;
    UINT ContextCount;
    DXGK_PRIMARYCONTEXTDATA **ppContextData;
    DXGK_MULTIPLANE_OVERLAY_ATTRIBUTES3 PlaneAttributes;
} DXGK_MULTIPLANE_OVERLAY_PLANE3;
typedef struct { RECT SrcRect, DstRect; UINT Rotation; } DXGK_MULTIPLANE_OVERLAY_POST_COMPOSITION;
typedef struct { UINT RetryAtLowerIrql : 1; } DXGK_SETVIDPNSOURCEADDRESS_INPUT_FLAGS;
typedef struct { union { struct { UINT PrePresentNeeded : 1; }; UINT Value; }; } DXGK_SETVIDPNSOURCEADDRESS_OUTPUT_FLAGS;
typedef struct
{
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
    DXGK_SETVIDPNSOURCEADDRESS_INPUT_FLAGS InputFlags;
    DXGK_SETVIDPNSOURCEADDRESS_OUTPUT_FLAGS OutputFlags;
    UINT PlaneCount;
    DXGK_MULTIPLANE_OVERLAY_PLANE3 **ppPlanes;
    DXGK_MULTIPLANE_OVERLAY_POST_COMPOSITION *pPostComposition;
} DXGKARG_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY3;
typedef struct { RECT SrcRect, DstRect, ClipRect; UINT Rotation; } DXGK_MULTIPLANE_OVERLAY_ATTRIBUTES;
typedef struct
{
    UINT LayerIndex;
    BOOLEAN Enabled;
    UINT AllocationSegment;
    PHYSICAL_ADDRESS AllocationAddress;
    HANDLE hAllocation;
    DXGK_MULTIPLANE_OVERLAY_ATTRIBUTES PlaneAttributes;
} DXGK_MULTIPLANE_OVERLAY_PLANE;
typedef struct
{
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
    UINT PlaneCount;
    DXGK_MULTIPLANE_OVERLAY_PLANE *pPlanes;
    struct { UINT FlipImmediate : 1; UINT FlipOnNextVSync : 1; } Flags;
} DXGKARG_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY;
typedef NTSTATUS (*PDXGKDDI_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY)(PVOID, DXGKARG_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY *);
typedef NTSTATUS (*PDXGKDDI_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY3)(PVOID, DXGKARG_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY3 *);
typedef BOOLEAN (NTAPI *PKSYNCHRONIZE_ROUTINE)(PVOID);

typedef struct
{
    PVOID MiniportDeviceContext;
    PDXGKDDI_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY3 DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3;
    PDXGKDDI_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay;
    volatile LONG64 VsyncScanoutSequence[32];
    volatile LONG64 ScanoutPendingUntil[32];
} DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
typedef struct { HANDLE MiniportHandle; UINT SegmentId; } DXGKVMM_ALLOCATION, *PDXGKVMM_ALLOCATION;

typedef struct
{
    BOOLEAN Synchronized;
    KIRQL Irql;
    UINT RetryAtLowerIrql;
    UINT OutputAtEntry, PlaneOutput, FlipLine;
    int KmdCalls;
} CALL_RECORD;

static KIRQL Irql = PASSIVE_LEVEL;
static BOOLEAN Synchronized;
static BOOLEAN AdmitKmdCall = TRUE;
static int KmdCalls;
static int Script;
static int CallCount;
static CALL_RECORD Calls[8];

static LONG64 InterlockedCompareExchange64(volatile LONG64 *Target, LONG64 Exchange, LONG64 Comparand)
{
    LONG64 Old = *Target;

    if (Old == Comparand)
        *Target = Exchange;
    return Old;
}

static LONG64 InterlockedExchange64(volatile LONG64 *Target, LONG64 Value)
{
    LONG64 Old = *Target;

    *Target = Value;
    return Old;
}

static KIRQL KeGetCurrentIrql(void)
{
    return Irql;
}

static BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER Adapter)
{
    (void)Adapter;
    if (!AdmitKmdCall)
        return FALSE;
    KmdCalls++;
    return TRUE;
}

static VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER Adapter)
{
    (void)Adapter;
    ASSERT(KmdCalls > 0);
    KmdCalls--;
}

static NTSTATUS DxgkSynchronizeScanoutExecution(PDXGKRNL_ADAPTER Adapter, PKSYNCHRONIZE_ROUTINE Routine, PVOID Context, BOOLEAN *ReturnValue)
{
    KIRQL Previous = Irql;

    (void)Adapter;
    ASSERT(!Synchronized);
    Synchronized = TRUE;
    Irql = DEVICE_LEVEL;
    *ReturnValue = Routine(Context);
    Irql = Previous;
    Synchronized = FALSE;
    return STATUS_SUCCESS;
}

static BOOLEAN DxgkPresentCorePostCompositionRects(ULONG Width, ULONG Height, RECT *Source, RECT *Destination)
{
    memset(Source, 0, sizeof(*Source));
    Source->right = (LONG)Width;
    Source->bottom = (LONG)Height;
    *Destination = *Source;
    return TRUE;
}

static NTSTATUS FakeMpo3(PVOID MiniportDeviceContext, DXGKARG_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY3 *Args)
{
    CALL_RECORD *Record;

    (void)MiniportDeviceContext;
    if (CallCount >= 8)
        abort();
    Record = &Calls[CallCount++];
    Record->Synchronized = Synchronized;
    Record->Irql = Irql;
    Record->RetryAtLowerIrql = Args->InputFlags.RetryAtLowerIrql;
    Record->OutputAtEntry = Args->OutputFlags.Value;
    for (UINT i = 0; i < Args->PlaneCount; ++i)
        Record->PlaneOutput |= Args->ppPlanes[i]->OutputFlags.Value;
    Record->FlipLine = Args->ppPlanes[0]->MaxImmediateFlipLine;
    Record->KmdCalls = KmdCalls;
    if (Script == 1 && CallCount == 1)
    {
        Args->OutputFlags.PrePresentNeeded = 1;
        for (UINT i = 0; i < Args->PlaneCount; ++i)
            Args->ppPlanes[i]->OutputFlags.Value = 1;
        return STATUS_RETRY;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS FakeMpo1(PVOID MiniportDeviceContext, DXGKARG_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY *Args)
{
    (void)MiniportDeviceContext;
    (void)Args;
    abort();
}
'''

driver = r'''
static int Failures;

static void Check(int Condition, const char *What)
{
    if (!Condition)
    {
        printf("FAIL: %s\n", What);
        Failures++;
    }
}

static NTSTATUS Flip(int Scenario, BOOLEAN Admit)
{
    DXGKRNL_ADAPTER Adapter;
    DXGKVMM_ALLOCATION Allocation;
    LARGE_INTEGER Address;

    memset(&Adapter, 0, sizeof(Adapter));
    memset(&Allocation, 0, sizeof(Allocation));
    memset(Calls, 0, sizeof(Calls));
    Adapter.MiniportDeviceContext = &Adapter;
    Adapter.DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3 = FakeMpo3;
    Adapter.DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay = FakeMpo1;
    Allocation.MiniportHandle = &Allocation;
    Allocation.SegmentId = 2;
    Address.QuadPart = 0x50000;
    Script = Scenario;
    CallCount = 0;
    AdmitKmdCall = Admit;
    Irql = PASSIVE_LEVEL;
    return DxgkpProgramScanoutViaMpo(&Adapter, &Allocation, 0, Address, 7, D3DDDI_FLIPINTERVAL_ONE, 2560, 1440);
}

typedef struct {
    DXGKARG_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY3 Args;
    DXGK_MULTIPLANE_OVERLAY_PLANE3 Planes[2];
    NTSTATUS Status;
} MMIO;
static BOOLEAN DxgkpSetMmioMpo3(MMIO *call)
{
    call->Status = FakeMpo3(NULL, &call->Args);
    return NT_SUCCESS(call->Status);
}
static void RetryPlanes(void)
{
    MMIO Mpo3Call = {0};
    UINT Other, PlaneCount = 2;
    DXGK_MULTIPLANE_OVERLAY_PLANE3 *planes[] = {&Mpo3Call.Planes[0], &Mpo3Call.Planes[1]};
    Mpo3Call.Args.ppPlanes = planes;
    Mpo3Call.Args.PlaneCount = PlaneCount;
    CallCount = 0;
    Script = 1;
    NTSTATUS Status = FakeMpo3(NULL, &Mpo3Call.Args);
''' + retry + r'''
    Check(CallCount == 2 && Status == STATUS_SUCCESS, "queued flip retried");
    Check(!Calls[1].PlaneOutput, "neither queued plane can inherit completion flags from a rejected flip");
}

int main(void)
{
    NTSTATUS Status;

    Status = Flip(0, TRUE);
    Check(Status == STATUS_SUCCESS, "an accepted flip succeeds");
    Check(CallCount == 1, "an accepted flip calls the miniport once");
    Check(Calls[0].Synchronized, "the flip runs synchronized with the miniport's interrupt");
    Check(Calls[0].Irql > DISPATCH_LEVEL, "the flip runs at interrupt level");
    Check(Calls[0].RetryAtLowerIrql == 0, "a call at interrupt level does not claim RetryAtLowerIrql");
    Check(Calls[0].FlipLine == MAXULONG, "a v-sync flip is never promoted to an immediate one");
    Check(Calls[0].KmdCalls == 1, "the flip holds its miniport call admission");
    Check(KmdCalls == 0, "the miniport call admission is released");

    Status = Flip(1, TRUE);
    Check(Status == STATUS_SUCCESS, "a flip the miniport asked to redo at PASSIVE_LEVEL succeeds");
    Check(CallCount == 2, "the miniport is called again once after STATUS_RETRY with PrePresentNeeded");
    Check(Calls[0].Synchronized && Calls[0].Irql > DISPATCH_LEVEL && Calls[0].RetryAtLowerIrql == 0,
          "the first attempt runs at interrupt level without RetryAtLowerIrql");
    Check(!Calls[1].Synchronized && Calls[1].Irql == PASSIVE_LEVEL, "the retry runs at PASSIVE_LEVEL");
    Check(Calls[1].RetryAtLowerIrql == 1, "the PASSIVE_LEVEL retry sets RetryAtLowerIrql");
    Check(Calls[1].OutputAtEntry == 0, "the retry starts with cleared output flags");
    Check(KmdCalls == 0, "the miniport call admission is released after the retry");

    Check(!Calls[1].PlaneOutput, "the shared primary retry starts with clear plane flags");
    RetryPlanes();

    Status = Flip(0, FALSE);
    Check(Status == STATUS_DELETE_PENDING, "a refused miniport call admission fails the flip");
    Check(CallCount == 0, "a refused admission never reaches the miniport");

    if (Failures != 0)
        return 1;
    printf("PASS\n");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'test.c').write_text(fixture + program + driver)
    built = subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-o', str(path / 'test'), str(path / 'test.c')],
                           capture_output=True, text=True)
    if built.returncode != 0:
        sys.stdout.write(built.stdout + built.stderr)
        sys.exit(1)
    result = subprocess.run([str(path / 'test')], capture_output=True, text=True)
    sys.stdout.write(result.stdout + result.stderr)
    sys.exit(result.returncode)
