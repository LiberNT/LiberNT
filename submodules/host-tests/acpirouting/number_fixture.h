/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The evaluation of the methods that number a PCI function
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdlib.h>

typedef uint8_t BOOLEAN;
typedef uint64_t ULONGLONG;
#undef TRUE
#undef FALSE
#define TRUE 1
#define FALSE 0

static int AccessConfig(AML_NODE *Node, uint64_t Offset, unsigned Width, int Write, uint64_t *Data);
static unsigned AmlHolds = 1;
static void *CurrentNumberThread = &AmlHolds;
static void *KeGetCurrentThread(void) { return CurrentNumberThread; }

static BOOLEAN LbpAmlOwned(void) { return AmlHolds != 0; }

#ifdef FIXTURE_CONTEXT
typedef struct { UCHAR Unused; } BUS_HEAP;
static void LbpOpenContext(AML_CONTEXT *Context, BUS_HEAP *Heap);
static void LbpFreeHeap(BUS_HEAP *Heap);
#else
typedef struct _FIXTURE_BLOCK
{
    struct _FIXTURE_BLOCK *Next;
    uint64_t Data[];
} FIXTURE_BLOCK;
typedef struct { FIXTURE_BLOCK *Blocks; } BUS_HEAP;

static void *
FixtureAllocate(void *Opaque, size_t Size)
{
    BUS_HEAP *Heap = Opaque;
    FIXTURE_BLOCK *Block = calloc(1, sizeof(*Block) + Size);

    if (!Block)
        abort();
    Block->Next = Heap->Blocks;
    Heap->Blocks = Block;
    return Block->Data;
}

static void
LbpFreeHeap(BUS_HEAP *Heap)
{
    FIXTURE_BLOCK *Block;

    while ((Block = Heap->Blocks) != NULL)
    {
        Heap->Blocks = Block->Next;
        free(Block);
    }
}

static void
LbpOpenContext(AML_CONTEXT *Context, BUS_HEAP *Heap)
{
    memset(Context, 0, sizeof(*Context));
    Context->Heap = Heap;
    Context->Allocate = FixtureAllocate;
    Context->Access = AccessConfig;
}
#endif
#ifndef ASSERT
#define ASSERT(e) do { if (!(e)) abort(); } while (0)
#endif
#ifndef DPRINT1
#define DPRINT1(...) ((void)0)
#endif
