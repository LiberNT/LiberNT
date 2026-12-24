#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A completed paging packet returns its pooled buffer while the retire worker is blocked
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
adapter = (args.root / 'drivers/directx/dxgkrnl/adapter.c').read_text()


paging_source = (args.root / 'drivers/directx/dxgkrnl/paging.c').read_text()


def function(name, source=adapter):
    match = re.search(r'(?ms)^(?:static )?(?:VOID|NTSTATUS|BOOLEAN|PDXGKRNL_DMA_BUFFER)\n(?:NTAPI\n)?' + name + r'\(.*?^\}\n', source)
    if match is None:
        raise SystemExit(f'FAIL {name} not found')
    return match[0]


tracked = (args.root / 'drivers/directx/dxgkrnl/tracked_work_core.c').read_text()
header = (args.root / 'drivers/directx/dxgkrnl/tracked_work_core.h').read_text()
types = header[header.index('typedef enum'):header.index('VOID DxgkTrackedWorkCoreInitialize')]
state = ''.join(re.search(r'(?ms)^(?:static )?(?:VOID|BOOLEAN) ' + name + r'\(.*?^\}\n', tracked)[0]
                for name in ('DxgkpTrackedWorkAdjustInFlightLocked', 'DxgkpTrackedWorkCompleteLocked',
                             'DxgkTrackedWorkCoreCommit', 'DxgkTrackedWorkCoreRetire'))
helper = ''
if 'DxgkpReturnCompletedPagingBuffers' in adapter:
    helper = function('DxgkpReturnCompletedPagingBuffers')
if 'DxgkpDetachCompletedPagingBuffer' in adapter:
    helper += function('DxgkpDetachCompletedPagingBuffer')

fixture = r'''
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char BOOLEAN, KIRQL;
typedef unsigned int ULONG;
typedef int LONG;
typedef int NTSTATUS;
typedef long long LONGLONG;
typedef unsigned long long ULONGLONG;
typedef void *PVOID;
#define VOID void
#define TRUE 1
#define FALSE 0
#define NTAPI
#define _In_
#define _Inout_
#define _Out_
#define PAGED_CODE()
#define ASSERT assert
#define STATUS_SUCCESS 0
#define STATUS_TIMEOUT 0x102
#define STATUS_IO_TIMEOUT ((NTSTATUS)0xC00000B5L)
#define REACTOS_WDDM_TARGET_LEVEL 2200
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static BOOLEAN IsListEmpty(PLIST_ENTRY h) { return h->Flink == h; }
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Blink = h->Blink; e->Flink = h; h->Blink->Flink = e; h->Blink = e; }
static void RemoveEntryList(PLIST_ENTRY e) { e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink; }
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h) { PLIST_ENTRY e = h->Flink; RemoveEntryList(e); return e; }
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER;
typedef int KSPIN_LOCK, KEVENT, WORK_QUEUE_ITEM;
#define KeAcquireSpinLock(l, o) (*(o) = 0)
#define KeReleaseSpinLock(l, o) ((void)(o))
#define KeClearEvent(e) ((void)0)
#define KeSetEvent(e, b, w) (++pool_signals)
#define IO_NO_INCREMENT 0
#define DelayedWorkQueue 1
#define Executive 0
#define KernelMode 0
static int pool_signals, workers, waits;
static ULONGLONG now;
#define ExQueueWorkItem(i, q) (++workers)
#define KeQueryInterruptTime() (now)
#define RtlZeroMemory(p, n) memset(p, 0, n)
static LONG InterlockedIncrement(LONG *v) { return ++*v; }
static LONG InterlockedDecrement(LONG *v) { return --*v; }
static LONG InterlockedCompareExchange(LONG *v, LONG x, LONG c) { LONG o = *v; if (o == c) *v = x; return o; }
typedef struct _ADAPTER *PDXGKRNL_ADAPTER;
typedef struct {
    PDXGKRNL_ADAPTER OwnerAdapter;
    ULONG SubmissionStartOffset, SubmissionEndOffset, PrivateDataUsed, PrivateDataSize;
    PVOID PrivateData;
    BOOLEAN PagingPoolOwned;
    LIST_ENTRY CacheListEntry;
} DXGKRNL_DMA_BUFFER, *PDXGKRNL_DMA_BUFFER;
#define _In_opt_
#define DISPATCH_LEVEL 2
#define KeGetCurrentIrql() DISPATCH_LEVEL
typedef BOOLEAN *PBOOLEAN;
''' + types + state + r'''
typedef struct { struct { BOOLEAN DisableGpuTimeout; } UserModeCreateFlags; } CONTEXT;
typedef struct {
    LIST_ENTRY ListEntry;
    ULONG NodeOrdinal, SubmissionFenceId;
    PDXGKRNL_DMA_BUFFER DmaBuffer;
    PDXGKRNL_ADAPTER Adapter;
    CONTEXT *Context;
    BOOLEAN TimeoutExempt;
    LONG ReservationActive;
    DXGK_TRACKED_WORK_CORE TrackedWork;
    BOOLEAN CleanupAsCompleted;
} DXGKRNL_SUBMIT_DMA_BUFFER, *PDXGKRNL_SUBMIT_DMA_BUFFER;
typedef struct _ADAPTER {
    ULONG LastCompletedSubmissionFenceId, NodeLastCompletedFenceId[8];
    LONG PagingVirtualReady, PagingApertureReady;
    LONG SubmitDmaRetireWorkQueued, SubmitDmaRetireActiveWorkers, State;
    KSPIN_LOCK SubmitDmaLock, PagingBufferPoolLock;
    KEVENT SubmitDmaRetireDrainedEvent, PagingBufferPoolEvent;
    LIST_ENTRY SubmitDmaListHead, SubmitDmaRetireListHead, PagingBufferPoolList;
    WORK_QUEUE_ITEM SubmitDmaRetireWorkItem;
} DXGKRNL_ADAPTER;
static LONG DxgkpRetireTraceCount;
#define DXGKRNL_TRACE(...) ((void)0)
static BOOLEAN DxgkpFenceIdReached(ULONG Completed, ULONG Fence) { return (LONG)(Completed - Fence) >= 0; }
static LONG InterlockedExchange(LONG *v, LONG x) { LONG old = *v; *v = x; return old; }
static int reserved, watched, signals, in_flight;
#define DxgkpStampTrackedDmaReferencesLocked(a,e) ((void)0)
#define DxgkpReleaseSubmitDmaReservationLocked(a) (--reserved)
#define DxgkpWatchSubmittedWork(a) (++watched)
static void Adjust(void *context, LONG delta) { in_flight += delta; assert(in_flight >= 0); }
static void Publish(void *context) { ++signals; }
static VOID DxgkFreeDmaBuffer(PDXGKRNL_DMA_BUFFER DmaBuffer)
{
    PDXGKRNL_ADAPTER Adapter;
    KIRQL OldIrql;
    if (DmaBuffer == NULL)
        return;
    Adapter = DmaBuffer->OwnerAdapter;
    assert(DmaBuffer->PagingPoolOwned);
    KeAcquireSpinLock(&Adapter->PagingBufferPoolLock, &OldIrql);
    InsertTailList(&Adapter->PagingBufferPoolList, &DmaBuffer->CacheListEntry);
    KeReleaseSpinLock(&Adapter->PagingBufferPoolLock, OldIrql);
    KeSetEvent(&Adapter->PagingBufferPoolEvent, IO_NO_INCREMENT, FALSE);
}
static NTSTATUS KeWaitForSingleObject(PVOID Object, int Reason, int Mode, BOOLEAN Alertable, LARGE_INTEGER *Timeout)
{
    (void)Object; (void)Reason; (void)Mode; (void)Alertable;
    ++waits;
    now += (ULONGLONG)(-Timeout->QuadPart);
    return STATUS_TIMEOUT;
}
''' + helper + function('DxgkRetireCompletedDmaBuffers') + function('DxgkAcquirePagingDmaBuffer') + r'''
#define NT_SUCCESS(s) ((s) >= 0)
#define DxgkpPagingBufferBytes(a) 131072u
#define DxgkTakePagingDmaBufferAtLeast(a,b,o) (abort(), -1)
#define DxgkpPagingAddApertureBuffer(a,s,b,o) (abort(), -1)
#define DxgkAllocateDmaBufferWithPrivateData(a,b,n,o) (abort(), -1)
#include <stdlib.h>
static unsigned acquisitions;
static NTSTATUS AcquireOnce(PDXGKRNL_ADAPTER adapter, PDXGKRNL_DMA_BUFFER *out)
{
    ++acquisitions;
    if (acquisitions > 1)
        return STATUS_SUCCESS;
    return DxgkAcquirePagingDmaBuffer(adapter, out);
}
#define DxgkAcquirePagingDmaBuffer AcquireOnce
''' + function('DxgkpPagingAllocateDmaBuffer', paging_source) + r'''
#undef DxgkAcquirePagingDmaBuffer
''' + function('DxgkCommitTrackedDmaBuffer') + r'''
int main(void)
{
    static DXGKRNL_ADAPTER a;
    static DXGKRNL_DMA_BUFFER paging;
    static DXGKRNL_SUBMIT_DMA_BUFFER entry;
    PDXGKRNL_DMA_BUFFER got = NULL;

    InitializeListHead(&a.SubmitDmaListHead);
    InitializeListHead(&a.SubmitDmaRetireListHead);
    InitializeListHead(&a.PagingBufferPoolList);
    paging.OwnerAdapter = &a;
    paging.PagingPoolOwned = TRUE;
    InitializeListHead(&paging.CacheListEntry);
    entry.TrackedWork.State = DxgkTrackedWorkCommitted;
    entry.NodeOrdinal = 5;
    entry.SubmissionFenceId = 40;
    entry.DmaBuffer = &paging;
    InsertTailList(&a.SubmitDmaListHead, &entry.ListEntry);
    a.NodeLastCompletedFenceId[5] = 40;

    assert(DxgkAcquirePagingDmaBuffer(&a, &got) == STATUS_SUCCESS);
    assert(got == &paging);
    assert(entry.DmaBuffer == NULL);
    assert(entry.TrackedWork.State == DxgkTrackedWorkRetired);
    assert(!IsListEmpty(&a.SubmitDmaRetireListHead));
    assert(workers == 1);
    assert(now < 2000ULL * 10000);

    {
        static DXGKRNL_ADAPTER other;
        static DXGKRNL_DMA_BUFFER foreign;
        static DXGKRNL_SUBMIT_DMA_BUFFER entry2;
        foreign.OwnerAdapter = &other;
        foreign.PagingPoolOwned = TRUE;
        InitializeListHead(&foreign.CacheListEntry);
        entry2.TrackedWork.State = DxgkTrackedWorkCommitted;
        entry2.NodeOrdinal = 5;
        entry2.SubmissionFenceId = 41;
        entry2.DmaBuffer = &foreign;
        InsertTailList(&a.SubmitDmaListHead, &entry2.ListEntry);
        a.NodeLastCompletedFenceId[5] = 41;
        DxgkRetireCompletedDmaBuffers(&a);
        assert(entry2.DmaBuffer == &foreign);
        assert(IsListEmpty(&a.PagingBufferPoolList));
    }
    got = NULL;
    assert(DxgkAcquirePagingDmaBuffer(&a, &got) == STATUS_IO_TIMEOUT);
    assert(got == NULL);
    assert(now >= 2000ULL * 10000);
    for (int aperture = 0; aperture <= 1; ++aperture)
    {
        a.PagingApertureReady = aperture;
        a.PagingVirtualReady = !aperture;
        acquisitions = 0;
        got = &paging;
        NTSTATUS status = DxgkpPagingAllocateDmaBuffer(&a, 131072, FALSE, &got);
        if (acquisitions != 1 || status != STATUS_IO_TIMEOUT || got != NULL)
        {
            printf("FAIL aperture=%d acquisitions=%u status=%x\n", aperture, acquisitions, status);
            return 1;
        }
        assert(entry.DmaBuffer == NULL);
        DxgkFreeDmaBuffer(&paging);
        acquisitions = 0;
        assert(DxgkpPagingAllocateDmaBuffer(&a, 131072, FALSE, &got) == STATUS_SUCCESS);
        assert(got == &paging && acquisitions == 1);
        assert(IsListEmpty(&a.PagingBufferPoolList));
    }
    static DXGKRNL_SUBMIT_DMA_BUFFER early[4], late;
    static DXGKRNL_DMA_BUFFER pool[4];
    int initial_signals = pool_signals;
    for (int i = 0; i < 4; ++i)
    {
        pool[i].OwnerAdapter = &a;
        pool[i].PagingPoolOwned = TRUE;
        InitializeListHead(&pool[i].CacheListEntry);
        early[i].Adapter = &a;
        early[i].NodeOrdinal = 5;
        early[i].SubmissionFenceId = 42 + i;
        early[i].ReservationActive = 1;
        early[i].DmaBuffer = &pool[i];
        early[i].TrackedWork.Callbacks.AdjustInFlight = Adjust;
        early[i].TrackedWork.Callbacks.PublishSignal = Publish;
        ++reserved;
        a.NodeLastCompletedFenceId[5] = early[i].SubmissionFenceId;
        DxgkCommitTrackedDmaBuffer(&a, &early[i]);
        assert(early[i].CleanupAsCompleted && !reserved && !in_flight);
        assert(early[i].TrackedWork.State == DxgkTrackedWorkRetired);
        assert(a.SubmitDmaRetireListHead.Blink == &early[i].ListEntry);
    }
    DxgkRetireCompletedDmaBuffers(&a);
    assert(workers == 1 && signals == 4 && watched == 0);
    if (pool_signals - initial_signals != 4)
    {
        printf("FAIL early completions returned %d of 4 paging buffers\n", pool_signals - initial_signals);
        return 1;
    }
    for (int i = 0; i < 4; ++i)
    {
        assert(early[i].DmaBuffer == NULL);
        assert(DxgkAcquirePagingDmaBuffer(&a, &got) == STATUS_SUCCESS && got == &pool[i]);
    }
    assert(IsListEmpty(&a.PagingBufferPoolList));
    late.Adapter = &a;
    late.NodeOrdinal = 5;
    late.SubmissionFenceId = 46;
    late.DmaBuffer = got;
    late.TrackedWork.Callbacks.AdjustInFlight = Adjust;
    late.TrackedWork.Callbacks.PublishSignal = Publish;
    a.NodeLastCompletedFenceId[0] = 99;
    DxgkCommitTrackedDmaBuffer(&a, &late);
    assert(watched == 1 && late.DmaBuffer == got && signals == 4 && in_flight == 1);
    assert(IsListEmpty(&a.PagingBufferPoolList));
    a.NodeLastCompletedFenceId[5] = 46;
    DxgkRetireCompletedDmaBuffers(&a);
    assert(late.DmaBuffer == NULL && signals == 5 && !in_flight);
    assert(DxgkAcquirePagingDmaBuffer(&a, &got) == STATUS_SUCCESS && got == &pool[3]);
    assert(IsListEmpty(&a.PagingBufferPoolList));
    puts("PASS a completed paging packet hands its pooled buffer back without the retire worker");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    source = Path(tmp) / 'pool.c'
    binary = Path(tmp) / 'pool'
    source.write_text(fixture)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-Wno-unused-variable', '-Wno-unused-but-set-variable', str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
