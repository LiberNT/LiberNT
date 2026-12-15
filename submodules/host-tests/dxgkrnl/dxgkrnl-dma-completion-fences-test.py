#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A DMA completion releases the waiters of a monitored fence after a monitored fence interrupt was seen
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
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
driver = pathlib.Path(args.root) / 'drivers/directx/dxgkrnl'
adapter, core, sync = ((driver / name).read_text() for name in ('adapter.c', 'fence_core.c', 'sync.c'))


def extract(source, name):
    match = re.search(r'(?ms)^(?:static )?(?:VOID|BOOLEAN|NTSTATUS|ULONG)\n(?:APIENTRY\n)?' + name + r'\(.*?^\}\n', source)
    if not match:
        raise RuntimeError(name + ' not found')
    return match.group(0) + '\n'


fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
typedef int32_t LONG;
typedef uint32_t ULONG, UINT;
typedef int64_t LONG64, LONGLONG;
typedef uint64_t UINT64;
typedef intptr_t LONG_PTR;
typedef unsigned char BOOLEAN, KIRQL;
typedef void VOID, *PVOID, *HANDLE;
typedef LONG NTSTATUS;
typedef union { int64_t QuadPart; } LARGE_INTEGER;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
#define TRUE 1
#define FALSE 0
#define APIENTRY
#define _In_
#define _In_opt_
#define _Inout_
#define _IRQL_requires_max_(x)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define REACTOS_WDDM_TARGET_LEVEL 2200
#define DXGKDDI_INTERFACE_VERSION 0x5023
#define DXGKDDI_INTERFACE_VERSION_WDDM2_1 0x6003
#define DXGKDDI_INTERFACE_VERSION_WDDM2_2 0x700A
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)
#define STATUS_DELETE_PENDING ((NTSTATUS)0xC0000056)
#define STATUS_DEVICE_REMOVED ((NTSTATUS)0xC00002B6)
#define DXGKRNL_WARN(...) ((void)0)
#define InterlockedIncrement(p) __atomic_add_fetch((p), 1, __ATOMIC_SEQ_CST)
#define InterlockedIncrement64(p) __atomic_add_fetch((p), 1, __ATOMIC_SEQ_CST)
#define InterlockedExchange(p, v) __atomic_exchange_n((p), (LONG)(v), __ATOMIC_SEQ_CST)
#define InterlockedExchange64(p, v) __atomic_exchange_n((p), (LONG64)(v), __ATOMIC_SEQ_CST)
#define InterlockedOr(p, v) __atomic_fetch_or((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedCompareExchange(p, n, o) __sync_val_compare_and_swap((p), (o), (n))
#define InterlockedCompareExchange64(p, n, o) __sync_val_compare_and_swap((p), (o), (n))
#define KeMemoryBarrier() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#define KeAcquireSpinLock(l, i) (*(i) = 0, ++*(l))
#define KeReleaseSpinLock(l, i) ((void)(i), --*(l))
#define ExAcquireRundownProtection(r) (++*(r), TRUE)
#define ExReleaseRundownProtection(r) (--*(r))
#define DxgkDiagNow100ns() 0
static LARGE_INTEGER KeQueryPerformanceCounter(void *Frequency) { LARGE_INTEGER Now = { 1 }; (void)Frequency; return Now; }

typedef enum
{
    DXGK_INTERRUPT_DMA_COMPLETED = 1,
    DXGK_INTERRUPT_DMA_PREEMPTED = 2,
    DXGK_INTERRUPT_CRTC_VSYNC = 3,
    DXGK_INTERRUPT_DMA_FAULTED = 4,
    DXGK_INTERRUPT_CRTC_VSYNC_WITH_MULTIPLANE_OVERLAY = 8,
    DXGK_INTERRUPT_DMA_PAGE_FAULTED = 9,
    DXGK_INTERRUPT_MONITORED_FENCE_SIGNALED = 11
} DXGK_INTERRUPT_TYPE;
typedef struct { ULONG LayerIndex, Enabled; LARGE_INTEGER PhysicalAddress; } DXGK_MULTIPLANE_OVERLAY_VSYNC_INFO;
typedef struct
{
    DXGK_INTERRUPT_TYPE InterruptType;
    struct { ULONG SubmissionFenceId, NodeOrdinal, EngineOrdinal; } DmaCompleted;
    struct { ULONG NodeOrdinal, EngineOrdinal; } MonitoredFenceSignaled;
    struct
    {
        struct { ULONG IsDeviceSpecificCode, DeviceSpecificCode; } FaultErrorCode;
        ULONG FaultedFenceId, FaultedPipelineStage, FaultedBindTableEntry, PageFaultFlags, NodeOrdinal, EngineOrdinal;
        ULONG PageTableLevel;
        UINT64 FaultedPrimitiveAPISequenceNumber, FaultedVirtualAddress;
        HANDLE FaultedProcessHandle;
    } DmaPageFaulted;
    struct { ULONG VidPnTargetId; LARGE_INTEGER PhysicalAddress; } CrtcVsync;
    struct
    {
        ULONG VidPnTargetId, MultiPlaneOverlayVsyncInfoCount;
        DXGK_MULTIPLANE_OVERLAY_VSYNC_INFO *pMultiPlaneOverlayVsyncInfo;
    } CrtcVsyncWithMultiPlaneOverlay;
} NOTIFY;
#define IN_CONST_PDXGKARGCB_NOTIFY_INTERRUPT_DATA const NOTIFY *

typedef struct { BOOLEAN UseDodLayout; struct { struct { ULONG Version; } s; } InitData; } MINIPORT;
typedef struct
{
    MINIPORT *MiniportContext;
    ULONG NodeCount;
    volatile LONG MonitoredFencePendingNodes, NotifyTotalCount, NotifyInterruptTypeCount[16];
    volatile LONG64 LastDmaNotifyTime100ns, LastDmaCompletedCounter, LastPageFaultPrimitiveSequence;
    volatile LONG64 LastPageFaultVirtualAddress, LastPageFaultProcessHandle, VsyncScanoutAddress[2], VsyncScanoutSequence[2];
    volatile LONG LastDmaCompletedFence, LastPageFaultFence, LastPageFaultPipelineStage, LastPageFaultBindTableEntry;
    volatile LONG LastPageFaultFlags, LastPageFaultNode, LastPageFaultEngine, LastPageFaultLevel, LastPageFaultErrorCode;
    volatile LONG VsyncReportsAddress[2], VsyncReportsPresentId[2], VsyncPending;
    ULONG Callbacks, Scheduled;
} DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;

typedef struct
{
    LIST_ENTRY SyncObjListEntry;
    PDXGKRNL_ADAPTER Adapter;
    ULONG MonitoredInterruptSequence, MonitoredEngineAffinity;
    volatile LONG Destroying;
    LONG MonitoredInterruptRundown;
    PVOID MonitoredValueKernelVa;
    struct { ULONG NoSignal; } Flags;
    volatile LONG64 FenceValue;
    LONG64 WaitValue;
    ULONG Released;
} DXGKRNL_SYNC_OBJECT, *PDXGKRNL_SYNC_OBJECT;

static volatile LONG DxgkSyncShareInitialized = 2, DxgkSyncMonitoredInterruptSequence;
static LONG DxgkSyncMonitoredLock;
static LIST_ENTRY DxgkSyncMonitoredListHead;

static BOOLEAN DxgkpAcquireVidSchCallback(PDXGKRNL_ADAPTER Adapter) { Adapter->Callbacks++; return TRUE; }
static void DxgkpReleaseVidSchCallback(PDXGKRNL_ADAPTER Adapter) { Adapter->Callbacks--; }
static void VidSchNotifyInterrupt(PDXGKRNL_ADAPTER Adapter, const NOTIFY *Data) { (void)Data; Adapter->Scheduled++; }
static ULONG DxgkVidPnVsyncSourceFromTarget(PDXGKRNL_ADAPTER Adapter, ULONG Target) { (void)Adapter; return Target; }
static ULONG DxgkCapsCoreInterfaceVersionToLevel(ULONG Version) { return Version; }
static BOOLEAN DxgkpIsListEntryLinked(const LIST_ENTRY *Entry) { return Entry->Flink != NULL; }
static BOOLEAN DxgkSyncObjectOnAdapter(PDXGKRNL_SYNC_OBJECT Object, PDXGKRNL_ADAPTER Adapter) { return Object->Adapter == Adapter; }
static NTSTATUS DxgkpSyncObjectPublishRetiredFence(PDXGKRNL_SYNC_OBJECT Object, UINT64 Value)
{
    Object->FenceValue = (LONG64)Value;
    if (Object->WaitValue != 0 && Object->FenceValue >= Object->WaitValue)
    {
        Object->WaitValue = 0;
        Object->Released++;
    }
    return STATUS_SUCCESS;
}
'''

tests = r'''
static int Failures;
#define CHECK(c) do { if (!(c)) { Failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
#define NODE 3u

static void Notify(PDXGKRNL_ADAPTER Adapter, DXGK_INTERRUPT_TYPE Type)
{
    NOTIFY Data = { 0 };

    Data.InterruptType = Type;
    if (Type == DXGK_INTERRUPT_DMA_COMPLETED)
        Data.DmaCompleted.NodeOrdinal = NODE;
    else if (Type == DXGK_INTERRUPT_MONITORED_FENCE_SIGNALED)
        Data.MonitoredFenceSignaled.NodeOrdinal = NODE;
    DxgkCbNotifyInterrupt(Adapter, &Data);
    CHECK(Adapter->Callbacks == 0);
}

int main(void)
{
    static const DXGK_INTERRUPT_TYPE Unrelated[] =
        { DXGK_INTERRUPT_CRTC_VSYNC, DXGK_INTERRUPT_DMA_PREEMPTED, DXGK_INTERRUPT_DMA_FAULTED };
    MINIPORT Miniport = { FALSE, { { 2200 } } };
    DXGKRNL_ADAPTER Adapter = { &Miniport, 4 };
    volatile LONG64 GpuValue = 0;
    DXGKRNL_SYNC_OBJECT Fence = { 0 };
    unsigned i;

    Fence.Adapter = &Adapter;
    Fence.MonitoredValueKernelVa = (PVOID)&GpuValue;
    DxgkSyncMonitoredListHead.Flink = DxgkSyncMonitoredListHead.Blink = &Fence.SyncObjListEntry;
    Fence.SyncObjListEntry.Flink = Fence.SyncObjListEntry.Blink = &DxgkSyncMonitoredListHead;

    Fence.WaitValue = 5;
    GpuValue = 5;
    Notify(&Adapter, DXGK_INTERRUPT_DMA_COMPLETED);
    CHECK(Adapter.MonitoredFencePendingNodes == 1 << NODE);
    DxgkpDrainMonitoredFenceInterruptHandoff(&Adapter);
    CHECK(Fence.Released == 1);

    Fence.WaitValue = 6;
    GpuValue = 6;
    Notify(&Adapter, DXGK_INTERRUPT_MONITORED_FENCE_SIGNALED);
    CHECK(Adapter.MonitoredFencePendingNodes == 1 << NODE);
    DxgkpDrainMonitoredFenceInterruptHandoff(&Adapter);
    CHECK(Adapter.MonitoredFencePendingNodes == 0);
    CHECK(Fence.FenceValue == 6 && Fence.Released == 2);

    Fence.WaitValue = 7;
    GpuValue = 8;
    for (i = 0; i < sizeof(Unrelated) / sizeof(Unrelated[0]); i++)
    {
        Notify(&Adapter, Unrelated[i]);
        CHECK(Adapter.MonitoredFencePendingNodes == 0);
        DxgkpDrainMonitoredFenceInterruptHandoff(&Adapter);
        CHECK(Fence.FenceValue == 6 && Fence.Released == 2);
    }

    Notify(&Adapter, DXGK_INTERRUPT_DMA_COMPLETED);
    CHECK(Adapter.MonitoredFencePendingNodes == 1 << NODE);
    DxgkpDrainMonitoredFenceInterruptHandoff(&Adapter);
    CHECK(Adapter.MonitoredFencePendingNodes == 0);
    CHECK(Fence.FenceValue == 8);
    CHECK(Fence.WaitValue == 0 && Fence.Released == 3);
    CHECK(Fence.MonitoredInterruptRundown == 0 && DxgkSyncMonitoredLock == 0);
    CHECK(Adapter.Scheduled == 6);
    printf("dma-completion-fences: %d failures\n", Failures);
    return Failures != 0;
}
'''

code = fixture
for name in re.findall(r'^(DxgkMonitoredInterruptCore\w+)\(', core, re.M):
    code += extract(core, name)
code += extract(sync, 'DxgkpSyncMonitoredInterruptSupported') + extract(sync, 'DxgkSyncNotifyMonitoredFence')
for name in ('DxgkpMonitoredFenceInterruptSupported', 'DxgkpQueueMonitoredFenceEvaluation',
             'DxgkpDrainMonitoredFenceInterruptHandoff', 'DxgkCbNotifyInterrupt'):
    code += extract(adapter, name)
code += tests

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'test.c').write_text(code)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-missing-field-initializers',
                    '-Wno-sign-compare', str(path / 'test.c'), '-o', str(path / 'test')], check=True)
    sys.exit(subprocess.run([str(path / 'test')]).returncode)
