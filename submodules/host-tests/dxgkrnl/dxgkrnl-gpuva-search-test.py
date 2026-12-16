#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A GPU address search returns the lowest free address and does not look at every range of the process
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
rbtree = rbtree[rbtree.index('static\nPRTL_BALANCED_NODE'):]

ENTRY_POINTS = ['GpuVaFindFreeRegion', 'GpuVaInsertRange', 'GpuVaRemoveRange', 'GpuVaExchangeSpan']
OPTIONAL = ['GpuVaInitializeRanges']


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
pending = ENTRY_POINTS + OPTIONAL
while pending:
    name = pending.pop()
    if name in found:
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
gap = re.search(r'(?ms)^#define DXGKRNL_GPUVA_GAP_CLASSES.*?^\} DXGKRNL_GPUVA_GAP[^;]*;', header)
gap_type = gap.group(0) if gap else ''
range_member = 'DXGKRNL_GPUVA_GAP Gap;' if gap else ''
process_members = 'DXGKRNL_GPUVA_GAP GpuVaLowestGap; RTL_RB_TREE GpuVaGapTrees[DXGKRNL_GPUVA_GAP_CLASSES];' if gap else ''
initialize = 'GpuVaInitializeRanges(&Process);' if gap else 'InitializeListHead(&Process.GpuVaRangeList);'

fixture = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
typedef unsigned char UCHAR, BOOLEAN, *PBOOLEAN;
typedef unsigned int ULONG;
typedef unsigned long long ULONGLONG;
typedef uintptr_t ULONG_PTR;
typedef void VOID, *PVOID;
typedef ULONGLONG D3DGPU_VIRTUAL_ADDRESS;
#define NTAPI
#define TRUE 1
#define FALSE 0
#define _In_
#define _In_opt_
#define _Out_
#define _Inout_
#define MAXULONGLONG 0xFFFFFFFFFFFFFFFFULL
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define GPUVA_PAGE_SIZE 4096ULL
#define GPUVA_PAGE_MASK 4095ULL
#define GPUVA_RESERVATION_ALIGNMENT 65536ULL
#define GPUVA_RESERVATION_MASK 65535ULL
#define GPUVA_START_ADDRESS 65536ULL
static long Steps;
#define CONTAINING_RECORD(a, t, f) (Steps++, (t *)((char *)(a) - offsetof(t, f)))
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
static signed char RtlFindMostSignificantBit(ULONGLONG v) { return v ? 63 - __builtin_clzll(v) : -1; }
typedef struct _RTL_BALANCED_NODE {
    union { struct _RTL_BALANCED_NODE *Children[2]; struct { struct _RTL_BALANCED_NODE *Left, *Right; }; };
    union { UCHAR Red : 1; UCHAR Balance : 2; ULONG_PTR ParentValue; };
} RTL_BALANCED_NODE, *PRTL_BALANCED_NODE;
#define RTL_BALANCED_NODE_RESERVED_PARENT_MASK 3
typedef struct { PRTL_BALANCED_NODE Root, Min; } RTL_RB_TREE, *PRTL_RB_TREE;
#define RtlZeroMemory(p, n) memset((p), 0, (n))
""" + gap_type + r"""
typedef struct { ULONGLONG GpuVirtualAddress, SizeInBytes; LIST_ENTRY RangeListEntry; RTL_BALANCED_NODE RangeTreeNode; """ + range_member + r""" } DXGKRNL_GPUVA_RANGE, *PDXGKRNL_GPUVA_RANGE;
static BOOLEAN DxgkGpuVaCoreRangesOverlap(ULONGLONG a, ULONGLONG x, ULONGLONG b, ULONGLONG y) { return x && y && a < b + y && b < a + x; }
typedef struct { LIST_ENTRY GpuVaRangeList; RTL_RB_TREE GpuVaRangeTree; """ + process_members + r""" ULONG GpuVaRangeCount; } DXGKRNL_PROCESS, *PDXGKRNL_PROCESS;
"""

tests = r"""
static DXGKRNL_PROCESS Process;
#define BASE 0x200000000ULL
#define PAGES 8192
#define SPACE_END (BASE + PAGES * GPUVA_PAGE_SIZE)
static int Owner[PAGES];
static PDXGKRNL_GPUVA_RANGE Ranges[PAGES];
static int RangeSlots;
static long Found, NotFound, Frees, Exchanges;

static unsigned long long Seed = 88172645463325252ULL;
static unsigned Random(unsigned n) { Seed ^= Seed << 13; Seed ^= Seed >> 7; Seed ^= Seed << 17; return (unsigned)(Seed % n); }

static void Start(void)
{
    memset(&Process, 0, sizeof(Process));
    """ + initialize + r"""
    memset(Owner, 0, sizeof(Owner));
    RangeSlots = 0;
}

static PDXGKRNL_GPUVA_RANGE NewRange(ULONGLONG Address, ULONGLONG Size)
{
    PDXGKRNL_GPUVA_RANGE r = calloc(1, sizeof(*r));

    r->GpuVirtualAddress = Address;
    r->SizeInBytes = Size;
    return r;
}

static void Mark(PDXGKRNL_GPUVA_RANGE r, int Value)
{
    for (ULONGLONG a = r->GpuVirtualAddress; a < r->GpuVirtualAddress + r->SizeInBytes; a += GPUVA_PAGE_SIZE) Owner[(a - BASE) / GPUVA_PAGE_SIZE] = Value;
}

static void Add(ULONGLONG Address, ULONGLONG Size)
{
    PDXGKRNL_GPUVA_RANGE r = NewRange(Address, Size);

    GpuVaInsertRange(&Process, r);
    Mark(r, 1);
    Ranges[RangeSlots++] = r;
}

static void Drop(int Slot)
{
    PDXGKRNL_GPUVA_RANGE r = Ranges[Slot];

    Mark(r, 0);
    GpuVaRemoveRange(&Process, r);
    free(r);
    Ranges[Slot] = Ranges[--RangeSlots];
}

/* Every aligned address from Lowest on, tried against a plain page map. */
static ULONGLONG Expected(ULONGLONG Lowest, ULONGLONG Highest, ULONGLONG Size, ULONGLONG Alignment)
{
    static int Taken[PAGES + 1];
    ULONGLONG a;

    for (int i = 0; i < PAGES; i++) Taken[i + 1] = Taken[i] + Owner[i];
    for (a = (Lowest + Alignment - 1) & ~(Alignment - 1); a < Highest && Size <= Highest - a; a += Alignment)
    {
        ULONGLONG First = (a - BASE) / GPUVA_PAGE_SIZE;

        if (Taken[First + Size / GPUVA_PAGE_SIZE] == Taken[First]) return a;
    }
    return 0;
}

/* Replaces the ranges of one span by others that leave part of it free, as a partial free does. */
static void Exchange(void)
{
    LIST_ENTRY New, Old;
    PDXGKRNL_GPUVA_RANGE r;
    ULONGLONG First, End, a;
    int Slot;

    if (RangeSlots == 0) return;
    Slot = Random(RangeSlots);
    r = Ranges[Slot];
    First = r->GpuVirtualAddress;
    End = First + r->SizeInBytes;
    Mark(r, 0);
    Ranges[Slot] = Ranges[--RangeSlots];
    InitializeListHead(&New);
    for (a = First; a < End;)
    {
        ULONGLONG Size = (1 + Random(40)) * GPUVA_PAGE_SIZE;

        Size = min(Size, End - a);
        if (Random(3))
        {
            PDXGKRNL_GPUVA_RANGE Part = NewRange(a, Size);

            InsertTailList(&New, &Part->RangeListEntry);
            Mark(Part, 1);
            Ranges[RangeSlots++] = Part;
        }
        a += Size;
    }
    GpuVaExchangeSpan(&Process, First, End, &New, &Old);
    CHECK(Old.Flink == &r->RangeListEntry && r->RangeListEntry.Flink == &Old, "the old range was not returned");
    free(r);
    Exchanges++;
}

static void TestResults(void)
{
    static const ULONGLONG Floors[] = { BASE, BASE, BASE, BASE + 0x400000, BASE + 0x801000, BASE + 0x900000, BASE + 0xa03000, BASE + 0xb00000 };

    Start();
    for (Step = 1; Step <= 200000 && Failures <= 25; Step++)
    {
        int Fill = (Step / 5000) % 2;

        if (RangeSlots < PAGES / 2 && Random(10) < (Fill ? 7U : 4U))
        {
            ULONGLONG Size = (Random(4) ? 1 + Random(32) : 1 + Random(600)) * GPUVA_PAGE_SIZE;
            ULONGLONG Lowest = Floors[Random(8)];
            ULONGLONG Highest = Random(4) ? SPACE_END : BASE + (1 + Random(PAGES)) * GPUVA_PAGE_SIZE;
            ULONGLONG Alignment = Random(6) ? GPUVA_RESERVATION_ALIGNMENT : GPUVA_PAGE_SIZE << Random(8);
            ULONGLONG Want = Expected(Lowest, Highest, Size, Alignment);
            ULONGLONG Got = GpuVaFindFreeRegion(&Process, Lowest, Highest, Size, Alignment);

            CHECK(Got == Want, "0x%llx bytes in 0x%llx-0x%llx by 0x%llx: 0x%llx, expected 0x%llx", Size, Lowest, Highest, Alignment, Got, Want);
            if (Got != Want) return;
            if (Got != 0) { Found++; if (Random(8)) Add(Got, Size); }
            else NotFound++;
        }
        else if (RangeSlots != 0 && Random(4)) { Drop(Random(RangeSlots)); Frees++; }
        else Exchange();
    }
    printf("found %ld not found %ld frees %ld exchanges %ld\n", Found, NotFound, Frees, Exchanges);
    CHECK(Found > 1000 && NotFound > 1000 && Frees > 1000 && Exchanges > 1000, "an operation hardly ran");
    while (RangeSlots != 0) Drop(RangeSlots - 1);
    CHECK(IsListEmpty(&Process.GpuVaRangeList) && Process.GpuVaRangeCount == 0, "ranges left");
}

/* A game streams: blocks of a few sizes are released and reserved among thousands of others. */
#define OTHERS 4000
#define TURNS 2000
static void TestCost(void)
{
    ULONGLONG End = BASE + (ULONGLONG)OTHERS * 16 * GPUVA_RESERVATION_ALIGNMENT;
    static PDXGKRNL_GPUVA_RANGE Streamed[OTHERS];
    long Total = 0, Worst = 0;

    Start();
    for (int i = 0; i < OTHERS; i++)
    {
        ULONGLONG Size = (ULONGLONG)(1 + i % 8) * GPUVA_RESERVATION_ALIGNMENT;
        ULONGLONG Address = GpuVaFindFreeRegion(&Process, BASE, End, Size, GPUVA_RESERVATION_ALIGNMENT);

        Streamed[i] = NewRange(Address, Size);
        GpuVaInsertRange(&Process, Streamed[i]);
    }
    for (int i = 0; i < TURNS; i++)
    {
        int k = OTHERS / 2 + Random(OTHERS / 2);
        ULONGLONG Address = Streamed[k]->GpuVirtualAddress, Got;

        GpuVaRemoveRange(&Process, Streamed[k]);
        Steps = 0;
        Got = GpuVaFindFreeRegion(&Process, BASE, End, Streamed[k]->SizeInBytes, GPUVA_RESERVATION_ALIGNMENT);
        Total += Steps;
        Worst = max(Worst, Steps);
        CHECK(Got == Address, "turn %d: 0x%llx, expected the released 0x%llx", i, Got, Address);
        GpuVaInsertRange(&Process, Streamed[k]);
    }
    printf("%ld entries looked at per search among %d ranges, %ld at most\n", Total / TURNS, OTHERS, Worst);
    CHECK(Worst <= 200, "a search among %d ranges looked at %ld entries", OTHERS, Worst);
    for (int i = 0; i < OTHERS; i++) { GpuVaRemoveRange(&Process, Streamed[i]); free(Streamed[i]); }
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    TestResults();
    Step = 0;
    TestCost();
    printf("%s: %d failures\n", Failures ? "FAILED" : "PASSED", Failures);
    return Failures != 0;
}
"""
text = fixture + rbtree + functions + tests
with tempfile.TemporaryDirectory() as work:
    path = pathlib.Path(work, 'gpuva_search.c')
    path.write_text(text)
    binary = os.path.join(work, 'gpuva_search')
    subprocess.run([args.cc, '-std=gnu11', '-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined',
                    '-Wall', '-Wno-unused-function', '-Wno-unknown-pragmas', str(path), '-o', binary], check=True)
    result = subprocess.run([binary])
sys.exit(result.returncode)
