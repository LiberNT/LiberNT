/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test heaps created in kernel mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#define BLOCK_COUNT 64
#define POOL_HEAP_SIZE 0x4000

static
BOOLEAN
IsFilled(
    _In_reads_bytes_(Size) const UCHAR *Block,
    _In_ SIZE_T Size,
    _In_ UCHAR Value)
{
    SIZE_T Index;

    for (Index = 0; Index < Size; Index++)
    {
        if (Block[Index] != Value)
            return FALSE;
    }
    return TRUE;
}

static
VOID
TestBlocks(
    _In_ PVOID Heap,
    _In_ SIZE_T Step)
{
    PUCHAR Blocks[BLOCK_COUNT];
    ULONG Index, Wrong = 0, Missing = 0, Unfreed = 0;
    PUCHAR Zeroed;

    for (Index = 0; Index < BLOCK_COUNT; Index++)
    {
        Blocks[Index] = RtlAllocateHeap(Heap, 0, (Index + 1) * Step);
        if (Blocks[Index] == NULL)
        {
            Missing++;
            continue;
        }
        RtlFillMemory(Blocks[Index], (Index + 1) * Step, (UCHAR)(Index + 1));
    }
    ok_eq_ulong(Missing, 0UL);

    for (Index = 0; Index < BLOCK_COUNT; Index += 2)
    {
        if (Blocks[Index] && !RtlFreeHeap(Heap, 0, Blocks[Index]))
            Unfreed++;
        Blocks[Index] = NULL;
    }
    ok_eq_ulong(Unfreed, 0UL);

    Zeroed = RtlAllocateHeap(Heap, HEAP_ZERO_MEMORY, 2 * Step);
    ok(Zeroed != NULL, "No zeroed block\n");
    if (Zeroed)
    {
        ok_bool_true(IsFilled(Zeroed, 2 * Step, 0), "Zeroed block is");
        ok_bool_true(RtlFreeHeap(Heap, 0, Zeroed), "Freeing the zeroed block returned");
    }

    for (Index = 1; Index < BLOCK_COUNT; Index += 2)
    {
        if (Blocks[Index] == NULL)
            continue;
        if (!IsFilled(Blocks[Index], (Index + 1) * Step, (UCHAR)(Index + 1)))
            Wrong++;
        if (!RtlFreeHeap(Heap, 0, Blocks[Index]))
            Unfreed++;
    }
    ok_eq_ulong(Wrong, 0UL);
    ok_eq_ulong(Unfreed, 0UL);
}

START_TEST(RtlHeapKM)
{
    PVOID Heap, Memory, Block;

    Heap = RtlCreateHeap(HEAP_GROWABLE, NULL, 0, 0, NULL, NULL);
    ok(Heap != NULL, "No growable heap\n");
    if (Heap)
    {
        TestBlocks(Heap, 8);
        TestBlocks(Heap, 0x230);

        Block = RtlAllocateHeap(Heap, 0, 0x180000);
        ok(Block != NULL, "No large block\n");
        if (Block)
        {
            RtlFillMemory(Block, 0x180000, 0x5A);
            ok_bool_true(RtlFreeHeap(Heap, 0, Block), "Freeing the large block returned");
        }
        ok_eq_pointer(RtlDestroyHeap(Heap), NULL);
    }

    Memory = ExAllocatePoolWithTag(PagedPool, POOL_HEAP_SIZE, 'pHmK');
    ok(Memory != NULL, "No pool memory\n");
    if (skip(Memory != NULL, "No pool memory\n"))
        return;

    RtlFillMemory(Memory, POOL_HEAP_SIZE, 0xCC);
    Heap = RtlCreateHeap(0, Memory, POOL_HEAP_SIZE, POOL_HEAP_SIZE, NULL, NULL);
    ok_eq_pointer(Heap, NULL);
    ok_bool_true(IsFilled(Memory, POOL_HEAP_SIZE, 0xCC), "Pool memory is unchanged");
    ExFreePoolWithTag(Memory, 'pHmK');
}
