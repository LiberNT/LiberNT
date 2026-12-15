#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A timeout reset and an MMIO flip that releases allocations finish without waiting for each other
# COPYRIGHT:   Copyright 2026 LiberNT
#
# The reset (DxgkpTdrWorker) takes KmdExclusiveMutex, closes KMD admission and blocks the VidMm destroy
# queues, then calls DxgkPresentRetireScanout, which waits for each queue's MmioPresentMutex. An MMIO flip
# holds MmioPresentMutex. When the flip destroys its present binding, or drops the last reference of the
# allocation it displaced, the destroy runs inline because the queues are blocked, and its page-table flush
# cannot begin a KMD transaction, so it waits in DxgkGpuVaWaitForKmdResetBoundary for KmdExclusiveMutex.
# The test builds DxgkpExecuteMmioFlip, DxgkPresentRetireScanout, DxgkGpuVaWaitForKmdResetBoundary and the
# scanout release helpers from the driver. The destroy chain between them (DxgkVidMmDestroyPresentBinding
# or DxgkVidMmDereferenceAllocation down to the flush) is a stub that calls the real wait, as the driver
# does when the flush returns STATUS_DELETE_PENDING. The reset starts while the flip holds the mutex; both
# must finish within 5 seconds.
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
driver = pathlib.Path(args.root) / 'drivers/directx/dxgkrnl'
present = (driver / 'present.c').read_text(encoding='latin-1')
gpuva = (driver / 'gpuva.c').read_text(encoding='latin-1')


def function(text, returns, name, required=True):
    match = re.search(r'(?ms)^%s\n%s\(.*?^\}\n' % (returns, name), text)
    if not match:
        if required:
            raise RuntimeError('%s not found' % name)
        return ''
    return match.group(0)


fixture = r'''
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#define _In_
#define _In_opt_
#define _Inout_
#define _Out_
#define VOID void
#define NTAPI
#define TRUE 1
#define FALSE 0
#define PAGED_CODE() ((void)0)
#define ASSERT(x) ((void)0)
#define DXGKRNL_WARN(...) ((void)0)
#define DXGKRNL_TRACE(...) ((void)0)
#define DXGKDDI_INTERFACE_VERSION 0
#define DXGKDDI_INTERFACE_VERSION_WDDM2_1 1
#define DXGKDDI_INTERFACE_VERSION_WDDM2_2 2
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define RtlCopyMemory memcpy
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_RETRY ((NTSTATUS)0xC000022D)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_INVALID_HANDLE ((NTSTATUS)0xC0000008)
#define STATUS_DELETE_PENDING ((NTSTATUS)0xC0000056)
#define STATUS_DEVICE_REMOVED ((NTSTATUS)0xC00002B6)
#define STATUS_DEVICE_RESET ((NTSTATUS)0xC000048B)
#define TAG_DXGK_PRESENT 0
#define Executive 0
#define KernelMode 0
#define RXGK_PRESENT_MAX_OVERLAYS 2
#define D3DDDI_FLIPINTERVAL_IMMEDIATE 0
#define D3DDDI_FLIPINTERVAL_ONE 1
#define D3DKMT_DEVICEEXECUTION_ACTIVE 1
#define DxgkAdapterStateStarted 2
typedef uint8_t BOOLEAN, UCHAR;
typedef uint32_t ULONG, UINT, D3DDDI_VIDEO_PRESENT_SOURCE_ID;
typedef int32_t LONG, NTSTATUS;
typedef int64_t LONG64, LONGLONG;
typedef uint64_t ULONG64;
typedef void *PVOID, *HANDLE;
typedef union { LONGLONG QuadPart; } PHYSICAL_ADDRESS;
typedef struct { LONG left, top, right, bottom; } RECT;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static int IsListEmpty(PLIST_ENTRY h) { return h->Flink == h; }
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h) { PLIST_ENTRY e = h->Flink; h->Flink = e->Flink; e->Flink->Blink = h; return e; }
#define InterlockedCompareExchange(p, x, c) __sync_val_compare_and_swap((p), (c), (x))
#define InterlockedCompareExchange64(p, x, c) __sync_val_compare_and_swap((p), (c), (x))
#define InterlockedIncrement(p) __sync_add_and_fetch((p), 1)
#define InterlockedExchange(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedAnd(p, v) __sync_fetch_and_and((p), (v))
#define ExFreePoolWithTag(p, t) free(p)
#define ObReferenceObject(o) ((void)(o))
#define ObDereferenceObject(o) ((void)(o))
#define PsGetCurrentThread() ((PVOID)(uintptr_t)pthread_self())

/* A KMUTEX: one owner, recursive, and every wait on it can be seen */
typedef struct { pthread_mutex_t Lock; pthread_cond_t Free; PVOID Owner; int Count; } KMUTEX;
static NTSTATUS KeWaitForSingleObject(PVOID Object, int Reason, int Mode, BOOLEAN Alertable, PVOID Timeout)
{
    KMUTEX *M = Object;
    PVOID Self = PsGetCurrentThread();
    (void)Reason; (void)Mode; (void)Alertable; (void)Timeout;
    pthread_mutex_lock(&M->Lock);
    while (M->Count && M->Owner != Self)
        pthread_cond_wait(&M->Free, &M->Lock);
    M->Owner = Self;
    M->Count++;
    pthread_mutex_unlock(&M->Lock);
    return STATUS_SUCCESS;
}
static LONG KeReleaseMutex(KMUTEX *M, BOOLEAN Wait)
{
    (void)Wait;
    pthread_mutex_lock(&M->Lock);
    if (--M->Count == 0)
    {
        M->Owner = NULL;
        pthread_cond_broadcast(&M->Free);
    }
    pthread_mutex_unlock(&M->Lock);
    return 0;
}
static BOOLEAN Holds(KMUTEX *M)
{
    BOOLEAN Held;
    pthread_mutex_lock(&M->Lock);
    Held = M->Count && M->Owner == PsGetCurrentThread();
    pthread_mutex_unlock(&M->Lock);
    return Held;
}

typedef struct { PVOID Process; HANDLE ContextHandle; } DXGKRNL_SCANOUT_OWNER, *PDXGKRNL_SCANOUT_OWNER;
typedef struct _DXGKVMM_ALLOCATION { HANDLE MiniportHandle; D3DDDI_VIDEO_PRESENT_SOURCE_ID PrimaryVidPnSourceId; ULONG SegmentId; LONG References; } DXGKVMM_ALLOCATION, *PDXGKVMM_ALLOCATION;
typedef struct { PDXGKVMM_ALLOCATION Allocation; ULONG LayerIndex; } DXGKRNL_PRESENT_OVERLAY;
typedef struct { LIST_ENTRY ListEntry; PDXGKVMM_ALLOCATION Allocation; DXGKRNL_PRESENT_OVERLAY Overlays[RXGK_PRESENT_MAX_OVERLAYS]; } DXGKP_UNCONFIRMED_FLIP, *PDXGKP_UNCONFIRMED_FLIP;
typedef struct { NTSTATUS Status; } DXGKRNL_FLIP_FAULT;
typedef struct _DXGKRNL_DEVICE { HANDLE hMiniportDevice; LONG ExecutionState, Destroying; PVOID OwnerProcess; } DXGKRNL_DEVICE, *PDXGKRNL_DEVICE;
typedef struct _DXGKRNL_CONTEXT { HANDLE hMiniportContext; LONG Destroying; PDXGKRNL_DEVICE Device; HANDLE Handle; } DXGKRNL_CONTEXT, *PDXGKRNL_CONTEXT;
typedef struct {
    PDXGKVMM_ALLOCATION SourceAllocation, MmioFlipBinding;
    HANDLE hDestination, hSource, Window;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
    PDXGKRNL_CONTEXT Context;
    PDXGKRNL_DEVICE Device;
    LONG64 CompositorGeneration;
    ULONG FlipInterval, OverlayCount;
    DXGKRNL_PRESENT_OVERLAY Overlays[RXGK_PRESENT_MAX_OVERLAYS];
    RECT SrcRect, DstRect;
    ULONG64 PresentId;
    PVOID DeviceWork;
} DXGKRNL_PRESENT_ENTRY, *PDXGKRNL_PRESENT_ENTRY;
typedef struct {
    KMUTEX MmioPresentMutex;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
    PDXGKVMM_ALLOCATION MmioPendingAllocation, MmioCurrentAllocation;
    HANDLE MmioPendingHandle, MmioCurrentHandle;
    DXGKRNL_PRESENT_OVERLAY MmioPendingOverlays[RXGK_PRESENT_MAX_OVERLAYS], MmioCurrentOverlays[RXGK_PRESENT_MAX_OVERLAYS];
    DXGKRNL_SCANOUT_OWNER MmioPendingOwner, MmioCurrentOwner;
    LONG64 MmioLastFlipSequence;
    BOOLEAN DmaFlipActive, HdrMetadataFromFlip, HdrMetadataApplied;
    LIST_ENTRY MmioUnconfirmedList;
    LONG PresentedFrameCount;
    DXGKRNL_FLIP_FAULT MmioFault;
} DXGKRNL_PRESENT_QUEUE, *PDXGKRNL_PRESENT_QUEUE;
typedef NTSTATUS (*DDI)(PVOID, PVOID);
typedef struct {
    PDXGKRNL_PRESENT_QUEUE PresentQueues;
    ULONG PresentQueueCount;
    LONG64 VsyncScanoutAddress[4], VsyncScanoutSequence[4], ScanoutModeSetGeneration[4], VBlankResetGeneration;
    LONG VBlankResetActive, PresentQueueStopping, MpoDisabledSources, MpoPostPresentLayers[32];
    struct { BOOLEAN MultiEngineAware; } SchedulingCaps;
    PVOID MiniportDeviceContext;
    struct { DDI DxgkDdiSetVidPnSourceAddress, DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay, DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3; } Cb;
    int State;
    LONG MiniportCallbacksValid, KmdCallsBlocked;
    PVOID KmdExclusiveOwnerThread, KmdTransactionOwnerThread;
    KMUTEX KmdExclusiveMutex;
} DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
#define DXGK_CB_FULL(a, f) ((a)->Cb.f)
typedef struct { ULONG Value; } FLAGS;
typedef struct { ULONG LayerIndex; BOOLEAN Enabled; ULONG AllocationSegment; PHYSICAL_ADDRESS AllocationAddress; HANDLE hAllocation; ULONG PlaneAttributes; } DXGK_MULTIPLANE_OVERLAY_PLANE;
typedef struct {
    PDXGKRNL_ADAPTER Adapter;
    struct { D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId; HANDLE hAllocation; ULONG PrimarySegment; PHYSICAL_ADDRESS PrimaryAddress;
             ULONG ContextCount; HANDLE Context[1]; struct { BOOLEAN FlipImmediate, FlipOnNextVSync; } Flags; } Args;
    LONG64 ArmSequence;
    NTSTATUS Status;
} DXGKP_MMIO_FLIP_CALL;
typedef struct {
    PDXGKRNL_ADAPTER Adapter;
    DXGK_MULTIPLANE_OVERLAY_PLANE Planes[RXGK_PRESENT_MAX_OVERLAYS * 2 + 1];
    struct { D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId; ULONG ContextCount; HANDLE Context[1]; ULONG PlaneCount;
             DXGK_MULTIPLANE_OVERLAY_PLANE *pPlanes; struct { BOOLEAN FlipImmediate, FlipOnNextVSync; } Flags; } Args;
    LONG64 ArmSequence;
    NTSTATUS Status;
} DXGKP_MMIO_OVERLAY_CALL;
typedef struct { int Unused; } DXGK_ALLOCATIONLIST;

/* The scenario: the reset starts while the flip holds MmioPresentMutex at its wait for scan-out */
static int FlipHolds, ResetHolds, FailFirstWait, ScanoutWaits;
static pthread_mutex_t StepLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Step = PTHREAD_COND_INITIALIZER;
static void Signal(int *Flag) { pthread_mutex_lock(&StepLock); *Flag = 1; pthread_cond_broadcast(&Step); pthread_mutex_unlock(&StepLock); }
static void Await(int *Flag) { pthread_mutex_lock(&StepLock); while (!*Flag) pthread_cond_wait(&Step, &StepLock); pthread_mutex_unlock(&StepLock); }
static int DestroyedUnderMutex;
static PDXGKRNL_PRESENT_QUEUE TheQueue;
BOOLEAN DxgkGpuVaWaitForKmdResetBoundary(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_DEVICE SubmissionDevice);
static PDXGKRNL_ADAPTER TheAdapter;
static PDXGKRNL_DEVICE TheDevice;
/* VidMm destroys inline while the reset blocks its queues, and the page-table flush finds admission closed */
static void DestroyInline(void)
{
    if (Holds(&TheQueue->MmioPresentMutex))
        DestroyedUnderMutex++;
    if (InterlockedCompareExchange(&TheAdapter->KmdCallsBlocked, 0, 0))
        (void)DxgkGpuVaWaitForKmdResetBoundary(TheAdapter, TheDevice);
}
static NTSTATUS DxgkVidMmDestroyPresentBinding(PDXGKRNL_DEVICE Device, PDXGKVMM_ALLOCATION Binding) { (void)Device; (void)Binding; DestroyInline(); return STATUS_SUCCESS; }
static VOID DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION Allocation)
{
    if (__sync_sub_and_fetch(&Allocation->References, 1) == 0)
        DestroyInline();
}
static VOID DxgkVidMmReleaseSubmissionResidencyPin(PDXGKVMM_ALLOCATION Allocation) { (void)Allocation; }
static NTSTATUS DxgkpWaitForMmioScanout(PDXGKRNL_PRESENT_QUEUE Queue, PDXGKRNL_PRESENT_ENTRY Entry, LONG64 ResetGeneration, BOOLEAN Armed,
                                        LONG64 Target, BOOLEAN Flipped, PHYSICAL_ADDRESS Address, ULONG64 PresentId, LONG64 *Observed)
{
    int Wait = ++ScanoutWaits;
    (void)Queue; (void)Entry; (void)ResetGeneration; (void)Armed; (void)Target; (void)Flipped; (void)Address; (void)PresentId;
    *Observed = Target;
    /* The first wait is before the flip, the second one after it */
    if ((FailFirstWait && Wait == 1) || (!FailFirstWait && Wait == 2))
    {
        Signal(&FlipHolds);
        Await(&ResetHolds);
        return FailFirstWait ? STATUS_DEVICE_RESET : STATUS_SUCCESS;
    }
    return STATUS_SUCCESS;
}
static BOOLEAN DxgkpMmioFlipUsesMpo3(PDXGKRNL_ADAPTER A) { (void)A; return FALSE; }
static NTSTATUS DxgkpWaitForPresentWrites(PDXGKRNL_PRESENT_ENTRY E, BOOLEAN W) { (void)E; (void)W; return STATUS_SUCCESS; }
static NTSTATUS DxgkpReopenMmioQueue(PDXGKRNL_ADAPTER A, PDXGKRNL_PRESENT_QUEUE Q) { (void)A; (void)Q; return STATUS_SUCCESS; }
static NTSTATUS DxgkVidPnAcquireScanoutLease(PDXGKRNL_ADAPTER A, PDXGKRNL_DEVICE D, D3DDDI_VIDEO_PRESENT_SOURCE_ID S, HANDLE W, LONG64 G, BOOLEAN *L)
{ (void)A; (void)D; (void)S; (void)W; (void)G; *L = TRUE; return STATUS_SUCCESS; }
static VOID DxgkVidPnReleaseScanoutLease(VOID) { }
static NTSTATUS DxgkFlipCoreScanoutStatus(NTSTATUS S) { return S; }
static VOID DxgkFlipCoreRecordFault(DXGKRNL_FLIP_FAULT *F, NTSTATUS S, LONG64 G) { (void)F; (void)S; (void)G; }
static NTSTATUS DxgkVidMmEnsureAllocationApertureMapped(PDXGKVMM_ALLOCATION A) { (void)A; return STATUS_SUCCESS; }
static NTSTATUS DxgkVidMmEnsureReferencedAllocationApertureMapped(PDXGKVMM_ALLOCATION A) { (void)A; return STATUS_SUCCESS; }
static NTSTATUS DxgkVidMmAcquireSubmissionResidencyPinEx(PDXGKVMM_ALLOCATION A, PDXGKRNL_ADAPTER D, DXGK_ALLOCATIONLIST *P, BOOLEAN W) { (void)A; (void)D; (void)P; (void)W; return STATUS_SUCCESS; }
static PHYSICAL_ADDRESS DxgkVidMmGetAllocationPrimaryAddress(PDXGKVMM_ALLOCATION A) { PHYSICAL_ADDRESS P; (void)A; P.QuadPart = 0x1000; return P; }
static BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER A) { return !InterlockedCompareExchange(&A->KmdCallsBlocked, 0, 0); }
static VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER A) { (void)A; }
static VOID DxgkMpoPrimaryPlane(RECT *S, RECT *D, DXGKRNL_PRESENT_OVERLAY *P) { (void)S; (void)D; memset(P, 0, sizeof(*P)); }
static VOID DxgkMpoAttributes(const DXGKRNL_PRESENT_OVERLAY *P, ULONG *A) { (void)P; *A = 0; }
static BOOLEAN DxgkAdvancedColorSourceActive(PDXGKRNL_ADAPTER A, D3DDDI_VIDEO_PRESENT_SOURCE_ID S) { (void)A; (void)S; return FALSE; }
static BOOLEAN DxgkMpo3Supported(PDXGKRNL_ADAPTER A) { (void)A; return FALSE; }
static NTSTATUS DxgkpSetMmioSourceAddress(PVOID C) { ((DXGKP_MMIO_FLIP_CALL *)C)->Status = STATUS_SUCCESS; return STATUS_SUCCESS; }
static NTSTATUS DxgkpSetMmioOverlays(PVOID C) { (void)C; return STATUS_SUCCESS; }
static NTSTATUS DxgkSynchronizeScanoutExecution(PDXGKRNL_ADAPTER A, NTSTATUS (*Routine)(PVOID), PVOID Context, BOOLEAN *Synchronized)
{ (void)A; *Synchronized = TRUE; return Routine(Context); }
static VOID DxgkPresentSetVisibilityIfDeferred(PDXGKRNL_ADAPTER A, D3DDDI_VIDEO_PRESENT_SOURCE_ID S) { (void)A; (void)S; }
static VOID DxgkDeviceCompletePresent(PDXGKRNL_DEVICE D, PVOID W, NTSTATUS S) { (void)D; (void)W; (void)S; }
static VOID DxgkpDeliverMpoPostPresent(PDXGKRNL_ADAPTER A, PDXGKRNL_PRESENT_QUEUE Q) { (void)A; (void)Q; }
'''

harness = r'''
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_PRESENT_QUEUE Queue;
static DXGKRNL_DEVICE Device = { (HANDLE)1, D3DKMT_DEVICEEXECUTION_ACTIVE, 0, NULL };
static DXGKVMM_ALLOCATION Source = { (HANDLE)2, 0, 1, 1 }, Binding = { (HANDLE)3, 0, 1, 1 }, Shown = { (HANDLE)4, 0, 1, 1 };
static DXGKRNL_PRESENT_ENTRY Entry;
static int FlipDone, ResetDone;
static NTSTATUS DummyDdi(PVOID A, PVOID B) { (void)A; (void)B; return STATUS_SUCCESS; }

static void InitMutex(KMUTEX *M) { pthread_mutex_init(&M->Lock, NULL); pthread_cond_init(&M->Free, NULL); M->Count = 0; M->Owner = NULL; }

/* DxgkpTdrWorker: the exclusive section, then the scan-out retire */
static void *Reset(void *Unused)
{
    (void)Unused;
    Await(&FlipHolds);
    KeWaitForSingleObject(&Adapter.KmdExclusiveMutex, 0, 0, FALSE, NULL);
    InterlockedExchange(&Adapter.KmdCallsBlocked, 1);
    InterlockedExchange(&Adapter.VBlankResetActive, 1);
    Adapter.KmdExclusiveOwnerThread = PsGetCurrentThread();
    Signal(&ResetHolds);
    DxgkPresentRetireScanout(&Adapter);
    Adapter.KmdExclusiveOwnerThread = NULL;
    KeReleaseMutex(&Adapter.KmdExclusiveMutex, FALSE);
    __atomic_store_n(&ResetDone, 1, __ATOMIC_SEQ_CST);
    return NULL;
}

static void *Flip(void *Unused)
{
    (void)Unused;
    DxgkpExecuteMmioFlip(&Adapter, &Queue, &Entry);
    __atomic_store_n(&FlipDone, 1, __ATOMIC_SEQ_CST);
    return NULL;
}

int main(int argc, char **argv)
{
    pthread_t A, B;
    struct timespec Start, Now;

    FailFirstWait = argc > 1 && !strcmp(argv[1], "failed");
    InitMutex(&Queue.MmioPresentMutex);
    InitMutex(&Adapter.KmdExclusiveMutex);
    InitializeListHead(&Queue.MmioUnconfirmedList);
    Adapter.PresentQueues = &Queue;
    Adapter.PresentQueueCount = 1;
    Adapter.Cb.DxgkDdiSetVidPnSourceAddress = DummyDdi;
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.MiniportCallbacksValid = 1;
    Queue.MmioCurrentAllocation = &Shown;
    Entry.SourceAllocation = &Source;
    Entry.MmioFlipBinding = &Binding;
    Entry.Device = &Device;
    Entry.FlipInterval = D3DDDI_FLIPINTERVAL_ONE;
    TheQueue = &Queue;
    TheAdapter = &Adapter;
    TheDevice = &Device;

    pthread_create(&A, NULL, Flip, NULL);
    pthread_create(&B, NULL, Reset, NULL);
    clock_gettime(CLOCK_MONOTONIC, &Start);
    for (;;)
    {
        usleep(10000);
        if (__atomic_load_n(&FlipDone, __ATOMIC_SEQ_CST) && __atomic_load_n(&ResetDone, __ATOMIC_SEQ_CST))
            break;
        clock_gettime(CLOCK_MONOTONIC, &Now);
        if (Now.tv_sec - Start.tv_sec >= 5)
        {
            printf("deadlock %d\n", DestroyedUnderMutex);
            fflush(stdout);
            _exit(0);
        }
    }
    pthread_join(A, NULL);
    pthread_join(B, NULL);
    printf("done %d\n", DestroyedUnderMutex);
    return 0;
}
'''

code = '\n'.join([fixture,
                  function(present, 'static VOID', 'DxgkpReleaseScanoutOwner'),
                  function(present, 'static VOID', 'DxgkpAssignScanoutOwner'),
                  function(present, 'static VOID', 'DxgkpReleaseScanoutAllocation'),
                  function(present, 'static VOID', 'DxgkpReleaseUnconfirmedFlipList', required=False),
                  function(present, 'static VOID', 'DxgkpReleaseUnconfirmedFlips'),
                  function(present, 'VOID', 'DxgkPresentRetireScanout'),
                  function(present, 'static NTSTATUS', 'DxgkpExecuteMmioFlip'),
                  function(gpuva, 'BOOLEAN', 'DxgkGpuVaWaitForKmdResetBoundary'),
                  harness])
checks = failures = 0
with tempfile.TemporaryDirectory() as work:
    work = pathlib.Path(work)
    (work / 'flip.c').write_text(code)
    subprocess.run([args.cc, '-O1', '-pthread', '-w', str(work / 'flip.c'), '-o', str(work / 'flip')], check=True)
    for case, text in (('failed', 'a flip that fails because a reset started destroys its present binding'),
                       ('flipped', 'a flip that completes as a reset starts releases the allocation it displaced')):
        result = subprocess.run([str(work / 'flip'), case], capture_output=True, text=True, check=True)
        outcome, under = result.stdout.split()
        checks += 1
        if outcome == 'done' and under == '0':
            print('ok   %s after MmioPresentMutex, and the reset and the flip both finish' % text)
        else:
            failures += 1
            print('fail %s after MmioPresentMutex, and the reset and the flip both finish: %s (%s release under the mutex)' %
                  (text, 'they wait for each other' if outcome == 'deadlock' else outcome, under))
print('checks: %d failures: %d' % (checks, failures))
raise SystemExit(1 if failures else 0)
