/*
 * PROJECT:     LiberNT Network Kernel Debugger
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Frame queues the network debugger shares with the kdnic miniport
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The debugger keeps the adapter; kdnic finds the queues through this value of the services key */
#define KDNIC_SHARE_KEY         L"KDNET\\KDNIC"
#define KDNIC_SHARE_VALUE       L"SharedMemory"

#define KDNIC_SHARE_SIGNATURE   0x636E646B
#define KDNIC_SHARE_VERSION     1
#define KDNIC_RING_FRAMES       128
#define KDNIC_FRAME_SIZE        1514

C_ASSERT((KDNIC_RING_FRAMES & (KDNIC_RING_FRAMES - 1)) == 0);

typedef struct _KDNIC_FRAME
{
    ULONG Length;
    UCHAR Data[KDNIC_FRAME_SIZE + 2];
} KDNIC_FRAME, *PKDNIC_FRAME;

/* One producer and one consumer, each serialized by its own lock. The counts run freely and wrap. */
typedef struct _KDNIC_RING
{
    volatile LONG Produced;
    volatile LONG Consumed;
    KDNIC_FRAME Frames[KDNIC_RING_FRAMES];
} KDNIC_RING, *PKDNIC_RING;

typedef struct _KDNIC_SHARE
{
    ULONG Signature;
    ULONG Version;
    ULONG Length;
    UCHAR Address[6];
    volatile UCHAR LinkUp;
    UCHAR LinkDuplex;
    ULONG LinkSpeed;
    volatile LONG Connected;
    KDNIC_RING Receive;
    KDNIC_RING Transmit;
} KDNIC_SHARE, *PKDNIC_SHARE;

/* The free frame the producer fills before KdNicRingProduce, NULL when the ring is full */
FORCEINLINE
PKDNIC_FRAME
KdNicRingFree(
    _In_ PKDNIC_RING Ring)
{
    ULONG Produced = (ULONG)Ring->Produced;
    ULONG Used = Produced - (ULONG)ReadAcquire(&Ring->Consumed);

    ASSERT(Used <= KDNIC_RING_FRAMES);
    return Used < KDNIC_RING_FRAMES ? &Ring->Frames[Produced & (KDNIC_RING_FRAMES - 1)] : NULL;
}

FORCEINLINE
VOID
KdNicRingProduce(
    _Inout_ PKDNIC_RING Ring)
{
    WriteRelease(&Ring->Produced, (LONG)((ULONG)Ring->Produced + 1));
}

/* The oldest frame, which stays the consumer's until KdNicRingConsume, NULL when the ring is empty */
FORCEINLINE
PKDNIC_FRAME
KdNicRingNext(
    _In_ PKDNIC_RING Ring)
{
    ULONG Consumed = (ULONG)Ring->Consumed;
    ULONG Used = (ULONG)ReadAcquire(&Ring->Produced) - Consumed;

    ASSERT(Used <= KDNIC_RING_FRAMES);
    return Used ? &Ring->Frames[Consumed & (KDNIC_RING_FRAMES - 1)] : NULL;
}

FORCEINLINE
VOID
KdNicRingConsume(
    _Inout_ PKDNIC_RING Ring)
{
    WriteRelease(&Ring->Consumed, (LONG)((ULONG)Ring->Consumed + 1));
}
