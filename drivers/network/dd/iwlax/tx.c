/*
 * PROJECT:     LiberNT Intel Wi-Fi 6 AX201 Miniport
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Data transmit queue, management/NDIS sends and TX completion
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "iwlax.h"

#define NDEBUG
#include <debug.h>

#define IWL_DOT11_FC0_TYPE_MASK         0x0C
#define IWL_DOT11_FC0_TYPE_DATA         0x08
#define IWL_DOT11_FC0_QOS_SUBTYPE       0x80
#define IWL_DOT11_FC1_TODS              0x01
#define IWL_DOT11_FC1_FROMDS            0x02
#define IWL_DOT11_FC1_PROTECTED         0x40
#define IWL_DOT11_FC1_ORDER             0x80
#define IWL_DOT11_FCS_LENGTH            4
#define IWL_DOT11_CCMP_OVERHEAD         16

static
ULONG
IwlTxHeaderLength(
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length)
{
    ULONG HeaderLength = IWL_DOT11_HEADER_LENGTH;

    if (Length < IWL_DOT11_HEADER_LENGTH)
        return 0;

    if ((Frame[0] & IWL_DOT11_FC0_TYPE_MASK) == IWL_DOT11_FC0_TYPE_DATA)
    {
        if ((Frame[1] & (IWL_DOT11_FC1_TODS | IWL_DOT11_FC1_FROMDS)) ==
            (IWL_DOT11_FC1_TODS | IWL_DOT11_FC1_FROMDS))
        {
            HeaderLength += IWL_ADDRESS_LENGTH;
        }
        if (Frame[0] & IWL_DOT11_FC0_QOS_SUBTYPE)
        {
            HeaderLength += 2;
            if (Frame[1] & IWL_DOT11_FC1_ORDER)
                HeaderLength += 4;
        }
    }
    else if (Frame[1] & IWL_DOT11_FC1_ORDER)
    {
        HeaderLength += 4;
    }

    return HeaderLength <= Length ? HeaderLength : 0;
}

static
VOID
IwlTxUpdateByteCount(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG WritePtr,
    _In_ ULONG ByteCount,
    _In_ ULONG NumTbs)
{
    PUSHORT ByteCounts = Adapter->DataByteCounts.Va;
    ULONG Slot = WritePtr & (IWL_DATA_QUEUE_SIZE - 1);
    USHORT Entry = 0;

    ASSERT(WritePtr < IWL_TFD_QUEUE_SIZE_MAX);

    if (ByteCount != 0)
    {
        ULONG FilledTfd = FIELD_OFFSET(IWL_TFH_TFD, Tbs) + NumTbs * sizeof(IWL_TFH_TB);
        ULONG FetchChunks = (FilledTfd + 63) / 64 - 1;
        ULONG Dwords = (ByteCount + 3) / 4;

        ASSERT(Dwords < 0x1000);
        ASSERT(FetchChunks < 4);
        Entry = (USHORT)(Dwords | (FetchChunks << 12));
    }

    ByteCounts[WritePtr] = Entry;
    ByteCounts[Slot] = Entry;
    if (WritePtr < IWL_TFD_QUEUE_BC_SIZE - IWL_TFD_QUEUE_SIZE_MAX)
        ByteCounts[IWL_TFD_QUEUE_SIZE_MAX + WritePtr] = Entry;
}

static
VOID
IwlTxClearTfd(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Slot)
{
    PIWL_TFH_TFD Tfd = (PIWL_TFH_TFD)Adapter->DataTfds.Va + Slot;
    ULONG NumTbs = Tfd->NumberOfTbs & 0x1F;
    ULONG Index;

    ASSERT(Slot < IWL_DATA_QUEUE_SIZE);

    for (Index = 1; Index < NumTbs && Index < IWL_TFH_NUM_TBS; Index++)
        RtlZeroMemory(&Tfd->Tbs[Index], sizeof(Tfd->Tbs[Index]));
    Tfd->NumberOfTbs = 1;
}

static
VOID
IwlTxCompleteNbls(
    _In_ PIWL_ADAPTER Adapter,
    _In_opt_ PNET_BUFFER_LIST Nbls,
    _In_ BOOLEAN AtDispatch)
{
    if (Nbls != NULL)
    {
        NdisMSendNetBufferListsComplete(Adapter->MiniportAdapterHandle,
                                        Nbls,
                                        AtDispatch ? NDIS_SEND_COMPLETE_FLAGS_DISPATCH_LEVEL : 0);
    }
}

static
NTSTATUS
IwlTxSubmitLocked(
    _In_ PIWL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length,
    _In_ BOOLEAN Management,
    _In_ BOOLEAN Encrypt,
    _In_ BOOLEAN HighPriority)
{
    ULONG HeaderLength;
    ULONG BodyLength;
    ULONG Pad;
    ULONG WritePtr;
    ULONG Slot;
    PUCHAR Buffer;
    ULONGLONG BufferPa;
    PUCHAR FirstTb;
    ULONGLONG FirstTbPa;
    PIWL_CMD_HEADER Header;
    PIWL_TX_CMD_GEN2 TxCmd;
    PIWL_TFH_TFD Tfd;
    PUCHAR DestFrame;
    USHORT OffloadAssist;
    ULONG Flags = 0;
    ULONG RateAndFlags = 0;
    ULONG ByteCount;
    ULONG NumTbs;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (!Adapter->TxEnabled || Adapter->ErrorCauses != 0)
        return STATUS_DEVICE_NOT_READY;
    if (Adapter->TxInFlight >= IWL_DATA_QUEUE_MAX_INFLIGHT)
        return STATUS_DEVICE_BUSY;
    if (Length < IWL_DOT11_HEADER_LENGTH || Length > IWL_MAX_80211_FRAME)
        return STATUS_INVALID_PARAMETER;

    HeaderLength = IwlTxHeaderLength(Frame, Length);
    if (HeaderLength == 0 || (HeaderLength & 1) != 0 || HeaderLength > 36)
        return STATUS_INVALID_PARAMETER;

    BodyLength = Length - HeaderLength;
    Pad = (HeaderLength & 3) ? (4 - (HeaderLength & 3)) : 0;
    ASSERT(IWL_TX_HEADROOM + HeaderLength + Pad + BodyLength <= IWL_TX_SLOT_SIZE);

    WritePtr = Adapter->TxWrite;
    Slot = WritePtr & (IWL_DATA_QUEUE_SIZE - 1);
    Buffer = Adapter->DataBuffers[Slot].Va;
    BufferPa = (ULONGLONG)Adapter->DataBuffers[Slot].Pa.QuadPart;
    FirstTb = (PUCHAR)Adapter->DataFirstTbs.Va + Slot * IWL_FIRST_TB_STRIDE;
    FirstTbPa = (ULONGLONG)Adapter->DataFirstTbs.Pa.QuadPart + Slot * IWL_FIRST_TB_STRIDE;
    Tfd = (PIWL_TFH_TFD)Adapter->DataTfds.Va + Slot;

    if (Management || (Frame[4] & 0x01) != 0)
    {
        Flags |= IWL_TX_FLAGS_CMD_RATE;
        RateAndFlags = Adapter->MgmtRate;
    }
    if (!Encrypt)
        Flags |= IWL_TX_FLAGS_ENCRYPT_DIS;
    if (HighPriority)
        Flags |= IWL_TX_FLAGS_HIGH_PRI;

    OffloadAssist = IWL_TX_CMD_OFFLD_MH_SIZE((HeaderLength / 2) & IWL_TX_CMD_OFFLD_MH_MASK);
    if (Pad != 0)
        OffloadAssist |= IWL_TX_CMD_OFFLD_PAD;

    Header = (PIWL_CMD_HEADER)Buffer;
    Header->Command = IWL_TX_CMD;
    Header->Group = 0;
    Header->Sequence = QUEUE_TO_SEQ(Adapter->TxQueueId) | INDEX_TO_SEQ(WritePtr);

    TxCmd = (PIWL_TX_CMD_GEN2)(Buffer + sizeof(*Header));
    RtlZeroMemory(TxCmd, sizeof(*TxCmd));
    TxCmd->Length = (USHORT)Length;
    TxCmd->OffloadAssist = OffloadAssist;
    TxCmd->Flags = Flags;
    TxCmd->RateAndFlags = RateAndFlags;

    DestFrame = Buffer + IWL_TX_HEADROOM;
    if (Frame == DestFrame)
    {
        if (Pad != 0 && BodyLength != 0)
            RtlMoveMemory(DestFrame + HeaderLength + Pad, DestFrame + HeaderLength, BodyLength);
    }
    else
    {
        RtlCopyMemory(DestFrame, Frame, HeaderLength);
        if (BodyLength != 0)
            RtlCopyMemory(DestFrame + HeaderLength + Pad, Frame + HeaderLength, BodyLength);
    }
    if (Management)
    {
        USHORT Sequence = (USHORT)((Adapter->MgmtSequence++ & 0x0FFF) << 4);

        DestFrame[22] = (UCHAR)(Sequence & 0xFF);
        DestFrame[23] = (UCHAR)(Sequence >> 8);
    }
    if (Encrypt)
        DestFrame[1] |= IWL_DOT11_FC1_PROTECTED;
    if (Pad != 0)
        RtlZeroMemory(DestFrame + HeaderLength, Pad);

    RtlCopyMemory(FirstTb, Buffer, IWL_FIRST_TB_SIZE);

    RtlZeroMemory(Tfd, sizeof(*Tfd));
    Tfd->Tbs[0].Length = IWL_FIRST_TB_SIZE;
    Tfd->Tbs[0].Address = FirstTbPa;
    Tfd->Tbs[1].Length = (USHORT)(IWL_TX_HEADROOM + HeaderLength + Pad - IWL_FIRST_TB_SIZE);
    Tfd->Tbs[1].Address = BufferPa + IWL_FIRST_TB_SIZE;
    NumTbs = 2;
    if (BodyLength != 0)
    {
        Tfd->Tbs[2].Length = (USHORT)BodyLength;
        Tfd->Tbs[2].Address = BufferPa + IWL_TX_HEADROOM + HeaderLength + Pad;
        NumTbs = 3;
    }
    Tfd->NumberOfTbs = (USHORT)NumTbs;

    ByteCount = Length + IWL_DOT11_FCS_LENGTH + (Encrypt ? IWL_DOT11_CCMP_OVERHEAD : 0);
    IwlTxUpdateByteCount(Adapter, WritePtr, ByteCount, NumTbs);

    Adapter->TxWrite = (WritePtr + 1) & (IWL_TFD_QUEUE_SIZE_MAX - 1);
    Adapter->TxInFlight++;

    KeMemoryBarrier();
    IwlWrite32(Adapter, HBUS_TARG_WRPTR, ((ULONG)Adapter->TxQueueId << 16) | Adapter->TxWrite);
    return STATUS_SUCCESS;
}

static
ULONG
IwlLinearizeNetBuffer(
    _In_ PNET_BUFFER NetBuffer,
    _Out_writes_bytes_(MaxLength) PUCHAR Dest,
    _In_ ULONG MaxLength)
{
    PMDL Mdl = NET_BUFFER_CURRENT_MDL(NetBuffer);
    ULONG Offset = NET_BUFFER_CURRENT_MDL_OFFSET(NetBuffer);
    ULONG Remaining = NET_BUFFER_DATA_LENGTH(NetBuffer);
    ULONG Copied = 0;

    if (Remaining > MaxLength)
        return 0;

    while (Mdl != NULL && Remaining != 0)
    {
        PUCHAR Va = MmGetSystemAddressForMdlSafe(Mdl, LowPagePriority);
        ULONG MdlLength = MmGetMdlByteCount(Mdl);
        ULONG Chunk;

        if (Va == NULL)
            return 0;
        if (Offset >= MdlLength)
        {
            Offset -= MdlLength;
            Mdl = Mdl->Next;
            continue;
        }

        Chunk = min(MdlLength - Offset, Remaining);
        RtlCopyMemory(Dest + Copied, Va + Offset, Chunk);
        Copied += Chunk;
        Remaining -= Chunk;
        Offset = 0;
        Mdl = Mdl->Next;
    }

    return Remaining == 0 ? Copied : 0;
}

static
VOID
IwlTxSnapshotState(
    _In_ PIWL_ADAPTER Adapter,
    _Out_ PBOOLEAN Associated,
    _Out_ PBOOLEAN PairwiseKeyValid,
    _Out_ PBOOLEAN SecureAuth)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    *Associated = Adapter->LinkState == IwlLinkAssociated;
    *PairwiseKeyValid = Adapter->PairwiseKeyValid;
    *SecureAuth = Adapter->AuthAlgorithm != DOT11_AUTH_ALGO_80211_OPEN;
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
}

static
PNET_BUFFER_LIST
IwlTxDrainPendingLocked(
    _In_ PIWL_ADAPTER Adapter,
    _In_ BOOLEAN Associated,
    _In_ BOOLEAN PairwiseKeyValid,
    _In_ BOOLEAN SecureAuth)
{
    PNET_BUFFER_LIST CompletedHead = NULL;
    PNET_BUFFER_LIST CompletedTail = NULL;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    while (Adapter->TxPendingHead != NULL &&
           Adapter->TxEnabled &&
           Adapter->DataPathRunning &&
           !Adapter->Halting &&
           Associated &&
           Adapter->TxInFlight < IWL_DATA_QUEUE_MAX_INFLIGHT)
    {
        PNET_BUFFER_LIST Nbl = Adapter->TxPendingHead;
        PNET_BUFFER NetBuffer = NET_BUFFER_LIST_FIRST_NB(Nbl);
        PDOT11_EXTSTA_SEND_CONTEXT SendContext;
        BOOLEAN Exempt;
        BOOLEAN HighPriority;
        NDIS_STATUS NblStatus = NDIS_STATUS_SUCCESS;
        ULONG NbCount = 0;
        PNET_BUFFER Walk;

        for (Walk = NetBuffer; Walk != NULL; Walk = NET_BUFFER_NEXT_NB(Walk))
            NbCount++;
        if (NbCount > IWL_DATA_QUEUE_MAX_INFLIGHT)
        {
            Adapter->TxPendingHead = NET_BUFFER_LIST_NEXT_NBL(Nbl);
            if (Adapter->TxPendingHead == NULL)
                Adapter->TxPendingTail = NULL;
            ASSERT(Adapter->TxPendingCount != 0);
            Adapter->TxPendingCount--;
            NET_BUFFER_LIST_NEXT_NBL(Nbl) = NULL;
            NET_BUFFER_LIST_STATUS(Nbl) = NDIS_STATUS_INVALID_DATA;
            InterlockedIncrement(&Adapter->TxError);
            if (CompletedTail != NULL)
                NET_BUFFER_LIST_NEXT_NBL(CompletedTail) = Nbl;
            else
                CompletedHead = Nbl;
            CompletedTail = Nbl;
            continue;
        }
        if (Adapter->TxInFlight + NbCount > IWL_DATA_QUEUE_MAX_INFLIGHT)
            break;

        Adapter->TxPendingHead = NET_BUFFER_LIST_NEXT_NBL(Nbl);
        if (Adapter->TxPendingHead == NULL)
            Adapter->TxPendingTail = NULL;
        ASSERT(Adapter->TxPendingCount != 0);
        Adapter->TxPendingCount--;
        NET_BUFFER_LIST_NEXT_NBL(Nbl) = NULL;

        SendContext = NET_BUFFER_LIST_INFO(Nbl, MediaSpecificInformation);
        Exempt = SendContext != NULL && SendContext->usExemptionActionType == DOT11_EXEMPT_ALWAYS;
        HighPriority = Exempt || (SecureAuth && !PairwiseKeyValid);

        if (NetBuffer == NULL)
            NblStatus = NDIS_STATUS_INVALID_DATA;

        for (; NetBuffer != NULL; NetBuffer = NET_BUFFER_NEXT_NB(NetBuffer))
        {
            ULONG Slot = Adapter->TxWrite & (IWL_DATA_QUEUE_SIZE - 1);
            PUCHAR Frame = (PUCHAR)Adapter->DataBuffers[Slot].Va + IWL_TX_HEADROOM;
            ULONG Length = IwlLinearizeNetBuffer(NetBuffer, Frame, IWL_MAX_80211_FRAME);
            BOOLEAN Encrypt;
            NTSTATUS Status;

            if (Length < IWL_DOT11_HEADER_LENGTH)
            {
                InterlockedIncrement(&Adapter->TxError);
                NblStatus = NDIS_STATUS_INVALID_DATA;
                continue;
            }

            Encrypt = !Exempt && PairwiseKeyValid &&
                      (Frame[0] & IWL_DOT11_FC0_TYPE_MASK) == IWL_DOT11_FC0_TYPE_DATA &&
                      (Frame[4] & 0x01) == 0;
            Status = IwlTxSubmitLocked(Adapter, Frame, Length, FALSE, Encrypt, HighPriority);
            if (NT_SUCCESS(Status))
            {
                InterlockedIncrement(&Adapter->TxOk);
            }
            else
            {
                InterlockedIncrement(&Adapter->TxError);
                NblStatus = NDIS_STATUS_FAILURE;
            }
        }

        NET_BUFFER_LIST_STATUS(Nbl) = NblStatus;
        if (CompletedTail != NULL)
            NET_BUFFER_LIST_NEXT_NBL(CompletedTail) = Nbl;
        else
            CompletedHead = Nbl;
        CompletedTail = Nbl;
    }

    return CompletedHead;
}

NTSTATUS
IwlTxEnableQueue(
    _In_ PIWL_ADAPTER Adapter,
    _In_ USHORT QueueId,
    _In_ USHORT WritePointer)
{
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (QueueId == IWL_CMD_QUEUE_ID || QueueId >= 32 || WritePointer >= IWL_TFD_QUEUE_SIZE_MAX)
        return STATUS_INVALID_PARAMETER;

    KeAcquireSpinLock(&Adapter->TxLock, &OldIrql);
    ASSERT(!Adapter->TxEnabled);
    RtlZeroMemory(Adapter->DataTfds.Va, Adapter->DataTfds.Length);
    RtlZeroMemory(Adapter->DataByteCounts.Va, Adapter->DataByteCounts.Length);
    Adapter->TxQueueId = QueueId;
    Adapter->TxWrite = WritePointer;
    Adapter->TxTail = WritePointer;
    Adapter->TxInFlight = 0;
    Adapter->MgmtSequence = 0;
    Adapter->TxEnabled = TRUE;
    KeReleaseSpinLock(&Adapter->TxLock, OldIrql);
    return STATUS_SUCCESS;
}

VOID
IwlTxDisableQueue(
    _In_ PIWL_ADAPTER Adapter)
{
    PNET_BUFFER_LIST Pending;
    PNET_BUFFER_LIST Walk;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->TxLock, &OldIrql);
    Adapter->TxEnabled = FALSE;
    Adapter->TxInFlight = 0;
    Adapter->TxWrite = 0;
    Adapter->TxTail = 0;
    Pending = Adapter->TxPendingHead;
    Adapter->TxPendingHead = NULL;
    Adapter->TxPendingTail = NULL;
    Adapter->TxPendingCount = 0;
    KeReleaseSpinLock(&Adapter->TxLock, OldIrql);

    for (Walk = Pending; Walk != NULL; Walk = NET_BUFFER_LIST_NEXT_NBL(Walk))
        NET_BUFFER_LIST_STATUS(Walk) = NDIS_STATUS_MEDIA_DISCONNECTED;
    IwlTxCompleteNbls(Adapter, Pending, FALSE);
}

NTSTATUS
IwlTxSendManagement(
    _In_ PIWL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length)
{
    KIRQL OldIrql;
    NTSTATUS Status;

    KeAcquireSpinLock(&Adapter->TxLock, &OldIrql);
    Status = IwlTxSubmitLocked(Adapter, Frame, Length, TRUE, FALSE, TRUE);
    KeReleaseSpinLock(&Adapter->TxLock, OldIrql);
    return Status;
}

VOID
IwlTxSendNetBufferLists(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ BOOLEAN AtDispatch)
{
    PNET_BUFFER_LIST FailHead = NULL;
    PNET_BUFFER_LIST FailTail = NULL;
    PNET_BUFFER_LIST DoneHead;
    PNET_BUFFER_LIST Nbl;
    PNET_BUFFER_LIST Next;
    BOOLEAN Associated;
    BOOLEAN PairwiseKeyValid;
    BOOLEAN SecureAuth;
    KIRQL OldIrql;

    IwlTxSnapshotState(Adapter, &Associated, &PairwiseKeyValid, &SecureAuth);

    KeAcquireSpinLock(&Adapter->TxLock, &OldIrql);

    for (Nbl = NetBufferLists; Nbl != NULL; Nbl = Next)
    {
        NDIS_STATUS FailStatus = NDIS_STATUS_SUCCESS;

        Next = NET_BUFFER_LIST_NEXT_NBL(Nbl);
        NET_BUFFER_LIST_NEXT_NBL(Nbl) = NULL;

        if (!Adapter->DataPathRunning || Adapter->Halting)
            FailStatus = NDIS_STATUS_PAUSED;
        else if (!Adapter->TxEnabled || !Associated)
            FailStatus = NDIS_STATUS_MEDIA_DISCONNECTED;
        else if (Adapter->TxPendingCount >= IWL_TX_PENDING_MAX)
        {
            InterlockedIncrement(&Adapter->TxError);
            FailStatus = NDIS_STATUS_RESOURCES;
        }

        if (FailStatus != NDIS_STATUS_SUCCESS)
        {
            NET_BUFFER_LIST_STATUS(Nbl) = FailStatus;
            if (FailTail != NULL)
                NET_BUFFER_LIST_NEXT_NBL(FailTail) = Nbl;
            else
                FailHead = Nbl;
            FailTail = Nbl;
            continue;
        }

        if (Adapter->TxPendingTail != NULL)
            NET_BUFFER_LIST_NEXT_NBL(Adapter->TxPendingTail) = Nbl;
        else
            Adapter->TxPendingHead = Nbl;
        Adapter->TxPendingTail = Nbl;
        Adapter->TxPendingCount++;
    }

    DoneHead = IwlTxDrainPendingLocked(Adapter, Associated, PairwiseKeyValid, SecureAuth);
    KeReleaseSpinLock(&Adapter->TxLock, OldIrql);

    IwlTxCompleteNbls(Adapter, FailHead, AtDispatch);
    IwlTxCompleteNbls(Adapter, DoneHead, AtDispatch);
}

VOID
IwlTxFlushPending(
    _In_ PIWL_ADAPTER Adapter,
    _In_ NDIS_STATUS Status)
{
    PNET_BUFFER_LIST Pending;
    PNET_BUFFER_LIST Walk;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->TxLock, &OldIrql);
    Pending = Adapter->TxPendingHead;
    Adapter->TxPendingHead = NULL;
    Adapter->TxPendingTail = NULL;
    Adapter->TxPendingCount = 0;
    KeReleaseSpinLock(&Adapter->TxLock, OldIrql);

    for (Walk = Pending; Walk != NULL; Walk = NET_BUFFER_LIST_NEXT_NBL(Walk))
        NET_BUFFER_LIST_STATUS(Walk) = Status;
    IwlTxCompleteNbls(Adapter, Pending, FALSE);
}

VOID
IwlTxComplete(
    _In_ PIWL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ ULONG Length,
    _In_ USHORT Sequence)
{
    const IWL_TX_RESP UNALIGNED *Response = Data;
    ULONG SsnOffset;
    ULONG NextIndex;
    USHORT TxStatus;
    BOOLEAN Associated;
    BOOLEAN PairwiseKeyValid;
    BOOLEAN SecureAuth;
    PNET_BUFFER_LIST DoneHead = NULL;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (Length < sizeof(*Response))
        return;

    SsnOffset = FIELD_OFFSET(IWL_TX_RESP, Status) + (ULONG)Response->FrameCount * sizeof(ULONG);
    if (Response->FrameCount == 0 || SsnOffset + sizeof(ULONG) > Length)
        return;

    if (Response->FrameCount == 1)
    {
        TxStatus = Response->Status & IWL_TX_STATUS_MSK;
        if (TxStatus != IWL_TX_STATUS_SUCCESS && TxStatus != IWL_TX_STATUS_DIRECT_DONE)
            InterlockedIncrement(&Adapter->TxError);
    }

    NextIndex = (*(const ULONG UNALIGNED *)((const UCHAR *)Data + SsnOffset)) & (IWL_TFD_QUEUE_SIZE_MAX - 1);

    IwlTxSnapshotState(Adapter, &Associated, &PairwiseKeyValid, &SecureAuth);

    KeAcquireSpinLockAtDpcLevel(&Adapter->TxLock);
    if (Adapter->TxEnabled && SEQ_TO_QUEUE(Sequence) == Adapter->TxQueueId)
    {
        ULONG Reclaimed = (NextIndex - Adapter->TxTail) & (IWL_TFD_QUEUE_SIZE_MAX - 1);

        if (Reclaimed != 0 && Reclaimed <= Adapter->TxInFlight)
        {
            while (Adapter->TxTail != NextIndex)
            {
                ULONG Slot = Adapter->TxTail & (IWL_DATA_QUEUE_SIZE - 1);

                IwlTxClearTfd(Adapter, Slot);
                IwlTxUpdateByteCount(Adapter, Adapter->TxTail, 0, 0);
                Adapter->TxTail = (Adapter->TxTail + 1) & (IWL_TFD_QUEUE_SIZE_MAX - 1);
                Adapter->TxInFlight--;
            }
        }
        DoneHead = IwlTxDrainPendingLocked(Adapter, Associated, PairwiseKeyValid, SecureAuth);
    }
    KeReleaseSpinLockFromDpcLevel(&Adapter->TxLock);

    IwlTxCompleteNbls(Adapter, DoneHead, TRUE);
}
