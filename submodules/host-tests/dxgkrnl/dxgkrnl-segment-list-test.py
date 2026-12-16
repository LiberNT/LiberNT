#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Placing an allocation keeps its segment list in offset order and does not walk the list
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
source = (root / 'drivers/directx/dxgkrnl/vidmm.c').read_text()
header = (root / 'drivers/directx/dxgkrnl/vidmm.h').read_text()
rbtree = (root / 'sdk/lib/rtl/rbtree.c').read_text()
rbtree = rbtree[rbtree.index('static\nPRTL_BALANCED_NODE'):]


def extract(name):
    match = re.search(r'(?ms)^static VOID\n%s\(.*?^\}\n' % name, source)
    return match.group(0) if match else None


insert = extract('DxgkpVidMmInsertSegmentEntryLocked')
if insert is None:
    print('FAIL DxgkpVidMmInsertSegmentEntryLocked not found in vidmm.c')
    sys.exit(1)
indexed = 'AllocationTree' in header
remove = extract('DxgkpVidMmRemoveSegmentEntryLocked') if indexed else r"""
static VOID DxgkpVidMmRemoveSegmentEntryLocked(PDXGKRNL_SEGMENT Segment, PDXGKVMM_ALLOCATION Allocation)
{ (void)Segment; RemoveEntryList(&Allocation->SegmentEntry); InitializeListHead(&Allocation->SegmentEntry); }
"""

fixture = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
typedef unsigned char UCHAR, BOOLEAN;
typedef unsigned int ULONG;
typedef unsigned long long ULONGLONG;
typedef uintptr_t ULONG_PTR;
typedef void VOID, *PVOID;
#define NTAPI
#define TRUE 1
#define FALSE 0
#define _In_
#define _In_opt_
#define _Inout_
#define _Out_
#define APC_LEVEL 1
#define KeGetCurrentIrql() APC_LEVEL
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
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
typedef struct _RTL_BALANCED_NODE {
    union { struct _RTL_BALANCED_NODE *Children[2]; struct { struct _RTL_BALANCED_NODE *Left, *Right; }; };
    union { UCHAR Red : 1; UCHAR Balance : 2; ULONG_PTR ParentValue; };
} RTL_BALANCED_NODE, *PRTL_BALANCED_NODE;
#define RTL_BALANCED_NODE_RESERVED_PARENT_MASK 3
typedef struct { PRTL_BALANCED_NODE Root, Min; } RTL_RB_TREE, *PRTL_RB_TREE;
typedef struct { LIST_ENTRY AllocationList; RTL_RB_TREE AllocationTree; } DXGKRNL_SEGMENT, *PDXGKRNL_SEGMENT;
typedef struct { ULONGLONG SegmentOffset; LIST_ENTRY SegmentEntry; RTL_BALANCED_NODE SegmentTreeNode; BOOLEAN Placed; } DXGKVMM_ALLOCATION, *PDXGKVMM_ALLOCATION;
"""

tests = r"""
#define ALLOCATIONS 4000
static DXGKRNL_SEGMENT Segment;
static DXGKVMM_ALLOCATION Allocations[ALLOCATIONS];
static unsigned long long Seed = 88172645463325252ULL;
static unsigned Random(unsigned n) { Seed ^= Seed << 13; Seed ^= Seed >> 7; Seed ^= Seed << 17; return (unsigned)(Seed % n); }

static void Place(PDXGKVMM_ALLOCATION a, ULONGLONG Offset)
{
    a->SegmentOffset = Offset;
    DxgkpVidMmInsertSegmentEntryLocked(&Segment, a);
    a->Placed = TRUE;
}

static void Release(PDXGKVMM_ALLOCATION a)
{
    DxgkpVidMmRemoveSegmentEntryLocked(&Segment, a);
    a->Placed = FALSE;
    CHECK(IsListEmpty(&a->SegmentEntry), "a released allocation is still linked");
}

static void CheckList(int Expected)
{
    ULONGLONG Last = 0;
    int Count = 0;

    for (PLIST_ENTRY e = Segment.AllocationList.Flink; e != &Segment.AllocationList; e = e->Flink, Count++)
    {
        PDXGKVMM_ALLOCATION a = CONTAINING_RECORD(e, DXGKVMM_ALLOCATION, SegmentEntry);

        CHECK(a->Placed, "a released allocation is on the list");
        CHECK(a->SegmentOffset >= Last, "offset 0x%llx follows 0x%llx", a->SegmentOffset, Last);
        CHECK(e->Flink->Blink == e, "broken list links");
        Last = a->SegmentOffset;
    }
    CHECK(Count == Expected, "%d allocations listed, %d placed", Count, Expected);
}

int main(void)
{
    int Placed = 0;
    long Worst = 0;

    setvbuf(stdout, NULL, _IONBF, 0);
    InitializeListHead(&Segment.AllocationList);
    for (int i = 0; i < ALLOCATIONS; i++) InitializeListHead(&Allocations[i].SegmentEntry);

    for (Step = 1; Step <= 20000 && Failures == 0; Step++)
    {
        PDXGKVMM_ALLOCATION a = &Allocations[Random(300)];

        if (!a->Placed) { Place(a, (ULONGLONG)Random(500) << 16); Placed++; }
        else if (Random(3) == 0) { Release(a); Place(a, (ULONGLONG)Random(500) << 16); }
        else { Release(a); Placed--; }
        CheckList(Placed);
    }
    for (int i = 0; i < 300; i++) if (Allocations[i].Placed) Release(&Allocations[i]);
    CheckList(0);

    Step = 0;
    for (int i = 0; i < ALLOCATIONS; i++) Place(&Allocations[i], (ULONGLONG)i << 16);
    for (int i = 0; i < 1000; i++)
    {
        int k = Random(ALLOCATIONS);
        ULONGLONG Offset = Allocations[k].SegmentOffset;

        Release(&Allocations[k]);
        Steps = 0;
        Place(&Allocations[k], Offset);
        if (Steps > Worst) Worst = Steps;
    }
    CheckList(ALLOCATIONS);
    printf("at most %ld of %d allocations looked at per placement\n", Worst, ALLOCATIONS);
    CHECK(Worst <= 32, "a placement among %d allocations looked at %ld of them", ALLOCATIONS, Worst);
    printf("%s: %d failures\n", Failures ? "FAILED" : "PASSED", Failures);
    return Failures != 0;
}
"""
text = fixture + rbtree + insert + remove + tests
with tempfile.TemporaryDirectory() as work:
    path = pathlib.Path(work, 'segment_list.c')
    path.write_text(text)
    binary = os.path.join(work, 'segment_list')
    subprocess.run([args.cc, '-std=gnu11', '-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined',
                    '-Wall', '-Wno-unused-function', '-Wno-unknown-pragmas', str(path), '-o', binary], check=True)
    result = subprocess.run([binary])
sys.exit(result.returncode)
