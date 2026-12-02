/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test which heap the allocation functions of msvcrt.dll use
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>

/* msvcrt.dll of Windows 11 allocates from the process heap on ARM64 and from a heap of its own on x64 */
#ifdef _M_ARM64
#define CRT_USES_PROCESS_HEAP TRUE
#else
#define CRT_USES_PROCESS_HEAP FALSE
#endif

static HANDLE
HeapOfBlock(void *Block)
{
    HANDLE Heaps[256];
    DWORD Count = GetProcessHeaps(RTL_NUMBER_OF(Heaps), Heaps), i;

    for (i = 0; i < Count && i < RTL_NUMBER_OF(Heaps); i++)
    {
        if (HeapValidate(Heaps[i], 0, Block))
            return Heaps[i];
    }
    return NULL;
}

static void
CheckBlock(const char *What, void *Block, SIZE_T Size)
{
    HANDLE Heap;

    ok(Block != NULL, "%s failed\n", What);
    if (!Block)
        return;
    Heap = HeapOfBlock(Block);
    ok(Heap != NULL, "%s block belongs to no heap of the process\n", What);
    ok((Heap == GetProcessHeap()) == CRT_USES_PROCESS_HEAP, "%s block is %sa block of the process heap\n", What,
       (Heap == GetProcessHeap()) ? "" : "not ");
    if (Heap)
        ok(HeapSize(Heap, 0, Block) == Size, "%s block has size %Iu in its heap, expected %Iu\n", What,
           HeapSize(Heap, 0, Block), Size);
    ok(_msize(Block) == Size, "%s block has _msize %Iu, expected %Iu\n", What, _msize(Block), Size);
}

START_TEST(ProcessHeap)
{
    void *Block, *Grown, *FromHeap;
    char *Copy;

    Block = malloc(24);
    CheckBlock("malloc", Block, 24);
    Grown = realloc(Block, 4000);
    CheckBlock("realloc", Grown, 4000);
    free(Grown);

    Block = calloc(3, 50);
    CheckBlock("calloc", Block, 150);
    free(Block);

    Copy = _strdup("process heap");
    CheckBlock("_strdup", Copy, sizeof("process heap"));
    free(Copy);

    if (!CRT_USES_PROCESS_HEAP)
        return;

    FromHeap = HeapAlloc(GetProcessHeap(), 0, 40);
    ok(FromHeap != NULL, "HeapAlloc failed\n");
    if (FromHeap)
    {
        ok(_msize(FromHeap) == 40, "_msize of a process heap block is %Iu\n", _msize(FromHeap));
        free(FromHeap);
        ok(HeapValidate(GetProcessHeap(), 0, NULL), "The process heap is not valid after free of one of its blocks\n");
    }

    Block = malloc(64);
    ok(Block != NULL, "malloc failed\n");
    if (Block)
    {
        ok(HeapFree(GetProcessHeap(), 0, Block), "HeapFree of a malloc block failed: %lu\n", GetLastError());
        ok(HeapValidate(GetProcessHeap(), 0, NULL), "The process heap is not valid after HeapFree of a malloc block\n");
    }
}
