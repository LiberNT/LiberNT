/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test for heaps created with HEAP_CREATE_ENABLE_EXECUTE
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CODE_SIZE 8
#define GROW_BLOCKS 64
#define GROW_BLOCK_SIZE 0x8000
#define LARGE_BLOCK_SIZE 0x200000

typedef ULONG (NTAPI *PCODE_ROUTINE)(VOID);

static
VOID
WriteCode(PVOID Address, USHORT Value)
{
#if defined(_M_IX86) || defined(_M_AMD64)
    PUCHAR Code = Address;

    Code[0] = 0xB8;
    Code[1] = LOBYTE(Value);
    Code[2] = HIBYTE(Value);
    Code[3] = 0;
    Code[4] = 0;
    Code[5] = 0xC3;
#elif defined(_M_ARM64)
    PULONG Code = Address;

    Code[0] = 0x52800000 | ((ULONG)Value << 5);
    Code[1] = 0xD65F03C0;
#endif
}

static
ULONG
RunCode(PVOID Address)
{
    NtFlushInstructionCache(NtCurrentProcess(), Address, CODE_SIZE);
    return ((PCODE_ROUTINE)Address)();
}

static
VOID
TestCodeBlock(PCSTR Name, PVOID Block, SIZE_T Size)
{
    MEMORY_BASIC_INFORMATION Information;
    PUCHAR Last = (PUCHAR)Block + ((Size - CODE_SIZE) & ~(SIZE_T)7);
    NTSTATUS Status;
    ULONG Result;

    Status = NtQueryVirtualMemory(NtCurrentProcess(), Block, MemoryBasicInformation, &Information, sizeof(Information), NULL);
    ok(Status == STATUS_SUCCESS, "%s: NtQueryVirtualMemory returned 0x%08lx\n", Name, Status);
    ok(Information.Protect == PAGE_EXECUTE_READWRITE, "%s: protection 0x%lx\n", Name, Information.Protect);

    WriteCode(Block, 0x1234);
    Result = RunCode(Block);
    ok(Result == 0x1234, "%s: first code returned 0x%lx\n", Name, Result);

    WriteCode(Block, 0x4321);
    Result = RunCode(Block);
    ok(Result == 0x4321, "%s: rewritten code returned 0x%lx\n", Name, Result);

    WriteCode(Last, 0x2468);
    Result = RunCode(Last);
    ok(Result == 0x2468, "%s: code at the end returned 0x%lx\n", Name, Result);
}

static
VOID
TestExecutableHeap(PCSTR Name, SIZE_T ReserveSize, ULONG Flags)
{
    PVOID Blocks[GROW_BLOCKS];
    PVOID Heap, Block;
    ULONG Index, Allocated = 0, Correct = 0;
    BOOLEAN Freed;

    Heap = RtlCreateHeap(HEAP_CREATE_ENABLE_EXECUTE | Flags, NULL, ReserveSize, 0, NULL, NULL);
    ok(Heap != NULL, "%s: RtlCreateHeap failed\n", Name);
    if (!Heap)
        return;

    Block = RtlAllocateHeap(Heap, 0, 64);
    ok(Block != NULL, "%s: small allocation failed\n", Name);
    if (Block)
    {
        TestCodeBlock(Name, Block, 64);
        Freed = RtlFreeHeap(Heap, 0, Block);
        ok(Freed, "%s: small free failed\n", Name);
    }

    for (Index = 0; Index < GROW_BLOCKS; ++Index)
    {
        Blocks[Index] = RtlAllocateHeap(Heap, 0, GROW_BLOCK_SIZE);
        if (!Blocks[Index])
            continue;
        ++Allocated;
        WriteCode(Blocks[Index], (USHORT)(Index + 1));
        if (RunCode(Blocks[Index]) == Index + 1)
            ++Correct;
    }
    ok(Allocated == GROW_BLOCKS, "%s: %lu blocks allocated\n", Name, Allocated);
    ok(Correct == Allocated, "%s: %lu of %lu blocks ran their code\n", Name, Correct, Allocated);

    for (Index = 0; Index < GROW_BLOCKS; ++Index)
    {
        if (Blocks[Index])
            RtlFreeHeap(Heap, 0, Blocks[Index]);
    }

    for (Index = 0, Correct = 0, Allocated = 0; Index < GROW_BLOCKS; ++Index)
    {
        Blocks[Index] = RtlAllocateHeap(Heap, 0, GROW_BLOCK_SIZE);
        if (!Blocks[Index])
            continue;
        ++Allocated;
        WriteCode(Blocks[Index], (USHORT)(Index + 0x100));
        if (RunCode(Blocks[Index]) == Index + 0x100)
            ++Correct;
    }
    ok(Allocated == GROW_BLOCKS, "%s: %lu blocks allocated again\n", Name, Allocated);
    ok(Correct == Allocated, "%s: %lu of %lu reused blocks ran their code\n", Name, Correct, Allocated);

    if (Flags & HEAP_GROWABLE)
    {
        Block = RtlAllocateHeap(Heap, 0, LARGE_BLOCK_SIZE);
        ok(Block != NULL, "%s: large allocation failed\n", Name);
        if (Block)
        {
            TestCodeBlock("large block", Block, LARGE_BLOCK_SIZE);
            Freed = RtlFreeHeap(Heap, 0, Block);
            ok(Freed, "%s: large free failed\n", Name);
        }
    }

    Heap = RtlDestroyHeap(Heap);
    ok(Heap == NULL, "%s: RtlDestroyHeap failed\n", Name);
}

START_TEST(RtlExecutableHeap)
{
    TestExecutableHeap("growable heap", 0, HEAP_GROWABLE);
    TestExecutableHeap("fixed heap", 0x400000, 0);
    TestExecutableHeap("recreated heap", 0, HEAP_GROWABLE);
}
