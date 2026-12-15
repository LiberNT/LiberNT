#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A GPU address change touches only the ranges of its span, and leaves what a plain page map predicts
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
rbtree = (root / 'sdk/lib/rtl/rbtree.c').read_text()

ENTRY_POINTS = ['DxgkGpuVaFree', 'DxgkGpuVaMap', 'DxgkpGpuVaUpdateWorker', 'DxgkpGpuVaPinRange', 'DxgkGpuVaUnpinRange', 'GpuVaInitializeRanges']
PROVIDED = {'GpuVaClearPteSpan', 'GpuVaRewriteSpanPtes', 'GpuVaWriteMapPtes', 'GpuVaEnsureRootPageTable',
            'GpuVaAddressSpaceEnd', 'GpuVaFindUserRegion', 'DxgkGpuVaCpuUpdatable', 'DxgkGpuVaRecordEvent',
            'DxgkGpuVaPageTableReady'}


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
    pending += re.findall(r'\b(GpuVa\w+|Dxgkp?GpuVa\w+)\(', body[1])
functions = '\n'.join(body.replace('FORCEINLINE', 'static') for _, body in sorted(found.values()))


def piece(text, pattern):
    match = re.search(pattern, text, re.S | re.M)
    if match is None:
        print('FAIL pattern %s not found' % pattern)
        sys.exit(1)
    return match.group(0)


states = piece(header, r'^typedef enum _DXGKRNL_GPUVA_STATE\b.*?^\} DXGKRNL_GPUVA_STATE[^;]*;')
range_type = piece(header, r'^typedef struct _DXGKRNL_GPUVA_RANGE\b.*?^\} DXGKRNL_GPUVA_RANGE[^;]*;')
gap_type = piece(header, r'^#define DXGKRNL_GPUVA_GAP_CLASSES.*?^\} DXGKRNL_GPUVA_GAP[^;]*;')
limits = '\n'.join(re.findall(r'(?m)^#define GPUVA_MAX_\w+ .*$', source))
rbtree = rbtree[rbtree.index('static\nPRTL_BALANCED_NODE'):]

fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
typedef unsigned char UCHAR, BOOLEAN, *PBOOLEAN;
typedef unsigned int UINT, ULONG, *PULONG, D3DKMT_HANDLE;
typedef int LONG, NTSTATUS;
typedef unsigned long long ULONGLONG, UINT64, *PULONGLONG;
typedef uintptr_t ULONG_PTR;
typedef void VOID, *PVOID, *HANDLE;
typedef ULONGLONG D3DGPU_VIRTUAL_ADDRESS;
#define CONST const
#define NTAPI
#define TRUE 1
#define FALSE 0
#define _In_
#define _In_opt_
#define _Out_
#define _Out_opt_
#define _Inout_
#define _In_reads_(n)
#define MAXULONGLONG 0xFFFFFFFFFFFFFFFFULL
#define MAXLONG 0x7FFFFFFF
#define MAXULONG 0xFFFFFFFFU
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INVALID_HANDLE ((NTSTATUS)0xC0000008)
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)
#define STATUS_CONFLICTING_ADDRESSES ((NTSTATUS)0xC0000018)
#define STATUS_QUOTA_EXCEEDED ((NTSTATUS)0xC0000044)
#define STATUS_DELETE_PENDING ((NTSTATUS)0xC0000056)
#define STATUS_INTEGER_OVERFLOW ((NTSTATUS)0xC0000095)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_INTERNAL_ERROR ((NTSTATUS)0xC00000E5)
#define STATUS_DEVICE_BUSY ((NTSTATUS)0x80000011)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define GPUVA_PAGE_SIZE 4096ULL
#define GPUVA_PAGE_MASK 4095ULL
#define GPUVA_RESERVATION_ALIGNMENT 65536ULL
#define GPUVA_RESERVATION_MASK 65535ULL
#define GPUVA_START_ADDRESS 65536ULL
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define PAGED_CODE()
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define DXGKRNL_ERR(...) ((void)0)
#define DXGKRNL_WARN(...) ((void)0)
#define NonPagedPool 0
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
static LONG InterlockedCompareExchange(LONG *t, LONG v, LONG c) { LONG o = *t; if (o == c) *t = v; return o; }
static LONG InterlockedDecrement(LONG *t) { return --*t; }
static LONG InterlockedIncrement(LONG *t) { return ++*t; }
static signed char RtlFindMostSignificantBit(ULONGLONG v) { return v ? 63 - __builtin_clzll(v) : -1; }
typedef struct _RTL_BALANCED_NODE {
    union { struct _RTL_BALANCED_NODE *Children[2]; struct { struct _RTL_BALANCED_NODE *Left, *Right; }; };
    union { UCHAR Red : 1; UCHAR Balance : 2; ULONG_PTR ParentValue; };
} RTL_BALANCED_NODE, *PRTL_BALANCED_NODE;
#define RTL_BALANCED_NODE_RESERVED_PARENT_MASK 3
typedef struct { PRTL_BALANCED_NODE Root, Min; } RTL_RB_TREE, *PRTL_RB_TREE;
typedef struct {
    union {
        struct { UINT64 Write : 1; UINT64 Execute : 1; UINT64 Zero : 1; UINT64 NoAccess : 1; UINT64 SystemUseOnly : 1; UINT64 Reserved : 59; };
        UINT64 Value;
    };
} D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE;
typedef enum {
    D3DDDI_UPDATEGPUVIRTUALADDRESS_MAP, D3DDDI_UPDATEGPUVIRTUALADDRESS_UNMAP,
    D3DDDI_UPDATEGPUVIRTUALADDRESS_COPY, D3DDDI_UPDATEGPUVIRTUALADDRESS_MAP_PROTECT
} OPERATION_TYPE;
typedef struct {
    OPERATION_TYPE OperationType;
    union {
        struct { ULONGLONG BaseAddress, SizeInBytes; D3DKMT_HANDLE hAllocation; ULONGLONG AllocationOffsetInBytes, AllocationSizeInBytes; } Map;
        struct { ULONGLONG BaseAddress, SizeInBytes; D3DKMT_HANDLE hAllocation; ULONGLONG AllocationOffsetInBytes, AllocationSizeInBytes;
                 D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection; UINT64 DriverProtection; } MapProtect;
        struct { ULONGLONG BaseAddress, SizeInBytes; D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection; } Unmap;
        struct { ULONGLONG SourceAddress, SizeInBytes, DestAddress; } Copy;
    };
} D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION;
typedef struct _ALLOCATION { LONG ReferenceCount, Destroying; ULONGLONG Size; PVOID SystemMemory; BOOLEAN Resident; D3DKMT_HANDLE Handle; } DXGKVMM_ALLOCATION, *PDXGKVMM_ALLOCATION;
typedef struct { LONG ReferenceCount; D3DKMT_HANDLE Handle; PDXGKVMM_ALLOCATION LogicalAllocation, BackingAllocation; } DXGKRNL_GPUVA_BINDING, *PDXGKRNL_GPUVA_BINDING;
typedef struct { struct { BOOLEAN NoExecuteMemorySupported; } GpuMmuCaps; } DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
typedef int FAST_MUTEX;
@GAP_TYPE@
typedef struct {
    PDXGKRNL_ADAPTER Adapter;
    LIST_ENTRY GpuVaRangeList, GpuVaPinList;
    RTL_RB_TREE GpuVaRangeTree;
    DXGKRNL_GPUVA_GAP GpuVaLowestGap;
    RTL_RB_TREE GpuVaGapTrees[DXGKRNL_GPUVA_GAP_CLASSES];
    FAST_MUTEX GpuVaLock;
    ULONG GpuVaRangeCount;
    ULONGLONG GpuVaTotalReserved, GpuVaTotalMapped;
    D3DGPU_VIRTUAL_ADDRESS GpuVaBumpHint;
} DXGKRNL_PROCESS, *PDXGKRNL_PROCESS;
typedef struct { LIST_ENTRY PinListEntry; D3DGPU_VIRTUAL_ADDRESS GpuVirtualAddress; ULONGLONG SizeInBytes; ULONG Count; } DXGKRNL_GPUVA_PIN, *PDXGKRNL_GPUVA_PIN;
#define TAG_DXGK_GPUVA 0
#define TAG_DXGK_GPUVA_PIN 0

static long PoolBlocks, PoolCalls, PoolFailAt = -1, RangeSteps, PteFailAt = -1;
static PVOID ExAllocatePoolWithTag(int t, size_t n, int g) { (void)t; (void)g; PoolCalls++; if (PoolFailAt >= 0 && PoolFailAt-- == 0) return NULL; PoolBlocks++; return malloc(n); }
static void ExFreePoolWithTag(PVOID p, int g) { (void)g; PoolBlocks--; free(p); }
static void ExAcquireFastMutex(FAST_MUTEX *m) { ASSERT(*m == 0); *m = 1; }
static void ExReleaseFastMutex(FAST_MUTEX *m) { ASSERT(*m == 1); *m = 0; }
static BOOLEAN DxgkGpuVaCoreRangeEnd(ULONGLONG a, ULONGLONG s, PULONGLONG e) { RangeSteps++; *e = 0; if (s == 0 || a > MAXULONGLONG - s) return FALSE; *e = a + s; return TRUE; }
static BOOLEAN DxgkGpuVaCoreRangesOverlap(ULONGLONG a, ULONGLONG x, ULONGLONG b, ULONGLONG y) { RangeSteps++; return x && y && a < b + y && b < a + x; }
static BOOLEAN DxgkGpuVaCoreProtectionValid(ULONG v) { (void)v; return TRUE; }
static BOOLEAN DxgkGpuVaCoreAllocationMapChunk(ULONGLONG size, ULONGLONG first, ULONGLONG total, ULONGLONG done, PULONGLONG from, PULONGLONG chunk)
{
    if (first >= size || done >= total) return FALSE;
    *from = first + done % (size - first);
    *chunk = min(size - *from, total - done);
    return TRUE;
}
#define ALLOCATIONS 8
static DXGKVMM_ALLOCATION Allocations[ALLOCATIONS];
static NTSTATUS DxgkVidMmAcquireGpuVaBindingReferences(HANDLE h, PDXGKRNL_ADAPTER a, PDXGKRNL_PROCESS p, PDXGKVMM_ALLOCATION *l, PDXGKVMM_ALLOCATION *b)
{
    ULONG_PTR i = (ULONG_PTR)h;
    (void)a; (void)p;
    if (i == 0 || i > ALLOCATIONS) return STATUS_INVALID_PARAMETER;
    *l = *b = &Allocations[i - 1];
    Allocations[i - 1].ReferenceCount += 2;
    return STATUS_SUCCESS;
}
static void DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION a) { a->ReferenceCount--; ASSERT(a->ReferenceCount >= 1); }
static void DxgkVidMmDereferenceLogicalAllocation(PDXGKVMM_ALLOCATION a) { a->ReferenceCount--; ASSERT(a->ReferenceCount >= 1); }
static NTSTATUS GpuVaEnsureRootPageTable(PDXGKRNL_PROCESS p) { (void)p; return STATUS_SUCCESS; }
static ULONGLONG GpuVaAddressSpaceEnd(PDXGKRNL_PROCESS p) { (void)p; return 1ULL << 40; }
static BOOLEAN DxgkGpuVaCpuUpdatable(PDXGKRNL_ADAPTER a) { (void)a; return TRUE; }
static BOOLEAN DxgkGpuVaPageTableReady(PDXGKRNL_ADAPTER a, PDXGKRNL_PROCESS p) { (void)a; (void)p; return TRUE; }
static void DxgkGpuVaRecordEvent(char c, ULONGLONG a, ULONGLONG s, ULONG h) { (void)c; (void)a; (void)s; (void)h; }
static void GpuVaClearPteSpan(PDXGKRNL_PROCESS p, ULONGLONG a, ULONGLONG s) { (void)p; (void)a; (void)s; }
static BOOLEAN PteWriteFails(void) { return PteFailAt >= 0 && PteFailAt-- == 0; }
static NTSTATUS GpuVaRewriteSpanPtes(PDXGKRNL_ADAPTER a, PDXGKRNL_PROCESS p, ULONGLONG v, ULONGLONG s) { (void)a; (void)p; (void)v; (void)s; return PteWriteFails() ? STATUS_INSUFFICIENT_RESOURCES : STATUS_SUCCESS; }
static NTSTATUS GpuVaWriteMapPtes(PDXGKRNL_PROCESS p, ULONGLONG v, ULONGLONG s, PDXGKVMM_ALLOCATION a, ULONGLONG o, D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE t) { (void)p; (void)v; (void)s; (void)a; (void)o; (void)t; return PteWriteFails() ? STATUS_INSUFFICIENT_RESOURCES : STATUS_SUCCESS; }
'''

fixture_after_types = r'''
static D3DGPU_VIRTUAL_ADDRESS GpuVaFindUserRegion(PDXGKRNL_PROCESS p, ULONGLONG lo, ULONGLONG hi, ULONGLONG s, ULONGLONG al) { (void)p; (void)lo; (void)hi; (void)s; (void)al; CHECK(0, "unexpected address search"); return 0; }
'''

tests = r'''
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_PROCESS Process;

#define BASE 0x1000000ULL
#define PAGES 1024
typedef struct { ULONGLONG State, Handle, Offset, Protection, ReservationBase, ReservationSize; } PAGE;
static PAGE Model[PAGES], Saved[PAGES];
static long Succeeded[4];

static unsigned long long Seed = 88172645463325252ULL;
static unsigned Random(unsigned n) { Seed ^= Seed << 13; Seed ^= Seed >> 7; Seed ^= Seed << 17; return (unsigned)(Seed % n); }

static void Start(void)
{
    memset(&Process, 0, sizeof(Process));
    Process.Adapter = &Adapter;
    GpuVaInitializeRanges(&Process);
    InitializeListHead(&Process.GpuVaPinList);
    for (int i = 0; i < ALLOCATIONS; i++)
    {
        Allocations[i].ReferenceCount = 1;
        Allocations[i].Destroying = 0;
        Allocations[i].Size = (ULONGLONG)(i + 1) * 4 * GPUVA_PAGE_SIZE;
        Allocations[i].SystemMemory = Allocations;
        Allocations[i].Handle = i + 1;
    }
}

static int TreeDepth(PRTL_BALANCED_NODE n) { int l, r; if (n == NULL) return 0; l = TreeDepth(n->Left); r = TreeDepth(n->Right); return 1 + max(l, r); }

static void CheckState(const char *What)
{
    static PAGE Seen[PAGES];
    ULONG Count = 0;
    ULONGLONG Reserved = 0, Mapped = 0, Last = 0;
    PLIST_ENTRY e;

    memset(Seen, 0, sizeof(Seen));
    for (e = Process.GpuVaRangeList.Flink; e != &Process.GpuVaRangeList; e = e->Flink)
    {
        PDXGKRNL_GPUVA_RANGE r = CONTAINING_RECORD(e, DXGKRNL_GPUVA_RANGE, RangeListEntry);

        CHECK(r->GpuVirtualAddress >= Last, "%s: range 0x%llx is out of order", What, r->GpuVirtualAddress);
        CHECK(e->Flink->Blink == e && e->Blink->Flink == e, "%s: broken list links", What);
        Last = r->GpuVirtualAddress + r->SizeInBytes;
        Reserved += r->SizeInBytes;
        Count++;
        if (r->State == GpuVaStateMapped)
        {
            Mapped += r->SizeInBytes;
            CHECK(r->Binding != NULL && r->Binding->ReferenceCount > 0, "%s: mapped range without its binding", What);
        }
        for (ULONGLONG a = r->GpuVirtualAddress; a < Last && a - BASE < PAGES * GPUVA_PAGE_SIZE; a += GPUVA_PAGE_SIZE)
        {
            PAGE *p = &Seen[(a - BASE) / GPUVA_PAGE_SIZE];

            p->State = r->State == GpuVaStateMapped ? 2 : 1;
            p->Handle = (ULONG_PTR)r->hAllocation;
            p->Offset = r->State == GpuVaStateMapped ? r->AllocationOffset + (a - r->GpuVirtualAddress) : 0;
            p->Protection = r->Protection.Value;
            p->ReservationBase = r->ReservationBase;
            p->ReservationSize = r->ReservationSize;
        }
    }
    for (int i = 0; i < PAGES; i++)
        CHECK(memcmp(&Seen[i], &Model[i], sizeof(PAGE)) == 0,
              "%s: page %d is state %llu handle %llu offset 0x%llx prot %llu res 0x%llx+0x%llx, expected %llu %llu 0x%llx %llu 0x%llx+0x%llx", What, i,
              Seen[i].State, Seen[i].Handle, Seen[i].Offset, Seen[i].Protection, Seen[i].ReservationBase, Seen[i].ReservationSize,
              Model[i].State, Model[i].Handle, Model[i].Offset, Model[i].Protection, Model[i].ReservationBase, Model[i].ReservationSize);
    CHECK(Count == Process.GpuVaRangeCount, "%s: %u ranges listed, %u counted", What, Count, Process.GpuVaRangeCount);
    CHECK(Reserved == Process.GpuVaTotalReserved, "%s: reserved 0x%llx, counted 0x%llx", What, Reserved, Process.GpuVaTotalReserved);
    CHECK(Mapped == Process.GpuVaTotalMapped, "%s: mapped 0x%llx, counted 0x%llx", What, Mapped, Process.GpuVaTotalMapped);
    CHECK(Process.GpuVaLock == 0, "%s: lock still held", What);
    if (Process.GpuVaRangeTree.Root != NULL)
    {
        int Depth = TreeDepth(Process.GpuVaRangeTree.Root);
        ULONG Limit = 1;

        for (int i = 0; i < Depth / 2; i++) Limit *= 2;
        CHECK(Limit <= Count + 1, "%s: index of %u ranges is %d deep", What, Count, Depth);
    }
}

static int Reservation(int First, int Pages)
{
    if (Pages <= 0 || First < 0 || First + Pages > PAGES || Model[First].State == 0) return 0;
    for (int i = First; i < First + Pages; i++)
        if (Model[i].State == 0 || Model[i].ReservationBase != Model[First].ReservationBase || Model[i].ReservationSize != Model[First].ReservationSize) return 0;
    return 1;
}

static void Put(int First, int Pages, int Handle, ULONGLONG Offset, ULONGLONG Repeat, ULONGLONG Protection)
{
    for (int i = 0; i < Pages; i++)
    {
        PAGE *p = &Model[First + i];

        p->State = Handle ? 2 : 1;
        p->Handle = Handle;
        p->Offset = Handle ? Offset + (i * GPUVA_PAGE_SIZE) % Repeat : 0;
        p->Protection = Protection;
    }
}

static int PickAllocation(int *Pages, ULONGLONG *Offset)
{
    int Handle = 1 + Random(ALLOCATIONS);
    int Whole = (int)(Allocations[Handle - 1].Size / GPUVA_PAGE_SIZE);
    int From = Random(Whole);

    *Offset = From * GPUVA_PAGE_SIZE;
    *Pages = 1 + Random(Whole - From);
    return Handle;
}

static NTSTATUS Map(int First, int Pages, int Handle, ULONGLONG Offset, ULONGLONG *Out)
{
    D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection = { .Value = 0 };

    if (Handle) Protection.Write = 1; else Protection.NoAccess = 1;
    return DxgkGpuVaMap(&Adapter, &Process, Handle ? &Allocations[Handle - 1] : NULL, Handle, Offset, BASE + First * GPUVA_PAGE_SIZE, 0, 0,
                        Pages * GPUVA_PAGE_SIZE, Protection, 0, 0, Out);
}

static void RandomMap(void)
{
    ULONGLONG Offset = 0, Out = 0;
    int First = Random(PAGES - 40), Pages = 1 + Random(40), Handle = 0, Inside, Free = 1;
    int Faults = PoolFailAt >= 0 || PteFailAt >= 0;
    NTSTATUS Status;

    if (Random(4)) Handle = PickAllocation(&Pages, &Offset);
    if (Random(4)) First &= ~15;
    for (int i = 0; i < Pages; i++) Free &= Model[First + i].State == 0;
    Inside = Reservation(First, Pages);
    Status = Map(First, Pages, Handle, Offset, &Out);
    if (!Inside && !Free) CHECK(!NT_SUCCESS(Status), "map page %d of %d pages over a reservation edge: 0x%x", First, Pages, Status);
    if (!Faults && (Inside || (Free && (First & 15) == 0))) CHECK(Status == STATUS_SUCCESS, "map page %d of %d pages: 0x%x", First, Pages, Status);
    if (!NT_SUCCESS(Status)) return;
    Succeeded[0]++;
    CHECK(Out == BASE + First * GPUVA_PAGE_SIZE, "mapped at 0x%llx", Out);
    if (!Inside)
        for (int i = First; i < First + Pages; i++)
        {
            Model[i].ReservationBase = BASE + First * GPUVA_PAGE_SIZE;
            Model[i].ReservationSize = Pages * GPUVA_PAGE_SIZE;
        }
    Put(First, Pages, Handle, Offset, MAXULONGLONG, Handle ? 1 : 8);
}

static void RandomFree(void)
{
    int First = Random(PAGES), Pages = 1 + Random(24), Faults = PoolFailAt >= 0;
    NTSTATUS Status;

    if (Model[First].State && Random(2))
    {
        Pages = (int)(Model[First].ReservationSize / GPUVA_PAGE_SIZE);
        First = (int)((Model[First].ReservationBase - BASE) / GPUVA_PAGE_SIZE);
    }
    Status = DxgkGpuVaFree(&Process, BASE + First * GPUVA_PAGE_SIZE, Pages * GPUVA_PAGE_SIZE);
    if (!Reservation(First, Pages)) CHECK(Status == STATUS_INVALID_PARAMETER, "free page %d of %d pages: 0x%x", First, Pages, Status);
    else if (!Faults) CHECK(Status == STATUS_SUCCESS, "free page %d of %d pages: 0x%x", First, Pages, Status);
    if (!NT_SUCCESS(Status)) return;
    Succeeded[1]++;
    memset(&Model[First], 0, Pages * sizeof(PAGE));
}

/* Every operation of one update targets one reservation, and every copy of it reads one reservation. */
static int SameReservation(PAGE *Expected, int Page)
{
    if (Expected->ReservationSize == 0) *Expected = Model[Page];
    return Expected->ReservationBase == Model[Page].ReservationBase && Expected->ReservationSize == Model[Page].ReservationSize;
}

static void RandomUpdate(void)
{
    D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION Ops[3];
    int Count = 1 + Random(3), Base, Size, Commit = Random(5) != 0, Good = 1, Faults = PoolFailAt >= 0 || PteFailAt >= 0;
    PAGE Target = { 0 }, Source = { 0 };
    NTSTATUS Status;

    for (Base = Random(PAGES), Size = 0; Size < PAGES && !Model[Base].State; Size++) Base = (Base + 1) % PAGES;
    if (!Model[Base].State) return;
    Size = (int)(Model[Base].ReservationSize / GPUVA_PAGE_SIZE);
    Base = (int)((Model[Base].ReservationBase - BASE) / GPUVA_PAGE_SIZE);
    memcpy(Saved, Model, sizeof(Model));
    memset(Ops, 0, sizeof(Ops));
    for (int i = 0; i < Count; i++)
    {
        int First = Base + Random(Size), Pages = 1 + Random(Base + Size - First), From, Handle, Chunk;
        ULONGLONG Offset;

        if (Random(12) == 0) { First = Random(PAGES - 8); Pages = 1 + Random(8); }
        switch (Random(3))
        {
            case 0:
                Handle = PickAllocation(&Chunk, &Offset);
                Chunk = min(Chunk, Pages);
                Pages -= Pages % Chunk;
                Ops[i].OperationType = D3DDDI_UPDATEGPUVIRTUALADDRESS_MAP;
                Ops[i].Map.BaseAddress = BASE + First * GPUVA_PAGE_SIZE;
                Ops[i].Map.SizeInBytes = Pages * GPUVA_PAGE_SIZE;
                Ops[i].Map.hAllocation = Handle;
                Ops[i].Map.AllocationOffsetInBytes = Offset;
                Ops[i].Map.AllocationSizeInBytes = Chunk * GPUVA_PAGE_SIZE;
                Good = Good && Reservation(First, Pages) && SameReservation(&Target, First);
                if (Good) Put(First, Pages, Handle, Offset, Chunk * GPUVA_PAGE_SIZE, 3);
                break;
            case 1:
                Ops[i].OperationType = D3DDDI_UPDATEGPUVIRTUALADDRESS_UNMAP;
                Ops[i].Unmap.BaseAddress = BASE + First * GPUVA_PAGE_SIZE;
                Ops[i].Unmap.SizeInBytes = Pages * GPUVA_PAGE_SIZE;
                Ops[i].Unmap.Protection.NoAccess = 1;
                Good = Good && Reservation(First, Pages) && SameReservation(&Target, First);
                if (Good) Put(First, Pages, 0, 0, 1, 8);
                break;
            default:
            {
                static PAGE Copy[PAGES];

                From = Random(3) ? Base + (int)Random(Size) : (int)Random(PAGES);
                Pages = min(Pages, PAGES - From);
                Ops[i].OperationType = D3DDDI_UPDATEGPUVIRTUALADDRESS_COPY;
                Ops[i].Copy.SourceAddress = BASE + From * GPUVA_PAGE_SIZE;
                Ops[i].Copy.DestAddress = BASE + First * GPUVA_PAGE_SIZE;
                Ops[i].Copy.SizeInBytes = Pages * GPUVA_PAGE_SIZE;
                Good = Good && Reservation(First, Pages) && Reservation(From, Pages) && SameReservation(&Target, First) && SameReservation(&Source, From);
                if (!Good) break;
                memcpy(Copy, &Model[From], Pages * sizeof(PAGE));
                for (int k = 0; k < Pages; k++)
                {
                    Copy[k].ReservationBase = Model[First + k].ReservationBase;
                    Copy[k].ReservationSize = Model[First + k].ReservationSize;
                }
                memcpy(&Model[First], Copy, Pages * sizeof(PAGE));
            }
        }
    }
    Status = DxgkpGpuVaUpdateWorker(&Adapter, &Process, Ops, Count, (BOOLEAN)Commit);
    if (!Good) CHECK(!NT_SUCCESS(Status), "update outside a reservation: 0x%x", Status);
    else if (!Faults) CHECK(Status == STATUS_SUCCESS, "update of %d operations: 0x%x", Count, Status);
    if (Commit && NT_SUCCESS(Status)) Succeeded[2]++;
    else memcpy(Model, Saved, sizeof(Model));
}

static void RandomPin(void)
{
    int First = Random(PAGES - 16), Pages = 1 + Random(16), Mapped = 1, Faults = PoolFailAt >= 0;
    BOOLEAN Valid;

    for (int i = First; i < First + Pages; i++) Mapped &= Model[i].State == 2;
    Valid = DxgkpGpuVaPinRange(&Adapter, &Process, BASE + First * GPUVA_PAGE_SIZE, Pages * GPUVA_PAGE_SIZE, FALSE, FALSE, NULL);
    CHECK(!Valid || Mapped, "pinned page %d of %d pages that is not mapped", First, Pages);
    if (!Faults) CHECK(Valid == Mapped, "page %d of %d pages: pinned %d mapped %d", First, Pages, Valid, Mapped);
    if (!Valid) return;
    Succeeded[3]++;
    DxgkGpuVaUnpinRange(&Process, BASE + First * GPUVA_PAGE_SIZE, Pages * GPUVA_PAGE_SIZE);
}

static void DropPins(void)
{
    while (!IsListEmpty(&Process.GpuVaPinList))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&Process.GpuVaPinList), DXGKRNL_GPUVA_PIN, PinListEntry), 0);
}

static void CheckNothingLeft(void)
{
    CHECK(IsListEmpty(&Process.GpuVaRangeList) && Process.GpuVaRangeCount == 0, "%u ranges left", Process.GpuVaRangeCount);
    CHECK(Process.GpuVaTotalReserved == 0 && Process.GpuVaTotalMapped == 0, "bytes left: 0x%llx 0x%llx", Process.GpuVaTotalReserved, Process.GpuVaTotalMapped);
    DropPins();
    CHECK(PoolBlocks == 0, "%ld pool blocks left", PoolBlocks);
    for (int i = 0; i < ALLOCATIONS; i++)
        CHECK(Allocations[i].ReferenceCount == 1, "allocation %d has %d references", i + 1, Allocations[i].ReferenceCount);
}

static void Clear(void)
{
    PoolFailAt = PteFailAt = -1;
    for (int i = 0; i < PAGES; i++)
        if (Model[i].State)
        {
            int Pages = 1;

            while (Reservation(i, Pages + 1)) Pages++;
            CHECK(DxgkGpuVaFree(&Process, BASE + i * GPUVA_PAGE_SIZE, Pages * GPUVA_PAGE_SIZE) == STATUS_SUCCESS, "free the reservation at page %d", i);
            memset(&Model[i], 0, Pages * sizeof(PAGE));
        }
    CheckState("empty");
    CheckNothingLeft();
}

/* The work for one range among many others must not grow with the others. */
#define OTHERS 4000
static void TestCost(void)
{
    ULONGLONG Address, Stride = 2 * GPUVA_RESERVATION_ALIGNMENT;
    D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Write = { .Value = 1 };
    D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION Op;
    PDXGKRNL_GPUVA_RANGE First;
    long Calls;

    Start();
    for (int i = 0; i < OTHERS; i++)
        CHECK(DxgkGpuVaMap(&Adapter, &Process, &Allocations[7], 8, 0, BASE + i * Stride, 0, 0, 8 * GPUVA_PAGE_SIZE, Write, 0, 0, &Address) == STATUS_SUCCESS, "map %d", i);
    First = CONTAINING_RECORD(Process.GpuVaRangeList.Flink, DXGKRNL_GPUVA_RANGE, RangeListEntry);

    Address = BASE + (OTHERS - 10) * Stride;
    Calls = PoolCalls;
    RangeSteps = 0;
    CHECK(DxgkGpuVaFree(&Process, Address + GPUVA_PAGE_SIZE, GPUVA_PAGE_SIZE) == STATUS_SUCCESS, "free inside a range");
    CHECK(PoolCalls - Calls <= 8, "a free among %d ranges made %ld allocations", OTHERS, PoolCalls - Calls);
    CHECK(RangeSteps <= 100, "a free among %d ranges looked at ranges %ld times", OTHERS, RangeSteps);
    CHECK(Process.GpuVaRangeCount == OTHERS + 1, "%u ranges after the split", Process.GpuVaRangeCount);

    Address += Stride;
    Calls = PoolCalls;
    RangeSteps = 0;
    CHECK(DxgkGpuVaMap(&Adapter, &Process, &Allocations[1], 2, 0, Address + GPUVA_PAGE_SIZE, 0, 0, GPUVA_PAGE_SIZE, Write, 0, 0, &Address) == STATUS_SUCCESS, "map over a range");
    CHECK(PoolCalls - Calls <= 8, "a map among %d ranges made %ld allocations", OTHERS, PoolCalls - Calls);
    CHECK(RangeSteps <= 100, "a map among %d ranges looked at ranges %ld times", OTHERS, RangeSteps);

    memset(&Op, 0, sizeof(Op));
    Op.OperationType = D3DDDI_UPDATEGPUVIRTUALADDRESS_UNMAP;
    Op.Unmap.BaseAddress = BASE + (OTHERS - 8) * Stride;
    Op.Unmap.SizeInBytes = GPUVA_PAGE_SIZE;
    Op.Unmap.Protection.NoAccess = 1;
    Calls = PoolCalls;
    RangeSteps = 0;
    CHECK(DxgkpGpuVaUpdateWorker(&Adapter, &Process, &Op, 1, TRUE) == STATUS_SUCCESS, "unmap inside a range");
    CHECK(PoolCalls - Calls <= 8, "an update among %d ranges made %ld allocations", OTHERS, PoolCalls - Calls);
    CHECK(RangeSteps <= 100, "an update among %d ranges looked at ranges %ld times", OTHERS, RangeSteps);

    Address = BASE + (OTHERS - 5) * Stride;
    RangeSteps = 0;
    CHECK(DxgkpGpuVaPinRange(&Adapter, &Process, Address, GPUVA_PAGE_SIZE, FALSE, FALSE, NULL), "pin a mapped page");
    CHECK(RangeSteps <= 100, "a submission among %d ranges looked at ranges %ld times", OTHERS, RangeSteps);
    DxgkGpuVaUnpinRange(&Process, Address, GPUVA_PAGE_SIZE);

    CHECK(First == CONTAINING_RECORD(Process.GpuVaRangeList.Flink, DXGKRNL_GPUVA_RANGE, RangeListEntry), "the first range was replaced");
    while (!IsListEmpty(&Process.GpuVaRangeList))
    {
        PDXGKRNL_GPUVA_RANGE r = CONTAINING_RECORD(Process.GpuVaRangeList.Flink, DXGKRNL_GPUVA_RANGE, RangeListEntry);

        if (DxgkGpuVaFree(&Process, r->GpuVirtualAddress, r->SizeInBytes) != STATUS_SUCCESS) { CHECK(0, "free at the end"); break; }
    }
    CheckNothingLeft();
}

/* A process at its limit can still change what does not add a range, and nothing else. */
static void TestLimit(void)
{
    D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Write = { .Value = 1 };
    ULONGLONG Address;

    Start();
    for (ULONG i = 0; i < GPUVA_MAX_PROCESS_RANGES; i++)
        if (DxgkGpuVaMap(&Adapter, &Process, &Allocations[0], 1, 0, BASE + i * GPUVA_RESERVATION_ALIGNMENT, 0, 0, 4 * GPUVA_PAGE_SIZE, Write, 0, 0, &Address) != STATUS_SUCCESS) { CHECK(0, "map %u below the limit", i); break; }
    CHECK(Process.GpuVaRangeCount == GPUVA_MAX_PROCESS_RANGES, "%u ranges at the limit", Process.GpuVaRangeCount);
    CHECK(DxgkGpuVaFree(&Process, BASE + GPUVA_PAGE_SIZE, GPUVA_PAGE_SIZE) == STATUS_QUOTA_EXCEEDED, "a free that adds a range above the limit");
    CHECK(DxgkGpuVaMap(&Adapter, &Process, &Allocations[0], 1, 0, BASE + GPUVA_PAGE_SIZE, 0, 0, GPUVA_PAGE_SIZE, Write, 0, 0, &Address) == STATUS_QUOTA_EXCEEDED, "a map that adds ranges above the limit");
    CHECK(Process.GpuVaRangeCount == GPUVA_MAX_PROCESS_RANGES, "%u ranges after the refusals", Process.GpuVaRangeCount);
    CHECK(DxgkGpuVaMap(&Adapter, &Process, &Allocations[1], 2, 0, BASE, 0, 0, 4 * GPUVA_PAGE_SIZE, Write, 0, 0, &Address) == STATUS_SUCCESS, "a map that replaces a range at the limit");
    CHECK(DxgkGpuVaFree(&Process, BASE, GPUVA_PAGE_SIZE) == STATUS_SUCCESS, "a free that shrinks a range at the limit");
    CHECK(Process.GpuVaRangeCount == GPUVA_MAX_PROCESS_RANGES, "%u ranges at the end", Process.GpuVaRangeCount);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    Start();
    for (Step = 1; Step <= 60000 && Failures <= 25; Step++)
    {
        PoolFailAt = Random(8) ? -1 : (long)Random(12);
        PteFailAt = Random(10) ? -1 : (long)Random(3);
        switch (Random(8))
        {
            case 0: case 1: case 2: RandomMap(); break;
            case 3: case 4: RandomFree(); break;
            case 5: case 6: RandomUpdate(); break;
            default: RandomPin(); break;
        }
        CheckState("random");
        if (Step % 3000 == 0) Clear();
    }
    Clear();
    printf("maps %ld frees %ld updates %ld pins %ld, %d failures\n", Succeeded[0], Succeeded[1], Succeeded[2], Succeeded[3], Failures);
    for (int i = 0; i < 4; i++) CHECK(Succeeded[i] > 100, "operation %d succeeded only %ld times", i, Succeeded[i]);
    Step = 0;
    TestCost();
    if (Failures == 0) TestLimit();
    printf("%s: %d failures\n", Failures ? "FAILED" : "PASSED", Failures);
    fflush(stdout);
    _Exit(Failures != 0);
}
'''
text = fixture.replace('@GAP_TYPE@', gap_type) + states + '\n' + range_type + '\n' + limits + '\n' + rbtree + fixture_after_types + functions + tests
with tempfile.TemporaryDirectory() as work:
    path = pathlib.Path(work, 'gpuva_list.c')
    path.write_text(text)
    binary = os.path.join(work, 'gpuva_list')
    subprocess.run([args.cc, '-std=gnu11', '-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined',
                    '-Wall', '-Wno-unused-function', '-Wno-unknown-pragmas', '-Wno-unused-variable', str(path), '-o', binary], check=True)
    result = subprocess.run([binary])
sys.exit(result.returncode)
