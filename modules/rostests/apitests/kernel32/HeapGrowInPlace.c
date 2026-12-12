/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test in-place heap growth and low fragmentation heap activation
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static
PCHAR
UncommittedAfter(
    _In_ HANDLE Heap,
    _In_ PVOID Block,
    _Out_ PBOOL Adjacent)
{
    PROCESS_HEAP_ENTRY Entry;
    PCHAR Next = NULL;

    *Adjacent = FALSE;
    Entry.lpData = NULL;
    while (HeapWalk(Heap, &Entry))
    {
        if ((Entry.wFlags & PROCESS_HEAP_REGION) || (PCHAR)Entry.lpData <= (PCHAR)Block)
            continue;
        if (!Next)
            *Adjacent = (Entry.wFlags & PROCESS_HEAP_UNCOMMITTED_RANGE) != 0;
        if (Entry.wFlags & PROCESS_HEAP_UNCOMMITTED_RANGE)
            return (PCHAR)Entry.lpData;
        Next = (PCHAR)Entry.lpData;
    }
    return NULL;
}

static
VOID
TestGrowthStopsAtCommittedEnd(VOID)
{
    static const SIZE_T Beyond[] = { 0x10, 0x1000, 0x8000 };
    HANDLE Heap = HeapCreate(0, 0, 0);
    PCHAR Block, CommitEnd;
    BOOL Adjacent = FALSE;
    ULONG Index;

    ok(Heap != NULL, "HeapCreate failed: %lu\n", GetLastError());
    if (!Heap)
        return;
    Block = HeapAlloc(Heap, 0, 0x100);
    ok(Block != NULL, "HeapAlloc failed\n");
    CommitEnd = Block ? UncommittedAfter(Heap, Block, &Adjacent) : NULL;
    ok(CommitEnd != NULL, "no reserved range follows the first block\n");
    ok(!Adjacent, "the first block ends the committed range\n");
    if (!CommitEnd)
    {
        HeapDestroy(Heap);
        return;
    }

    ok(HeapReAlloc(Heap, HEAP_REALLOC_IN_PLACE_ONLY, Block, CommitEnd - Block - 0x100) == Block,
       "growing within the committed pages failed\n");
    for (Index = 0; Index < ARRAYSIZE(Beyond); Index++)
    {
        ok(HeapReAlloc(Heap, HEAP_REALLOC_IN_PLACE_ONLY, Block, CommitEnd - Block + Beyond[Index]) == NULL,
           "growing %#Ix past the committed pages succeeded\n", (size_t)Beyond[Index]);
        ok(UncommittedAfter(Heap, Block, &Adjacent) == CommitEnd, "growing %#Ix moved the committed end\n",
           (size_t)Beyond[Index]);
    }
    HeapDestroy(Heap);
}

static
VOID
TestLastCommittedBlockDoesNotGrow(VOID)
{
    SIZE_T Size;
    BOOL Found = FALSE;

    for (Size = 0x100; Size <= 0x4000 && !Found; Size += 0x10)
    {
        HANDLE Heap = HeapCreate(0, 0, 0);
        PCHAR Block;
        BOOL Adjacent;

        ok(Heap != NULL, "HeapCreate failed: %lu\n", GetLastError());
        if (!Heap)
            return;
        Block = HeapAlloc(Heap, 0, Size);
        if (Block && UncommittedAfter(Heap, Block, &Adjacent) && Adjacent)
        {
            Found = TRUE;
            ok(HeapReAlloc(Heap, HEAP_REALLOC_IN_PLACE_ONLY, Block, Size + 0x1000) == NULL,
               "a %#Ix block that ends the committed range grew in place\n", (size_t)Size);
        }
        HeapDestroy(Heap);
    }
    ok(Found, "no block size ends the committed range of a fresh heap\n");
}

static
ULONG
FirstLowFragmentationBlock(
    _In_ HANDLE Heap,
    _In_ SIZE_T Size)
{
    PCHAR Blocks[32];
    ULONG Count;

    for (Count = 0; Count < ARRAYSIZE(Blocks); Count++)
    {
        Blocks[Count] = HeapAlloc(Heap, 0, Size);
        ok(Blocks[Count] != NULL, "HeapAlloc(%Iu) failed\n", (size_t)Size);
        if (Count >= 2 && Blocks[Count] - Blocks[Count - 1] != Blocks[1] - Blocks[0])
            return Count;
    }
    return 0;
}

static
VOID
TestLowFragmentationActivation(VOID)
{
    static const SIZE_T Sizes[] = { 0x10, 0x100 };
    ULONG Index, First;

    for (Index = 0; Index < ARRAYSIZE(Sizes); Index++)
    {
        HANDLE Heap = HeapCreate(0, 0, 0);

        ok(Heap != NULL, "HeapCreate failed: %lu\n", GetLastError());
        if (!Heap)
            continue;
        First = FirstLowFragmentationBlock(Heap, Sizes[Index]);
        ok(First == 17, "size %Iu: the first block not next to the one before is number %lu, expected 17\n",
           (size_t)Sizes[Index], First);
        HeapDestroy(Heap);
    }
}

static
VOID
TestTinyFreeChargesItsBlock(VOID)
{
    HANDLE Heap;
    ULONG Cycle, First;

    /* A 4-byte request counts in the smallest size class, its 32-byte block is released from the next one */
    if (sizeof(PVOID) != sizeof(ULONG64))
    {
        skip("With 8-byte heap granularity a 4-byte request and its block share one size class\n");
        return;
    }
    Heap = HeapCreate(0, 0, 0);
    ok(Heap != NULL, "HeapCreate failed: %lu\n", GetLastError());
    if (!Heap)
        return;
    for (Cycle = 0; Cycle < 10; Cycle++)
        HeapFree(Heap, 0, HeapAlloc(Heap, 0, 4));
    First = FirstLowFragmentationBlock(Heap, 4);
    ok(First == 7, "after 10 cycles of 4 bytes the first block from the low fragmentation heap is number %lu, expected 7\n", First);
    HeapDestroy(Heap);

    Heap = HeapCreate(0, 0, 0);
    ok(Heap != NULL, "HeapCreate failed: %lu\n", GetLastError());
    if (!Heap)
        return;
    for (Cycle = 0; Cycle < 5; Cycle++)
        ok(HeapAlloc(Heap, 0, 12) != NULL, "HeapAlloc(12) failed\n");
    for (Cycle = 0; Cycle < 3; Cycle++)
        HeapFree(Heap, 0, HeapAlloc(Heap, 0, 4));
    First = FirstLowFragmentationBlock(Heap, 12);
    ok(First == 15, "after 3 cycles of 4 bytes the first 12-byte block from the low fragmentation heap is number %lu, expected 15\n", First);
    HeapDestroy(Heap);
}

START_TEST(HeapGrowInPlace)
{
    TestGrowthStopsAtCommittedEnd();
    TestLastCommittedBlockDoesNotGrow();
    TestLowFragmentationActivation();
    TestTinyFreeChargesItsBlock();
}
