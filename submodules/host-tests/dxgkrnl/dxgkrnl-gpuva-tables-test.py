#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A page table update describes every change to the GPU, in order, and looks only at the tables that changed
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
import argparse
import os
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
source = (root / 'drivers/directx/dxgkrnl/gpuva.c').read_text()
header = (root / 'drivers/directx/dxgkrnl/dxgkrnl_private.h').read_text()
core = (root / 'drivers/directx/dxgkrnl/gpuva_core.c').read_text().replace('#include "gpuva_core.h"', '')
core_header = re.sub(r'(?m)^#include.*$', '', (root / 'drivers/directx/dxgkrnl/gpuva_core.h').read_text())

ENTRY_POINTS = ['DxgkpGpuVaFlushPageTableUpdatesOnce', 'DxgkGpuVaPlacePendingPageTables', 'GpuVaNotifyPageTableUpdate',
                'GpuVaAllocPageTable', 'GpuVaFreePageTables', 'GpuVaMarkTablesLostLocked', 'GpuVaLinkChildEntry']
PROVIDED = {'GpuVaLeafHolds64KPages', 'GpuVaExecutePageTableBatch', 'GpuVaPoolAllocate', 'GpuVaPoolFree', 'GpuVaPageTablesGpuWritten',
            'GpuVaReferenceBinding', 'GpuVaDereferenceBinding', 'GpuVaLevelSegmentId', 'GpuVaPublishRootAddress',
            'GpuVaFirstRangeEntry', 'GpuVaTableBytes', 'GpuVaEntriesPerTable'}


def extract(name):
    match = re.search(r'(?m)^%s\(\n?[^;{]*?\)\n\{' % name, source)
    if match is None:
        return None
    lines = source[:match.start()].split('\n')[:-1]
    head = []
    while lines and lines[-1].strip() and not lines[-1].rstrip().endswith('*/') and not lines[-1].startswith(('}', '#')):
        head.insert(0, lines.pop())
    end = source.index('\n}\n', match.start()) + 3
    return match.start(), '\n'.join(head) + '\n' + source[match.start():end]


found = {}
pending = list(ENTRY_POINTS)
while pending:
    name = pending.pop()
    if name in found or name in PROVIDED:
        continue
    body = extract(name)
    if body is None:
        if name in ENTRY_POINTS:
            print('FAIL %s not found in gpuva.c' % name)
            sys.exit(1)
        continue
    found[name] = body
    pending += re.findall(r'\b(GpuVa\w+)\(', body[1])
functions = '\n'.join(body.replace('FORCEINLINE', 'static') for _, body in sorted(found.values()))


def piece(text, pattern):
    match = re.search(pattern, text, re.S | re.M)
    if match is None:
        print('FAIL pattern %s not found' % pattern)
        sys.exit(1)
    return match.group(0)


table_type = piece(header, r'^typedef struct _DXGKRNL_GPUVA_PAGE_TABLE\b.*?^\} DXGKRNL_GPUVA_PAGE_TABLE[^;]*;')
run_type = piece(header, r'^typedef struct _DXGKVMM_HOST_APERTURE_RUN\b.*?^\} DXGKVMM_HOST_APERTURE_RUN[^;]*;')
signal_type = piece(header, r'^typedef struct _DXGK_GPUVA_FLUSH_SIGNAL\b.*?^\} DXGK_GPUVA_FLUSH_SIGNAL[^;]*;')
span_type = piece(source, r'^typedef struct _DXGKP_GPUVA_MAP_SPAN\b.*?^\} DXGKP_GPUVA_MAP_SPAN[^;]*;')
snapshot_type = piece(source, r'^typedef struct _DXGKP_GPUVA_TABLE_SNAPSHOT\b.*?^\} DXGKP_GPUVA_TABLE_SNAPSHOT[^;]*;')
changed = 'GpuVaChangedTableList' in header
process_members = 'LIST_ENTRY GpuVaChangedTableList; ULONG GpuVaChangedTableCount;' if changed else ''
initialize = 'InitializeListHead(&Process.GpuVaChangedTableList);' if changed else ''

fixture = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
typedef unsigned char UCHAR, BOOLEAN, *PBOOLEAN;
typedef unsigned int UINT, ULONG, *PULONG, D3DKMT_HANDLE;
typedef int LONG, NTSTATUS, MEMORY_CACHING_TYPE;
typedef long long LONGLONG, LONG64;
typedef unsigned long long ULONGLONG, UINT64, ULONG64, *PULONGLONG;
typedef uintptr_t ULONG_PTR;
typedef size_t SIZE_T;
typedef void VOID, *PVOID, *HANDLE, *PMDL;
typedef const void *PCVOID;
typedef ULONGLONG D3DGPU_VIRTUAL_ADDRESS;
typedef union { LONGLONG QuadPart; } PHYSICAL_ADDRESS, LARGE_INTEGER;
#define CONST const
#define FORCEINLINE static inline
#define NTAPI
#define TRUE 1
#define FALSE 0
#define _In_
#define _In_opt_
#define _Out_
#define _Out_opt_
#define _Inout_
#define _Inout_opt_
#define _In_reads_(n)
#define _In_reads_opt_(n)
#define _In_reads_bytes_(n)
#define _Out_writes_(n)
#define C_ASSERT(x) _Static_assert(x, #x)
#define FIELD_OFFSET(t, f) offsetof(t, f)
#define PAGE_SHIFT 12
#define PAGE_SIZE 4096
#define MAXULONGLONG 0xFFFFFFFFFFFFFFFFULL
#define MAXULONG_PTR UINTPTR_MAX
#define MAXULONG 0xFFFFFFFFU
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)
#define STATUS_DATA_ERROR ((NTSTATUS)0xC000003E)
#define STATUS_DELETE_PENDING ((NTSTATUS)0xC0000056)
#define STATUS_INTEGER_OVERFLOW ((NTSTATUS)0xC0000095)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_DEVICE_NOT_READY ((NTSTATUS)0xC00000A3)
#define STATUS_IO_TIMEOUT ((NTSTATUS)0xC00000B5)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)
#define STATUS_INVALID_DEVICE_STATE ((NTSTATUS)0xC0000184)
#define STATUS_DEVICE_REMOVED ((NTSTATUS)0xC00002B6)
#define STATUS_GRAPHICS_GPU_EXCEPTION_ON_DEVICE ((NTSTATUS)0xC01E0200)
#define STATUS_DEVICE_BUSY ((NTSTATUS)0x80000011)
#define GPUVA_PAGING_SYNC_TIMEOUT_MS 1000
#define TAG_DXGK_GPUVA_PT 0
#define NonPagedPool 0
#define Executive 0
#define KernelMode 0
#define MmCached 1
#define MmNonCached 0
static long Steps, PoolBytes, PoolBlocks, PoolFailAt = -1;
#define CONTAINING_RECORD(a, t, f) (Steps++, (t *)((char *)(a) - offsetof(t, f)))
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define RtlCopyMemory(d, s, n) memcpy((d), (s), (n))
#define PAGED_CODE()
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define DXGKRNL_ERR(...) ((void)0)
#define DXGKRNL_WARN(...) ((void)0)
static int Failures;
static unsigned long long Step;
#define CHECK(x, ...) do { if (!(x)) { if (++Failures <= 25) { printf("FAIL step %llu line %d: ", Step, __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)
#define ASSERT(x) CHECK(x, "assertion %s", #x)
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static BOOLEAN IsListEmpty(const LIST_ENTRY *h) { return h->Flink == h; }
static BOOLEAN RemoveEntryList(PLIST_ENTRY e) { e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink; return e->Flink == e->Blink; }
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h) { PLIST_ENTRY e = h->Flink; RemoveEntryList(e); return e; }
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
static void InsertHeadList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Blink = h; e->Flink = h->Flink; h->Flink->Blink = e; h->Flink = e; }
static LONG InterlockedIncrement(volatile LONG *t) { return ++*t; }
typedef struct {
    union {
        struct { ULONGLONG Valid : 1; ULONGLONG Zero : 1; ULONGLONG CacheCoherent : 1; ULONGLONG ReadOnly : 1; ULONGLONG NoExecute : 1; ULONGLONG Segment : 5;
                 ULONGLONG LargePage : 1; ULONGLONG PhysicalAdapterIndex : 6; ULONGLONG PageTablePageSize : 2; ULONGLONG SystemReserved0 : 1; ULONGLONG Reserved : 44; };
        ULONGLONG Flags;
    };
    union { ULONGLONG PageAddress; ULONGLONG PageTableAddress; };
} DXGK_PTE;
#define DXGK_PTE_PAGE_TABLE_PAGE_4KB 0
#define DXGK_PTE_PAGE_TABLE_PAGE_64KB 1
typedef enum { DXGK_PAGETABLEUPDATE_CPU_VIRTUAL, DXGK_PAGETABLEUPDATE_GPU_VIRTUAL, DXGK_PAGETABLEUPDATE_GPU_PHYSICAL } DXGK_PAGETABLEUPDATEMODE;
typedef struct { ULONG SegmentId; ULONGLONG SegmentOffset; } D3DGPU_PHYSICAL_ADDRESS;
typedef struct { D3DGPU_PHYSICAL_ADDRESS GpuPhysical; ULONGLONG GpuVirtual; PVOID CpuVirtual; } DXGK_PAGETABLEUPDATEADDRESS;
typedef enum { DxgkPagingOpUpdatePageTable, DxgkPagingOpFlushTlb } DXGKRNL_PAGING_OP_TYPE;
typedef struct {
    DXGKRNL_PAGING_OP_TYPE Type;
    HANDLE hMiniportDevice, hMiniportAllocation, hMiniportProcess;
    ULONG PageTableLevel;
    DXGK_PAGETABLEUPDATEADDRESS PageTableAddress;
    DXGK_PTE *PageTableEntries, *PageTableEntries64KB;
    ULONG StartIndex, NumPageTableEntries;
    ULONG64 AllocationOffsetInBytes;
    DXGK_PAGETABLEUPDATEMODE UpdateMode;
    BOOLEAN Repeat, InitialUpdate, Use64KBPages;
    D3DGPU_PHYSICAL_ADDRESS RootPageTableAddress;
    ULONGLONG StartVirtualAddress, EndVirtualAddress;
    UINT64 DriverProtection;
} DXGKRNL_PAGING_OP, *PDXGKRNL_PAGING_OP;
#define DXGKP_GPU_PAGES_PER_LEAF 512
typedef int FAST_MUTEX, KMUTEX;
typedef struct _DXGKRNL_PROCESS DXGKRNL_PROCESS, *PDXGKRNL_PROCESS;
typedef struct _DXGKRNL_ADAPTER DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
typedef struct { PDXGKRNL_PROCESS ProcessRecord; PDXGKRNL_ADAPTER Adapter; HANDLE hMiniportDevice; } DXGKRNL_DEVICE, *PDXGKRNL_DEVICE;
typedef struct { ULONG PageTableIndexBitCount, PageTableAlignmentInBytes; } DXGK_PAGE_TABLE_LEVEL_DESC;
typedef struct { struct { BOOLEAN Aperture, Agp; } Flags; } DXGKRNL_SEGMENT, *PDXGKRNL_SEGMENT;
struct _DXGKRNL_ADAPTER {
    BOOLEAN PagingProcessInitializing, PageTableLevelsValid, GpuMmuCapsValid;
    PDXGKRNL_DEVICE PagingSystemDevice;
    PVOID Segments;
    ULONG SegmentCount, PageTablePoolSegmentId;
    PHYSICAL_ADDRESS HighestAcceptableAddress;
    DXGK_PAGE_TABLE_LEVEL_DESC PageTableLevels[3];
    struct { ULONG PageTableUpdateMode, PageTableLevelCount, LeafPageTableSizeFor64KPagesInBytes; BOOLEAN CachedPageTables, InvalidTlbEntriesNotCached, DualPteSupported, SysMem64KBPageSupported; } GpuMmuCaps;
};
typedef struct { HANDLE MiniportHandle; } DXGKVMM_ALLOCATION, *PDXGKVMM_ALLOCATION;
typedef struct { PDXGKVMM_ALLOCATION LogicalAllocation, BackingAllocation; } DXGKRNL_GPUVA_BINDING, *PDXGKRNL_GPUVA_BINDING;
typedef enum { GpuVaStateReserved, GpuVaStateMapped } DXGKRNL_GPUVA_STATE;
typedef struct { ULONGLONG GpuVirtualAddress, SizeInBytes, AllocationOffset; UINT64 DriverProtection; DXGKRNL_GPUVA_STATE State; PDXGKRNL_GPUVA_BINDING Binding; LIST_ENTRY RangeListEntry; } DXGKRNL_GPUVA_RANGE, *PDXGKRNL_GPUVA_RANGE;
""" + core_header + core + run_type + '\n' + table_type + '\n' + signal_type + '\n' + span_type + '\n' + snapshot_type + r"""
struct _DXGKRNL_PROCESS {
    PDXGKRNL_ADAPTER Adapter;
    HANDLE hMiniportProcess, hRootPageTable;
    BOOLEAN PageTableUpdatePending, PageTableResendSpan;
    ULONGLONG PageTableUpdateStart, PageTableUpdateEnd;
    KMUTEX PageTableFlushMutex;
    ULONG PageTableFenceId;
    volatile LONG PageTableUpdateSequence;
    D3DGPU_PHYSICAL_ADDRESS RootPageTableAddress;
    UINT RootPageTableEntries;
    BOOLEAN RootPageTableProgrammed;
    LIST_ENTRY GpuVaPageTableList, GpuVaRangeList;
    """ + process_members + r"""
    ULONG GpuVaPageTableCount;
    ULONGLONG GpuVaPageTableBytes, GpuVaPageTableBudget;
    FAST_MUTEX GpuVaLock;
};

static PVOID ExAllocatePoolWithTag(int t, size_t n, int g) { (void)t; (void)g; if (PoolFailAt >= 0 && PoolFailAt-- == 0) return NULL; PoolBlocks++; PoolBytes += (long)n; return malloc(n); }
static void ExFreePoolWithTag(PVOID p, int g) { (void)g; PoolBlocks--; free(p); }
static void ExAcquireFastMutex(FAST_MUTEX *m) { ASSERT(*m == 0); *m = 1; }
static void ExReleaseFastMutex(FAST_MUTEX *m) { ASSERT(*m == 1); *m = 0; }
static NTSTATUS KeWaitForSingleObject(KMUTEX *m, int a, int b, int c, PVOID d) { (void)a; (void)b; (void)c; (void)d; ASSERT(*m == 0); *m = 1; return STATUS_SUCCESS; }
static LONG KeReleaseMutex(KMUTEX *m, int w) { (void)w; ASSERT(*m == 1); *m = 0; return 0; }
static int Transactions;
static BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER a) { (void)a; Transactions++; return TRUE; }
static void DxgkEndKmdTransaction(PDXGKRNL_ADAPTER a) { (void)a; Transactions--; }
static BOOLEAN DxgkPagingOperationSupported(PDXGKRNL_ADAPTER a, DXGKRNL_PAGING_OP_TYPE t) { (void)a; (void)t; return TRUE; }
static NTSTATUS DxgkPagingWaitForFence(PDXGKRNL_ADAPTER a, ULONG f, ULONG t) { (void)a; (void)f; (void)t; return STATUS_SUCCESS; }
static DXGKRNL_DEVICE Device = { NULL, NULL, &Device };
static NTSTATUS DxgkReferenceProcessPagingDevice(PDXGKRNL_PROCESS p, PDXGKRNL_DEVICE *d, HANDLE *h) { (void)p; *d = &Device; *h = &Device; return STATUS_SUCCESS; }
static BOOLEAN DxgkReferenceDevice(PDXGKRNL_DEVICE d) { (void)d; return TRUE; }
static void DxgkDereferenceDevice(PDXGKRNL_DEVICE d) { (void)d; }
static PVOID MmAllocateContiguousMemorySpecifyCache(SIZE_T n, PHYSICAL_ADDRESS l, PHYSICAL_ADDRESS h, PHYSICAL_ADDRESS b, int c) { (void)l; (void)h; (void)b; (void)c; return malloc(n); }
static void MmFreeContiguousMemorySpecifyCache(PVOID p, SIZE_T n, int c) { (void)n; (void)c; free(p); }
static PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID p) { PHYSICAL_ADDRESS a = { (LONGLONG)(ULONG_PTR)p }; return a; }
static void MmUnmapIoSpace(PVOID p, SIZE_T n) { (void)p; (void)n; }
static NTSTATUS DxgkVidMmMapPageTableSegment(PDXGKRNL_ADAPTER a, ...) { (void)a; CHECK(0, "unexpected segment mapping"); return STATUS_NOT_SUPPORTED; }
static NTSTATUS DxgkVidMmPlaceLocalPageTable(PDXGKRNL_ADAPTER a, ...) { (void)a; CHECK(0, "unexpected local placement"); return STATUS_NOT_SUPPORTED; }
static PVOID DxgkVidMmMapPageTableHostAperture(PDXGKRNL_ADAPTER a, ...) { (void)a; CHECK(0, "unexpected aperture mapping"); return NULL; }
static void DxgkVidMmUnmapPageTableHostAperture(PDXGKRNL_ADAPTER a, ...) { (void)a; }
static void DxgkVidMmUnmapPageTableSegment(PDXGKRNL_ADAPTER a, ...) { (void)a; }
static ULONGLONG PoolNext, SegmentOf = 0;
static NTSTATUS GpuVaPoolAllocate(PDXGKRNL_ADAPTER a, ULONG n, ULONG al, PULONGLONG o, ULONGLONG *v) { (void)a; (void)al; *o = PoolNext += 0x10000; *v = 0x7000000000ULL + PoolNext; (void)n; return STATUS_SUCCESS; }
static void GpuVaPoolFree(PDXGKRNL_ADAPTER a, ULONGLONG o, ULONG n) { (void)a; (void)o; (void)n; }
static BOOLEAN GpuVaPageTablesGpuWritten(PDXGKRNL_ADAPTER a, PDXGKRNL_PROCESS p) { (void)a; (void)p; return TRUE; }
static BOOLEAN GpuVaReferenceBinding(PDXGKRNL_GPUVA_BINDING b) { (void)b; return TRUE; }
static void GpuVaDereferenceBinding(PDXGKRNL_GPUVA_BINDING b) { (void)b; }
static ULONG GpuVaLevelSegmentId(PDXGKRNL_ADAPTER a, PDXGKRNL_PROCESS p, ULONG l) { (void)a; (void)p; (void)l; return (ULONG)SegmentOf; }
static void GpuVaPublishRootAddress(PDXGKRNL_PROCESS p) { (void)p; }
static PLIST_ENTRY GpuVaFirstRangeEntry(PDXGKRNL_PROCESS p, ULONGLONG a) { (void)a; return &p->GpuVaRangeList; }
static ULONG GpuVaTableBytes(PDXGKRNL_ADAPTER a, ULONG l) { (void)a; (void)l; return 4096; }
static ULONGLONG GpuVaEntriesPerTable(PDXGKRNL_ADAPTER a, ULONG l) { return 1ULL << a->PageTableLevels[l].PageTableIndexBitCount; }
static BOOLEAN GpuVaLeafHolds64KPages(PDXGKRNL_ADAPTER a, PDXGKRNL_GPUVA_PAGE_TABLE t) { (void)a; return (BOOLEAN)(t->Entries[0].Valid && t->Entries[0].NoExecute); }
static NTSTATUS GpuVaExecutePageTableBatch(PDXGKRNL_ADAPTER a, const DXGKRNL_PAGING_OP *Ops, ULONG n, PDXGK_GPUVA_FLUSH_SIGNAL s, ULONG *f, BOOLEAN *h);
"""

tests = r"""
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_PROCESS Process;
static DXGKRNL_SEGMENT Segment;
static PDXGKRNL_GPUVA_PAGE_TABLE Root;
#define LEAF_BITS 5
#define MID_BITS 8
#define ROOT_BITS 5
#define MAX_TABLES 9000
typedef struct { DXGK_PTE Entries[1 << MID_BITS]; BOOLEAN Initialized; } SEEN;
static SEEN *Seen[MAX_TABLES];
static PDXGKRNL_GPUVA_PAGE_TABLE Tables[MAX_TABLES];
static int TableTotal;
static NTSTATUS BatchStatus;
static long Batches, Described, Rejected;

static unsigned long long Seed = 88172645463325252ULL;
static unsigned Random(unsigned n) { Seed ^= Seed << 13; Seed ^= Seed >> 7; Seed ^= Seed << 17; return (unsigned)(Seed % n); }

static int Find(const DXGKRNL_PAGING_OP *Op)
{
    for (int i = 0; i < TableTotal; i++)
        if (Op->UpdateMode == DXGK_PAGETABLEUPDATE_GPU_VIRTUAL ? Op->PageTableAddress.GpuVirtual == Tables[i]->PagingVa : Op->PageTableAddress.CpuVirtual == Tables[i]->KernelVa) return i;
    return -1;
}

/* The simulated GPU: it applies the updates of one packet, or refuses the whole packet. */
static NTSTATUS GpuVaExecutePageTableBatch(PDXGKRNL_ADAPTER a, const DXGKRNL_PAGING_OP *Ops, ULONG n, PDXGK_GPUVA_FLUSH_SIGNAL s, ULONG *f, BOOLEAN *h)
{
    int Last = -1;

    (void)a; (void)s; (void)f; (void)h;
    ASSERT(Process.GpuVaLock == 0);
    if (!NT_SUCCESS(BatchStatus)) { Rejected++; return BatchStatus; }
    Batches++;
    for (ULONG i = 0; i < n; i++)
    {
        int t;

        if (Ops[i].Type != DxgkPagingOpUpdatePageTable) continue;
        t = Find(&Ops[i]);
        CHECK(t >= 0, "update of an unknown table");
        if (t < 0) continue;
        CHECK(t >= Last, "table %d is described after table %d", t, Last);
        Last = t;
        Described++;
        for (ULONG k = 0; k < Ops[i].NumPageTableEntries; k++)
            Seen[t]->Entries[Ops[i].StartIndex + k] = Ops[i].PageTableEntries[Ops[i].Repeat ? 0 : k];
        if (Ops[i].InitialUpdate) Seen[t]->Initialized = TRUE;
        CHECK(Seen[t]->Initialized, "table %d is updated before it is initialized", t);
    }
    return STATUS_SUCCESS;
}

static PDXGKRNL_GPUVA_PAGE_TABLE NewTable(ULONG Level, ULONGLONG Base, PDXGKRNL_GPUVA_PAGE_TABLE Parent, ULONG Index)
{
    PDXGKRNL_GPUVA_PAGE_TABLE t = GpuVaAllocPageTable(&Process, Level, Base, Parent, Index);

    if (t == NULL) return NULL;
    memset(t->Entries, 0, t->EntryCount * sizeof(DXGK_PTE));
    Seen[TableTotal] = calloc(1, sizeof(SEEN));
    Tables[TableTotal++] = t;
    if (Parent != NULL)
    {
        Parent->Children[Index] = t;
        GpuVaLinkChildEntry(Parent, Index, t);
        GpuVaNotifyPageTableUpdate(&Process, Parent, Index, 1, Base);
    }
    return t;
}

static void Write(int Page, ULONGLONG Flags);

static void Start(void)
{
    memset(&Process, 0, sizeof(Process));
    memset(&Adapter, 0, sizeof(Adapter));
    Adapter.PageTableLevelsValid = Adapter.GpuMmuCapsValid = TRUE;
    Adapter.GpuMmuCaps.PageTableLevelCount = 3;
    Adapter.GpuMmuCaps.PageTableUpdateMode = DXGK_PAGETABLEUPDATE_GPU_VIRTUAL;
    Adapter.PageTableLevels[0].PageTableIndexBitCount = LEAF_BITS;
    Adapter.PageTableLevels[1].PageTableIndexBitCount = MID_BITS;
    Adapter.PageTableLevels[2].PageTableIndexBitCount = ROOT_BITS;
    Adapter.Segments = &Segment;
    Adapter.SegmentCount = 1;
    Adapter.PageTablePoolSegmentId = 1;
    Process.Adapter = &Adapter;
    Process.GpuVaPageTableBudget = 1ULL << 40;
    InitializeListHead(&Process.GpuVaPageTableList);
    InitializeListHead(&Process.GpuVaRangeList);
    """ + initialize + r"""
    TableTotal = 0;
    SegmentOf = 1;
    BatchStatus = STATUS_SUCCESS;
    ExAcquireFastMutex(&Process.GpuVaLock);
    Root = NewTable(2, 0, NULL, 0);
    Process.hRootPageTable = Root;
    Process.RootPageTableEntries = 1 << ROOT_BITS;
    Write(0, 1);
    ExReleaseFastMutex(&Process.GpuVaLock);
}

static void Stop(void)
{
    PoolFailAt = -1;
    GpuVaFreePageTables(&Process);
    for (int i = 0; i < TableTotal; i++) free(Seen[i]);
    CHECK(PoolBlocks == 0, "%ld pool blocks left", PoolBlocks);
}

static void Write(int Page, ULONGLONG Flags)
{
    ULONGLONG Address = (ULONGLONG)Page << PAGE_SHIFT;
    ULONG r = Page >> (LEAF_BITS + MID_BITS), m = (Page >> LEAF_BITS) & ((1 << MID_BITS) - 1), l = Page & ((1 << LEAF_BITS) - 1);
    PDXGKRNL_GPUVA_PAGE_TABLE Mid = Root->Children[r], Leaf;

    if (Mid == NULL) Mid = NewTable(1, (ULONGLONG)r << (LEAF_BITS + MID_BITS + PAGE_SHIFT), Root, r);
    if (Mid == NULL) return;
    Leaf = Mid->Children[m];
    if (Leaf == NULL) Leaf = NewTable(0, Address & ~((1ULL << (LEAF_BITS + PAGE_SHIFT)) - 1), Mid, m);
    if (Leaf == NULL) return;
    Leaf->Entries[l].Flags = Flags;
    Leaf->Entries[l].PageAddress = Flags ? Random(1 << 30) : 0;
    GpuVaNotifyPageTableUpdate(&Process, Leaf, l, 1, Address);
}

static NTSTATUS Flush(void) { return DxgkpGpuVaFlushPageTableUpdatesOnce(&Process, NULL, NULL); }

static void CheckSeen(void)
{
    CHECK(Transactions == 0 && Process.GpuVaLock == 0 && Process.PageTableFlushMutex == 0, "a lock is still held");
    for (int i = 0; i < TableTotal; i++)
    {
        CHECK(!Tables[i]->PlacementPending && !Tables[i]->InitialUpdatePending && Tables[i]->DirtyEndIndex == 0, "table %d still waits", i);
        for (ULONG k = 0; k < Tables[i]->EntryCount; k++)
            if (memcmp(&Seen[i]->Entries[k], &Tables[i]->Entries[k], sizeof(DXGK_PTE)) != 0)
            {
                CHECK(0, "table %d level %u entry %u: the GPU has 0x%llx 0x%llx, expected 0x%llx 0x%llx", i, Tables[i]->Level, k,
                      Seen[i]->Entries[k].Flags, Seen[i]->Entries[k].PageAddress, Tables[i]->Entries[k].Flags, Tables[i]->Entries[k].PageAddress);
                return;
            }
    }
}

static void TestUpdates(void)
{
    long Succeeded = 0, Failed = 0, Lost = 0;

    for (int Round = 0; Round < 30 && Failures == 0; Round++)
    {
        Start();
        for (int i = 0; i < 400 && Failures == 0; i++, Step++)
        {
            int Changes = Random(6);
            NTSTATUS Status;

            ExAcquireFastMutex(&Process.GpuVaLock);
            while (Changes--) Write(Random(2) ? Random(1 << 10) : Random(1 << 17), Random(4) ? 1 | (Random(2) ? 16 : 0) : 0);
            if (Random(60) == 0)
            {
                GpuVaMarkTablesLostLocked(&Adapter, &Process);
                for (int k = 0; k < TableTotal; k++) memset(Seen[k], 0, sizeof(SEEN));
                Lost++;
            }
            if (Random(40) == 0 && Process.PageTableUpdatePending) Process.PageTableResendSpan = TRUE;
            ExReleaseFastMutex(&Process.GpuVaLock);

            BatchStatus = Random(5) ? STATUS_SUCCESS : STATUS_DEVICE_BUSY;
            PoolFailAt = Random(5) ? -1 : (long)Random(8);
            Status = Flush();
            PoolFailAt = -1;
            if (NT_SUCCESS(Status)) { CheckSeen(); Succeeded++; }
            else Failed++;
        }
        BatchStatus = STATUS_SUCCESS;
        CHECK(Flush() == STATUS_SUCCESS, "the last update");
        CheckSeen();
        Stop();
    }
    printf("updates %ld refused %ld lost %ld, %ld packets %ld descriptions %ld rejected\n", Succeeded, Failed, Lost, Batches, Described, Rejected);
    CHECK(Succeeded > 5000 && Failed > 1000 && Lost > 50 && Rejected > 500, "an operation hardly ran");
}

/* One change in a process with many tables. */
static void TestCost(void)
{
    long Before;

    Start();
    ExAcquireFastMutex(&Process.GpuVaLock);
    for (int i = 0; i < 4000; i++) Write(i << LEAF_BITS, 1);
    ExReleaseFastMutex(&Process.GpuVaLock);
    CHECK(Flush() == STATUS_SUCCESS, "the first update");
    CheckSeen();

    ExAcquireFastMutex(&Process.GpuVaLock);
    Write((2500 << LEAF_BITS) + 3, 1);
    ExReleaseFastMutex(&Process.GpuVaLock);
    Steps = 0;
    Before = PoolBytes;
    CHECK(Flush() == STATUS_SUCCESS, "one change");
    printf("one change among %d tables: looked at %ld tables, allocated %ld bytes\n", TableTotal, Steps, PoolBytes - Before);
    CHECK(Steps <= 20, "one change among %d tables looked at %ld of them", TableTotal, Steps);
    CHECK(PoolBytes - Before <= 16384, "one change among %d tables allocated %ld bytes", TableTotal, PoolBytes - Before);
    CheckSeen();
    Stop();
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    TestUpdates();
    Step = 0;
    if (Failures == 0) TestCost();
    printf("%s: %d failures\n", Failures ? "FAILED" : "PASSED", Failures);
    return Failures != 0;
}
"""
text = fixture + functions + tests
with tempfile.TemporaryDirectory() as work:
    path = pathlib.Path(work, 'gpuva_tables.c')
    path.write_text(text)
    binary = os.path.join(work, 'gpuva_tables')
    subprocess.run([args.cc, '-std=gnu11', '-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined',
                    '-Wall', '-Wno-unused-function', '-Wno-unknown-pragmas', '-Wno-unused-variable', '-Wno-unused-label', str(path), '-o', binary], check=True)
    result = subprocess.run([binary])
sys.exit(result.returncode)
