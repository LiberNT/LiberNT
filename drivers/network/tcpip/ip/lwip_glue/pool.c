/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Nonpaged storage for the network core
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <lwip/prot/ip4.h>
#include <lwip/prot/tcp.h>

typedef union _NET_ALLOCATION
{
    SIZE_T Size;
    UCHAR Alignment[MEMORY_ALLOCATION_ALIGNMENT];
} NET_ALLOCATION, *PNET_ALLOCATION;

C_ASSERT(sizeof(NET_ALLOCATION) == MEMORY_ALLOCATION_ALIGNMENT);
C_ASSERT(MEMORY_ALLOCATION_ALIGNMENT % MEM_ALIGNMENT == 0);

/* Full send and receive pbufs differ in headroom. Allow for the largest
 * pbuf layer, including the alignment padding applied by pbuf_alloc. */
#define FULL_PACKET_SIZE (LWIP_MEM_ALIGN_SIZE(sizeof(struct pbuf)) + \
                          LWIP_MEM_ALIGN_SIZE(PBUF_TRANSPORT) + LWIP_MEM_ALIGN_SIZE(LWIP_LOOPBACK_MTU))

/* PBUF_RAW reserves no link or transport headroom. Cache a separate
 * allocation class for a full TCP data segment from an Ethernet link. */
#define RX_PACKET_SIZE (LWIP_MEM_ALIGN_SIZE(sizeof(struct pbuf)) + \
                        LWIP_MEM_ALIGN_SIZE(IP_HLEN + TCP_HLEN + TCP_MSS))
C_ASSERT(RX_PACKET_SIZE < LWIP_LOOPBACK_MTU);
static NPAGED_LOOKASIDE_LIST FullPackets, ReceivePackets;

void
LibIPPoolInit(void)
{
    ExInitializeNPagedLookasideList(&ReceivePackets, NULL, NULL, 0, sizeof(NET_ALLOCATION) + RX_PACKET_SIZE, LWIP_TAG, 0);
    ExInitializeNPagedLookasideList(&FullPackets, NULL, NULL, 0, sizeof(NET_ALLOCATION) + FULL_PACKET_SIZE, LWIP_TAG, 0);
}

void
LibIPPoolShutdown(void)
{
    ExDeleteNPagedLookasideList(&FullPackets);
    ExDeleteNPagedLookasideList(&ReceivePackets);
}

static int
FullPacket(size_t Size)
{
    return Size >= LWIP_LOOPBACK_MTU && Size <= FULL_PACKET_SIZE;
}

void *
malloc(size_t Size)
{
    PNET_ALLOCATION Allocation;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (!Size || Size > MAXULONG_PTR - sizeof(*Allocation))
        return NULL;
    if (Size == RX_PACKET_SIZE)
        Allocation = ExAllocateFromNPagedLookasideList(&ReceivePackets);
    else if (FullPacket(Size))
        Allocation = ExAllocateFromNPagedLookasideList(&FullPackets);
    else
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
    {
        PNET_ALLOCATION Allocation = (PNET_ALLOCATION)Data - 1;

        ASSERT(Allocation->Size > 0);
        if (Allocation->Size == RX_PACKET_SIZE)
            ExFreeToNPagedLookasideList(&ReceivePackets, Allocation);
        else if (FullPacket(Allocation->Size))
            ExFreeToNPagedLookasideList(&FullPackets, Allocation);
        else
            ExFreePoolWithTag(Allocation, LWIP_TAG);
    }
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
