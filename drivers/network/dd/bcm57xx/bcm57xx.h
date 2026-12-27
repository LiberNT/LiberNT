/*
 * PROJECT:     LiberNT Broadcom BCM5784M Ethernet Driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     BCM5784M miniport adapter state
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ntddk.h>
#include <ndis.h>
#include <ifdef.h>
#include <ipifcons.h>

#define NDEBUG
#include <libernt/debug.h>

#include "hw.h"

#ifndef ETH_LENGTH_OF_ADDRESS
#define ETH_LENGTH_OF_ADDRESS 6
#endif

#define BCM_TAG '75cB'
#define BCM_REGISTER_LENGTH 0x8000
#define BCM_BUFFER_SIZE 2048
#define BCM_MTU 1500
#define BCM_FRAME_SIZE 1514
#define BCM_MIN_FRAME 60
#define BCM_MAX_MULTICAST 32
#define BCM_DRIVER_VERSION 0x0100
#define BCM_MAC_OPTIONS (NDIS_MAC_OPTION_TRANSFERS_NOT_PEND | \
                         NDIS_MAC_OPTION_COPY_LOOKAHEAD_DATA | \
                         NDIS_MAC_OPTION_NO_LOOPBACK)
#define BCM_SUPPORTED_FILTERS (NDIS_PACKET_TYPE_DIRECTED | \
                               NDIS_PACKET_TYPE_MULTICAST | \
                               NDIS_PACKET_TYPE_ALL_MULTICAST | \
                               NDIS_PACKET_TYPE_BROADCAST | \
                               NDIS_PACKET_TYPE_PROMISCUOUS)

#define BCM_DMA_TX_RING 0
#define BCM_DMA_RX_STD (BCM_DMA_TX_RING + BCM_TX_RING_SIZE * sizeof(BCM_TX_BD))
#define BCM_DMA_RX_RETURN (BCM_DMA_RX_STD + BCM_RX_STD_RING_SIZE * sizeof(BCM_RX_BD))
#define BCM_DMA_STATUS (BCM_DMA_RX_RETURN + BCM_RX_RET_RING_SIZE * sizeof(BCM_RX_BD))
#define BCM_DMA_LENGTH (BCM_DMA_STATUS + sizeof(BCM_STATUS_BLOCK))

C_ASSERT((BCM_DMA_RX_STD % 4096) == 0);
C_ASSERT((BCM_DMA_RX_RETURN % 4096) == 0);
C_ASSERT((BCM_DMA_STATUS % 4096) == 0);
C_ASSERT((PAGE_SIZE % BCM_BUFFER_SIZE) == 0);
C_ASSERT(BCM_RX_BUFFER_LENGTH <= BCM_BUFFER_SIZE);

typedef struct _BCM_BUFFER
{
    PVOID VirtualAddress;
    NDIS_PHYSICAL_ADDRESS PhysicalAddress;
} BCM_BUFFER, *PBCM_BUFFER;

typedef struct _BCM_RX_SLOT
{
    BCM_BUFFER Buffer;
    PMDL Mdl;
    PNET_BUFFER_LIST NetBufferList;
} BCM_RX_SLOT, *PBCM_RX_SLOT;

typedef struct _BCM_ADAPTER
{
    BCM_HW Hw;
    NDIS_HANDLE MiniportHandle;
    NDIS_HANDLE InterruptHandle;
    NDIS_HANDLE RxNblPool;
    ULONG RegisterLength;
    PUCHAR Dma;
    NDIS_PHYSICAL_ADDRESS DmaPhysical;
    PBCM_TX_BD TxRing;
    PBCM_RX_BD RxStd;
    PBCM_RX_BD RxReturn;
    PBCM_STATUS_BLOCK Status;
    PVOID TxPages[BCM_TX_RING_SIZE * BCM_BUFFER_SIZE / PAGE_SIZE];
    PVOID RxPages[BCM_RX_BUFFERS * BCM_BUFFER_SIZE / PAGE_SIZE];
    BCM_BUFFER Tx[BCM_TX_RING_SIZE];
    BCM_RX_SLOT Rx[BCM_RX_BUFFERS];
    USHORT RxRecycle[BCM_RX_BUFFERS];
    ULONG TxProduced;
    ULONG TxCompleted;
    ULONG TxCompletedAtCheck;
    ULONG TxStalledChecks;
    ULONG RxStdProduced;
    ULONG RxReturnConsumed;
    ULONG LastInterruptTag;
    volatile LONG Interrupts;
    volatile LONG DpcActive;
    NDIS_SPIN_LOCK TxLock;
    volatile BOOLEAN Activated;
    volatile BOOLEAN Paused;
    BOOLEAN ReportedNoInterrupt;
    UCHAR MulticastList[BCM_MAX_MULTICAST * ETH_LENGTH_OF_ADDRESS];
    ULONG MulticastCount;
    ULONG PacketFilter;
    ULONG Lookahead;
    NDIS_MEDIA_CONNECT_STATE MediaConnectState;
    NDIS_MEDIA_DUPLEX_STATE MediaDuplexState;
    ULONG64 LinkSpeed;
    ULONG64 TxPackets;
    ULONG64 RxPackets;
    ULONG64 TxErrors;
    ULONG64 RxErrors;
    ULONG64 RxNoBuffer;
} BCM_ADAPTER, *PBCM_ADAPTER;
