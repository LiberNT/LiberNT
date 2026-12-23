/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Block Ack receive reordering and the firmware's block ack commands and events
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mrvlwifi.h"

#define MRVL_BA_DELBA_PARAM_END         9

static
USHORT
MrvlBaGetLe16(
    _In_ const UCHAR *Source)
{
    return (USHORT)(Source[0] | (Source[1] << 8));
}

static
VOID
MrvlBaPutLe16(
    _Out_ PUCHAR Destination,
    _In_ USHORT Value)
{
    Destination[0] = (UCHAR)Value;
    Destination[1] = (UCHAR)(Value >> 8);
}

VOID
MrvlReorderInit(
    _Out_ PMRVL_REORDER Reorder,
    _In_ PMRVL_REORDER_RELEASE Deliver,
    _In_ PMRVL_REORDER_RELEASE Discard,
    _In_opt_ PVOID Context)
{
    ASSERT(Reorder != NULL);
    ASSERT(Deliver != NULL);
    ASSERT(Discard != NULL);

    RtlZeroMemory(Reorder, sizeof(*Reorder));
    Reorder->Deliver = Deliver;
    Reorder->Discard = Discard;
    Reorder->Context = Context;
}

static
VOID
MrvlReorderTake(
    _Inout_ PMRVL_REORDER Reorder,
    _Inout_ PMRVL_REORDER_STREAM Stream,
    _In_ ULONG Index,
    _In_ BOOLEAN Deliver)
{
    PVOID Packet = Stream->Slot[Index];

    ASSERT(Index < Stream->WinSize);
    ASSERT(Packet != NULL);
    ASSERT(Stream->Buffered > 0);
    ASSERT(Reorder->Buffered >= Stream->Buffered);

    Stream->Slot[Index] = NULL;
    Stream->Buffered--;
    Reorder->Buffered--;
    if (Deliver)
    {
        Reorder->Deliver(Reorder->Context, Packet);
    }
    else
    {
        Reorder->Discard(Reorder->Context, Packet);
    }
}

static
VOID
MrvlReorderAdvance(
    _Inout_ PMRVL_REORDER Reorder,
    _Inout_ PMRVL_REORDER_STREAM Stream,
    _In_ ULONG Count)
{
    ULONG Release = min(Count, (ULONG)Stream->WinSize);
    ULONG i;

    ASSERT(Count < MRVL_BA_SEQ_HALF);

    for (i = 0; i < Release && Stream->Buffered != 0; i++)
    {
        ULONG Index = (Stream->Head + i) % Stream->WinSize;

        if (Stream->Slot[Index] != NULL)
        {
            MrvlReorderTake(Reorder, Stream, Index, TRUE);
        }
    }
    Stream->Head = (USHORT)((Stream->Head + Count) % Stream->WinSize);
    Stream->WinStart = (USHORT)((Stream->WinStart + Count) & MRVL_BA_SEQ_MASK);
}

static
VOID
MrvlReorderReleaseInOrder(
    _Inout_ PMRVL_REORDER Reorder,
    _Inout_ PMRVL_REORDER_STREAM Stream)
{
    while (Stream->Slot[Stream->Head] != NULL)
    {
        MrvlReorderTake(Reorder, Stream, Stream->Head, TRUE);
        Stream->Head = (USHORT)((Stream->Head + 1) % Stream->WinSize);
        Stream->WinStart = (USHORT)((Stream->WinStart + 1) & MRVL_BA_SEQ_MASK);
    }
}

static
VOID
MrvlReorderEnd(
    _Inout_ PMRVL_REORDER Reorder,
    _Inout_ PMRVL_REORDER_STREAM Stream,
    _In_ BOOLEAN Deliver)
{
    ULONG i;

    for (i = 0; i < Stream->WinSize && Stream->Buffered != 0; i++)
    {
        ULONG Index = (Stream->Head + i) % Stream->WinSize;

        if (Stream->Slot[Index] != NULL)
        {
            MrvlReorderTake(Reorder, Stream, Index, Deliver);
        }
    }
    ASSERT(Stream->Buffered == 0);
    Stream->Active = FALSE;
}

VOID
MrvlReorderStart(
    _Inout_ PMRVL_REORDER Reorder,
    _In_ ULONG Tid,
    _In_ USHORT Ssn,
    _In_ USHORT WinSize)
{
    PMRVL_REORDER_STREAM Stream;

    ASSERT(Reorder != NULL);
    ASSERT(Tid < MRVL_BA_MAX_TID);
    ASSERT(WinSize >= 1 && WinSize <= MRVL_BA_WIN_MAX);

    Stream = &Reorder->Stream[Tid];
    if (Stream->Active)
    {
        MrvlReorderEnd(Reorder, Stream, TRUE);
    }
    RtlZeroMemory(Stream, sizeof(*Stream));
    Stream->WinStart = Ssn & MRVL_BA_SEQ_MASK;
    Stream->WinSize = WinSize;
    Stream->Active = TRUE;
}

VOID
MrvlReorderStop(
    _Inout_ PMRVL_REORDER Reorder,
    _In_ ULONG Tid)
{
    ASSERT(Reorder != NULL);

    if (Tid < MRVL_BA_MAX_TID && Reorder->Stream[Tid].Active)
    {
        MrvlReorderEnd(Reorder, &Reorder->Stream[Tid], TRUE);
    }
}

VOID
MrvlReorderReset(
    _Inout_ PMRVL_REORDER Reorder)
{
    ULONG Tid;

    ASSERT(Reorder != NULL);

    for (Tid = 0; Tid < MRVL_BA_MAX_TID; Tid++)
    {
        if (Reorder->Stream[Tid].Active)
        {
            MrvlReorderEnd(Reorder, &Reorder->Stream[Tid], FALSE);
        }
        ASSERT(Reorder->Stream[Tid].Buffered == 0);
    }
    ASSERT(Reorder->Buffered == 0);
}

VOID
MrvlReorderRx(
    _Inout_ PMRVL_REORDER Reorder,
    _In_ ULONG Tid,
    _In_ USHORT Seq,
    _In_ PVOID Packet,
    _In_ ULONGLONG Now)
{
    PMRVL_REORDER_STREAM Stream;
    ULONG Distance;
    ULONG Index;

    ASSERT(Reorder != NULL);
    ASSERT(Packet != NULL);

    if (Tid >= MRVL_BA_MAX_TID || !Reorder->Stream[Tid].Active)
    {
        Reorder->Deliver(Reorder->Context, Packet);
        return;
    }
    Stream = &Reorder->Stream[Tid];

    Distance = (Seq - Stream->WinStart) & MRVL_BA_SEQ_MASK;
    if (Distance >= MRVL_BA_SEQ_HALF)
    {
        Reorder->Discard(Reorder->Context, Packet);
        return;
    }
    if (Distance >= Stream->WinSize)
    {
        MrvlReorderAdvance(Reorder, Stream, Distance - Stream->WinSize + 1);
        Distance = Stream->WinSize - 1;
    }

    Index = (Stream->Head + Distance) % Stream->WinSize;
    if (Stream->Slot[Index] != NULL)
    {
        Reorder->Discard(Reorder->Context, Packet);
        return;
    }
    Stream->Slot[Index] = Packet;
    Stream->Arrival[Index] = Now;
    Stream->Buffered++;
    Reorder->Buffered++;
    MrvlReorderReleaseInOrder(Reorder, Stream);
}

VOID
MrvlReorderBar(
    _Inout_ PMRVL_REORDER Reorder,
    _In_ ULONG Tid,
    _In_ USHORT Ssn)
{
    PMRVL_REORDER_STREAM Stream;
    ULONG Distance;

    ASSERT(Reorder != NULL);

    if (Tid >= MRVL_BA_MAX_TID || !Reorder->Stream[Tid].Active)
    {
        return;
    }
    Stream = &Reorder->Stream[Tid];

    Distance = (Ssn - Stream->WinStart) & MRVL_BA_SEQ_MASK;
    if (Distance == 0 || Distance >= MRVL_BA_SEQ_HALF)
    {
        return;
    }
    MrvlReorderAdvance(Reorder, Stream, Distance);
    MrvlReorderReleaseInOrder(Reorder, Stream);
}

VOID
MrvlReorderExpire(
    _Inout_ PMRVL_REORDER Reorder,
    _In_ ULONGLONG Now)
{
    ULONG Tid;

    ASSERT(Reorder != NULL);

    for (Tid = 0; Tid < MRVL_BA_MAX_TID && Reorder->Buffered != 0; Tid++)
    {
        PMRVL_REORDER_STREAM Stream = &Reorder->Stream[Tid];
        ULONG Last = MAXULONG;
        ULONG i;

        if (!Stream->Active || Stream->Buffered == 0)
        {
            continue;
        }
        for (i = 0; i < Stream->WinSize; i++)
        {
            ULONG Index = (Stream->Head + i) % Stream->WinSize;

            if (Stream->Slot[Index] != NULL && Now - Stream->Arrival[Index] >= MRVL_BA_TIMEOUT_100NS)
            {
                Last = i;
            }
        }
        if (Last != MAXULONG)
        {
            MrvlReorderAdvance(Reorder, Stream, Last + 1);
            MrvlReorderReleaseInOrder(Reorder, Stream);
        }
    }
}

NTSTATUS
MrvlBaParseAddba(
    _In_reads_bytes_(Length) const UCHAR *Body,
    _In_ ULONG Length,
    _Out_ PMRVL_BA_REQUEST Request)
{
    ASSERT(Body != NULL);
    ASSERT(Request != NULL);

    RtlZeroMemory(Request, sizeof(*Request));
    if (Length < MRVL_BA_ADDBA_REQ_LENGTH)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    RtlCopyMemory(Request->Peer, Body + 1, MRVL_ADDRESS_LENGTH);
    Request->DialogToken = Body[7];
    Request->Param = MrvlBaGetLe16(Body + 8);
    Request->Timeout = MrvlBaGetLe16(Body + 10);
    Request->Ssn = MrvlBaGetLe16(Body + 12);
    return STATUS_SUCCESS;
}

USHORT
MrvlBaBuildAddbaRsp(
    _In_ const MRVL_BA_REQUEST *Request,
    _Out_writes_bytes_(MRVL_BA_ADDBA_RSP_LENGTH) PUCHAR Body,
    _Out_ PUSHORT WinSize)
{
    ULONG Tid = (Request->Param & MRVL_BA_PARAM_TID_MASK) >> MRVL_BA_PARAM_TID_SHIFT;
    ULONG Requested = (Request->Param & MRVL_BA_PARAM_WIN_MASK) >> MRVL_BA_PARAM_WIN_SHIFT;
    USHORT Param = Request->Param & ~(MRVL_BA_PARAM_WIN_MASK | MRVL_BA_PARAM_AMSDU);
    USHORT Status = MRVL_BA_STATUS_SUCCESS;

    ASSERT(Body != NULL);
    ASSERT(WinSize != NULL);

    *WinSize = 0;
    if (Tid >= MRVL_BA_MAX_TID)
    {
        Status = MRVL_BA_STATUS_DECLINED;
    }
    else
    {
        *WinSize = (Requested == 0 || Requested > MRVL_BA_WIN_MAX) ? MRVL_BA_WIN_MAX : (USHORT)Requested;
        Param |= (USHORT)(*WinSize << MRVL_BA_PARAM_WIN_SHIFT);
    }

    RtlZeroMemory(Body, MRVL_BA_ADDBA_RSP_LENGTH);
    RtlCopyMemory(Body + 1, Request->Peer, MRVL_ADDRESS_LENGTH);
    Body[7] = Request->DialogToken;
    MrvlBaPutLe16(Body + 8, Status);
    MrvlBaPutLe16(Body + 10, Param);
    MrvlBaPutLe16(Body + 12, Request->Timeout);
    MrvlBaPutLe16(Body + 14, Request->Ssn);
    return Status;
}

NTSTATUS
MrvlBaParseAddbaRsp(
    _In_reads_bytes_(Length) const UCHAR *Body,
    _In_ ULONG Length)
{
    ASSERT(Body != NULL);

    if (Length < MRVL_BA_ADDBA_RSP_LENGTH)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    if (Body[0] != MRVL_BA_STATUS_SUCCESS || MrvlBaGetLe16(Body + 8) != MRVL_BA_STATUS_SUCCESS)
    {
        return STATUS_UNSUCCESSFUL;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
MrvlBaParseDelba(
    _In_reads_bytes_(Length) const UCHAR *Body,
    _In_ ULONG Length,
    _Out_ PULONG Tid,
    _Out_ PBOOLEAN Initiator)
{
    USHORT Param;

    ASSERT(Body != NULL);
    ASSERT(Tid != NULL);
    ASSERT(Initiator != NULL);

    *Tid = 0;
    *Initiator = FALSE;
    if (Length < MRVL_BA_DELBA_PARAM_END)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    Param = MrvlBaGetLe16(Body + 7);
    *Tid = Param >> MRVL_BA_DELBA_TID_SHIFT;
    *Initiator = (Param & MRVL_BA_DELBA_INITIATOR) != 0;
    return STATUS_SUCCESS;
}

NTSTATUS
MrvlBaParseTimeout(
    _In_reads_bytes_(Length) const UCHAR *Body,
    _In_ ULONG Length,
    _Out_ PULONG Tid,
    _Out_writes_bytes_(MRVL_ADDRESS_LENGTH) PUCHAR Peer,
    _Out_ PBOOLEAN Originator)
{
    ASSERT(Body != NULL);
    ASSERT(Tid != NULL);
    ASSERT(Peer != NULL);
    ASSERT(Originator != NULL);

    *Tid = 0;
    *Originator = FALSE;
    if (Length < MRVL_BA_TIMEOUT_EVENT_LENGTH)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    *Tid = Body[0];
    RtlCopyMemory(Peer, Body + 1, MRVL_ADDRESS_LENGTH);
    *Originator = Body[7] != 0;
    return STATUS_SUCCESS;
}

VOID
MrvlBaBuildDelba(
    _In_ ULONG Tid,
    _In_reads_bytes_(MRVL_ADDRESS_LENGTH) const UCHAR *Peer,
    _In_ BOOLEAN Initiator,
    _In_ USHORT Reason,
    _Out_writes_bytes_(MRVL_BA_DELBA_LENGTH) PUCHAR Body)
{
    ASSERT(Tid < 16);
    ASSERT(Peer != NULL);
    ASSERT(Body != NULL);

    RtlZeroMemory(Body, MRVL_BA_DELBA_LENGTH);
    RtlCopyMemory(Body + 1, Peer, MRVL_ADDRESS_LENGTH);
    MrvlBaPutLe16(Body + 7, (USHORT)((Tid << MRVL_BA_DELBA_TID_SHIFT) | (Initiator ? MRVL_BA_DELBA_INITIATOR : 0)));
    MrvlBaPutLe16(Body + 9, Reason);
}

VOID
MrvlTxBaReset(
    _Inout_ PMRVL_TX_BA TxBa,
    _In_ BOOLEAN Enabled)
{
    UCHAR DialogToken;

    ASSERT(TxBa != NULL);

    DialogToken = TxBa->DialogToken;
    RtlZeroMemory(TxBa, sizeof(*TxBa));
    TxBa->Enabled = Enabled;
    TxBa->DialogToken = DialogToken;
}

static
ULONG
MrvlTxBaStreams(
    _In_ const MRVL_TX_BA *TxBa)
{
    ULONG Count = 0;
    ULONG Tid;

    for (Tid = 0; Tid < MRVL_BA_MAX_TID; Tid++)
    {
        ASSERT(TxBa->State[Tid] <= MrvlTxBaRefused);
        if (TxBa->State[Tid] != MrvlTxBaIdle && TxBa->State[Tid] != MrvlTxBaRefused)
        {
            Count++;
        }
    }
    ASSERT(Count <= MRVL_BA_TX_STREAMS_MAX);
    return Count;
}

BOOLEAN
MrvlTxBaCount(
    _Inout_ PMRVL_TX_BA TxBa,
    _In_ ULONG Tid)
{
    ASSERT(TxBa != NULL);

    if (!TxBa->Enabled || Tid >= MRVL_BA_MAX_TID || Tid == MRVL_BA_TX_TID_VOICE || TxBa->State[Tid] != MrvlTxBaIdle)
    {
        return FALSE;
    }
    ASSERT(TxBa->Packets[Tid] <= MRVL_BA_TX_PACKET_THRESHOLD);
    if (TxBa->Packets[Tid] < MRVL_BA_TX_PACKET_THRESHOLD)
    {
        TxBa->Packets[Tid]++;
    }
    if (TxBa->Packets[Tid] < MRVL_BA_TX_PACKET_THRESHOLD || MrvlTxBaStreams(TxBa) == MRVL_BA_TX_STREAMS_MAX)
    {
        return FALSE;
    }
    TxBa->State[Tid] = MrvlTxBaWanted;
    return TRUE;
}

BOOLEAN
MrvlTxBaNextRequest(
    _Inout_ PMRVL_TX_BA TxBa,
    _In_reads_bytes_(MRVL_ADDRESS_LENGTH) const UCHAR *Peer,
    _Out_ PULONG Tid,
    _Out_writes_bytes_(MRVL_BA_ADDBA_REQ_LENGTH) PUCHAR Body)
{
    ULONG i;

    ASSERT(TxBa != NULL);
    ASSERT(Peer != NULL);
    ASSERT(Tid != NULL);
    ASSERT(Body != NULL);

    *Tid = 0;
    for (i = 0; i < MRVL_BA_MAX_TID; i++)
    {
        if (TxBa->State[i] == MrvlTxBaWanted)
        {
            break;
        }
    }
    if (i == MRVL_BA_MAX_TID)
    {
        return FALSE;
    }
    ASSERT(TxBa->Enabled);
    ASSERT(i != MRVL_BA_TX_TID_VOICE);

    TxBa->State[i] = MrvlTxBaRequested;
    if (++TxBa->DialogToken == 0)
    {
        TxBa->DialogToken = 1;
    }
    RtlZeroMemory(Body, MRVL_BA_ADDBA_REQ_LENGTH);
    RtlCopyMemory(Body + 1, Peer, MRVL_ADDRESS_LENGTH);
    Body[7] = TxBa->DialogToken;
    MrvlBaPutLe16(Body + 8, (USHORT)((MRVL_BA_TX_WIN_SIZE << MRVL_BA_PARAM_WIN_SHIFT) |
                                     (i << MRVL_BA_PARAM_TID_SHIFT) | MRVL_BA_PARAM_IMMEDIATE));
    MrvlBaPutLe16(Body + 10, MRVL_BA_TX_TIMEOUT);
    *Tid = i;
    return TRUE;
}

VOID
MrvlTxBaRequestDone(
    _Inout_ PMRVL_TX_BA TxBa,
    _In_ ULONG Tid,
    _In_ NTSTATUS Status,
    _In_reads_bytes_opt_(Length) const UCHAR *Response,
    _In_ ULONG Length)
{
    BOOLEAN Complete;

    ASSERT(TxBa != NULL);
    ASSERT(Tid < MRVL_BA_MAX_TID);
    ASSERT(Length == 0 || Response != NULL);

    if (TxBa->State[Tid] != MrvlTxBaRequested)
    {
        return;
    }
    Complete = NT_SUCCESS(Status) && Length >= MRVL_BA_ADDBA_RSP_LENGTH;
    if (Complete && Response[0] == MRVL_BA_STATUS_SUCCESS && MrvlBaGetLe16(Response + 8) == MRVL_BA_STATUS_SUCCESS &&
        ((MrvlBaGetLe16(Response + 10) & MRVL_BA_PARAM_TID_MASK) >> MRVL_BA_PARAM_TID_SHIFT) == Tid)
    {
        TxBa->State[Tid] = MrvlTxBaActive;
    }
    else if (Status == STATUS_IO_TIMEOUT || (Complete && Response[0] == MRVL_BA_RESULT_TIMEOUT))
    {
        TxBa->State[Tid] = MrvlTxBaIdle;
        TxBa->Packets[Tid] = 0;
    }
    else
    {
        TxBa->State[Tid] = MrvlTxBaRefused;
    }
}

VOID
MrvlTxBaStop(
    _Inout_ PMRVL_TX_BA TxBa,
    _In_ ULONG Tid)
{
    ASSERT(TxBa != NULL);

    if (Tid < MRVL_BA_MAX_TID && (TxBa->State[Tid] == MrvlTxBaActive || TxBa->State[Tid] == MrvlTxBaTeardown))
    {
        TxBa->State[Tid] = MrvlTxBaIdle;
        TxBa->Packets[Tid] = 0;
    }
}

BOOLEAN
MrvlTxBaTimeout(
    _Inout_ PMRVL_TX_BA TxBa,
    _In_ ULONG Tid)
{
    ASSERT(TxBa != NULL);

    if (Tid >= MRVL_BA_MAX_TID || TxBa->State[Tid] != MrvlTxBaActive)
    {
        return FALSE;
    }
    TxBa->State[Tid] = MrvlTxBaTeardown;
    return TRUE;
}

BOOLEAN
MrvlTxBaNextTeardown(
    _Inout_ PMRVL_TX_BA TxBa,
    _Out_ PULONG Tid)
{
    ULONG i;

    ASSERT(TxBa != NULL);
    ASSERT(Tid != NULL);

    *Tid = 0;
    for (i = 0; i < MRVL_BA_MAX_TID; i++)
    {
        if (TxBa->State[i] == MrvlTxBaTeardown)
        {
            TxBa->State[i] = MrvlTxBaIdle;
            TxBa->Packets[i] = 0;
            *Tid = i;
            return TRUE;
        }
    }
    return FALSE;
}
