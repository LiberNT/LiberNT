/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SDIO packet service: command responses, events, receive and transmit
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mrvlwifi.h"

#define NDEBUG
#include <debug.h>

#define MRVL_NBL_LINK(_Nbl) ((PLIST_ENTRY)&(_Nbl)->MiniportReserved[0])

C_ASSERT(sizeof(LIST_ENTRY) <= sizeof(((PNET_BUFFER_LIST)0)->MiniportReserved));

BOOLEAN
MrvlIsAssociated(
    _In_ PMRVL_ADAPTER Adapter)
{
    BOOLEAN Associated;

    NdisAcquireSpinLock(&Adapter->Lock);
    Associated = Adapter->Associated;
    NdisReleaseSpinLock(&Adapter->Lock);
    return Associated;
}

VOID
MrvlIoWake(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    KeSetEvent(&Adapter->ServiceWake, IO_NO_INCREMENT, FALSE);
}

VOID
NTAPI
MrvlIoCardInterrupt(
    _In_ PVOID Context,
    _In_ ULONG InterruptType)
{
    PMRVL_ADAPTER Adapter = Context;

    ASSERT(Adapter != NULL);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    UNREFERENCED_PARAMETER(InterruptType);

    InterlockedExchange(&Adapter->CardInterruptPending, 1);
    MrvlIoWake(Adapter);
}

static
VOID
MrvlIoReorderUpdated(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    LONG Pending = Adapter->Reorder.Buffered != 0;

    ASSERT(MRVL_CMD_LOCK_HELD(Adapter));

    if (InterlockedExchange(&Adapter->ReorderPending, Pending) == 0 && Pending)
    {
        MrvlIoWake(Adapter);
    }
}

static
VOID
MrvlIoResetReorderLocked(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    ASSERT(MRVL_CMD_LOCK_HELD(Adapter));

    MrvlReorderReset(&Adapter->Reorder);
    MrvlTxBaReset(&Adapter->TxBa, FALSE);
    Adapter->PendingAddbaCount = 0;
    Adapter->PendingDelba = 0;
    MrvlIoReorderUpdated(Adapter);
}

VOID
MrvlIoResetReorder(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeWaitForSingleObject(&Adapter->CmdLock, Executive, KernelMode, FALSE, NULL);
    MrvlIoResetReorderLocked(Adapter);
    KeReleaseMutex(&Adapter->CmdLock, FALSE);
}

VOID
MrvlIoStartTxBa(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ BOOLEAN Ht)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeWaitForSingleObject(&Adapter->CmdLock, Executive, KernelMode, FALSE, NULL);
    MrvlTxBaReset(&Adapter->TxBa, Ht);
    KeReleaseMutex(&Adapter->CmdLock, FALSE);
}

static
VOID
MrvlIoHandleBlockAckEvent(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ ULONG EventId,
    _In_reads_bytes_(Length) const UCHAR *Body,
    _In_ ULONG Length)
{
    MRVL_BA_REQUEST Request;
    UCHAR Peer[MRVL_ADDRESS_LENGTH];
    ULONG Tid;
    BOOLEAN Flag;

    ASSERT(MRVL_CMD_LOCK_HELD(Adapter));
    ASSERT(Adapter->PendingAddbaCount <= MRVL_BA_PENDING_MAX);

    switch (EventId)
    {
        case MRVL_EVENT_ADDBA:
            if (!NT_SUCCESS(MrvlBaParseAddba(Body, Length, &Request)))
            {
                DPRINT1("MRVL: malformed ADDBA event\n");
                return;
            }
            if (Adapter->PendingAddbaCount == MRVL_BA_PENDING_MAX)
            {
                DPRINT1("MRVL: ADDBA request dropped, %lu pending\n", Adapter->PendingAddbaCount);
                return;
            }
            Adapter->PendingAddba[Adapter->PendingAddbaCount++] = Request;
            break;
        case MRVL_EVENT_DELBA:
            if (!NT_SUCCESS(MrvlBaParseDelba(Body, Length, &Tid, &Flag)))
            {
                DPRINT1("MRVL: malformed DELBA event\n");
                return;
            }
            if (Flag)
            {
                MrvlReorderStop(&Adapter->Reorder, Tid);
            }
            else
            {
                MrvlTxBaStop(&Adapter->TxBa, Tid);
            }
            MrvlIoReorderUpdated(Adapter);
            return;
        case MRVL_EVENT_BA_STREAM_TIMEOUT:
            if (!NT_SUCCESS(MrvlBaParseTimeout(Body, Length, &Tid, Peer, &Flag)))
            {
                DPRINT1("MRVL: malformed block ack timeout event\n");
                return;
            }
            if (Tid >= MRVL_BA_MAX_TID)
            {
                return;
            }
            if (Flag)
            {
                if (!MrvlTxBaTimeout(&Adapter->TxBa, Tid))
                {
                    return;
                }
                break;
            }
            MrvlReorderStop(&Adapter->Reorder, Tid);
            MrvlIoReorderUpdated(Adapter);
            RtlCopyMemory(Adapter->PendingDelbaPeer[Tid], Peer, MRVL_ADDRESS_LENGTH);
            Adapter->PendingDelba |= (UCHAR)(1 << Tid);
            break;
        default:
            ASSERT(FALSE);
            return;
    }
    InterlockedOr(&Adapter->EventFlags, MRVL_EVT_BLOCK_ACK);
    MrvlIoWake(Adapter);
}

static
VOID
MrvlIoHandleEvent(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length)
{
    ULONG EventId;

    ASSERT(MRVL_CMD_LOCK_HELD(Adapter));

    if (!NT_SUCCESS(MrvlEventParse(Packet, Length, &EventId)))
    {
        DPRINT1("MRVL: malformed event packet\n");
        return;
    }

    switch (EventId)
    {
        case MRVL_EVENT_LINK_LOST:
        case MRVL_EVENT_DEAUTHENTICATED:
        case MRVL_EVENT_DISASSOCIATED:
        case MRVL_EVENT_CHANNEL_SWITCH:
            DPRINT("MRVL: event %lu, connection lost\n", EventId);
            NdisAcquireSpinLock(&Adapter->Lock);
            if (Adapter->Associated)
            {
                Adapter->Associated = FALSE;
                Adapter->DisconnectEvent = EventId;
                Adapter->DisconnectReason = MrvlEventReason(Packet, Length);
                InterlockedOr(&Adapter->EventFlags, MRVL_EVT_DISCONNECT);
            }
            NdisReleaseSpinLock(&Adapter->Lock);
            MrvlIoResetReorderLocked(Adapter);
            MrvlIoWake(Adapter);
            break;
        case MRVL_EVENT_ADDBA:
        case MRVL_EVENT_DELBA:
        case MRVL_EVENT_BA_STREAM_TIMEOUT:
            MrvlIoHandleBlockAckEvent(Adapter, EventId, Packet + MRVL_EVENT_HDR_LEN,
                                      (ULONG)(Packet[0] | (Packet[1] << 8)) - MRVL_EVENT_HDR_LEN);
            break;
        case MRVL_EVENT_PS_SLEEP:
        case MRVL_EVENT_PS_AWAKE:
            MrvlPsHandleEvent(Adapter, EventId);
            break;
        default:
            DPRINT("MRVL: event 0x%lx ignored\n", EventId);
            break;
    }
}

VOID
MrvlIoDeliverRx(
    _In_ PVOID Context,
    _In_ PVOID Packet)
{
    PMRVL_ADAPTER Adapter = Context;
    PNET_BUFFER_LIST Nbl = Packet;

    ASSERT(NET_BUFFER_LIST_NEXT_NBL(Nbl) == NULL);

    NdisAcquireSpinLock(&Adapter->Lock);
    ASSERT(Adapter->OutstandingRx > 0);
    if (Adapter->RxTail != NULL)
    {
        NET_BUFFER_LIST_NEXT_NBL(Adapter->RxTail) = Nbl;
    }
    else
    {
        Adapter->RxHead = Nbl;
    }
    Adapter->RxTail = Nbl;
    Adapter->RxCount++;
    NdisReleaseSpinLock(&Adapter->Lock);
    InterlockedIncrement64(&Adapter->RxOkCount);
}

VOID
MrvlIoDiscardRx(
    _In_ PVOID Context,
    _In_ PVOID Packet)
{
    PNET_BUFFER_LIST Nbl = Packet;

    ASSERT(NET_BUFFER_LIST_NEXT_NBL(Nbl) == NULL);
    MrvlIoReturnNbls(Context, Nbl);
}

static
PNET_BUFFER_LIST
MrvlIoRxNbl(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ PMRVL_RX_BUF Rb,
    _In_ ULONG FrameLength,
    _In_ LONG Rssi)
{
    PNET_BUFFER_LIST Nbl;

    ASSERT(Rb != NULL);
    ASSERT(FrameLength != 0);
    ASSERT(FrameLength <= sizeof(Rb->Frame));

    Rb->Mdl = IoAllocateMdl(Rb->Frame, FrameLength, FALSE, FALSE, NULL);
    if (Rb->Mdl == NULL)
    {
        MrvlFree(Rb);
        return NULL;
    }
    MmBuildMdlForNonPagedPool(Rb->Mdl);
    Nbl = NdisAllocateNetBufferAndNetBufferList(Adapter->RxNblPool, 0, 0, Rb->Mdl, 0, FrameLength);
    if (Nbl == NULL)
    {
        IoFreeMdl(Rb->Mdl);
        MrvlFree(Rb);
        return NULL;
    }

    Rb->Context.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Rb->Context.Header.Revision = DOT11_EXTSTA_RECV_CONTEXT_REVISION_1;
    Rb->Context.Header.Size = sizeof(Rb->Context);
    Rb->Context.uChCenterFrequency = 0;
    Rb->Context.usNumberOfMPDUsReceived = 1;
    Rb->Context.lRSSI = Rssi;
    Nbl->MiniportReserved[0] = Rb;
    Nbl->SourceHandle = Adapter->MiniportAdapterHandle;
    NET_BUFFER_LIST_STATUS(Nbl) = NDIS_STATUS_SUCCESS;
    NET_BUFFER_LIST_NEXT_NBL(Nbl) = NULL;
    NET_BUFFER_LIST_INFO(Nbl, MediaSpecificInformation) = &Rb->Context;

    NdisAcquireSpinLock(&Adapter->Lock);
    ASSERT(Adapter->OutstandingRx >= 0);
    if (Adapter->OutstandingRx++ == 0)
    {
        KeResetEvent(&Adapter->RxDrained);
    }
    NdisReleaseSpinLock(&Adapter->Lock);
    return Nbl;
}

static
VOID
MrvlIoHandleAmsdu(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length,
    _In_reads_bytes_(MRVL_ADDRESS_LENGTH) const UCHAR *Bssid,
    _In_ LONG Rssi)
{
    PMRVL_RX_BUF Rb;
    PNET_BUFFER_LIST Nbl;
    ULONG FrameLength;
    ULONG Offset = 0;
    ULONG Count = 0;
    ULONG i;
    NTSTATUS Status;

    ASSERT(MRVL_CMD_LOCK_HELD(Adapter));

    while ((Status = MrvlFrameAmsduNext(Packet, Length, Bssid, &Offset, NULL, 0, &FrameLength)) == STATUS_SUCCESS)
    {
        Count++;
    }
    if (Status != STATUS_NO_MORE_ENTRIES)
    {
        DPRINT1("MRVL: bad A-MSDU packet (0x%08lx)\n", Status);
        return;
    }
    ASSERT(Count != 0);

    Offset = 0;
    for (i = 0; i < Count; i++)
    {
        Rb = MrvlAllocate(sizeof(*Rb));
        if (Rb == NULL)
        {
            return;
        }
        Status = MrvlFrameAmsduNext(Packet, Length, Bssid, &Offset, Rb->Frame, sizeof(Rb->Frame), &FrameLength);
        ASSERT(Status == STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
        {
            MrvlFree(Rb);
            return;
        }
        Nbl = MrvlIoRxNbl(Adapter, Rb, FrameLength, Rssi);
        if (Nbl == NULL)
        {
            return;
        }
        MrvlIoDeliverRx(Adapter, Nbl);
    }
}

static
VOID
MrvlIoHandleData(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length)
{
    PMRVL_RX_BUF Rb;
    PNET_BUFFER_LIST Nbl;
    MRVL_RX_INFO Info;
    MRVL_RX_PD Pd;
    UCHAR Bssid[MRVL_ADDRESS_LENGTH];
    ULONG FrameLength;
    LONG Rssi;
    NTSTATUS Status;

    ASSERT(MRVL_CMD_LOCK_HELD(Adapter));

    Status = MrvlFrameRxPd(Packet, Length, &Pd);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("MRVL: bad data packet (0x%08lx)\n", Status);
        return;
    }

    NdisAcquireSpinLock(&Adapter->Lock);
    RtlCopyMemory(Bssid, Adapter->ConnectedBssid, sizeof(Bssid));
    Rssi = Adapter->ConnectedRssi;
    if (!Adapter->Associated || Adapter->Paused != 0 || Adapter->Halting != 0)
    {
        NdisReleaseSpinLock(&Adapter->Lock);
        return;
    }
    NdisReleaseSpinLock(&Adapter->Lock);

    if (Pd.PktType == MRVL_RX_PKT_TYPE_BAR)
    {
        MrvlReorderBar(&Adapter->Reorder, Pd.Priority, Pd.Seq);
        MrvlIoReorderUpdated(Adapter);
        return;
    }
    if (Pd.PktType == MRVL_RX_PKT_TYPE_AMSDU)
    {
        MrvlIoHandleAmsdu(Adapter, Packet, Length, Bssid, Rssi);
        return;
    }

    Rb = MrvlAllocate(sizeof(*Rb));
    if (Rb == NULL)
    {
        return;
    }
    Status = MrvlFrameParseRx(Packet, Length, Bssid, Rb->Frame, sizeof(Rb->Frame), &FrameLength, &Info);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("MRVL: bad data packet (0x%08lx)\n", Status);
        MrvlFree(Rb);
        return;
    }

    Nbl = MrvlIoRxNbl(Adapter, Rb, FrameLength, Rssi);
    if (Nbl == NULL)
    {
        return;
    }

    if ((Rb->Frame[4] & 0x01) == 0)
    {
        MrvlReorderRx(&Adapter->Reorder, Pd.Priority, Pd.Seq, Nbl, KeQueryInterruptTime());
        MrvlIoReorderUpdated(Adapter);
    }
    else
    {
        MrvlIoDeliverRx(Adapter, Nbl);
    }
}

static
NTSTATUS
MrvlIoPortLength(
    _In_ PMRVL_ADAPTER Adapter,
    _In_ ULONG Port,
    _Out_ PULONG Length)
{
    ULONG ReadLength = MrvlPortsRdLength(Adapter->MpRegs, Port);
    ULONG MaxLength = Port == MRVL_CTRL_PORT ? MRVL_FW_UPLD_SIZE : MRVL_RX_DATA_MAX;

    *Length = 0;
    if (ReadLength <= MRVL_SDIO_HDR_LEN || ReadLength > MaxLength)
    {
        DPRINT1("MRVL: port %lu length %lu out of range\n", Port, ReadLength);
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    *Length = ((ReadLength + MRVL_SDIO_BLOCK_SIZE - 1) / MRVL_SDIO_BLOCK_SIZE) * MRVL_SDIO_BLOCK_SIZE;
    return STATUS_SUCCESS;
}

static
NTSTATUS
MrvlIoReadPacket(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ ULONG Port,
    _Out_writes_bytes_(MRVL_FW_SCRATCH_SIZE) PUCHAR Buffer,
    _Out_ PULONG Length)
{
    NTSTATUS Status;

    Status = MrvlIoPortLength(Adapter, Port, Length);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    return MrvlSdioReadPort(&Adapter->Sdio, Adapter->IoPort + Port, Buffer, *Length);
}

static
NTSTATUS
MrvlIoReadAggr(
    _Inout_ PMRVL_ADAPTER Adapter,
    _Inout_ PMRVL_RX_AGGR Aggr)
{
    NTSTATUS Status;
    ULONG Offset = 0;
    ULONG i;

    ASSERT(Aggr->Count <= MRVL_RX_AGGR_MAX_PACKETS);
    ASSERT(Aggr->Length <= MRVL_RX_AGGR_BUFFER_SIZE);

    if (Aggr->Count == 0)
    {
        return STATUS_SUCCESS;
    }

    Status = MrvlSdioReadPort(&Adapter->Sdio, MrvlRxAggrAddress(Aggr, Adapter->IoPort), Adapter->RxBuffer, Aggr->Length);
    if (NT_SUCCESS(Status))
    {
        for (i = 0; i < Aggr->Count; i++)
        {
            const UCHAR *Packet = Adapter->RxBuffer + Offset;

            ASSERT(Offset + Aggr->Lengths[i] <= Aggr->Length);
            if (Packet[2] == MRVL_SDIO_TYPE_DATA)
            {
                MrvlIoHandleData(Adapter, Packet, Aggr->Lengths[i]);
            }
            else
            {
                DPRINT1("MRVL: data port %lu packet of type %u dropped\n",
                        (Aggr->StartPort + i) & (MRVL_MAX_PORTS - 1), Packet[2]);
            }
            Offset += Aggr->Lengths[i];
        }
        ASSERT(Offset == Aggr->Length);
    }
    MrvlRxAggrReset(Aggr);
    return Status;
}

static
VOID
MrvlIoHandleControl(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ ULONG Length,
    _Inout_ PBOOLEAN GotResponse)
{
    ASSERT(MRVL_CMD_LOCK_HELD(Adapter));

    switch (Adapter->RespBuffer[2])
    {
        case MRVL_SDIO_TYPE_CMD:
            if (!MrvlPsHandleResponse(Adapter, Adapter->RespBuffer, Length))
            {
                *GotResponse = TRUE;
            }
            break;
        case MRVL_SDIO_TYPE_EVENT:
            MrvlIoHandleEvent(Adapter, Adapter->RespBuffer, Length);
            break;
        default:
            DPRINT1("MRVL: control port packet of type %u dropped\n", Adapter->RespBuffer[2]);
            break;
    }
}

NTSTATUS
MrvlIoDrain(
    _Inout_ PMRVL_ADAPTER Adapter,
    _Out_ PBOOLEAN GotResponse)
{
    MRVL_RX_AGGR Aggr;
    NTSTATUS Status;
    ULONG Port;
    ULONG Length;
    BOOLEAN Aggregate;

    ASSERT(Adapter != NULL);
    ASSERT(GotResponse != NULL);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);

    *GotResponse = FALSE;
    MrvlRxAggrReset(&Aggr);
    Aggregate = (Adapter->IoPort & MRVL_RX_AGGR_ADDR_MASK) == 0;

    Status = MrvlSdioReadRegs(&Adapter->Sdio, Adapter->MpRegs);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    MrvlPortsLoadRdBitmap(&Adapter->Ports, Adapter->MpRegs);

    for (;;)
    {
        Status = MrvlPortsGetRdPort(&Adapter->Ports, &Port);
        if (Status == STATUS_NO_MORE_ENTRIES)
        {
            return MrvlIoReadAggr(Adapter, &Aggr);
        }
        ASSERT(NT_SUCCESS(Status));

        if (Port == MRVL_CTRL_PORT)
        {
            Status = MrvlIoReadPacket(Adapter, Port, Adapter->RespBuffer, &Length);
            if (!NT_SUCCESS(Status))
            {
                return Status;
            }
            MrvlIoHandleControl(Adapter, Length, GotResponse);
        }
        else
        {
            Status = MrvlIoPortLength(Adapter, Port, &Length);
            if (!NT_SUCCESS(Status))
            {
                return Status;
            }
            if (!MrvlRxAggrAdd(&Aggr, Port, Length))
            {
                Status = MrvlIoReadAggr(Adapter, &Aggr);
                if (!NT_SUCCESS(Status))
                {
                    return Status;
                }
                ASSERT(Aggr.Count == 0);
                (VOID)MrvlRxAggrAdd(&Aggr, Port, Length);
                ASSERT(Aggr.Count == 1);
            }
            if (Aggr.Count == MRVL_RX_AGGR_MAX_PACKETS || !Aggregate)
            {
                Status = MrvlIoReadAggr(Adapter, &Aggr);
                if (!NT_SUCCESS(Status))
                {
                    return Status;
                }
            }
        }
    }
}

VOID
MrvlIoIndicateRx(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    PNET_BUFFER_LIST Head;
    ULONG Count;

    NdisAcquireSpinLock(&Adapter->Lock);
    Head = Adapter->RxHead;
    Count = Adapter->RxCount;
    Adapter->RxHead = NULL;
    Adapter->RxTail = NULL;
    Adapter->RxCount = 0;
    NdisReleaseSpinLock(&Adapter->Lock);

    if (Head == NULL)
    {
        return;
    }
    if (Adapter->Paused != 0 || Adapter->Halting != 0)
    {
        MrvlIoReturnNbls(Adapter, Head);
        return;
    }
    NdisMIndicateReceiveNetBufferLists(Adapter->MiniportAdapterHandle, Head, NDIS_DEFAULT_PORT_NUMBER, Count, 0);
}

VOID
MrvlIoReturnNbls(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ PNET_BUFFER_LIST NetBufferLists)
{
    PNET_BUFFER_LIST Nbl = NetBufferLists;

    while (Nbl != NULL)
    {
        PNET_BUFFER_LIST Next = NET_BUFFER_LIST_NEXT_NBL(Nbl);
        PMRVL_RX_BUF Rb = Nbl->MiniportReserved[0];

        ASSERT(Rb != NULL);
        NdisFreeNetBufferList(Nbl);
        IoFreeMdl(Rb->Mdl);
        MrvlFree(Rb);

        NdisAcquireSpinLock(&Adapter->Lock);
        ASSERT(Adapter->OutstandingRx > 0);
        if (--Adapter->OutstandingRx == 0)
        {
            KeSetEvent(&Adapter->RxDrained, IO_NO_INCREMENT, FALSE);
        }
        NdisReleaseSpinLock(&Adapter->Lock);
        Nbl = Next;
    }
}

static
VOID
MrvlIoCountTx(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ USHORT EtherType)
{
    ASSERT(MRVL_CMD_LOCK_HELD(Adapter));

    if (EtherType != MRVL_ETHERTYPE_EAPOL &&
        MrvlTxBaCount(&Adapter->TxBa, Adapter->TxWire[MRVL_SDIO_HDR_LEN + MRVL_TXPD_PRIORITY_OFFSET]))
    {
        InterlockedOr(&Adapter->EventFlags, MRVL_EVT_BLOCK_ACK);
    }
}

static
VOID
MrvlIoProcessBlockAck(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    UCHAR Body[MRVL_BA_ADDBA_RSP_LENGTH];
    UCHAR Response[MRVL_BA_ADDBA_RSP_LENGTH];
    UCHAR Peer[MRVL_ADDRESS_LENGTH];
    MRVL_BA_REQUEST Request;
    ULONG ResponseLength;
    ULONG Tid;
    USHORT WinSize;
    USHORT BaStatus;
    BOOLEAN Associated;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    for (;;)
    {
        KeWaitForSingleObject(&Adapter->CmdLock, Executive, KernelMode, FALSE, NULL);
        ASSERT(Adapter->PendingAddbaCount <= MRVL_BA_PENDING_MAX);
        if (Adapter->PendingDelba != 0)
        {
            for (Tid = 0; (Adapter->PendingDelba & (1 << Tid)) == 0; Tid++);
            ASSERT(Tid < MRVL_BA_MAX_TID);
            Adapter->PendingDelba &= (UCHAR)~(1 << Tid);
            MrvlBaBuildDelba(Tid, Adapter->PendingDelbaPeer[Tid], FALSE, MRVL_BA_REASON_TIMEOUT, Body);
            KeReleaseMutex(&Adapter->CmdLock, FALSE);

            DPRINT("MRVL: block ack TID %lu timed out\n", Tid);
            Status = MrvlCmdExchange(Adapter, MRVL_CMD_11N_DELBA, Body, MRVL_BA_DELBA_LENGTH, NULL, 0, NULL);
            if (!NT_SUCCESS(Status))
            {
                DPRINT1("MRVL: DELBA TID %lu failed (0x%08lx)\n", Tid, Status);
            }
            continue;
        }
        if (MrvlTxBaNextTeardown(&Adapter->TxBa, &Tid))
        {
            NdisAcquireSpinLock(&Adapter->Lock);
            RtlCopyMemory(Peer, Adapter->ConnectedBssid, sizeof(Peer));
            NdisReleaseSpinLock(&Adapter->Lock);
            MrvlBaBuildDelba(Tid, Peer, TRUE, MRVL_BA_REASON_TIMEOUT, Body);
            KeReleaseMutex(&Adapter->CmdLock, FALSE);

            DPRINT("MRVL: transmit block ack TID %lu timed out\n", Tid);
            Status = MrvlCmdExchange(Adapter, MRVL_CMD_11N_DELBA, Body, MRVL_BA_DELBA_LENGTH, NULL, 0, NULL);
            if (!NT_SUCCESS(Status))
            {
                DPRINT1("MRVL: DELBA TID %lu failed (0x%08lx)\n", Tid, Status);
            }
            continue;
        }
        if (Adapter->PendingAddbaCount == 0)
        {
            NdisAcquireSpinLock(&Adapter->Lock);
            RtlCopyMemory(Peer, Adapter->ConnectedBssid, sizeof(Peer));
            Associated = Adapter->Associated;
            NdisReleaseSpinLock(&Adapter->Lock);
            if (!Associated || !MrvlTxBaNextRequest(&Adapter->TxBa, Peer, &Tid, Body))
            {
                KeReleaseMutex(&Adapter->CmdLock, FALSE);
                break;
            }
            KeReleaseMutex(&Adapter->CmdLock, FALSE);

            Status = MrvlCmdExchange(Adapter, MRVL_CMD_11N_ADDBA_REQ, Body, MRVL_BA_ADDBA_REQ_LENGTH,
                                     Response, sizeof(Response), &ResponseLength);
            if (!NT_SUCCESS(Status))
            {
                ResponseLength = 0;
            }
            KeWaitForSingleObject(&Adapter->CmdLock, Executive, KernelMode, FALSE, NULL);
            MrvlTxBaRequestDone(&Adapter->TxBa, Tid, Status, Response, ResponseLength);
            if (Adapter->TxBa.State[Tid] != MrvlTxBaActive)
            {
                DPRINT1("MRVL: transmit block ack TID %lu not set up (0x%08lx), result %u, status %u\n", Tid, Status,
                        ResponseLength >= MRVL_BA_ADDBA_RSP_LENGTH ? Response[0] : 0,
                        ResponseLength >= MRVL_BA_ADDBA_RSP_LENGTH ? Response[8] | (Response[9] << 8) : 0);
            }
            KeReleaseMutex(&Adapter->CmdLock, FALSE);
            continue;
        }
        Request = Adapter->PendingAddba[0];
        Adapter->PendingAddbaCount--;
        RtlMoveMemory(&Adapter->PendingAddba[0], &Adapter->PendingAddba[1],
                      Adapter->PendingAddbaCount * sizeof(Adapter->PendingAddba[0]));

        Tid = (Request.Param & MRVL_BA_PARAM_TID_MASK) >> MRVL_BA_PARAM_TID_SHIFT;
        BaStatus = MrvlBaBuildAddbaRsp(&Request, Body, &WinSize);
        NdisAcquireSpinLock(&Adapter->Lock);
        Associated = Adapter->Associated;
        NdisReleaseSpinLock(&Adapter->Lock);
        if (BaStatus == MRVL_BA_STATUS_SUCCESS && Associated)
        {
            MrvlReorderStart(&Adapter->Reorder, Tid, Request.Ssn, WinSize);
            MrvlIoReorderUpdated(Adapter);
        }
        KeReleaseMutex(&Adapter->CmdLock, FALSE);

        DPRINT("MRVL: ADDBA TID %lu SSN %u window %u, status %u\n", Tid, Request.Ssn, WinSize, BaStatus);
        Status = MrvlCmdExchange(Adapter, MRVL_CMD_11N_ADDBA_RSP, Body, sizeof(Body), Response, sizeof(Response), &ResponseLength);
        if (NT_SUCCESS(Status))
        {
            Status = MrvlBaParseAddbaRsp(Response, ResponseLength);
        }
        if (!NT_SUCCESS(Status) && BaStatus == MRVL_BA_STATUS_SUCCESS)
        {
            DPRINT1("MRVL: ADDBA response TID %lu failed (0x%08lx)\n", Tid, Status);
            KeWaitForSingleObject(&Adapter->CmdLock, Executive, KernelMode, FALSE, NULL);
            MrvlReorderStop(&Adapter->Reorder, Tid);
            MrvlIoReorderUpdated(Adapter);
            KeReleaseMutex(&Adapter->CmdLock, FALSE);
        }
    }
}

VOID
MrvlIoProcessEvents(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeWaitForSingleObject(&Adapter->EventLock, Executive, KernelMode, FALSE, NULL);
    if ((InterlockedAnd(&Adapter->EventFlags, ~MRVL_EVT_DISCONNECT) & MRVL_EVT_DISCONNECT) != 0)
    {
        MrvlConnectionLost(Adapter);
    }
    if ((InterlockedAnd(&Adapter->EventFlags, ~MRVL_EVT_BLOCK_ACK) & MRVL_EVT_BLOCK_ACK) != 0)
    {
        MrvlIoProcessBlockAck(Adapter);
    }
    KeReleaseMutex(&Adapter->EventLock, FALSE);
}

static
NDIS_STATUS
MrvlIoSendOne(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ PNET_BUFFER Nb)
{
    ULONG FrameLength = NET_BUFFER_DATA_LENGTH(Nb);
    PUCHAR Frame;
    ULONG WireLength;
    ULONG Port = 0;
    ULONG Tries;
    USHORT EtherType;
    BOOLEAN Got;
    NTSTATUS Status;

    if (FrameLength > MRVL_RX_FRAME_MAX)
    {
        return NDIS_STATUS_INVALID_LENGTH;
    }
    if (!MrvlIsAssociated(Adapter))
    {
        return NDIS_STATUS_MEDIA_DISCONNECTED;
    }
    Frame = NdisGetDataBuffer(Nb, FrameLength, Adapter->TxFrame, 1, 0);
    if (Frame == NULL)
    {
        return NDIS_STATUS_RESOURCES;
    }
    Status = MrvlFrameBuildTx(Adapter->TxWire, MRVL_CMD_WIRE_MAX, Frame, FrameLength, &WireLength, &EtherType);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("MRVL: unsupported transmit frame of %lu bytes (0x%08lx)\n", FrameLength, Status);
        return NDIS_STATUS_INVALID_DATA;
    }

    for (Tries = 0; Tries < MRVL_TX_PORT_TRIES; Tries++)
    {
        Status = MrvlIoDrain(Adapter, &Got);
        if (!NT_SUCCESS(Status))
        {
            return NDIS_STATUS_FAILURE;
        }
        MrvlPortsLoadWrBitmap(&Adapter->Ports, Adapter->MpRegs);
        if (NT_SUCCESS(MrvlPortsGetWrPort(&Adapter->Ports, &Port)))
        {
            break;
        }
        MrvlSdioOps.Delay(&Adapter->Sdio, 500);
    }
    if (Tries == MRVL_TX_PORT_TRIES)
    {
        DPRINT1("MRVL: no transmit port\n");
        return NDIS_STATUS_RESOURCES;
    }

    Status = MrvlSdioOps.WritePort(&Adapter->Sdio, Adapter->IoPort + Port, Adapter->TxWire, WireLength);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("MRVL: transmit write failed (0x%08lx)\n", Status);
        MrvlPortsReleaseWrPort(&Adapter->Ports, Port);
        return NDIS_STATUS_FAILURE;
    }
    MrvlIoCountTx(Adapter, EtherType);
    return NDIS_STATUS_SUCCESS;
}

static
VOID
MrvlIoCompleteSend(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ PNET_BUFFER_LIST Nbl,
    _In_ NDIS_STATUS Status)
{
    NET_BUFFER_LIST_NEXT_NBL(Nbl) = NULL;
    NET_BUFFER_LIST_STATUS(Nbl) = Status;
    if (Status == NDIS_STATUS_SUCCESS)
    {
        InterlockedIncrement64(&Adapter->TxOkCount);
    }
    else
    {
        InterlockedIncrement64(&Adapter->TxErrCount);
    }
    NdisMSendNetBufferListsComplete(Adapter->MiniportAdapterHandle, Nbl,
                                    KeGetCurrentIrql() == DISPATCH_LEVEL ? NDIS_SEND_COMPLETE_FLAGS_DISPATCH_LEVEL : 0);
}

static
PNET_BUFFER_LIST
MrvlIoDequeueSend(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    PNET_BUFFER_LIST Nbl = NULL;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->TxLock, &OldIrql);
    if (!IsListEmpty(&Adapter->TxQueue))
    {
        PLIST_ENTRY Entry = RemoveHeadList(&Adapter->TxQueue);

        Nbl = CONTAINING_RECORD(Entry, NET_BUFFER_LIST, MiniportReserved);
    }
    KeReleaseSpinLock(&Adapter->TxLock, OldIrql);
    return Nbl;
}

VOID
MrvlIoQueueSend(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ ULONG SendFlags)
{
    PNET_BUFFER_LIST Nbl = NetBufferLists;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(SendFlags);

    while (Nbl != NULL)
    {
        PNET_BUFFER_LIST Next = NET_BUFFER_LIST_NEXT_NBL(Nbl);
        NDIS_STATUS Rejected = NDIS_STATUS_SUCCESS;

        NET_BUFFER_LIST_NEXT_NBL(Nbl) = NULL;
        KeAcquireSpinLock(&Adapter->TxLock, &OldIrql);
        if (Adapter->Halting != 0)
        {
            Rejected = NDIS_STATUS_FAILURE;
        }
        else if (Adapter->Paused != 0)
        {
            Rejected = NDIS_STATUS_PAUSED;
        }
        else
        {
            InsertTailList(&Adapter->TxQueue, MRVL_NBL_LINK(Nbl));
        }
        KeReleaseSpinLock(&Adapter->TxLock, OldIrql);
        if (Rejected != NDIS_STATUS_SUCCESS)
        {
            MrvlIoCompleteSend(Adapter, Nbl, Rejected);
        }
        Nbl = Next;
    }
    MrvlIoWake(Adapter);
}

static
BOOLEAN
MrvlIoSendPending(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    BOOLEAN Pending;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->TxLock, &OldIrql);
    Pending = !IsListEmpty(&Adapter->TxQueue);
    KeReleaseSpinLock(&Adapter->TxLock, OldIrql);
    return Pending;
}

VOID
MrvlIoFailQueuedSends(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ NDIS_STATUS Status)
{
    PNET_BUFFER_LIST Nbl;

    while ((Nbl = MrvlIoDequeueSend(Adapter)) != NULL)
    {
        MrvlIoCompleteSend(Adapter, Nbl, Status);
    }
}

static
VOID
MrvlIoServiceOnce(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    PNET_BUFFER_LIST Nbl;
    BOOLEAN Got;
    BOOLEAN Interrupted;
    NTSTATUS Status;

    KeWaitForSingleObject(&Adapter->CmdLock, Executive, KernelMode, FALSE, NULL);
    Interrupted = InterlockedExchange(&Adapter->CardInterruptPending, 0) != 0;
    if (Interrupted)
    {
        MrvlPsInterrupted(Adapter);
    }
    Status = STATUS_SUCCESS;
    Got = FALSE;
    if (Interrupted || MrvlPsCardAwake(Adapter))
    {
        Status = MrvlIoDrain(Adapter, &Got);
    }
    if (Interrupted)
    {
        MrvlSdioAcknowledgeInterrupt(&Adapter->Sdio);
    }
    if (Adapter->Reorder.Buffered != 0)
    {
        MrvlReorderExpire(&Adapter->Reorder, KeQueryInterruptTime());
        MrvlIoReorderUpdated(Adapter);
    }
    if (!NT_SUCCESS(Status) && Status != Adapter->LastIoStatus)
    {
        DPRINT1("MRVL: service poll failed (0x%08lx)\n", Status);
    }
    Adapter->LastIoStatus = Status;
    if (Got)
    {
        DPRINT1("MRVL: unexpected command response dropped\n");
    }

    while (NT_SUCCESS(Status) && Adapter->PsState == MRVL_PS_AWAKE && (Nbl = MrvlIoDequeueSend(Adapter)) != NULL)
    {
        PNET_BUFFER Nb;
        NDIS_STATUS SendStatus = NDIS_STATUS_SUCCESS;

        for (Nb = NET_BUFFER_LIST_FIRST_NB(Nbl); Nb != NULL && SendStatus == NDIS_STATUS_SUCCESS; Nb = NET_BUFFER_NEXT_NB(Nb))
        {
            SendStatus = MrvlIoSendOne(Adapter, Nb);
        }
        MrvlIoCompleteSend(Adapter, Nbl, SendStatus);
    }
    if (NT_SUCCESS(Status))
    {
        Status = MrvlPsServiceLocked(Adapter, MrvlIoSendPending(Adapter), KeQueryInterruptTime());
    }
    if (!NT_SUCCESS(Status))
    {
        MrvlIoFailQueuedSends(Adapter, NDIS_STATUS_FAILURE);
    }
    KeReleaseMutex(&Adapter->CmdLock, FALSE);

    MrvlIoIndicateRx(Adapter);
    MrvlIoProcessEvents(Adapter);
}

static
BOOLEAN
MrvlIoNeedsPoll(
    _In_ PMRVL_ADAPTER Adapter)
{
    return Adapter->ReorderPending != 0 || Adapter->PsState == MRVL_PS_WAKING;
}

static
VOID
NTAPI
MrvlIoServiceThread(
    _In_ PVOID Context)
{
    PMRVL_ADAPTER Adapter = Context;
    PVOID Events[2];
    LARGE_INTEGER ExpirePoll;
    NTSTATUS Status;

    Events[0] = &Adapter->ServiceStop;
    Events[1] = &Adapter->ServiceWake;
    ExpirePoll.QuadPart = -(LONGLONG)MRVL_BA_EXPIRE_POLL_100NS;

    for (;;)
    {
        Status = KeWaitForMultipleObjects(2, Events, WaitAny, Executive, KernelMode, FALSE,
                                          MrvlIoNeedsPoll(Adapter) ? &ExpirePoll : NULL, NULL);
        ASSERT(Status == STATUS_WAIT_0 || Status == STATUS_WAIT_1 || Status == STATUS_TIMEOUT);
        if (Status == STATUS_WAIT_0)
        {
            break;
        }
        MrvlIoServiceOnce(Adapter);
    }
    PsTerminateSystemThread(STATUS_SUCCESS);
}

NTSTATUS
MrvlIoStart(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    HANDLE Thread;
    NTSTATUS Status;

    ASSERT(Adapter->ServiceThread == NULL);

    Status = PsCreateSystemThread(&Thread, THREAD_ALL_ACCESS, NULL, NULL, NULL, MrvlIoServiceThread, Adapter);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = ObReferenceObjectByHandle(Thread, THREAD_ALL_ACCESS, NULL, KernelMode, (PVOID *)&Adapter->ServiceThread, NULL);
    ZwClose(Thread);
    if (!NT_SUCCESS(Status))
    {
        KeSetEvent(&Adapter->ServiceStop, IO_NO_INCREMENT, FALSE);
        Adapter->ServiceThread = NULL;
    }
    return Status;
}

VOID
MrvlIoStop(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    if (Adapter->ServiceThread == NULL)
    {
        return;
    }
    KeSetEvent(&Adapter->ServiceStop, IO_NO_INCREMENT, FALSE);
    KeWaitForSingleObject(Adapter->ServiceThread, Executive, KernelMode, FALSE, NULL);
    ObDereferenceObject(Adapter->ServiceThread);
    Adapter->ServiceThread = NULL;
}
