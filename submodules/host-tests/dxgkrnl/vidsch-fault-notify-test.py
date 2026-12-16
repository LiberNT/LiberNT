# PROJECT:     LiberNT graphics host tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that a page fault no submission can be blamed for still gets the adapter reset it asks for
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
source = (args.root / "drivers/directx/dxgkrnl/vidsch.c").read_text()


def function(name, prefix=""):
    start = source.index(f"{prefix}VOID\n{name}(")
    return source[start:source.index("\n}\n", start) + 3]


latch = function("VidSchpLatchFaultReset", "static ") if "VidSchpLatchFaultReset(\n" in source else ""
consume = function("VidSchpConsumePageFaultInterrupt", "static ")
functions = consume + latch + function("VidSchNotifyInterrupt") + function("VidSchNotifyDpc")

fixture = r"""
#include <stdio.h>
#include <string.h>
typedef int NTSTATUS, LONG, BOOLEAN;
typedef unsigned ULONG, UINT;
typedef unsigned long ULONG_PTR;
typedef void VOID, *PVOID, *HANDLE;
typedef long long LONGLONG;
typedef unsigned long long ULONGLONG;
typedef unsigned KIRQL;
#define _In_
#define _Inout_
#undef NULL
#define NULL ((void *)0)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define DelayedWorkQueue 1
#define DXGK_PAGE_FAULT_FATAL_HARDWARE_ERROR 16
#define CONST const
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(s) ((s) >= 0)
#define REACTOS_WDDM_TARGET_LEVEL 3200
#define DXGK_MAX_TRACKED_NODES 32
#define DXGK_CAPS_CORE_LEVEL_WDDM_2_0 1
#define DISPATCH_LEVEL 2
enum { DXGK_INTERRUPT_DMA_COMPLETED = 1, DXGK_INTERRUPT_DMA_PREEMPTED = 2, DXGK_INTERRUPT_DMA_PAGE_FAULTED = 9 };
enum { DXGK_PAGE_FAULT_WRITE = 1, DXGK_PAGE_FAULT_FENCE_INVALID = 2, DXGK_PAGE_FAULT_ADAPTER_RESET_REQUIRED = 4,
       DXGK_PAGE_FAULT_ENGINE_RESET_REQUIRED = 8 };
typedef enum { VidSchEngineError, VidSchEngineRunning, VidSchEnginePreempting, VidSchEngineResetting } VIDSCH_ENGINE_STATE;
typedef struct { ULONG LastCompletedFence; } DXGMMS2_FENCE_SNAPSHOT_V1;
typedef struct
{
    int InterruptType;
    struct { ULONG SubmissionFenceId, NodeOrdinal, EngineOrdinal; } DmaCompleted;
    struct { ULONG LastCompletedFenceId, NodeOrdinal, EngineOrdinal, PreemptionFenceId; } DmaPreempted;
    struct
    {
        ULONG FaultedFenceId, NodeOrdinal, EngineOrdinal, PageFaultFlags, FaultedPipelineStage, FaultedBindTableEntry, FaultErrorCode, PageTableLevel;
        ULONGLONG FaultedPrimitiveAPISequenceNumber, FaultedVirtualAddress;
        HANDLE FaultedProcessHandle;
    } DmaPageFaulted;
} DXGKARGCB_NOTIFY_INTERRUPT_DATA;
typedef struct
{
    ULONG FaultedPipelineStage, FaultedBindTableEntry, PageFaultFlags, FaultErrorCode;
    ULONGLONG FaultedPrimitiveAPISequenceNumber, FaultedVirtualAddress;
} D3DKMT_DEVICEPAGEFAULT_STATE;
typedef struct { void *ProcessRecord; } DXGKRNL_DEVICE, *PDXGKRNL_DEVICE;
typedef struct { struct { ULONGLONG Sequence, Address; } LastBase[5]; LONGLONG SubmissionCount, BaseCommandCount; } DXGKRNL_CONTEXT, *PDXGKRNL_CONTEXT;
typedef struct
{
    volatile LONG ReferenceCount, CancelFaultedDevicePackets;
    ULONGLONG DmaBufferGpuVa;
    ULONG VirtualDmaBufferSize, BatchHeadBytes;
    unsigned char BatchHead[16];
    void *GpuVaPinProcess, *Context;
    PDXGKRNL_DEVICE Device;
} VIDSCH_DMA_PACKET, *PVIDSCH_DMA_PACKET;
typedef struct
{
    void *SchedulerHandle;
    BOOLEAN (*GetOldestDispatchedOnEngine)(void *, ULONG, ULONG *, ULONGLONG *);
    BOOLEAN (*NotifyCompletion)(void *, ULONG, ULONG);
} DXGMMS2_SCHEDULER_INTERFACE_V1, *PDXGMMS2_SCHEDULER_INTERFACE_V1;
typedef struct _DXGKRNL_ADAPTER DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
typedef struct
{
    PDXGKRNL_ADAPTER Adapter;
    ULONG SchedulerOrdinal;
    int QueueLock, FaultDumpWorkItem;
    LONG FaultDumpQueued;
    PVIDSCH_DMA_PACKET FaultDumpPacket;
    ULONGLONG LastFaultDmaGpuVa, LastFaultVa, LastFaultBaseSequence[5], LastFaultBaseAddress[5];
    ULONG LastFaultDmaSize, LastFaultFence, LastFaultFlags, LastFaultBatchHeadBytes;
    LONGLONG LastFaultSubmissionCount, LastFaultBaseCommandCount;
    void *LastFaultProcess, *LastFaultContext;
    unsigned char LastFaultBatchHead[16];
    volatile LONG CompletionPending, CompletionActive, PageFaultInterruptState, PendingPreemptionFenceId, PreemptionInterruptPending;
    ULONG PendingPreemptionEngineOrdinal, LastCompletedFence;
    DXGKARGCB_NOTIFY_INTERRUPT_DATA PageFaultInterruptData;
} VIDSCH_ENGINE, *PVIDSCH_ENGINE;
typedef struct
{
    PVIDSCH_ENGINE Engines;
    ULONG EngineCount;
    volatile LONG FaultResetPending;
    BOOLEAN Initialized;
} VIDSCH_CONTEXT, *PVIDSCH_CONTEXT;
typedef struct { struct { struct { int Version; } s; } InitData; } MINIPORT;
struct _DXGKRNL_ADAPTER
{
    void *VidSchContext;
    MINIPORT *MiniportContext;
    volatile LONG TdrCompletionNotificationsEnabled;
    ULONG NodeCount;
    volatile LONG NodeLastSubmittedFenceId[4], NodeLastCompletedFenceId[4], NodeLastTerminalFenceId[4];
};

static unsigned failures, processed, resets, irql, workers;
static ULONG oldest;
static PVIDSCH_DMA_PACKET faulted;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); ++failures; } } while (0)
#define ASSERT(x) CHECK(x)
static LONG InterlockedExchange(volatile LONG *p, LONG v) { LONG o = *p; *p = v; return o; }
static LONG InterlockedCompareExchange(volatile LONG *p, LONG v, LONG c) { LONG o = *p; if (o == c) *p = v; return o; }
#define KeMemoryBarrier() ((void)0)
static unsigned KeGetCurrentIrql(void) { return irql; }
static void KeBugCheckEx(ULONG a, ULONG_PTR b, ULONG_PTR c, ULONG_PTR d, ULONG_PTR e) { (void)a; (void)b; (void)c; (void)d; (void)e; CHECK(!"bugcheck"); }
static void VidSchpBugCheckInvalidFence(PDXGKRNL_ADAPTER a, ULONG f, ULONG l) { (void)a; (void)f; (void)l; CHECK(!"invalid fence"); }
static BOOLEAN DxgkCapsCoreInterfaceVersionAtLeast(int v, int l) { return v >= l; }
static BOOLEAN VidSchPolicyNodeEngineSupported(ULONG n, ULONG e, ULONG c) { return n < c && e == 0; }
static BOOLEAN VidSchpFenceReached(ULONG c, ULONG f) { return (LONG)(c - f) >= 0; }
static BOOLEAN DxgkIsSubmittedFenceIdentity(PDXGKRNL_ADAPTER a, ULONG n, ULONG f) { (void)a; (void)n; return f == 7 || f == 8; }
static VIDSCH_ENGINE_STATE VidSchpEngineStateAtInterrupt(PVIDSCH_ENGINE e) { (void)e; return VidSchEngineRunning; }
static BOOLEAN VidSchPolicyIgnoreEngineInterrupt(int s, int r) { return s == r; }
static BOOLEAN VidSchPolicyFenceAbortedByReset(ULONG f, ULONG c, ULONG t) { (void)f; (void)c; (void)t; return FALSE; }
static BOOLEAN VidSchPolicyCompletionAlreadyRetired(BOOLEAN p, ULONG f, ULONG c) { return !p && VidSchpFenceReached(c, f); }
static NTSTATUS DxgkNotifySubmissionFenceCompletion(PDXGKRNL_ADAPTER a, ULONG n, ULONG f, BOOLEAN p, DXGMMS2_FENCE_SNAPSHOT_V1 *s)
{ (void)p; a->NodeLastCompletedFenceId[n] = (LONG)f; s->LastCompletedFence = f; return 0; }
static void VidSchpUpdateFence(ULONG *t, ULONG f) { *t = f; }
static BOOLEAN VidSchpAcquireCall(PDXGKRNL_ADAPTER a) { (void)a; return TRUE; }
static void VidSchpReleaseCall(PDXGKRNL_ADAPTER a) { (void)a; }
static void DXGKRNL_ERR(const char *format, ...) { (void)format; }
static void DxgkpRequestAdapterTimeoutRecovery(PDXGKRNL_ADAPTER a) { (void)a; CHECK(irql == DISPATCH_LEVEL); ++resets; }
static LONG InterlockedIncrement(volatile LONG *p) { return ++*p; }
static LONG InterlockedOr(volatile LONG *p, LONG v) { LONG o = *p; *p |= v; return o; }
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define RtlCopyMemory memcpy
static LONGLONG DxgkDiagSequence(void) { return 0; }
static void KeAcquireSpinLock(int *l, KIRQL *o) { CHECK(!*l); *l = 1; *o = 0; }
static void KeReleaseSpinLock(int *l, KIRQL o) { (void)o; CHECK(*l); *l = 0; }
static BOOLEAN OldestDispatched(void *h, ULONG n, ULONG *f, ULONGLONG *c) { (void)h; (void)n; *f = oldest; *c = 1; return oldest != 0; }
static BOOLEAN Retire(void *h, ULONG n, ULONG f) { (void)h; (void)n; (void)f; return TRUE; }
static DXGMMS2_SCHEDULER_INTERFACE_V1 scheduler = { 0, OldestDispatched, Retire };
static PDXGMMS2_SCHEDULER_INTERFACE_V1 VidSchpScheduler(PDXGKRNL_ADAPTER a) { (void)a; return &scheduler; }
static PVIDSCH_DMA_PACKET VidSchpMarkActivePacketFaulted(PVIDSCH_ENGINE e, const DXGKARGCB_NOTIFY_INTERRUPT_DATA *d, ULONGLONG c, PDXGKRNL_DEVICE *v)
{ (void)e; (void)d; (void)c; if (faulted) { ++faulted->ReferenceCount; *v = faulted->Device; } return faulted; }
static BOOLEAN VidSchpForceEngineState(PVIDSCH_ENGINE e, int s) { (void)e; (void)s; return TRUE; }
static void VidSchpReferenceActiveCall(PDXGKRNL_ADAPTER a) { (void)a; }
static void VidSchpReferenceOutstandingWorkerLocked(PVIDSCH_ENGINE e) { CHECK(e->QueueLock); }
static void VidSchpFaultDumpWorker(void *p) { (void)p; }
static void ExInitializeWorkItem(int *w, void (*f)(void *), void *c) { (void)f; (void)c; *w = 1; }
static void ExQueueWorkItem(int *w, int q) { (void)q; CHECK(*w == 1); ++workers; }
static void VidSchDumpEngineDiagnostics(PDXGKRNL_ADAPTER a, BOOLEAN f) { (void)a; (void)f; }
static void DxgkGpuVaDumpRecentEvents(void) { }
static void DxgkDumpRecentKmtIoctls(void) { }
static void DxgkDeviceSetPageFaultState(PDXGKRNL_DEVICE d, D3DKMT_DEVICEPAGEFAULT_STATE *s) { (void)d; (void)s; }
static BOOLEAN DxgkDeviceSetPageFaultExecutionState(PDXGKRNL_DEVICE d) { (void)d; return TRUE; }
static void DxgkNotifySubmissionFenceTermination(PDXGKRNL_ADAPTER a, ULONG n, ULONG f) { (void)a; (void)n; (void)f; }
static BOOLEAN VidSchpDrainRetirements(PDXGKRNL_ADAPTER a) { (void)a; return TRUE; }
static void VidSchpDereferencePacket(PVIDSCH_DMA_PACKET p) { --p->ReferenceCount; }
static void VidSchpConsumePageFaultInterrupt(PVIDSCH_ENGINE Engine);
static void VidSchpProcessCompletion(PVIDSCH_ENGINE e) { ++processed; VidSchpConsumePageFaultInterrupt(e); }
"""

cases = r"""
static MINIPORT miniport;
static DXGKRNL_DEVICE device;
static VIDSCH_DMA_PACKET packet;
static VIDSCH_ENGINE engines[4];
static VIDSCH_CONTEXT context;
static DXGKRNL_ADAPTER adapter;

static void Reset(void)
{
    ULONG i;

    memset(engines, 0, sizeof(engines));
    memset(&context, 0, sizeof(context));
    memset(&adapter, 0, sizeof(adapter));
    context.Engines = engines;
    context.EngineCount = 4;
    context.Initialized = TRUE;
    miniport.InitData.s.Version = DXGK_CAPS_CORE_LEVEL_WDDM_2_0;
    adapter.VidSchContext = &context;
    adapter.MiniportContext = &miniport;
    adapter.TdrCompletionNotificationsEnabled = 1;
    adapter.NodeCount = 4;
    for (i = 0; i < 4; ++i)
    {
        adapter.NodeLastSubmittedFenceId[i] = 8;
        adapter.NodeLastCompletedFenceId[i] = 6;
        engines[i].Adapter = &adapter;
        engines[i].SchedulerOrdinal = i;
    }
    memset(&packet, 0, sizeof(packet));
    packet.ReferenceCount = 1;
    packet.Device = &device;
    faulted = &packet;
    oldest = 7;
    processed = resets = workers = 0;
}

static void Fault(ULONG node, ULONG fence, ULONG flags)
{
    DXGKARGCB_NOTIFY_INTERRUPT_DATA data;

    memset(&data, 0, sizeof(data));
    data.InterruptType = DXGK_INTERRUPT_DMA_PAGE_FAULTED;
    data.DmaPageFaulted.NodeOrdinal = node;
    data.DmaPageFaulted.FaultedFenceId = fence;
    data.DmaPageFaulted.PageFaultFlags = flags;
    irql = 11;
    VidSchNotifyInterrupt(&adapter, &data);
    CHECK(resets == 0);
}

static void Dpc(void)
{
    irql = DISPATCH_LEVEL;
    VidSchNotifyDpc(&adapter);
}

int main(void)
{
    const ULONG adapter_reset = DXGK_PAGE_FAULT_ADAPTER_RESET_REQUIRED;
    DXGKARGCB_NOTIFY_INTERRUPT_DATA done;

    /* no fence: what the RTX 3090 driver reports */
    Reset(); Fault(0, 0, DXGK_PAGE_FAULT_FENCE_INVALID | adapter_reset); Dpc();
    CHECK(resets == 1 && processed == 0);
    Dpc();
    CHECK(resets == 1);

    Reset(); Fault(1, 7, DXGK_PAGE_FAULT_FENCE_INVALID | adapter_reset); Dpc();
    CHECK(resets == 1 && processed == 0);
    Reset(); Fault(1, 0, adapter_reset); Dpc();
    CHECK(resets == 1);
    Reset(); Fault(1, 9, adapter_reset); Dpc();
    CHECK(resets == 1);
    Reset(); Fault(1, 5, adapter_reset); Dpc();
    CHECK(resets == 1);
    Reset(); Fault(9, 7, adapter_reset); Dpc();
    CHECK(resets == 1);

    /* several reports before one DPC ask for one reset */
    Reset(); Fault(0, 0, 6); Fault(2, 0, 6); Dpc();
    CHECK(resets == 1);
    Reset(); Fault(0, 0, 6); Dpc(); resets = 0; Fault(0, 0, 6); Dpc();
    CHECK(resets == 1);

    /* no reset asked for */
    Reset(); Fault(0, 0, DXGK_PAGE_FAULT_FENCE_INVALID | DXGK_PAGE_FAULT_WRITE); Dpc();
    CHECK(resets == 0 && processed == 0);

    /* a fault with a known submission is left to the engine's worker, which asks for the reset */
    Reset(); Fault(1, 7, adapter_reset); Dpc();
    CHECK(resets == 0 && processed == 1 && workers == 1 && engines[1].LastFaultFlags == adapter_reset);
    CHECK(engines[1].PageFaultInterruptState == 0 && packet.ReferenceCount == 2);

    /* a second report while the first waits for its DPC */
    Reset(); Fault(1, 7, DXGK_PAGE_FAULT_WRITE); Fault(1, 8, adapter_reset); Dpc();
    CHECK(resets == 1 && workers == 1);

    /* the submission retired, or is not the oldest, before the DPC */
    Reset(); Fault(1, 7, adapter_reset); adapter.NodeLastCompletedFenceId[1] = 7; Dpc();
    CHECK(resets == 1 && workers == 0 && engines[1].PageFaultInterruptState == 0);
    Reset(); oldest = 8; Fault(1, 7, adapter_reset); Dpc();
    CHECK(resets == 1 && workers == 0);
    Reset(); faulted = NULL; Fault(1, 7, adapter_reset); Dpc();
    CHECK(resets == 1 && workers == 0);
    Reset(); faulted = NULL; Fault(1, 7, DXGK_PAGE_FAULT_WRITE); Dpc();
    CHECK(resets == 0 && workers == 0);

    /* a reset in progress already answers the report */
    Reset(); adapter.TdrCompletionNotificationsEnabled = 0; Fault(0, 0, 6); Dpc();
    CHECK(resets == 0);
    Reset(); context.Initialized = FALSE; Fault(0, 0, 6); Dpc();
    CHECK(resets == 0);

    /* completions are unchanged */
    Reset();
    memset(&done, 0, sizeof(done));
    done.InterruptType = DXGK_INTERRUPT_DMA_COMPLETED;
    done.DmaCompleted.SubmissionFenceId = 7;
    done.DmaCompleted.NodeOrdinal = 3;
    irql = 11;
    VidSchNotifyInterrupt(&adapter, &done);
    Dpc();
    CHECK(resets == 0 && processed == 1 && adapter.NodeLastCompletedFenceId[3] == 7);

    printf("vidsch fault notify: %u failures\n", failures);
    return failures != 0;
}
"""

with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "fault-notify-test"
    subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-Wno-unused-function",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-g",
                    "-x", "c", "-", "-o", str(exe)], input=fixture + functions + cases, text=True, check=True)
    subprocess.run([str(exe)], check=True)
