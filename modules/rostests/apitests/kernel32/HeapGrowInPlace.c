/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test in-place heap growth and low fragmentation heap activation
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static
VOID
TestDefaultHeapBlocks(VOID)
{
    static const struct
    {
        SIZE_T Size;
        SIZE_T Largest;
        BOOLEAN Shrinks;
    } Blocks[] =
    {
        { 0x18, 0x20, FALSE },
        { 0x40, 0x40, FALSE },
        { 0x3E8, 0x3F0, FALSE },
        { 0x4000, 0x4000, FALSE },
        { 0x9C40, 0x9C40, FALSE },
        { 0x20000, 0x20000, FALSE },
        { 0x20001, 0x21000, TRUE },
        { 0x493E0, 0x4A000, TRUE },
        { 0x7F000, 0x7F000, TRUE },
        { 0x927C0, 0xA0000, TRUE },
        { 0x200000, 0x200000, TRUE },
    };
    PVOID Block, Next;
    HANDLE Heap;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Blocks); Index++)
    {
        Heap = HeapCreate(0, 0, 0);
        ok(Heap != NULL, "HeapCreate failed: %lu\n", GetLastError());
        Block = HeapAlloc(Heap, 0, Blocks[Index].Size);
        ok(Block != NULL, "Size %Ix: HeapAlloc failed\n", (size_t)Blocks[Index].Size);
        Next = HeapAlloc(Heap, 0, Blocks[Index].Size);
        ok(Next != NULL, "Size %Ix: the second HeapAlloc failed\n", (size_t)Blocks[Index].Size);

        SetLastError(0xDEADBEEF);
        ok(HeapReAlloc(Heap, HEAP_REALLOC_IN_PLACE_ONLY, Block, Blocks[Index].Largest + 1) == NULL,
           "Size %Ix: grew past %Ix bytes\n", (size_t)Blocks[Index].Size, (size_t)Blocks[Index].Largest);
        ok(GetLastError() == ERROR_NOT_ENOUGH_MEMORY, "Size %Ix: error %lu\n", (size_t)Blocks[Index].Size, GetLastError());
        ok(HeapSize(Heap, 0, Block) == Blocks[Index].Size, "Size %Ix: size %Ix after a refused growth\n",
           (size_t)Blocks[Index].Size, (size_t)HeapSize(Heap, 0, Block));

        Next = HeapReAlloc(Heap, HEAP_REALLOC_IN_PLACE_ONLY, Block, Blocks[Index].Size / 2);
        ok(Next == (Blocks[Index].Shrinks ? Block : NULL), "Size %Ix: shrinking in place returned %p for %p\n",
           (size_t)Blocks[Index].Size, Next, Block);
        if (Blocks[Index].Shrinks)
        {
            ok(HeapReAlloc(Heap, HEAP_REALLOC_IN_PLACE_ONLY, Block, Blocks[Index].Size) == NULL,
               "Size %Ix: grew back in place\n", (size_t)Blocks[Index].Size);
        }
        else
        {
            Next = HeapReAlloc(Heap, 0, Block, Blocks[Index].Size / 2);
            ok(Next != NULL && Next != Block, "Size %Ix: shrinking returned %p for %p\n", (size_t)Blocks[Index].Size,
               Next, Block);
        }
        HeapDestroy(Heap);
    }
}

static
VOID
TestFixedHeapBlocks(VOID)
{
    static const SIZE_T Sizes[] = { 0x100, 0x20000, 0x40000, 0x90000 };
    HANDLE Heap;
    PVOID Block;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Sizes); Index++)
    {
        Heap = HeapCreate(0, 0, 0x1000000);
        ok(Heap != NULL, "HeapCreate failed: %lu\n", GetLastError());
        Block = HeapAlloc(Heap, 0, Sizes[Index]);
        ok(Block != NULL, "Size %Ix: HeapAlloc failed\n", (size_t)Sizes[Index]);
        ok(HeapReAlloc(Heap, HEAP_REALLOC_IN_PLACE_ONLY, Block, Sizes[Index] / 4) == Block,
           "Size %Ix: did not shrink in place\n", (size_t)Sizes[Index]);
        ok(HeapReAlloc(Heap, HEAP_REALLOC_IN_PLACE_ONLY, Block, Sizes[Index] / 2) == Block,
           "Size %Ix: did not grow to half the size in place\n", (size_t)Sizes[Index]);
        ok(HeapReAlloc(Heap, HEAP_REALLOC_IN_PLACE_ONLY, Block, Sizes[Index]) == Block,
           "Size %Ix: did not grow back in place\n", (size_t)Sizes[Index]);
        ok(HeapReAlloc(Heap, HEAP_REALLOC_IN_PLACE_ONLY, Block, Sizes[Index] + 0x10000) == NULL,
           "Size %Ix: grew past the committed pages\n", (size_t)Sizes[Index]);
        ok(HeapValidate(Heap, 0, NULL), "Size %Ix: the heap is damaged\n", (size_t)Sizes[Index]);
        HeapDestroy(Heap);
    }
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
        ok(First == 16, "size %Iu: the first block not next to the one before is number %lu, expected 16\n",
           (size_t)Sizes[Index], First);
        HeapDestroy(Heap);
    }
}

static
VOID
TestFreedBlocksDoNotCount(VOID)
{
    HANDLE Heap;
    ULONG Cycle, First;

    Heap = HeapCreate(0, 0, 0);
    ok(Heap != NULL, "HeapCreate failed: %lu\n", GetLastError());
    if (!Heap)
        return;
    for (Cycle = 0; Cycle < 10; Cycle++)
        HeapFree(Heap, 0, HeapAlloc(Heap, 0, 4));
    First = FirstLowFragmentationBlock(Heap, 4);
    ok(First == 16, "after 10 cycles of 4 bytes the first block from the low fragmentation heap is number %lu, expected 16\n", First);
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
    ok(First == 11, "after 3 cycles of 4 bytes the first 12-byte block from the low fragmentation heap is number %lu, expected 11\n", First);
    HeapDestroy(Heap);
}

START_TEST(HeapGrowInPlace)
{
    TestDefaultHeapBlocks();
    TestFixedHeapBlocks();
    TestLowFragmentationActivation();
    TestFreedBlocksDoNotCount();
}
