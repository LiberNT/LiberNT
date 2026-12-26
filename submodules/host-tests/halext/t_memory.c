/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Loader descriptor accounting for early HAL allocations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef uint64_t ULONG64, PFN_NUMBER;
typedef uint32_t ULONG;
typedef unsigned char BOOLEAN;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { LIST_ENTRY MemoryDescriptorListHead; } LOADER_PARAMETER_BLOCK, *PLOADER_PARAMETER_BLOCK;
typedef struct
{
    LIST_ENTRY ListEntry;
    enum { LoaderFree, LoaderMemoryData } MemoryType;
    PFN_NUMBER BasePage, PageCount;
} MEMORY_ALLOCATION_DESCRIPTOR, *PMEMORY_ALLOCATION_DESCRIPTOR;

#define NTAPI
#define _In_
#define CODE_SEG(s)
#define PAGE_SHIFT 12
#define PAGE_SIZE (UINT64_C(1) << PAGE_SHIFT)
#define MM_ALLOCATION_GRANULARITY 65536
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define ASSERT assert
#define max(a, b) ((a) > (b) ? (a) : (b))
#define CHECK(x) do { if (!(x)) { printf("Failed line %d: %s\n", __LINE__, #x); return 1; } } while (0)

static BOOLEAN MiPoolReady, Fail;
static MEMORY_ALLOCATION_DESCRIPTOR Nodes[8];
static size_t Used;

static void *
MiKmAllocate(size_t Size)
{
    size_t Start = Used;

    if (Fail)
        return NULL;
    Used += Size / sizeof(*Nodes);
    assert(Used <= 8);
    return &Nodes[Start];
}

static void
InsertHeadList(PLIST_ENTRY Head, PLIST_ENTRY Link)
{
    Link->Flink = Head->Flink;
    Link->Blink = Head;
    Head->Flink->Blink = Link;
    Head->Flink = Link;
}

#define InsertTailList(head, entry) InsertHeadList((head)->Blink, entry)
#include "hal_memory.h"

int main(void)
{
    LOADER_PARAMETER_BLOCK Block;
    PLIST_ENTRY Head = &Block.MemoryDescriptorListHead, Link;
    MEMORY_ALLOCATION_DESCRIPTOR Free = {{NULL, NULL}, LoaderFree, 0, 32};
    PFN_NUMBER Next = 0, Reserved = 0;

    Head->Flink = Head->Blink = Head;
    CHECK(!HalpAllocPhysicalMemory(&Block, UINT64_MAX, 1, 0));
    InsertHeadList(Head, &Free.ListEntry);
    CHECK(!HalpAllocPhysicalMemory(&Block, UINT64_MAX, 0, 0));
    CHECK(!HalpAllocPhysicalMemory(&Block, UINT64_MAX, UINT64_MAX, 1));
    CHECK(!HalpAllocPhysicalMemory(&Block, 19 * PAGE_SIZE - 2, 3, 1));
    Fail = 1;
    CHECK(!HalpAllocPhysicalMemory(&Block, UINT64_MAX, 3, 1));
    CHECK(Free.PageCount == 32 && !Free.BasePage && Free.ListEntry.Flink == Head && Head->Blink == &Free.ListEntry);
    Fail = 0;
    CHECK(HalpAllocPhysicalMemory(&Block, 19 * PAGE_SIZE - 1, 3, 1) == 16 * PAGE_SIZE);
    CHECK(HalpAllocPhysicalMemory(&Block, UINT64_MAX, 15, 0) == PAGE_SIZE);
    CHECK(HalpAllocPhysicalMemory(&Block, UINT64_MAX, 1, 0) == 19 * PAGE_SIZE);
    CHECK(HalpAllocPhysicalMemory(&Block, UINT64_MAX, 12, 0) == 20 * PAGE_SIZE);
    CHECK(!HalpAllocPhysicalMemory(&Block, UINT64_MAX, 1, 0));
    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        PMEMORY_ALLOCATION_DESCRIPTOR Node = CONTAINING_RECORD(Link, MEMORY_ALLOCATION_DESCRIPTOR, ListEntry);
        CHECK(Link->Flink->Blink == Link && Link->Blink->Flink == Link);
        CHECK(Node->BasePage == Next && Node->PageCount > 0);
        Next += Node->PageCount;
        if (Node->MemoryType == LoaderMemoryData)
            Reserved += Node->PageCount;
    }
    CHECK(Next == 32 && Reserved == 31);
    return 0;
}
