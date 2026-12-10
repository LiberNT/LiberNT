#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     A zero GPU VA reservation uses upper-level Zero entries instead of one leaf table per 2 MB
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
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
source = (pathlib.Path(args.root) / 'drivers/directx/dxgkrnl/gpuva.c').read_text()

WANTED = ['GpuVaLevelShift', 'GpuVaPteIndexFor', 'GpuVaUpperZeroSupported', 'GpuVaEntryIsZero', 'GpuVaSetZeroEntry',
          'GpuVaEnsureChildTable', 'GpuVaGetLeafTable', 'GpuVaClearTableSpan', 'GpuVaClearPteSpan',
          'GpuVaWriteZeroTableSpan', 'GpuVaWritePteSpan']
REQUIRED = {'GpuVaLevelShift', 'GpuVaPteIndexFor', 'GpuVaGetLeafTable', 'GpuVaClearPteSpan', 'GpuVaWritePteSpan'}


def extract(name):
    match = re.search(r'(?m)^%s\(' % name, source)
    if match is None:
        return None
    lines = source[:match.start()].split('\n')[:-1]
    head = []
    while lines and lines[-1].strip() and not lines[-1].rstrip().endswith('*/') and not lines[-1].startswith('}'):
        head.insert(0, lines.pop())
    end = source.index('\n}\n', match.start()) + 3
    return match.start(), '\n'.join(head) + '\n' + source[match.start():end]


bodies = []
for name in WANTED:
    found = extract(name)
    if found is None:
        if name in REQUIRED:
            print('FAIL %s not found in gpuva.c' % name)
            sys.exit(1)
        continue
    bodies.append(found)
bodies.sort()
functions = '\n'.join(body.replace('FORCEINLINE', 'static') for _, body in bodies)

fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
typedef unsigned char UCHAR, BOOLEAN;
typedef unsigned int UINT, ULONG;
typedef unsigned long long ULONGLONG, UINT64, *PULONGLONG;
typedef int NTSTATUS;
typedef void VOID, *PVOID;
typedef ULONGLONG D3DGPU_VIRTUAL_ADDRESS;
#define CONST const
#define TRUE 1
#define FALSE 0
#define _In_
#define _In_opt_
#define _Out_
#define _Inout_
#define MAXULONGLONG 0xFFFFFFFFFFFFFFFFULL
#define min(a, b) ((a) < (b) ? (a) : (b))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE ((NTSTATUS)0xC01E0310)
#define GPUVA_PAGE_SIZE 0x1000ULL
#define RtlZeroMemory(p, n) memset((p), 0, (n))
static int Failures;
#define ASSERT(x) do { if (!(x)) { printf("FAIL assertion %s (line %d)\n", #x, __LINE__); Failures++; } } while (0)
typedef struct {
    union {
        struct {
            ULONGLONG Valid : 1;
            ULONGLONG Zero : 1;
            ULONGLONG CacheCoherent : 1;
            ULONGLONG ReadOnly : 1;
            ULONGLONG NoExecute : 1;
            ULONGLONG Segment : 5;
            ULONGLONG LargePage : 1;
            ULONGLONG PhysicalAdapterIndex : 6;
            ULONGLONG PageTablePageSize : 2;
            ULONGLONG SystemReserved0 : 1;
            ULONGLONG Reserved : 44;
        };
        ULONGLONG Flags;
    };
    union {
        ULONGLONG PageAddress;
        ULONGLONG PageTableAddress;
    };
} DXGK_PTE;
typedef struct {
    union {
        struct { UINT64 Write : 1; UINT64 Execute : 1; UINT64 Zero : 1; UINT64 NoAccess : 1; UINT64 SystemUseOnly : 1; UINT64 Reserved : 59; };
        UINT64 Value;
    };
} D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE;
typedef struct { ULONG PageTableIndexBitCount; } LEVEL_DESC;
typedef struct {
    ULONG PageTableLevelCount;
    BOOLEAN ZeroInPteSupported, CacheCoherentMemorySupported, ReadOnlyMemorySupported, NoExecuteMemorySupported;
} MMU_CAPS;
typedef struct { BOOLEAN PageTableLevelsValid, GpuMmuCapsValid; MMU_CAPS GpuMmuCaps; LEVEL_DESC PageTableLevels[6]; } DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
typedef struct _TABLE {
    ULONG Level, EntryCount;
    ULONGLONG CoverageBase;
    DXGK_PTE *Entries;
    struct _TABLE **Children;
} DXGKRNL_GPUVA_PAGE_TABLE, *PDXGKRNL_GPUVA_PAGE_TABLE;
typedef struct { PVOID hRootPageTable; PDXGKRNL_ADAPTER Adapter; } DXGKRNL_PROCESS, *PDXGKRNL_PROCESS;
typedef struct { BOOLEAN Cached, SysMem64KBacking; PVOID SystemMemory; } DXGKVMM_ALLOCATION, *PDXGKVMM_ALLOCATION;
static ULONG TablesAllocated;
static ULONG GpuVaLevelCount(PDXGKRNL_ADAPTER Adapter) { return Adapter->GpuMmuCaps.PageTableLevelCount; }
static ULONGLONG GpuVaEntriesPerTable(PDXGKRNL_ADAPTER Adapter, ULONG Level) { return 1ULL << Adapter->PageTableLevels[Level].PageTableIndexBitCount; }
static PDXGKRNL_GPUVA_PAGE_TABLE GpuVaAllocPageTable(PDXGKRNL_PROCESS Process, ULONG Level, ULONGLONG CoverageBase,
                                                     PDXGKRNL_GPUVA_PAGE_TABLE Parent, ULONG ParentIndex)
{
    PDXGKRNL_GPUVA_PAGE_TABLE Table = calloc(1, sizeof(*Table));
    (void)Parent; (void)ParentIndex;
    Table->Level = Level;
    Table->EntryCount = (ULONG)GpuVaEntriesPerTable(Process->Adapter, Level);
    Table->CoverageBase = CoverageBase;
    Table->Entries = calloc(Table->EntryCount, sizeof(DXGK_PTE));
    if (Level > 0)
        Table->Children = calloc(Table->EntryCount, sizeof(PDXGKRNL_GPUVA_PAGE_TABLE));
    TablesAllocated++;
    return Table;
}
static VOID GpuVaLinkChildEntry(PDXGKRNL_GPUVA_PAGE_TABLE Parent, ULONG Index, PDXGKRNL_GPUVA_PAGE_TABLE Child)
{
    Parent->Entries[Index].Flags = 0;
    Parent->Entries[Index].Valid = 1;
    Parent->Entries[Index].PageTableAddress = (ULONGLONG)(uintptr_t)Child >> 4;
}
static NTSTATUS GpuVaNotifyPageTableUpdate(PDXGKRNL_PROCESS Process, PDXGKRNL_GPUVA_PAGE_TABLE Table, ULONG StartIndex,
                                           ULONG Count, ULONGLONG FirstVirtualAddress)
{
    (void)Process; (void)FirstVirtualAddress;
    if (StartIndex >= Table->EntryCount || Count > Table->EntryCount - StartIndex)
    {
        printf("FAIL notification outside table (start %u count %u)\n", StartIndex, Count);
        Failures++;
        return STATUS_INVALID_PARAMETER;
    }
    return STATUS_SUCCESS;
}
static VOID GpuVaMarkChunkPage(PDXGKRNL_GPUVA_PAGE_TABLE Leaf, ULONG Index, BOOLEAN Chunked) { (void)Leaf; (void)Index; (void)Chunked; }
static BOOLEAN GpuVaAllocationPageAddress(PDXGKVMM_ALLOCATION Allocation, ULONGLONG Offset, ULONG *SegmentId, ULONGLONG *PageAddress)
{
    (void)Allocation;
    *SegmentId = 0;
    *PageAddress = 0x1000 + (Offset >> 12);
    return TRUE;
}
'''

harness = r'''
enum { XL_INVALID, XL_ZERO, XL_MAPPED, XL_BROKEN };

static int Translate(PDXGKRNL_PROCESS Process, ULONGLONG Va)
{
    PDXGKRNL_GPUVA_PAGE_TABLE Table = Process->hRootPageTable;
    ULONG Level;

    for (Level = Table->Level;; Level--)
    {
        ULONG Index = GpuVaPteIndexFor(Process->Adapter, Va, Level);
        DXGK_PTE *Entry = &Table->Entries[Index];

        if (!Entry->Valid)
            return XL_INVALID;
        if (Level == 0)
            return Entry->Zero ? XL_ZERO : XL_MAPPED;
        if (Table->Children[Index] == NULL)
            return Entry->Zero ? XL_ZERO : XL_BROKEN;
        if (Entry->Zero)
            return XL_BROKEN;
        Table = Table->Children[Index];
    }
}

static int UpperZeroEntries(PDXGKRNL_GPUVA_PAGE_TABLE Table)
{
    int Count = 0;
    ULONG i;

    if (Table->Level == 0)
        return 0;
    for (i = 0; i < Table->EntryCount; i++)
    {
        if (Table->Entries[i].Valid && Table->Entries[i].Zero)
            Count++;
        if (Table->Children[i] != NULL)
            Count += UpperZeroEntries(Table->Children[i]);
    }
    return Count;
}

static void Check(int Condition, const char *What)
{
    if (!Condition)
    {
        printf("FAIL %s\n", What);
        Failures++;
    }
}

static void CheckSpan(PDXGKRNL_PROCESS Process, ULONGLONG Start, ULONGLONG End, ULONGLONG Step, int Want, const char *What)
{
    ULONGLONG Va;

    for (Va = Start; Va < End; Va += Step)
    {
        int Got = Translate(Process, Va);
        if (Got != Want)
        {
            printf("FAIL %s: va 0x%llx translates as %d, expected %d\n", What, Va, Got, Want);
            Failures++;
            return;
        }
    }
}

static void Setup(PDXGKRNL_PROCESS Process, PDXGKRNL_ADAPTER Adapter, BOOLEAN ZeroInPte)
{
    ULONG i;

    memset(Adapter, 0, sizeof(*Adapter));
    Adapter->PageTableLevelsValid = TRUE;
    Adapter->GpuMmuCapsValid = TRUE;
    Adapter->GpuMmuCaps.PageTableLevelCount = 4;
    Adapter->GpuMmuCaps.ZeroInPteSupported = ZeroInPte;
    for (i = 0; i < 4; i++)
        Adapter->PageTableLevels[i].PageTableIndexBitCount = 9;
    Process->Adapter = Adapter;
    Process->hRootPageTable = GpuVaAllocPageTable(Process, 3, 0, NULL, 0);
    TablesAllocated = 0;
}

int main(void)
{
    const ULONGLONG Base = 0xb80209af0000ULL, Size = 0x80000000ULL, Page = 0x1000ULL, Big = 0x200000ULL;
    const ULONGLONG Middle = 0xb80240000000ULL;
    D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Zero = { .Zero = 1 }, Write = { .Write = 1 };
    DXGKVMM_ALLOCATION Allocation = { 0 };
    DXGKRNL_ADAPTER Adapter;
    DXGKRNL_PROCESS Process;
    char Text[160];
    ULONG Tables;

    /* The 2 GB zero reservation every D3D process makes on a GPU MMU that takes Zero at every level. */
    Setup(&Process, &Adapter, TRUE);
    Check(GpuVaWritePteSpan(&Process, Base, Size, NULL, 0, Zero) == STATUS_SUCCESS, "zero reservation succeeds");
    snprintf(Text, sizeof(Text), "zero reservation allocates only the edge tables (allocated %u, at most 5)", TablesAllocated);
    Check(TablesAllocated <= 5, Text);
    Check(UpperZeroEntries(Process.hRootPageTable) > 0, "whole 2 MB and 1 GB pieces become upper-level Zero entries");
    CheckSpan(&Process, Base, Base + Size, 0x10000, XL_ZERO, "every page of the reservation reads zero");
    CheckSpan(&Process, Base + Size - Page, Base + Size, Page, XL_ZERO, "last page reads zero");
    Check(Translate(&Process, Base - Page) == XL_INVALID, "page below the reservation stays invalid");
    Check(Translate(&Process, Base + Size) == XL_INVALID, "page above the reservation stays invalid");

    /* Mapping one page inside a 1 GB Zero entry splits it down to that page only. */
    Tables = TablesAllocated;
    Check(GpuVaWritePteSpan(&Process, Middle + 5 * Big + 3 * Page, Page, &Allocation, 0, Write) == STATUS_SUCCESS, "map inside zero succeeds");
    snprintf(Text, sizeof(Text), "map inside a 1 GB Zero entry allocates one table per level (allocated %u)", TablesAllocated - Tables);
    Check(TablesAllocated - Tables <= 2, Text);
    Check(Translate(&Process, Middle + 5 * Big + 3 * Page) == XL_MAPPED, "mapped page translates to its allocation");
    Check(Translate(&Process, Middle + 5 * Big + 2 * Page) == XL_ZERO, "page before the mapped one still reads zero");
    Check(Translate(&Process, Middle + 5 * Big + 4 * Page) == XL_ZERO, "page after the mapped one still reads zero");
    CheckSpan(&Process, Middle, Middle + 0x40000000ULL, Big, XL_ZERO, "rest of the split 1 GB entry still reads zero");

    /* A partial clear inside a 2 MB Zero entry keeps the rest of it zero. */
    Check(Translate(&Process, Middle + 9 * Big) == XL_ZERO, "2 MB piece reads zero before the clear");
    GpuVaClearPteSpan(&Process, Middle + 9 * Big + 0x10000, 0x10000);
    CheckSpan(&Process, Middle + 9 * Big + 0x10000, Middle + 9 * Big + 0x20000, Page, XL_INVALID, "cleared pages are invalid");
    CheckSpan(&Process, Middle + 9 * Big, Middle + 9 * Big + 0x10000, Page, XL_ZERO, "pages before the cleared span still read zero");
    CheckSpan(&Process, Middle + 9 * Big + 0x20000, Middle + 10 * Big, Page, XL_ZERO, "pages after the cleared span still read zero");

    /* Freeing the reservation clears every translation, the upper-level Zero entries included. */
    GpuVaClearPteSpan(&Process, Base, Size);
    CheckSpan(&Process, Base, Base + Size, 0x10000, XL_INVALID, "freed reservation is invalid everywhere");
    Check(UpperZeroEntries(Process.hRootPageTable) == 0, "no upper-level Zero entry survives the free");

    /* Without ZeroInPteSupported only leaf PTEs carry Zero. */
    Setup(&Process, &Adapter, FALSE);
    Check(GpuVaWritePteSpan(&Process, Middle, 32 * Big, NULL, 0, Zero) == STATUS_SUCCESS, "leaf-only zero reservation succeeds");
    Check(UpperZeroEntries(Process.hRootPageTable) == 0, "no upper-level Zero entry without ZeroInPteSupported");
    CheckSpan(&Process, Middle, Middle + 32 * Big, Page, XL_ZERO, "every page of the leaf-only reservation reads zero");

    printf("dxgkrnl zero reservation: %s\n", Failures ? "FAIL" : "PASS");
    return Failures ? 1 : 0;
}
'''

with tempfile.TemporaryDirectory() as temp:
    path = pathlib.Path(temp) / 'zero_reservation.c'
    binary = pathlib.Path(temp) / 'zero_reservation'
    path.write_text(fixture + functions + harness)
    build = subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-fsanitize=address,undefined',
                            '-o', str(binary), str(path)], capture_output=True, text=True)
    if build.returncode != 0:
        print(build.stdout + build.stderr)
        print('FAIL fixture does not build')
        sys.exit(1)
    run = subprocess.run([str(binary)], capture_output=True, text=True, env=dict(os.environ, ASAN_OPTIONS='detect_leaks=0'))
    sys.stdout.write(run.stdout + run.stderr)
    sys.exit(run.returncode)
