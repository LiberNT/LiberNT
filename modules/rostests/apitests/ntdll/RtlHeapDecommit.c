/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test when freed heap blocks are decommitted
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static VOID
GetHeapState(PVOID Heap, PSIZE_T Uncommitted, PSIZE_T Free)
{
    PROCESS_HEAP_ENTRY Entry;

    *Uncommitted = 0;
    *Free = 0;
    Entry.lpData = NULL;
    while (HeapWalk(Heap, &Entry))
    {
        if (Entry.wFlags & PROCESS_HEAP_UNCOMMITTED_RANGE)
            *Uncommitted += Entry.cbData;
        else if (!(Entry.wFlags & (PROCESS_HEAP_ENTRY_BUSY | PROCESS_HEAP_REGION)))
            *Free += Entry.cbData;
    }
}

static VOID
TestFirstDecommit(SIZE_T ReserveSize, SIZE_T BlockSize, BOOLEAN UseCommitted)
{
    const SIZE_T MinimumTotalFree = 0x10000 * 2 * sizeof(PVOID);
    PVOID Blocks[512];
    SIZE_T Uncommitted, Free, PreviousUncommitted, PreviousFree, Threshold;
    ULONG Count, Index;
    BOOLEAN Decommitted = FALSE;
    PVOID Heap;

    Heap = RtlCreateHeap(0, NULL, ReserveSize, 0, NULL, NULL);
    ok(Heap != NULL, "Could not create a %lu MB heap\n", (ULONG)(ReserveSize >> 20));
    if (!Heap)
        return;

    for (Count = 0; Count < RTL_NUMBER_OF(Blocks); ++Count)
    {
        Blocks[Count] = RtlAllocateHeap(Heap, 0, BlockSize);
        if (!Blocks[Count])
            break;
    }
    ok(Count > 16, "Only %lu blocks of %lu KB\n", Count, (ULONG)(BlockSize >> 10));

    GetHeapState(Heap, &PreviousUncommitted, &PreviousFree);
    for (Index = 0; Index < Count && !Decommitted; ++Index)
    {
        Threshold = MinimumTotalFree;
        if (UseCommitted)
            Threshold = (ReserveSize - PreviousUncommitted) / 16;

        RtlFreeHeap(Heap, 0, Blocks[Index]);
        GetHeapState(Heap, &Uncommitted, &Free);
        Decommitted = Uncommitted > PreviousUncommitted;
        ok(Decommitted == (PreviousFree + BlockSize >= Threshold),
           "%lu MB heap, %lu KB blocks, free %lu: %lu KB free against a %lu KB threshold, decommitted %lu KB\n",
           (ULONG)(ReserveSize >> 20), (ULONG)(BlockSize >> 10), Index, (ULONG)((PreviousFree + BlockSize) >> 10),
           (ULONG)(Threshold >> 10), (ULONG)((Uncommitted - PreviousUncommitted) >> 10));
        PreviousUncommitted = Uncommitted;
        PreviousFree = Free;
    }
    ok(Decommitted, "%lu MB heap, %lu KB blocks: nothing was decommitted\n",
       (ULONG)(ReserveSize >> 20), (ULONG)(BlockSize >> 10));

    for (; Index < Count; ++Index)
        RtlFreeHeap(Heap, 0, Blocks[Index]);
    ok(RtlDestroyHeap(Heap) == NULL, "Failed to destroy heap\n");
}

static VOID
TestMergedBlock(VOID)
{
    const SIZE_T LargestBlock = (0x10000 - 0x1000 / (2 * sizeof(PVOID))) * 2 * sizeof(PVOID);
    const SIZE_T Overhead = sizeof(PVOID) * 2;
    PVOID Guard, First, Second;
    SIZE_T Uncommitted, Free, PreviousUncommitted, Total;
    ULONG Case;
    PVOID Heap;

    for (Case = 0; Case < 2; ++Case)
    {
        Heap = RtlCreateHeap(0, NULL, 4 * 1024 * 1024, 0, NULL, NULL);
        ok(Heap != NULL, "Case %lu: no heap\n", Case);
        if (!Heap)
            return;
        Total = LargestBlock + Case * Overhead;
        Guard = RtlAllocateHeap(Heap, 0, 0x2000);
        First = RtlAllocateHeap(Heap, 0, LargestBlock / 2 - Overhead);
        Second = RtlAllocateHeap(Heap, 0, Total - LargestBlock / 2 - Overhead);
        ok(Guard && First && Second && RtlAllocateHeap(Heap, 0, 0x2000), "Case %lu: allocation failed\n", Case);
        RtlFreeHeap(Heap, 0, First);
        GetHeapState(Heap, &PreviousUncommitted, &Free);
        RtlFreeHeap(Heap, 0, Second);
        GetHeapState(Heap, &Uncommitted, &Free);
        ok((Uncommitted > PreviousUncommitted) == (Case == 1), "Case %lu: a range of 0x%Ix bytes, decommitted 0x%Ix\n",
           Case, (size_t)Total, (size_t)(Uncommitted - PreviousUncommitted));
        ok(RtlDestroyHeap(Heap) == NULL, "Failed to destroy heap\n");
    }
}

static VOID
TestSeparateBlocks(VOID)
{
    PVOID Blocks[128];
    SIZE_T Uncommitted, Free, PreviousUncommitted;
    ULONG Count, Index;
    PVOID Heap;

    Heap = RtlCreateHeap(0, NULL, 16 * 1024 * 1024, 0, NULL, NULL);
    ok(Heap != NULL, "No heap\n");
    if (!Heap)
        return;
    for (Count = 0; Count < RTL_NUMBER_OF(Blocks); ++Count)
    {
        Blocks[Count] = RtlAllocateHeap(Heap, 0, 128 * 1024);
        if (!Blocks[Count])
            break;
    }
    ok(Count > 64, "Only %lu blocks\n", Count);
    GetHeapState(Heap, &PreviousUncommitted, &Free);
    for (Index = 1; Index < Count; Index += 2)
        RtlFreeHeap(Heap, 0, Blocks[Index]);
    GetHeapState(Heap, &Uncommitted, &Free);
    ok(Free >= 32 * 128 * 1024, "Only 0x%Ix bytes are free\n", (size_t)Free);
    ok(Uncommitted == PreviousUncommitted, "Separate blocks: decommitted 0x%Ix bytes\n",
       (size_t)(Uncommitted - PreviousUncommitted));
    ok(RtlDestroyHeap(Heap) == NULL, "Failed to destroy heap\n");
}

#ifdef _WIN64
static VOID
TestNearlyFullHeap(VOID)
{
    static const struct
    {
        SIZE_T Reserve;
        SIZE_T Size;
        ULONG Count;
    } Heaps[] =
    {
        { 0x100000, 0x5000, 50 },
        { 0x100000, 0x10000, 14 },
        { 0x100000, 0x18000, 10 },
        { 0x200000, 0x18000, 20 },
        { 0x400000, 0x23450, 28 },
        { 0x400000, 0x40000, 15 },
    };
    ULONG Index, Count;
    PVOID Heap;

    for (Index = 0; Index < RTL_NUMBER_OF(Heaps); ++Index)
    {
        Heap = RtlCreateHeap(0, NULL, Heaps[Index].Reserve, 0, NULL, NULL);
        ok(Heap != NULL, "Heap %lu: not created\n", Index);
        if (!Heap)
            continue;
        for (Count = 0; RtlAllocateHeap(Heap, 0, Heaps[Index].Size); ++Count);
        ok(Count == Heaps[Index].Count, "Heap %lu: holds %lu blocks, expected %lu\n", Index, Count, Heaps[Index].Count);
        ok(RtlDestroyHeap(Heap) == NULL, "Failed to destroy heap\n");
    }
}
#endif

START_TEST(RtlHeapDecommit)
{
#ifdef _WIN64
    TestNearlyFullHeap();
#endif
    TestFirstDecommit(4 * 1024 * 1024, 32 * 1024, FALSE);
    TestFirstDecommit(4 * 1024 * 1024, 64 * 1024, FALSE);
    TestFirstDecommit(64 * 1024 * 1024, 256 * 1024, TRUE);
    TestMergedBlock();
    TestSeparateBlocks();
}
