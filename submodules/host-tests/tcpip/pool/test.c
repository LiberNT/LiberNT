/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check allocation failure, integer limits and network buffer lifetime
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include "precomp.h"
#include <stdio.h>

#undef malloc
#undef free
#undef realloc
#undef calloc

static unsigned Live;
static int Fail;
static unsigned Hits;

PVOID ExAllocateFromNPagedLookasideList(NPAGED_LOOKASIDE_LIST *List)
{
    PVOID Entry = List->Cached;
    if (!Entry)
        return GetBlock(List->Size);
    List->Cached = NULL;
    Hits++;
    return Entry;
}

void ExFreeToNPagedLookasideList(NPAGED_LOOKASIDE_LIST *List, PVOID Entry)
{
    if (List->Cached)
        PutBlock(Entry);
    else
        List->Cached = Entry;
}

PVOID GetBlock(size_t Bytes)
{
    if (Fail)
        return NULL;
    Live++;
    return malloc(Bytes);
}

void PutBlock(PVOID Data)
{
    ASSERT(Live);
    Live--;
    free(Data);
}

int main(void)
{
    UCHAR *Data, *Grown;
    PVOID Result;

    LibIPPoolInit();
    Result = NetAllocate(SIZE_MAX);
    ASSERT(!Result && !Live);
    Result = NetAllocateZero(SIZE_MAX / 2 + 1, 2);
    ASSERT(!Result && !Live);
    Data = NetAllocateZero(8, 2);
    ASSERT(Data && Live == 1 && (uintptr_t)Data % MEMORY_ALLOCATION_ALIGNMENT == 0);
    for (unsigned i = 0; i < 16; ++i)
    {
        ASSERT(Data[i] == 0);
        Data[i] = (UCHAR)(i + 1);
    }
    Fail = 1;
    Grown = NetResize(Data, 64);
    ASSERT(!Grown && Live == 1 && Data[15] == 16);
    Fail = 0;
    Grown = NetResize(Data, 64);
    ASSERT(Grown && Live == 1);
    for (unsigned i = 0; i < 16; ++i)
        ASSERT(Grown[i] == i + 1);
    Data = NetResize(Grown, 4);
    ASSERT(Data && Data[3] == 4 && Live == 1);
    Result = NetResize(Data, 0);
    ASSERT(!Live && !Result);
    NetFree(NULL);
    Data = NetAllocate(LWIP_LOOPBACK_MTU);
    ASSERT(Data != NULL);
    memset(Data, 0x55, LWIP_LOOPBACK_MTU);
    NetFree(Data);
    Grown = NetAllocateZero(1, LWIP_LOOPBACK_MTU + 64);
    ASSERT(Hits == 1 && Grown);
    for (unsigned i = 0; i < LWIP_LOOPBACK_MTU + 64; ++i)
        ASSERT(!Grown[i]);
    Fail = 1;
    ASSERT(!NetAllocate(LWIP_LOOPBACK_MTU));
    ASSERT(!NetResize(Grown, (size_t)2 * LWIP_LOOPBACK_MTU));
    Fail = 0;
    NetFree(Grown);
    Result = NetAllocate((size_t)2 * LWIP_LOOPBACK_MTU);
    ASSERT(Result && Hits == 1);
    NetFree(Result);
    /* A full Ethernet receive must be reusable even when a fresh pool
     * allocation fails. Its storage is separate from the loopback cache. */
    Data = NetAllocate(1500 + LWIP_MEM_ALIGN_SIZE(sizeof(struct pbuf)));
    ASSERT(Data);
    memset(Data, 0x7d, 1500);
    NetFree(Data);
    Fail = 1;
    Grown = NetAllocateZero(1, 1500 + LWIP_MEM_ALIGN_SIZE(sizeof(struct pbuf)));
    ASSERT(Grown && Hits == 2 && Live == 2);
    for (unsigned i = 0; i < 1500; ++i)
        ASSERT(!Grown[i]);
    ASSERT(!NetAllocate(1500 + LWIP_MEM_ALIGN_SIZE(sizeof(struct pbuf))));
    NetFree(Grown);
    ASSERT(!NetAllocate(4096));
    Fail = 0;
    LibIPPoolShutdown();
    ASSERT(!Live);
    puts("Network pool allocation, growth, failure and release passed");
    return 0;
}
