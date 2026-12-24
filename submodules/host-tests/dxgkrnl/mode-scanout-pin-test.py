#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The primary that D3DKMTSetDisplayMode scans out stays referenced and resident until a later flip replaces it
# COPYRIGHT:   Copyright 2026 LiberNT
#
# D3DKMTSetDisplayMode makes the caller's primary allocation the source's
# scan-out surface. The display keeps reading it after the call returns, so
# releasing it there lets its memory be unmapped or reused while it is on
# screen. The surface it displaces is read until the next v-sync.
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
root = pathlib.Path(args.root)
present = (root / 'drivers/directx/dxgkrnl/present.c').read_text()
vidpn = (root / 'drivers/directx/dxgkrnl/vidpn.c').read_text()


def function(text, name, required=True):
    match = re.search(r'^(?:static )?[A-Z][A-Z0-9_]*\n(?:NTAPI\n)?' + name + r'\([^;{]*?\)\n\{.*?^\}\n', text, re.M | re.S)
    if not match:
        if required:
            raise RuntimeError(name + ' not found')
        return ''
    return match.group(0) + '\n'


fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char BOOLEAN;
typedef int LONG, NTSTATUS;
typedef long long LONG64;
typedef unsigned int ULONG, UINT, D3DDDI_VIDEO_PRESENT_SOURCE_ID, D3DKMT_HANDLE;
typedef void *PVOID, *HANDLE;
typedef unsigned long long ULONG_PTR;
typedef union { struct { ULONG LowPart; LONG HighPart; } u; long long QuadPart; } LARGE_INTEGER, PHYSICAL_ADDRESS;
#define VOID void
#define TRUE 1
#define FALSE 0
#define NTAPI
#define _In_
#define _Inout_
#define _In_opt_
#define _Out_
#define _Out_opt_
#define PAGED_CODE()
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_DELETE_PENDING ((NTSTATUS)0xC0000056)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_INVALID_DEVICE_STATE ((NTSTATUS)0xC0000184)
#define NT_SUCCESS(Status) ((NTSTATUS)(Status) >= 0)
#define ASSERT(Condition) do { if (!(Condition)) { printf("ASSERT %s\n", #Condition); abort(); } } while (0)
#define RtlZeroMemory(Destination, Length) memset((Destination), 0, (Length))
#define DXGK_CB(Adapter, Name) ((Adapter)->Name)
#define DXGK_CB_FULL(Adapter, Name) ((Adapter)->Name)
#define DXGKRNL_TRACE(...) do { } while (0)
#define DXGKRNL_WARN(...) do { } while (0)
#define TAG_DXGK_VIDPN 0
#define NonPagedPool 0
#define ExAllocatePoolWithTag(Type, Size, Tag) calloc(1, (Size))
#define ExFreePoolWithTag(Pointer, Tag) free(Pointer)
#define Executive 0
#define KernelMode 0
enum { D3DDDI_VSSLO_PROGRESSIVE = 1, D3DDDI_VSSLO_INTERLACED_LOWERFIELDFIRST = 4 };
enum { D3DDDI_ROTATION_IDENTITY = 1, D3DDDI_ROTATION_270 = 4 };
#define DXGKP_VIDPN_SIGNATURE 0x4E506456

typedef struct { int Held; } KMUTEX;
typedef struct { D3DKMT_HANDLE hDevice; D3DKMT_HANDLE hPrimaryAllocation; UINT ScanLineOrdering; UINT DisplayOrientation; } D3DKMT_SETDISPLAYMODE;
typedef struct
{
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
    HANDLE hAllocation;
    PHYSICAL_ADDRESS PrimaryAddress;
    UINT PrimarySegment;
    struct { UINT FlipImmediate : 1; UINT FlipOnNextVSync : 1; UINT ModeChange : 1; } Flags;
} DXGKARG_SETVIDPNSOURCEADDRESS, *PDXGKARG_SETVIDPNSOURCEADDRESS;
typedef struct { D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId; BOOLEAN Visible; } DXGKARG_SETVIDPNSOURCEVISIBILITY;
typedef struct { HANDLE hDeviceSpecificAllocation; } DXGK_ALLOCATIONLIST;
typedef struct { PVOID Process; D3DKMT_HANDLE ContextHandle; } DXGKRNL_SCANOUT_OWNER, *PDXGKRNL_SCANOUT_OWNER;
typedef struct { ULONG Signature; } DXGKP_VIDPN, *PDXGKP_VIDPN;
typedef struct { HANDLE MiniportHandle; UINT SegmentId; ULONG PrimaryVidPnSourceId; int References; int Pins; } DXGKVMM_ALLOCATION, *PDXGKVMM_ALLOCATION;
struct _DXGKRNL_ADAPTER;
typedef struct
{
    struct _DXGKRNL_ADAPTER *Adapter;
    ULONG VidPnSourceId;
    KMUTEX MmioPresentMutex;
    PDXGKVMM_ALLOCATION MmioCurrentAllocation;
    D3DKMT_HANDLE MmioCurrentHandle;
    DXGKRNL_SCANOUT_OWNER MmioCurrentOwner;
} DXGKRNL_PRESENT_QUEUE, *PDXGKRNL_PRESENT_QUEUE;
typedef NTSTATUS (*PDXGKDDI_SETVIDPNSOURCEADDRESS)(PVOID, DXGKARG_SETVIDPNSOURCEADDRESS *);
typedef NTSTATUS (*PDXGKDDI_SETVIDPNSOURCEVISIBILITY)(PVOID, const DXGKARG_SETVIDPNSOURCEVISIBILITY *);
typedef struct _DXGKRNL_ADAPTER
{
    PVOID MiniportDeviceContext;
    ULONG NumberOfVideoPresentSources;
    KMUTEX VidPnMutex;
    KMUTEX SharedPrimaryMutex;
    PVOID VidPn;
    PVOID PresentQueues;
    ULONG PresentQueueCount;
    volatile LONG DeferredVisibleSourceMask;
    PDXGKDDI_SETVIDPNSOURCEADDRESS DxgkDdiSetVidPnSourceAddress;
    PDXGKDDI_SETVIDPNSOURCEVISIBILITY DxgkDdiSetVidPnSourceVisibility;
} DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
typedef struct { PDXGKRNL_ADAPTER Adapter; int References; } DXGKRNL_DEVICE, *PDXGKRNL_DEVICE;

static DXGKRNL_ADAPTER TestAdapter;
static DXGKRNL_PRESENT_QUEUE TestQueue;
static DXGKRNL_DEVICE TestDevice;
static DXGKP_VIDPN TestVidPn = { DXGKP_VIDPN_SIGNATURE };
static DXGKVMM_ALLOCATION First, Second;
static NTSTATUS DdiResult;
static int KmdCalls, VsyncWaits, DdiCalls, VisibilityCalls;
static int PinsAtVsync;

static LONG InterlockedAnd(volatile LONG *Target, LONG Value) { LONG Old = *Target; *Target &= Value; return Old; }
static LONG InterlockedOr(volatile LONG *Target, LONG Value) { LONG Old = *Target; *Target |= Value; return Old; }
static NTSTATUS KeWaitForSingleObject(KMUTEX *Mutex, int Reason, int Mode, BOOLEAN Alertable, PVOID Timeout)
{
    (void)Reason; (void)Mode; (void)Alertable; (void)Timeout;
    ASSERT(!Mutex->Held);
    Mutex->Held = 1;
    return STATUS_SUCCESS;
}
static LONG KeReleaseMutex(KMUTEX *Mutex, BOOLEAN Wait) { (void)Wait; ASSERT(Mutex->Held); Mutex->Held = 0; return 0; }
static BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER Adapter) { (void)Adapter; KmdCalls++; return TRUE; }
static VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER Adapter) { (void)Adapter; ASSERT(KmdCalls > 0); KmdCalls--; }
static PDXGKRNL_DEVICE DxgkLookupDeviceByHandle(D3DKMT_HANDLE Handle, PDXGKRNL_ADAPTER *Adapter)
{
    (void)Handle;
    TestDevice.References++;
    *Adapter = &TestAdapter;
    return &TestDevice;
}
static VOID DxgkDereferenceDevice(PDXGKRNL_DEVICE Device) { ASSERT(Device->References > 0); Device->References--; }
static NTSTATUS DxgkVidMmReferenceAllocation(HANDLE Handle, PDXGKRNL_ADAPTER Adapter, PDXGKRNL_DEVICE Device, PDXGKVMM_ALLOCATION *Allocation)
{
    PDXGKVMM_ALLOCATION Found = (ULONG_PTR)Handle == 1 ? &First : &Second;
    (void)Adapter; (void)Device;
    Found->References++;
    *Allocation = Found;
    return STATUS_SUCCESS;
}
static BOOLEAN DxgkVidMmDuplicateAllocationReference(PDXGKVMM_ALLOCATION Allocation)
{
    ASSERT(Allocation->References > 0);
    Allocation->References++;
    return TRUE;
}
static VOID DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION Allocation) { ASSERT(Allocation->References > 0); Allocation->References--; }
static NTSTATUS DxgkVidMmAcquireSubmissionResidencyPinEx(PDXGKVMM_ALLOCATION Allocation, PDXGKRNL_ADAPTER Adapter, DXGK_ALLOCATIONLIST *List, BOOLEAN CpuDirty)
{
    (void)Adapter; (void)List; (void)CpuDirty;
    Allocation->Pins++;
    return STATUS_SUCCESS;
}
static VOID DxgkVidMmReleaseSubmissionResidencyPin(PDXGKVMM_ALLOCATION Allocation) { ASSERT(Allocation->Pins > 0); Allocation->Pins--; }
static NTSTATUS DxgkVidMmEnsureAllocationApertureMapped(PDXGKVMM_ALLOCATION Allocation) { (void)Allocation; return STATUS_SUCCESS; }
static LARGE_INTEGER DxgkVidMmGetAllocationPrimaryAddress(PDXGKVMM_ALLOCATION Allocation)
{
    LARGE_INTEGER Address;
    Address.QuadPart = Allocation == &First ? 0x226a0000 : 0x50000;
    return Address;
}
static BOOLEAN DxgkpSourceUsesSourcePrimary(PDXGKRNL_ADAPTER Adapter, ULONG Source) { (void)Adapter; (void)Source; return TRUE; }
static NTSTATUS DxgkpEnsureSharedPrimaryLocked(PDXGKRNL_ADAPTER Adapter, ULONG Source) { (void)Adapter; (void)Source; return STATUS_SUCCESS; }
static VOID ObDereferenceObject(PVOID Object) { (void)Object; }
static NTSTATUS DxgkpWaitForNextMmioVsync(PDXGKRNL_PRESENT_QUEUE Queue)
{
    ASSERT(Queue == &TestQueue);
    ASSERT(Queue->MmioPresentMutex.Held);
    VsyncWaits++;
    PinsAtVsync = First.Pins;
    return STATUS_SUCCESS;
}
static NTSTATUS FakeSetSourceAddress(PVOID Miniport, DXGKARG_SETVIDPNSOURCEADDRESS *Args)
{
    (void)Miniport;
    ASSERT(Args->Flags.ModeChange);
    DdiCalls++;
    return DdiResult;
}
static NTSTATUS FakeVisibility(PVOID Miniport, const DXGKARG_SETVIDPNSOURCEVISIBILITY *Args)
{
    (void)Miniport; (void)Args;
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

static NTSTATUS SetMode(D3DKMT_HANDLE Primary)
{
    D3DKMT_SETDISPLAYMODE Args;

    memset(&Args, 0, sizeof(Args));
    Args.hDevice = 7;
    Args.hPrimaryAllocation = Primary;
    Args.ScanLineOrdering = D3DDDI_VSSLO_PROGRESSIVE;
    Args.DisplayOrientation = D3DDDI_ROTATION_IDENTITY;
    return DxgkSetDisplayMode(&Args);
}

int main(void)
{
    memset(&TestAdapter, 0, sizeof(TestAdapter));
    TestAdapter.MiniportDeviceContext = &TestAdapter;
    TestAdapter.NumberOfVideoPresentSources = 1;
    TestAdapter.VidPn = &TestVidPn;
    TestAdapter.PresentQueues = &TestQueue;
    TestAdapter.PresentQueueCount = 1;
    TestAdapter.DxgkDdiSetVidPnSourceAddress = FakeSetSourceAddress;
    TestAdapter.DxgkDdiSetVidPnSourceVisibility = FakeVisibility;
    TestQueue.Adapter = &TestAdapter;
    First.MiniportHandle = &First;
    Second.MiniportHandle = &Second;
    First.References = Second.References = 1;
    DdiResult = STATUS_SUCCESS;

    Check(SetMode(1) == STATUS_SUCCESS, "the exclusive primary is set");
    Check(DdiCalls == 1, "the miniport scans the primary out");
    Check(First.References == 2, "the scanned-out primary stays referenced after the call");
    Check(First.Pins == 1, "the scanned-out primary stays resident after the call");
    Check(TestQueue.MmioCurrentAllocation == &First, "the source records the primary it scans out");
    Check(VisibilityCalls == 0, "a visible source is not made visible again");

    Check(SetMode(2) == STATUS_SUCCESS, "another primary replaces it");
    Check(VsyncWaits == 1 && PinsAtVsync == 1, "the displaced primary stays resident until the v-sync that stops its scan-out");
    Check(First.References == 1 && First.Pins == 0, "the displaced primary is released after that v-sync");
    Check(Second.References == 2 && Second.Pins == 1, "the new primary is held while scanned out");

    DdiResult = STATUS_UNSUCCESSFUL;
    Check(SetMode(1) == STATUS_UNSUCCESSFUL, "a refused primary fails");
    Check(First.References == 1 && First.Pins == 0, "a refused primary is not held");
    Check(TestQueue.MmioCurrentAllocation == &Second, "a refused primary leaves the scanned-out one in place");
    Check(KmdCalls == 0 && TestDevice.References == 0, "every admission and device reference is returned");
    Check(!TestQueue.MmioPresentMutex.Held && !TestAdapter.VidPnMutex.Held && !TestAdapter.SharedPrimaryMutex.Held, "every lock is released");

    if (Failures != 0)
        return 1;
    printf("PASS\n");
    return 0;
}
'''

program = ''.join([
    function(present, 'DxgkpReleaseScanoutAllocation'),
    function(present, 'DxgkpReleaseScanoutOwner'),
    function(present, 'DxgkpShowDeferredSource', False),
    function(present, 'DxgkPresentSetModeScanout', False),
    function(vidpn, 'DxgkSetDisplayMode'),
])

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
