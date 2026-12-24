#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A desktop re-flip keeps one flip pending per source and shows the source only while it waits for its first frame
# COPYRIGHT:   Copyright 2026 LiberNT
#
# DXGK_DRIVERCAPS.MaxQueuedFlipOnVSync (Microsoft Learn): "The number of flips
# that can be queued and pending at the graphics hardware"; each flip "is
# latched ... at every VSync interrupt, in order". One pending flip is within
# every driver's limit. DxgkDdiSetVidPnSourceVisibility "programs the video
# output codec ... to either start scanning or stop scanning the source's
# primary surface": a source made visible stays visible, so a flip does not
# call it again.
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


def region():
    match = re.search(r'^DxgkpHasPrimaryScanout\(.*?^\}\n(.*?^DxgkpProgramScanoutViaMpo\(.*?^\}\n)', source, re.M | re.S)
    if not match:
        raise RuntimeError('DxgkpProgramScanoutViaMpo not found in drivers/directx/dxgkrnl/present.c')
    return match.group(1)


def function(name, required=True):
    match = re.search(r'^(?:static )?[A-Z][A-Z0-9_]*\n' + name + r'\([^;{]*?\)\n\{.*?^\}\n', source, re.M | re.S)
    if not match:
        if required:
            raise RuntimeError(name + ' not found in drivers/directx/dxgkrnl/present.c')
        return ''
    return match.group(0) + '\n'


fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char BOOLEAN, KIRQL;
typedef int LONG, NTSTATUS;
typedef long long LONG64, *PLONG64;
typedef unsigned int ULONG, UINT, D3DDDI_VIDEO_PRESENT_SOURCE_ID, D3DKMT_HANDLE;
typedef unsigned short WORD;
typedef unsigned long long ULONG64, ULONG_PTR;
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
#define _Out_
#define PAGED_CODE()
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_RETRY ((NTSTATUS)0x80000022)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_DELETE_PENDING ((NTSTATUS)0xC0000056)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_IO_TIMEOUT ((NTSTATUS)0xC00000B5)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_GRAPHICS_VIDPN_SOURCE_IN_USE ((NTSTATUS)0xC01E0328)
#define NT_SUCCESS(Status) ((NTSTATUS)(Status) >= 0)
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define DEVICE_LEVEL 10
#define DXGKDDI_INTERFACE_VERSION_WDDM2_1 0x7004
#define DXGKDDI_INTERFACE_VERSION 0xF003
#define ASSERT(Condition) do { if (!(Condition)) { printf("ASSERT %s\n", #Condition); abort(); } } while (0)
#define RTL_NUMBER_OF(Array) (sizeof(Array) / sizeof((Array)[0]))
#define RtlZeroMemory(Destination, Length) memset((Destination), 0, (Length))
#define DXGK_CB(Adapter, Name) ((Adapter)->Name)
#define DXGK_CB_FULL(Adapter, Name) ((Adapter)->Name)
#define DXGKRNL_TRACE(...) do { } while (0)
#define DXGKRNL_WARN(...) do { } while (0)
#define _SEH2_TRY if (1)
#define _SEH2_EXCEPT(Filter) else
#define _SEH2_END
#define _SEH2_GetExceptionCode() STATUS_SUCCESS
#define TAG_DXGK_PRESENT 0
#define NonPagedPool 0
#define ExAllocatePoolWithTag(Type, Size, Tag) calloc(1, (Size))
#define ExFreePoolWithTag(Pointer, Tag) free(Pointer)
typedef int DPT_SCOPE;
#define DPT_BLIT 0
static int g_DxgPresentTrace;
#define DptBegin(Trace, Kind) 0
#define DptEnd(Trace, Scope, Ok, Extra) ((void)(Scope))
typedef enum { D3DDDI_FLIPINTERVAL_IMMEDIATE = 0, D3DDDI_FLIPINTERVAL_ONE = 1 } D3DDDI_FLIPINTERVAL_TYPE;
#define D3DDDI_ROTATION_IDENTITY 1
#define DXGK_MULTIPLANE_OVERLAY_STRETCH_QUALITY_BILINEAR 1

typedef struct { HANDLE hAllocation; WORD SegmentId; PHYSICAL_ADDRESS SegmentAddress; } DXGK_PRIMARYCONTEXTDATA;
typedef struct { RECT SrcRect, DstRect, ClipRect; UINT Rotation; UINT StretchQuality; } DXGK_MULTIPLANE_OVERLAY_ATTRIBUTES3;
typedef struct { UINT Enabled : 1; UINT FlipImmediate : 1; UINT FlipOnNextVSync : 1; } DXGK_PLANE_SPECIFIC_INPUT_FLAGS;
typedef struct { union { struct { UINT FlipConvertedToImmediate : 1; }; UINT Value; }; } DXGK_PLANE_SPECIFIC_OUTPUT_FLAGS;
typedef struct
{
    UINT LayerIndex;
    ULONG64 PresentId;
    DXGK_PLANE_SPECIFIC_INPUT_FLAGS InputFlags;
    DXGK_PLANE_SPECIFIC_OUTPUT_FLAGS OutputFlags;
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
typedef struct
{
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
    HANDLE hAllocation;
    PHYSICAL_ADDRESS PrimaryAddress;
    UINT PrimarySegment;
    struct { UINT FlipImmediate : 1; UINT FlipOnNextVSync : 1; UINT ModeChange : 1; } Flags;
} DXGKARG_SETVIDPNSOURCEADDRESS, *PDXGKARG_SETVIDPNSOURCEADDRESS;
typedef struct { D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId; BOOLEAN Visible; } DXGKARG_SETVIDPNSOURCEVISIBILITY;
typedef NTSTATUS (*PDXGKDDI_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY)(PVOID, DXGKARG_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY *);
typedef NTSTATUS (*PDXGKDDI_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY3)(PVOID, DXGKARG_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY3 *);
typedef NTSTATUS (*PDXGKDDI_SETVIDPNSOURCEADDRESS)(PVOID, DXGKARG_SETVIDPNSOURCEADDRESS *);
typedef NTSTATUS (*PDXGKDDI_SETVIDPNSOURCEVISIBILITY)(PVOID, const DXGKARG_SETVIDPNSOURCEVISIBILITY *);
typedef BOOLEAN (NTAPI *PKSYNCHRONIZE_ROUTINE)(PVOID);

typedef struct { BOOLEAN IsDisplayOnlyDriver; } DXGKRNL_MINIPORT_CONTEXT;
typedef struct { UINT FlipOnVSyncMmIo : 1; UINT FlipImmediateMmIo : 1; } DXGK_FLIPCAPS;
struct _DXGKRNL_ADAPTER;
typedef struct { struct _DXGKRNL_ADAPTER *Adapter; ULONG VidPnSourceId; } DXGKRNL_PRESENT_QUEUE, *PDXGKRNL_PRESENT_QUEUE;
typedef struct _DXGKRNL_ADAPTER
{
    DXGKRNL_MINIPORT_CONTEXT *MiniportContext;
    PVOID MiniportDeviceContext;
    ULONG CommittedWidth, CommittedHeight;
    ULONG SharedPrimaryVidPnSourceId;
    DXGK_FLIPCAPS FlipCaps;
    ULONG DriverCapsWddmVersion;
    volatile LONG DeferredVisibleSourceMask;
    volatile LONG64 VsyncScanoutSequence[32];
    volatile LONG64 ScanoutPendingUntil[32];
    PVOID PresentQueues;
    ULONG PresentQueueCount;
    PDXGKDDI_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY3 DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3;
    PDXGKDDI_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay;
    PDXGKDDI_SETVIDPNSOURCEADDRESS DxgkDdiSetVidPnSourceAddress;
    PDXGKDDI_SETVIDPNSOURCEVISIBILITY DxgkDdiSetVidPnSourceVisibility;
} DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
typedef struct { HANDLE MiniportHandle; UINT SegmentId; } DXGKVMM_ALLOCATION, *PDXGKVMM_ALLOCATION;
typedef struct { struct _DXGKRNL_DEVICE *Unused; } DXGKRNL_DEVICE, *PDXGKRNL_DEVICE;
typedef struct
{
    PDXGKRNL_ADAPTER Adapter;
    DXGKARG_SETVIDPNSOURCEADDRESS Args;
    LONG64 ArmSequence;
    NTSTATUS Status;
} DXGKP_MMIO_FLIP_CALL;

static KIRQL Irql = PASSIVE_LEVEL;
static int KmdCalls, Transactions, Leases;
static int ArmedSinceVsync, MostArmedPerVsync, Flips, VisibilityCalls, VsyncWaits;
static BOOLEAN VsyncsArrive = TRUE;
static volatile LONG g_SharedPrimaryScanoutTraceCount;

static LONG InterlockedIncrement(volatile LONG *Target) { return ++*Target; }
static LONG InterlockedAnd(volatile LONG *Target, LONG Value) { LONG Old = *Target; *Target &= Value; return Old; }
static LONG InterlockedOr(volatile LONG *Target, LONG Value) { LONG Old = *Target; *Target |= Value; return Old; }
static LONG64 InterlockedCompareExchange64(volatile LONG64 *Target, LONG64 Exchange, LONG64 Comparand)
{
    LONG64 Old = *Target;
    if (Old == Comparand)
        *Target = Exchange;
    return Old;
}
static LONG64 InterlockedExchange64(volatile LONG64 *Target, LONG64 Value) { LONG64 Old = *Target; *Target = Value; return Old; }
static KIRQL KeGetCurrentIrql(void) { return Irql; }
static BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER Adapter) { (void)Adapter; KmdCalls++; return TRUE; }
static VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER Adapter) { (void)Adapter; ASSERT(KmdCalls > 0); KmdCalls--; }
static BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER Adapter) { (void)Adapter; Transactions++; return TRUE; }
static VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER Adapter) { (void)Adapter; Transactions--; }
static BOOLEAN DxgkpHasPrimaryScanout(PDXGKRNL_ADAPTER Adapter) { (void)Adapter; return TRUE; }
static BOOLEAN DxgkVidPnGetCompositorOutputSize(PDXGKRNL_ADAPTER Adapter, ULONG Source, ULONG *Width, ULONG *Height)
{
    (void)Adapter; (void)Source; *Width = 2560; *Height = 1440; return TRUE;
}
static NTSTATUS DxgkVidPnAcquireScanoutLease(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_DEVICE Device, ULONG Source, ULONG_PTR Window, ULONG64 Generation, BOOLEAN *Program)
{
    (void)Adapter; (void)Device; (void)Source; (void)Window; (void)Generation;
    Leases++;
    *Program = TRUE;
    return STATUS_SUCCESS;
}
static VOID DxgkVidPnReleaseScanoutLease(void) { Leases--; }
static NTSTATUS DxgkVidMmEnsureAllocationApertureMapped(PDXGKVMM_ALLOCATION Allocation) { (void)Allocation; return STATUS_SUCCESS; }
static PHYSICAL_ADDRESS DxgkVidMmGetAllocationPrimaryAddress(PDXGKVMM_ALLOCATION Allocation)
{
    PHYSICAL_ADDRESS Address;
    (void)Allocation;
    Address.QuadPart = 0x50000;
    return Address;
}
static NTSTATUS DxgkpApplyPendingScanoutModeChange(PDXGKRNL_ADAPTER Adapter, ULONG Source, PDXGKVMM_ALLOCATION Allocation, PHYSICAL_ADDRESS Address)
{
    (void)Adapter; (void)Source; (void)Allocation; (void)Address; return STATUS_SUCCESS;
}
static BOOLEAN DxgkPresentCoreRetiredFlipProgramsSource(BOOLEAN OnVSync, BOOLEAN Immediate, ULONG Version)
{
    (void)OnVSync; (void)Immediate; (void)Version; return TRUE;
}
static BOOLEAN DxgkpShouldTraceOrdinal(LONG Sequence) { (void)Sequence; return FALSE; }
static BOOLEAN DxgkPresentCorePostCompositionRects(ULONG Width, ULONG Height, RECT *Source, RECT *Destination)
{
    memset(Source, 0, sizeof(*Source));
    Source->right = (LONG)Width;
    Source->bottom = (LONG)Height;
    *Destination = *Source;
    return TRUE;
}
static NTSTATUS DxgkSynchronizeScanoutExecution(PDXGKRNL_ADAPTER Adapter, PKSYNCHRONIZE_ROUTINE Routine, PVOID Context, BOOLEAN *ReturnValue)
{
    KIRQL Previous = Irql;
    (void)Adapter;
    Irql = DEVICE_LEVEL;
    *ReturnValue = Routine(Context);
    Irql = Previous;
    return STATUS_SUCCESS;
}
static BOOLEAN NTAPI DxgkpSetMmioSourceAddress(PVOID Context) { (void)Context; abort(); }

static int Programmed;
static void DxgkpRecordProgrammedFlip(PDXGKRNL_ADAPTER Adapter, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source, ULONG64 PresentId, LONG64 Address, BOOLEAN ByPlane)
{
    (void)Adapter; (void)Source; (void)ByPlane;
    if (PresentId != 0)
    {
        ASSERT(Address == 0x50000);
        Programmed++;
    }
}
static NTSTATUS DxgkpGetSourceScanoutSize(PDXGKRNL_ADAPTER Adapter, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source, ULONG64 Generation, ULONG *Width, ULONG *Height)
{
    (void)Source; (void)Generation; *Width = Adapter->CommittedWidth; *Height = Adapter->CommittedHeight; return STATUS_SUCCESS;
}
static LONG InterlockedCompareExchange(volatile LONG *Target, LONG Exchange, LONG Comparand)
{
    LONG Old = *Target;
    if (Old == Comparand)
        *Target = Exchange;
    return Old;
}

static DXGKRNL_ADAPTER TestAdapter;
static DXGKRNL_PRESENT_QUEUE TestQueue;

static VOID Vsync(void)
{
    TestAdapter.VsyncScanoutSequence[0]++;
    ArmedSinceVsync = 0;
}

static NTSTATUS DxgkpWaitForNextMmioVsync(PDXGKRNL_PRESENT_QUEUE Queue)
{
    ASSERT(Queue == &TestQueue);
    VsyncWaits++;
    if (!VsyncsArrive)
        return STATUS_IO_TIMEOUT;
    Vsync();
    return STATUS_SUCCESS;
}

static NTSTATUS FakeMpo3(PVOID Miniport, DXGKARG_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY3 *Args)
{
    (void)Miniport; (void)Args;
    Flips++;
    ArmedSinceVsync++;
    if (ArmedSinceVsync > MostArmedPerVsync)
        MostArmedPerVsync = ArmedSinceVsync;
    return STATUS_SUCCESS;
}

static NTSTATUS FakeVisibility(PVOID Miniport, const DXGKARG_SETVIDPNSOURCEVISIBILITY *Args)
{
    (void)Miniport;
    ASSERT(Args->Visible);
    VisibilityCalls++;
    return STATUS_SUCCESS;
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

static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKVMM_ALLOCATION Primary;

static void Reset(void)
{
    memset(&TestAdapter, 0, sizeof(TestAdapter));
    TestAdapter.MiniportContext = &Miniport;
    TestAdapter.MiniportDeviceContext = &TestAdapter;
    TestAdapter.CommittedWidth = 2560;
    TestAdapter.CommittedHeight = 1440;
    TestAdapter.DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3 = FakeMpo3;
    TestAdapter.DxgkDdiSetVidPnSourceVisibility = FakeVisibility;
    TestQueue.Adapter = &TestAdapter;
    TestQueue.VidPnSourceId = 0;
    TestAdapter.PresentQueues = &TestQueue;
    TestAdapter.PresentQueueCount = 1;
    Primary.MiniportHandle = &Primary;
    Primary.SegmentId = 2;
    ArmedSinceVsync = MostArmedPerVsync = Flips = VisibilityCalls = VsyncWaits = Programmed = 0;
    VsyncsArrive = TRUE;
}

static NTSTATUS Flip(BOOLEAN Retired)
{
    return DxgkpProgramSharedPrimaryScanout(&TestAdapter, &Primary, 0, 0x4D4D414F, 7, D3DDDI_FLIPINTERVAL_ONE, NULL, 0, 0, Retired);
}

static NTSTATUS Refresh(void)
{
    return Flip(TRUE);
}

int main(void)
{
    int Index;

    Reset();
    for (Index = 0; Index < 4; ++Index)
        Check(Refresh() == STATUS_SUCCESS, "a desktop re-flip succeeds");
    Check(Programmed == 4, "every accepted re-flip is recorded for its v-sync");
    Check(Flips == 4, "every re-flip reaches the miniport");
    Check(MostArmedPerVsync <= 1, "back-to-back re-flips never leave two flips pending at one v-sync");
    Check(VisibilityCalls == 0, "a re-flip of a source already visible does not call SetVidPnSourceVisibility");
    Check(KmdCalls == 0 && Transactions == 0 && Leases == 0, "the re-flips release their admission, transaction and lease");

    Reset();
    TestAdapter.DeferredVisibleSourceMask = 1;
    Check(Refresh() == STATUS_SUCCESS, "a retired flip of a deferred source flips");
    Check(VisibilityCalls == 0 && (TestAdapter.DeferredVisibleSourceMask & 1) != 0, "a retired flip leaves the source hidden until a v-sync confirms it");
    Check(Programmed == 1, "the retired flip is recorded for the v-sync that shows the source");
    Check(Flip(FALSE) == STATUS_SUCCESS, "the first frame of a deferred source flips");
    Check(VisibilityCalls == 1, "the first frame of a deferred source makes it visible");
    Check((TestAdapter.DeferredVisibleSourceMask & 1) == 0, "the source is no longer deferred after its first frame");
    Check(Refresh() == STATUS_SUCCESS, "the next re-flip succeeds");
    Check(VisibilityCalls == 1, "a visible source is not made visible again");

    Reset();
    VsyncsArrive = FALSE;
    Check(Refresh() == STATUS_SUCCESS, "a re-flip succeeds without v-sync interrupts");
    Check(Refresh() == STATUS_SUCCESS, "a re-flip still proceeds when no v-sync arrives within the bound");
    Check(Flips == 2, "no re-flip is lost when v-syncs stop");

    if (Failures != 0)
        return 1;
    printf("PASS\n");
    return 0;
}
'''

program = function('DxgkpRetiredFlipStaysHidden') + region() + function('DxgkpShowDeferredSource', False) + function('DxgkpWaitForScanoutQueueRoom', False) + function('DxgkpProgramSharedPrimaryScanout')

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'test.c').write_text(fixture + program + driver)
    built = subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-Wno-unused-variable', '-o', str(path / 'test'), str(path / 'test.c')],
                           capture_output=True, text=True)
    if built.returncode != 0:
        sys.stdout.write(built.stdout + built.stderr)
        sys.exit(1)
    result = subprocess.run([str(path / 'test')], capture_output=True, text=True)
    sys.stdout.write(result.stdout + result.stderr)
    sys.exit(result.returncode)
