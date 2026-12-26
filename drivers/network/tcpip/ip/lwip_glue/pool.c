/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Nonpaged storage for the network core
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef union _NET_ALLOCATION
{
    SIZE_T Size;
    UCHAR Alignment[MEMORY_ALLOCATION_ALIGNMENT];
} NET_ALLOCATION, *PNET_ALLOCATION;

C_ASSERT(sizeof(NET_ALLOCATION) == MEMORY_ALLOCATION_ALIGNMENT);
C_ASSERT(MEMORY_ALLOCATION_ALIGNMENT % MEM_ALIGNMENT == 0);

void *
malloc(size_t Size)
{
    PNET_ALLOCATION Allocation;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (!Size || Size > MAXULONG_PTR - sizeof(*Allocation))
        return NULL;
    Allocation = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Allocation) + Size, LWIP_TAG);
    if (!Allocation)
        return NULL;
    Allocation->Size = Size;
    return Allocation + 1;
}

void
free(void *Data)
{
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (Data)
        ExFreePoolWithTag((PNET_ALLOCATION)Data - 1, LWIP_TAG);
}

void *
calloc(size_t Count, size_t Size)
{
    PVOID Data;

    if (!Size || Count > MAXULONG_PTR / Size)
        return NULL;
    Data = malloc(Count * Size);
    if (Data)
        RtlZeroMemory(Data, Count * Size);
    return Data;
}

void *
realloc(void *Data, size_t Size)
{
    PNET_ALLOCATION Allocation;
    PVOID Replacement;

    if (!Data)
        return malloc(Size);
    if (!Size)
    {
        free(Data);
        return NULL;
    }
    Allocation = (PNET_ALLOCATION)Data - 1;
    ASSERT(Allocation->Size > 0);
    if (Size <= Allocation->Size)
        return Data;
    Replacement = malloc(Size);
    if (Replacement)
    {
        RtlCopyMemory(Replacement, Data, Allocation->Size);
        free(Data);
    }
    return Replacement;
}
