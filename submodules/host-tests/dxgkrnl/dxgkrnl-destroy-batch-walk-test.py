#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A walk of the destroy batches never reads an allocation their worker has freed
# COPYRIGHT:   Copyright 2026 LiberNT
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
source = (pathlib.Path(args.root) / 'drivers/directx/dxgkrnl/vidmm.c').read_text()


def extract(prefix, name):
    match = re.search(r'(?ms)^' + prefix + r'\n' + name + r'\([^;{]*?\)\n\{.*?^\}\n', source)
    if not match:
        raise RuntimeError(name + ' not found in vidmm.c')
    return match.group(0) + '\n'


def structure(name):
    match = re.search(r'(?ms)^typedef struct ' + name + r'\n\{.*?^\} .*?;\n', source)
    if not match:
        raise RuntimeError(name + ' not found in vidmm.c')
    return match.group(0) + '\n'


fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <stdint.h>
typedef unsigned char BOOLEAN;
typedef unsigned int ULONG, UINT;
typedef int LONG, NTSTATUS;
typedef size_t SIZE_T;
typedef void VOID, *PVOID, *HANDLE, **PHANDLE;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef int WORK_QUEUE_ITEM, KEVENT, KMUTEX, FAST_MUTEX;
#define TRUE 1
#define FALSE 0
#define NTAPI
#define _In_
#define _Out_
#define _Inout_
#define PAGED_CODE()
#define MAXULONG_PTR SIZE_MAX
#define NonPagedPool 0
#define TAG_VIDMM_ALLOC 0
#define Executive 0
#define KernelMode 0
#define IO_NO_INCREMENT 0
#define DXGK_MAX_TRACKED_NODES 1
#define DXGKP_VIDMM_PAGING_ADMISSION_TIMEOUT_MS 0
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_INTEGER_OVERFLOW ((NTSTATUS)0xC0000095)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_DEVICE_NOT_READY ((NTSTATUS)0xC00000A3)
#define STATUS_RETRY ((NTSTATUS)0xC000022D)
#define NT_SUCCESS(s) ((s) >= 0)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define InterlockedCompareExchange(p, v, c) __sync_val_compare_and_swap((p), (c), (v))
#define InterlockedExchange(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedIncrement(p) __sync_add_and_fetch((p), 1)
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define ExAllocatePoolWithTag(p, n, t) malloc(n)
#define ExFreePoolWithTag(p, t) free(p)
#define DPRINT(...)
#define DPRINT1(...)
static int Failures;
#define ASSERT(x) do { if (!(x)) { printf("assertion failed: %s\n", #x); Failures++; } } while (0)
#define KeWaitForSingleObject(o, r, m, a, t) ((void)(o), STATUS_SUCCESS)
#define KeReleaseMutex(m, w) ((void)(m))
#define KeSetEvent(e, i, w) ((void)(e))
#define KeResetEvent(e) ((void)(e))
enum { DxgkAdapterStateStarted = 1 };
typedef struct { NTSTATUS (*DxgkDdiDestroyAllocation)(PVOID, const void *); } CALLBACKS;
typedef struct { int State; LONG MiniportCallbacksValid, RundownStarted, RemoveRundownStarted; PVOID MiniportDeviceContext; CALLBACKS Callbacks; } DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
#define DXGK_CB_FULL(a, f) ((a)->Callbacks.f)
typedef struct _DXGKVMM_RESOURCE { KMUTEX MiniportResourceLock; HANDLE MiniportHandle; } DXGKVMM_RESOURCE, *PDXGKVMM_RESOURCE;
struct _DXGKVMM_DESTROY_BATCH;
typedef struct _DXGKVMM_ALLOCATION
{
    LIST_ENTRY GlobalAllocationEntry;
    PDXGKRNL_ADAPTER Adapter;
    struct _DXGKVMM_ALLOCATION *BackingAllocation;
    LONG ReferenceCount, LogicalReferenceCount, FinalizeQueued;
    HANDLE MiniportHandle, MiniportResourceHandle;
    BOOLEAN DestroyMiniportResource, ApertureMapped;
    struct _DXGKVMM_DESTROY_BATCH *DestroyBatch;
} DXGKVMM_ALLOCATION, *PDXGKVMM_ALLOCATION;
typedef int DXGKRNL_PAGING_OP;
typedef struct { UINT NumAllocations; PHANDLE pAllocationList; HANDLE hResource; struct { UINT DestroyResource; } Flags; } DXGKARG_DESTROYALLOCATION;
static int ListLocks;
static void ExAcquireFastMutex(FAST_MUTEX *m) { ASSERT(*m == 0); *m = 1; ListLocks++; }
static void ExReleaseFastMutex(FAST_MUTEX *m) { ASSERT(*m == 1); *m = 0; ListLocks--; }
static FAST_MUTEX DxgkVidMmAllocationListLock, DxgkVidMmDestroyBatchListLock;
static LIST_ENTRY DxgkVidMmAllocationListHead = { &DxgkVidMmAllocationListHead, &DxgkVidMmAllocationListHead };
static LIST_ENTRY DxgkVidMmDestroyBatchListHead = { &DxgkVidMmDestroyBatchListHead, &DxgkVidMmDestroyBatchListHead };
static void DxgkpVidMmEnsureGlobalsInitialized(void) {}
static NTSTATUS DxgkpVidMmFillAperturePagingOperation(PDXGKVMM_ALLOCATION a, BOOLEAN m, DXGKRNL_PAGING_OP *o) { return STATUS_NOT_SUPPORTED; }
#define DxgkPagingExecuteBatch(...) STATUS_NOT_SUPPORTED
#define DxgkPagingWaitForFence(a, f, t) ((void)0)
static void DxgkReleaseKmdCall(PDXGKRNL_ADAPTER a) {}
static BOOLEAN DxgkAcquireMiniportCallbackFromReservedKmdCall(PDXGKRNL_ADAPTER a) { return TRUE; }
static BOOLEAN DxgkAcquireMiniportCallback(PDXGKRNL_ADAPTER a) { return TRUE; }
static void DxgkReleaseMiniportCallback(PDXGKRNL_ADAPTER a) {}
'''

stubs = r'''
static DXGKRNL_ADAPTER TheAdapter = { DxgkAdapterStateStarted };
static int Walks, HeldEntries;
static void DxgkpVidMmPoisonDestroyBatchResource(PDXGKVMM_DESTROY_BATCH b) {}
static void DxgkpVidMmReleaseDestroyBatchResourcePoison(PDXGKVMM_DESTROY_BATCH b, PDXGKVMM_RESOURCE r) {}
static void DxgkpVidMmQuarantineDestroyBatch(PDXGKVMM_DESTROY_BATCH b) {}
static void DxgkpVidMmRetireFailedDestroyBatchWorker(PDXGKVMM_DESTROY_BATCH b) {}
static void DxgkVidMmDereferenceResource(PDXGKVMM_RESOURCE r) {}
static void DxgkpVidMmRetireDestroyWorkerCount(PDXGKRNL_ADAPTER a) {}
static void DxgkpVidMmFreeDestroyBatch(PDXGKVMM_DESTROY_BATCH b) { InterlockedExchange(&b->LifetimeReferenceCount, b->LifetimeReferenceCount - 1); }
static void DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION a) { InterlockedExchange(&a->ReferenceCount, a->ReferenceCount - 1); }
static BOOLEAN DxgkVidMmDuplicateAllocationReference(PDXGKVMM_ALLOCATION a)
{
    if (a->ReferenceCount <= 0)
        return FALSE;
    a->ReferenceCount++;
    return TRUE;
}
static void Walk(void);
static void DxgkpVidMmFinalizeAllocation(PDXGKVMM_ALLOCATION a) { ASSERT(ListLocks == 0); free(a); Walk(); }
static BOOLEAN DxgkpVidMmReleaseActiveDestroyBatch(PDXGKVMM_DESTROY_BATCH b)
{
    Walk();
    b->QuarantineEntry.Flink->Blink = b->QuarantineEntry.Blink;
    b->QuarantineEntry.Blink->Flink = b->QuarantineEntry.Flink;
    b->Listed = 0;
    return FALSE;
}
'''

harness = r'''
static void Walk(void)
{
    DXGKVMM_ALLOCATION_SNAPSHOT Snapshot;
    SIZE_T Index;

    ASSERT(DxgkpVidMmCaptureAdapterAllocations(&TheAdapter, TRUE, &Snapshot) == STATUS_SUCCESS);
    for (Index = 0; Index < Snapshot.EntryCount; ++Index)
        HeldEntries += Snapshot.Entries[Index].ReferenceHeld;
    DxgkpVidMmReleaseAllocationSnapshot(&Snapshot);
    Walks++;
}

int main(void)
{
    enum { COUNT = 3 };
    PDXGKVMM_ALLOCATION Allocations[COUNT];
    DXGKVMM_DESTROY_BATCH Batch = { 0 };
    UINT Index;

    for (Index = 0; Index < COUNT; ++Index)
    {
        Allocations[Index] = calloc(1, sizeof(**Allocations));
        Allocations[Index]->Adapter = &TheAdapter;
        Allocations[Index]->ReferenceCount = 1;
        Allocations[Index]->DestroyBatch = &Batch;
    }
    Batch.Adapter = &TheAdapter;
    Batch.Allocations = Allocations;
    Batch.AllocationCount = COUNT;
    Batch.PendingAllocationCount = COUNT;
    Batch.LifetimeReferenceCount = 1;
    Batch.Listed = 1;
    Batch.ForceLocalRelease = TRUE;
    Batch.QuarantineEntry.Flink = Batch.QuarantineEntry.Blink = &DxgkVidMmDestroyBatchListHead;
    DxgkVidMmDestroyBatchListHead.Flink = DxgkVidMmDestroyBatchListHead.Blink = &Batch.QuarantineEntry;

    Walk();
    ASSERT(HeldEntries == COUNT);
    for (Index = 0; Index < COUNT; ++Index)
    {
        ASSERT(Allocations[Index]->ReferenceCount == 1);
        Allocations[Index]->ReferenceCount = 0;
    }
    Batch.PendingAllocationCount = 0;
    HeldEntries = 0;

    DxgkpVidMmDestroyBatchWorker(&Batch);
    ASSERT(Walks == COUNT + 2);
    ASSERT(HeldEntries == 0);
    ASSERT(Batch.LifetimeReferenceCount == 1);
    ASSERT(ListLocks == 0);
    printf("%s: %d walks, %d failure(s)\n", Failures ? "FAIL" : "PASS", Walks, Failures);
    return Failures != 0;
}
'''

program = fixture
for name in ('_DXGKVMM_RETIRE_SNAPSHOT', '_DXGKVMM_DESTROY_BATCH', '_DXGKVMM_ALLOCATION_SNAPSHOT_ENTRY', '_DXGKVMM_ALLOCATION_SNAPSHOT'):
    program += structure(name)
program += stubs
program += extract('static BOOLEAN', 'DxgkpVidMmSnapshotContains')
program += extract('static VOID', 'DxgkpVidMmReleaseAllocationSnapshot')
program += extract('static NTSTATUS', 'DxgkpVidMmCaptureAdapterAllocations')
program += extract('static VOID\nNTAPI', 'DxgkpVidMmDestroyBatchWorker')
program += harness
with tempfile.TemporaryDirectory() as temp:
    path = pathlib.Path(temp) / 'test.c'
    binary = pathlib.Path(temp) / 'test'
    path.write_text(program)
    subprocess.run([args.cc, '-std=gnu11', '-g', '-fsanitize=address', '-Wall', '-Wno-unused-function', '-Wno-unused-variable',
                    '-Wno-unused-value', '-o', str(binary), str(path)], check=True)
    sys.exit(subprocess.run([str(binary)]).returncode)
