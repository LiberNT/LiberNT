/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPv4 neighbor and pending packet ownership
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Original file: drivers/network/tcpip/include/neighbor.h
 * COPYRIGHT:   See COPYING in the top level directory
 */

#pragma once

#define NUD_INCOMPLETE 0x01
#define NUD_PERMANENT  0x02
#define NUD_STALE      0x04

typedef VOID (*PNEIGHBOR_PACKET_COMPLETE)(PVOID Context, PNDIS_PACKET Packet, NDIS_STATUS Status);

typedef struct NEIGHBOR_CACHE_ENTRY
{
    LIST_ENTRY Link;
    LIST_ENTRY Queue;
    LONG RefCount;
    PIP_INTERFACE Interface;
    IP_ADDRESS Address;
    ULONGLONG Deadline;
    ULONG Pending;
    UINT LinkAddressLength;
    UCHAR LinkAddress[8];
    UCHAR State;
    UCHAR Attempts;
    BOOLEAN Removed;
} NEIGHBOR_CACHE_ENTRY, *PNEIGHBOR_CACHE_ENTRY;

VOID NBStartup(VOID);
VOID NBShutdown(VOID);
VOID NBFastTimeout(VOID);
VOID NBReferenceNeighbor(PNEIGHBOR_CACHE_ENTRY Neighbor);
VOID NBDereferenceNeighbor(PNEIGHBOR_CACHE_ENTRY Neighbor);
PNEIGHBOR_CACHE_ENTRY NBAddNeighbor(PIP_INTERFACE Interface, PIP_ADDRESS Address, PVOID LinkAddress, UINT Length, UCHAR State);
BOOLEAN NBConfigureNeighbor(PNEIGHBOR_CACHE_ENTRY Neighbor, PVOID LinkAddress, UCHAR State);
VOID NBUpdateNeighbor(PNEIGHBOR_CACHE_ENTRY Neighbor, PVOID LinkAddress, UCHAR State);
BOOLEAN NBCopyLinkAddress(PNEIGHBOR_CACHE_ENTRY Neighbor, PUCHAR LinkAddress);
PNEIGHBOR_CACHE_ENTRY NBLocateNeighbor(PIP_ADDRESS Address, PIP_INTERFACE Interface);
PNEIGHBOR_CACHE_ENTRY NBFindOrCreateNeighbor(PIP_INTERFACE Interface, PIP_ADDRESS Address);
NTSTATUS NBResolveAddress(PNEIGHBOR_CACHE_ENTRY Neighbor, PIRP Irp);
BOOLEAN NBQueuePacket(PNEIGHBOR_CACHE_ENTRY Neighbor, PNDIS_PACKET Packet, PNEIGHBOR_PACKET_COMPLETE Complete, PVOID Context);
VOID NBRemoveNeighbor(PNEIGHBOR_CACHE_ENTRY Neighbor);
ULONG NBCopyNeighbors(PIP_INTERFACE Interface, PIPARP_ENTRY Table, ULONG Capacity);
VOID NBResetNeighborTimeout(PIP_INTERFACE Interface, PIP_ADDRESS Address);
VOID NBDestroyNeighborsForInterface(PIP_INTERFACE Interface);
VOID NBInvalidateNeighborsForInterface(PIP_INTERFACE Interface);
VOID NBSolicitIncomplete(PIP_INTERFACE Interface);
