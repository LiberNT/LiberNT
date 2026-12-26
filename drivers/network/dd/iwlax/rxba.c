/*
 * PROJECT:     LiberNT Intel Wi-Fi 6 AX201 Miniport
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Receive BlockAck sessions and A-MPDU reordering
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "iwlax.h"

#define NDEBUG
#include <debug.h>

#define IWL_RX_BA_SN_MASK               0x0FFF
#define IWL_RX_BA_MAX_STORED            256
#define IWL_RX_BA_FRAME_TAG             'bIwI'
#define IWL_RX_BA_DOT11_TYPE_MASK       0x0C
#define IWL_RX_BA_DOT11_TYPE_DATA       0x08
#define IWL_RX_BA_DOT11_QOS_SUBTYPE     0x80
#define IWL_RX_BA_DOT11_NODATA_BIT      0x40
#define IWL_RX_BA_DOT11_DIR_MASK        0x03
#define IWL_RX_BA_STATUS_SUCCESS        0
#define IWL_RX_BA_STATUS_DECLINED       37
#define IWL_RX_BA_PARAM_BUFFER_SHIFT    6

static
BOOLEAN
IwlRxBaSnLess(
    _In_ USHORT Left,
    _In_ USHORT Right)
{
    return ((Left - Right) & IWL_RX_BA_SN_MASK) > 2048;
}

static
BOOLEAN
IwlRxBaQosTid(
    _In_reads_bytes_(MpduLength) const UCHAR *Frame,
    _In_ ULONG MpduLength,
    _Out_ PULONG Tid)
{
    ULONG QosOffset;

    *Tid = 0;
    if (MpduLength < IWL_DOT11_HEADER_LENGTH)
        return FALSE;
    if (Frame[4] & 0x01)
        return FALSE;
    if ((Frame[0] & IWL_RX_BA_DOT11_TYPE_MASK) != IWL_RX_BA_DOT11_TYPE_DATA)
        return FALSE;
    if (!(Frame[0] & IWL_RX_BA_DOT11_QOS_SUBTYPE) || (Frame[0] & IWL_RX_BA_DOT11_NODATA_BIT))
        return FALSE;

    QosOffset = ((Frame[1] & IWL_RX_BA_DOT11_DIR_MASK) == IWL_RX_BA_DOT11_DIR_MASK) ?
                IWL_DOT11_HEADER_LENGTH + IWL_ADDRESS_LENGTH : IWL_DOT11_HEADER_LENGTH;
    if (MpduLength < QosOffset + 2)
        return FALSE;

    *Tid = Frame[QosOffset] & 0x0F;
    return TRUE;
}

VOID
IwlRxBaInitialize(
    _Inout_ PIWL_ADAPTER Adapter)
{
    KeInitializeSpinLock(&Adapter->RxBaLock);
    RtlZeroMemory(Adapter->RxBa, sizeof(Adapter->RxBa));
    Adapter->RxBaStored = 0;
}

static
VOID
IwlRxBaReleaseSlot(
    _In_ PIWL_ADAPTER Adapter,
    _Inout_ PIWL_RX_BA Ba,
    _Inout_ PIWL_RX_BA_SLOT Slot,
    _Inout_ PIWL_RX_CHAIN Chain)
{
    PIWL_RX_BA_FRAME Entry = Slot->Head;

    Slot->Head = NULL;
    Slot->Tail = NULL;
    while (Entry != NULL)
    {
        PIWL_RX_BA_FRAME Next = Entry->Next;

        ASSERT(Ba->Stored != 0);
        Ba->Stored--;
        InterlockedDecrement(&Adapter->RxBaStored);
        IwlRxDeliverData(Adapter, &Entry->Descriptor, Entry->Frame, Entry->MpduLength, Chain);
        ExFreePoolWithTag(Entry, IWL_RX_BA_FRAME_TAG);
        Entry = Next;
    }
}

static
VOID
IwlRxBaRelease(
    _In_ PIWL_ADAPTER Adapter,
    _Inout_ PIWL_RX_BA Ba,
    _In_ USHORT Nssn,
    _Inout_ PIWL_RX_CHAIN Chain)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Ba->Active && Ba->WinSize != 0 && Ba->WinSize <= IWL_RX_BA_WINDOW);

    if (!IwlRxBaSnLess(Ba->HeadSn, Nssn))
        return;

    while (IwlRxBaSnLess(Ba->HeadSn, Nssn))
    {
        IwlRxBaReleaseSlot(Adapter, Ba, &Ba->Slots[Ba->HeadSn % Ba->WinSize], Chain);
        Ba->HeadSn = (Ba->HeadSn + 1) & IWL_RX_BA_SN_MASK;
    }
    ASSERT(Ba->HeadSn == Nssn);

    if (Ba->Stored != 0)
        Ba->StoredSince = KeQueryInterruptTime();
}

BOOLEAN
IwlRxBaProcess(
    _In_ PIWL_ADAPTER Adapter,
    _In_ const IWL_RX_MPDU_DESC_V1 UNALIGNED *Descriptor,
    _In_reads_bytes_(MpduLength) const UCHAR *Frame,
    _In_ ULONG MpduLength,
    _Inout_ PIWL_RX_CHAIN Chain)
{
    ULONG Reorder = Descriptor->ReorderData;
    ULONG Baid = (Reorder & IWL_RX_MPDU_REORDER_BAID_MASK) >> IWL_RX_MPDU_REORDER_BAID_SHIFT;
    USHORT Nssn = (USHORT)(Reorder & IWL_RX_MPDU_REORDER_NSSN_MASK);
    USHORT Sn = (USHORT)((Reorder & IWL_RX_MPDU_REORDER_SN_MASK) >> IWL_RX_MPDU_REORDER_SN_SHIFT);
    BOOLEAN IsAmsdu = (Descriptor->MacFlags2 & IWL_RX_MPDU_MFLG2_AMSDU) != 0;
    BOOLEAN LastSubframe = !IsAmsdu || (Descriptor->AmsduInfo & IWL_RX_MPDU_AMSDU_LAST_SUBFRAME) != 0;
    BOOLEAN WakeWorker = FALSE;
    PIWL_RX_BA_FRAME Entry;
    PIWL_RX_BA_SLOT Slot;
    PIWL_RX_BA Ba;
    ULONG Tid;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (Baid == IWL_RX_REORDER_DATA_INVALID_BAID || !IwlRxBaQosTid(Frame, MpduLength, &Tid) || Tid >= IWL_RX_BA_MAX_TID)
        return FALSE;

    KeAcquireSpinLockAtDpcLevel(&Adapter->RxBaLock);
    Ba = &Adapter->RxBa[Tid];
    if (!Ba->Active || Ba->Baid != Baid)
    {
        KeReleaseSpinLockFromDpcLevel(&Adapter->RxBaLock);
        return FALSE;
    }

    if (!Ba->Valid)
    {
        if (Reorder & IWL_RX_MPDU_REORDER_BA_OLD_SN)
        {
            KeReleaseSpinLockFromDpcLevel(&Adapter->RxBaLock);
            return FALSE;
        }
        Ba->Valid = TRUE;
    }

    if ((Descriptor->Status & IWL_RX_MPDU_RES_STATUS_DUPLICATE) || (Reorder & IWL_RX_MPDU_REORDER_BA_OLD_SN))
        goto Done;

    if (Ba->Stored == 0 && IwlRxBaSnLess(Sn, Nssn))
    {
        if (LastSubframe)
            Ba->HeadSn = Nssn;
        IwlRxDeliverData(Adapter, Descriptor, Frame, MpduLength, Chain);
        goto Done;
    }

    if (Ba->Stored == 0 && Sn == Ba->HeadSn)
    {
        if (LastSubframe)
            Ba->HeadSn = (Ba->HeadSn + 1) & IWL_RX_BA_SN_MASK;
        IwlRxDeliverData(Adapter, Descriptor, Frame, MpduLength, Chain);
        goto Done;
    }

    Slot = &Ba->Slots[Sn % Ba->WinSize];
    if ((Slot->Head != NULL && !IsAmsdu) || Adapter->RxBaStored >= IWL_RX_BA_MAX_STORED)
        goto Done;

    Entry = ExAllocatePoolZero(NonPagedPoolNx, FIELD_OFFSET(IWL_RX_BA_FRAME, Frame) + MpduLength, IWL_RX_BA_FRAME_TAG);
    if (Entry == NULL)
    {
        InterlockedIncrement(&Adapter->RxError);
        goto Done;
    }
    RtlCopyMemory(&Entry->Descriptor, (const VOID *)Descriptor, sizeof(Entry->Descriptor));
    RtlCopyMemory(Entry->Frame, Frame, MpduLength);
    Entry->MpduLength = MpduLength;

    if (Slot->Tail != NULL)
        Slot->Tail->Next = Entry;
    else
        Slot->Head = Entry;
    Slot->Tail = Entry;
    if (Ba->Stored++ == 0)
        Ba->StoredSince = KeQueryInterruptTime();
    if (InterlockedIncrement(&Adapter->RxBaStored) == 1)
        WakeWorker = TRUE;

    if (LastSubframe)
        IwlRxBaRelease(Adapter, Ba, Nssn, Chain);

Done:
    KeReleaseSpinLockFromDpcLevel(&Adapter->RxBaLock);
    if (WakeWorker)
        KeSetEvent(&Adapter->WorkerEvent, IO_NETWORK_INCREMENT, FALSE);
    return TRUE;
}

VOID
IwlRxBaBarRelease(
    _In_ PIWL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length)
{
    const IWL_BAR_FRAME_RELEASE_NOTIF UNALIGNED *Release = (const IWL_BAR_FRAME_RELEASE_NOTIF UNALIGNED *)Data;
    IWL_RX_CHAIN Chain = { NULL, NULL, 0 };
    ULONG Baid;
    ULONG Tid;
    ULONG StaId;
    PIWL_RX_BA Ba;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (Length < sizeof(*Release))
        return;

    Baid = (Release->BaInfo & IWL_BAR_FRAME_RELEASE_BAID_MASK) >> IWL_BAR_FRAME_RELEASE_BAID_SHIFT;
    Tid = Release->StaTid & IWL_BAR_FRAME_RELEASE_TID_MASK;
    StaId = (Release->StaTid & IWL_BAR_FRAME_RELEASE_STA_MASK) >> IWL_BAR_FRAME_RELEASE_STA_SHIFT;
    if (StaId != IWL_STATION_ID || Tid >= IWL_RX_BA_MAX_TID)
        return;

    KeAcquireSpinLockAtDpcLevel(&Adapter->RxBaLock);
    Ba = &Adapter->RxBa[Tid];
    if (Ba->Active && Ba->Baid == Baid)
        IwlRxBaRelease(Adapter, Ba, (USHORT)(Release->BaInfo & IWL_BAR_FRAME_RELEASE_NSSN_MASK), &Chain);
    KeReleaseSpinLockFromDpcLevel(&Adapter->RxBaLock);

    IwlRxIndicateChain(Adapter, &Chain);
}

static
VOID
IwlRxBaFlush(
    _In_ PIWL_ADAPTER Adapter)
{
    IWL_RX_CHAIN Chain = { NULL, NULL, 0 };
    ULONGLONG Now = KeQueryInterruptTime();
    KIRQL OldIrql;
    ULONG Tid;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Adapter->RxBaStored == 0)
        return;

    KeAcquireSpinLock(&Adapter->RxBaLock, &OldIrql);
    for (Tid = 0; Tid < IWL_RX_BA_MAX_TID; Tid++)
    {
        PIWL_RX_BA Ba = &Adapter->RxBa[Tid];
        ULONG Offset;

        if (!Ba->Active || Ba->Stored == 0 || Now - Ba->StoredSince < IWL_RX_BA_FLUSH_MS * 10000ULL)
            continue;

        for (Offset = Ba->WinSize; Offset > 0; Offset--)
        {
            if (Ba->Slots[(Ba->HeadSn + Offset - 1) % Ba->WinSize].Head != NULL)
                break;
        }
        ASSERT(Offset != 0);
        DPRINT1("IWLAX: BlockAck TID %lu released %lu frames held past a gap at %u\n", Tid, Ba->Stored, Ba->HeadSn);
        IwlRxBaRelease(Adapter, Ba, (USHORT)((Ba->HeadSn + Offset) & IWL_RX_BA_SN_MASK), &Chain);
        ASSERT(Ba->Stored == 0);
    }
    KeReleaseSpinLock(&Adapter->RxBaLock, OldIrql);

    IwlRxIndicateChain(Adapter, &Chain);
}

ULONG
IwlRxBaPollMs(
    _In_ PIWL_ADAPTER Adapter)
{
    return Adapter->RxBaStored != 0 ? IWL_RX_BA_POLL_MS : IWL_WORKER_PERIOD_MS;
}

static
NTSTATUS
IwlRxBaFirmwareStart(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Tid,
    _In_ USHORT Ssn,
    _In_ USHORT WinSize,
    _Out_ PUCHAR Baid)
{
    ULONG Response = 0;
    ULONG Returned = 0;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    *Baid = IWL_RX_REORDER_DATA_INVALID_BAID;

    if (IwlFirmwareHasCapability(Adapter, IWL_UCODE_TLV_CAPA_BAID_ML_SUPPORT))
    {
        IWL_RX_BAID_CFG_CMD Command;

        RtlZeroMemory(&Command, sizeof(Command));
        Command.Action = IWL_RX_BAID_ACTION_ADD;
        Command.u.Alloc.StaIdMask = 1UL << IWL_STATION_ID;
        Command.u.Alloc.Tid = (UCHAR)Tid;
        Command.u.Alloc.Ssn = Ssn;
        Command.u.Alloc.WinSize = WinSize;
        Status = IwlTransSendCommand(Adapter, IWL_DATA_PATH_GROUP, IWL_RX_BAID_ALLOCATION_CONFIG_CMD, 0,
                                     &Command, sizeof(Command), &Response, sizeof(Response), &Returned);
        if (NT_SUCCESS(Status) && (Returned < sizeof(Response) || Response >= IWL_RX_BA_MAX_BAID))
            Status = STATUS_UNSUCCESSFUL;
    }
    else
    {
        IWL_ADD_STA_CMD Command;

        RtlZeroMemory(&Command, sizeof(Command));
        Command.AddModify = IWL_STA_MODE_MODIFY;
        Command.MacIdAndColor = IWL_FW_CMD_ID_AND_COLOR(IWL_MAC_ID, 0);
        Command.StaId = IWL_STATION_ID;
        Command.ModifyMask = IWL_STA_MODIFY_ADD_BA_TID;
        Command.AddImmediateBaTid = (UCHAR)Tid;
        Command.AddImmediateBaSsn = Ssn;
        Command.RxBaWindow = WinSize;
        Status = IwlTransSendCommand(Adapter, IWL_LONG_GROUP, IWL_ADD_STA, 0,
                                     &Command, sizeof(Command), &Response, sizeof(Response), &Returned);
        if (NT_SUCCESS(Status) &&
            (Returned < sizeof(Response) ||
             (Response & IWL_ADD_STA_STATUS_MASK) != IWL_ADD_STA_SUCCESS ||
             !(Response & IWL_ADD_STA_BAID_VALID_MASK)))
        {
            Status = STATUS_UNSUCCESSFUL;
        }
        if (NT_SUCCESS(Status))
        {
            Response = (Response & IWL_ADD_STA_BAID_MASK) >> IWL_ADD_STA_BAID_SHIFT;
            if (Response >= IWL_RX_BA_MAX_BAID)
                Status = STATUS_UNSUCCESSFUL;
        }
    }

    if (NT_SUCCESS(Status))
        *Baid = (UCHAR)Response;
    else
        DPRINT1("IWLAX: BlockAck TID %lu was refused by the firmware (0x%08lx, response 0x%08lx)\n", Tid, Status, Response);
    return Status;
}

static
VOID
IwlRxBaFirmwareStop(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Tid,
    _In_ UCHAR Baid)
{
    ULONG Response = 0;
    ULONG Returned = 0;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (IwlFirmwareHasCapability(Adapter, IWL_UCODE_TLV_CAPA_BAID_ML_SUPPORT))
    {
        IWL_RX_BAID_CFG_CMD Command;

        RtlZeroMemory(&Command, sizeof(Command));
        Command.Action = IWL_RX_BAID_ACTION_REMOVE;
        if (IwlFirmwareCommandVersion(Adapter, IWL_DATA_PATH_GROUP, IWL_RX_BAID_ALLOCATION_CONFIG_CMD, FALSE, 1) == 1)
        {
            Command.u.RemoveV1.Baid = Baid;
        }
        else
        {
            Command.u.Remove.StaIdMask = 1UL << IWL_STATION_ID;
            Command.u.Remove.Tid = Tid;
        }
        Status = IwlTransSendCommand(Adapter, IWL_DATA_PATH_GROUP, IWL_RX_BAID_ALLOCATION_CONFIG_CMD, 0,
                                     &Command, sizeof(Command), &Response, sizeof(Response), &Returned);
    }
    else
    {
        IWL_ADD_STA_CMD Command;

        RtlZeroMemory(&Command, sizeof(Command));
        Command.AddModify = IWL_STA_MODE_MODIFY;
        Command.MacIdAndColor = IWL_FW_CMD_ID_AND_COLOR(IWL_MAC_ID, 0);
        Command.StaId = IWL_STATION_ID;
        Command.ModifyMask = IWL_STA_MODIFY_REMOVE_BA_TID;
        Command.RemoveImmediateBaTid = (UCHAR)Tid;
        Status = IwlTransSendCommand(Adapter, IWL_LONG_GROUP, IWL_ADD_STA, 0,
                                     &Command, sizeof(Command), &Response, sizeof(Response), &Returned);
    }

    if (!NT_SUCCESS(Status))
        DPRINT1("IWLAX: removing BlockAck TID %lu (BAID %u) failed 0x%08lx\n", Tid, Baid, Status);
}

static
VOID
IwlRxBaStop(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Tid,
    _In_ BOOLEAN SendCommand)
{
    PIWL_RX_BA_FRAME FreeList = NULL;
    PIWL_RX_BA Ba = &Adapter->RxBa[Tid];
    BOOLEAN WasActive;
    UCHAR Baid;
    KIRQL OldIrql;
    ULONG Index;

    ASSERT(Tid < IWL_RX_BA_MAX_TID);

    KeAcquireSpinLock(&Adapter->RxBaLock, &OldIrql);
    WasActive = Ba->Active;
    Baid = Ba->Baid;
    for (Index = 0; Index < RTL_NUMBER_OF(Ba->Slots); Index++)
    {
        PIWL_RX_BA_FRAME Entry = Ba->Slots[Index].Head;

        while (Entry != NULL)
        {
            PIWL_RX_BA_FRAME Next = Entry->Next;

            Entry->Next = FreeList;
            FreeList = Entry;
            InterlockedDecrement(&Adapter->RxBaStored);
            Entry = Next;
        }
    }
    RtlZeroMemory(Ba, sizeof(*Ba));
    KeReleaseSpinLock(&Adapter->RxBaLock, OldIrql);

    while (FreeList != NULL)
    {
        PIWL_RX_BA_FRAME Next = FreeList->Next;

        ExFreePoolWithTag(FreeList, IWL_RX_BA_FRAME_TAG);
        FreeList = Next;
    }

    if (WasActive)
    {
        DPRINT1("IWLAX: BlockAck TID %lu (BAID %u) stopped\n", Tid, Baid);
        if (SendCommand)
            IwlRxBaFirmwareStop(Adapter, Tid, Baid);
    }
}

VOID
IwlRxBaStopAll(
    _In_ PIWL_ADAPTER Adapter,
    _In_ BOOLEAN SendCommands)
{
    ULONG Tid;

    ASSERT(!SendCommands || KeGetCurrentIrql() == PASSIVE_LEVEL);

    for (Tid = 0; Tid < IWL_RX_BA_MAX_TID; Tid++)
        IwlRxBaStop(Adapter, Tid, SendCommands);
    ASSERT(Adapter->RxBaStored == 0);
}

static
VOID
IwlRxBaStart(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Tid,
    _In_ const IWL_ADDBA_REQUEST *Request,
    _In_reads_bytes_(IWL_ADDRESS_LENGTH) const UCHAR *Bssid)
{
    USHORT WinSize = Request->Parameters >> IWL_RX_BA_PARAM_BUFFER_SHIFT;
    PIWL_RX_BA Ba = &Adapter->RxBa[Tid];
    BOOLEAN Conflict = FALSE;
    NTSTATUS Status;
    KIRQL OldIrql;
    UCHAR Baid;
    ULONG Index;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Tid < IWL_RX_BA_MAX_TID);

    if (WinSize == 0 || WinSize > IWL_RX_BA_WINDOW)
        WinSize = IWL_RX_BA_WINDOW;

    if (Ba->Active)
        IwlRxBaStop(Adapter, Tid, TRUE);

    Status = IwlRxBaFirmwareStart(Adapter, Tid, Request->Ssn, WinSize, &Baid);
    if (NT_SUCCESS(Status))
    {
        KeAcquireSpinLock(&Adapter->RxBaLock, &OldIrql);
        for (Index = 0; Index < IWL_RX_BA_MAX_TID; Index++)
        {
            if (Adapter->RxBa[Index].Active && Adapter->RxBa[Index].Baid == Baid)
                Conflict = TRUE;
        }
        if (!Conflict)
        {
            ASSERT(Ba->Stored == 0);
            RtlZeroMemory(Ba, sizeof(*Ba));
            Ba->Baid = Baid;
            Ba->HeadSn = Request->Ssn & IWL_RX_BA_SN_MASK;
            Ba->WinSize = WinSize;
            Ba->Active = TRUE;
        }
        KeReleaseSpinLock(&Adapter->RxBaLock, OldIrql);

        if (Conflict)
        {
            DPRINT1("IWLAX: firmware gave TID %lu BAID %u, which another session holds\n", Tid, Baid);
            IwlRxBaFirmwareStop(Adapter, Tid, Baid);
            Status = STATUS_UNSUCCESSFUL;
        }
        else
        {
            DPRINT1("IWLAX: BlockAck TID %lu started, BAID %u, SSN %u, window %u\n", Tid, Baid, Request->Ssn, WinSize);
        }
    }

    IwlSendAddbaResponse(Adapter,
                         Bssid,
                         Request,
                         NT_SUCCESS(Status) ? IWL_RX_BA_STATUS_SUCCESS : IWL_RX_BA_STATUS_DECLINED,
                         NT_SUCCESS(Status) ? WinSize : 0);
}

VOID
IwlRxBaWork(
    _In_ PIWL_ADAPTER Adapter)
{
    IWL_ADDBA_REQUEST Requests[IWL_RX_BA_MAX_TID];
    UCHAR Bssid[IWL_ADDRESS_LENGTH];
    BOOLEAN Associated;
    ULONG StartMask;
    ULONG StopMask;
    KIRQL OldIrql;
    ULONG Tid;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    StartMask = Adapter->AddbaStartMask;
    StopMask = Adapter->AddbaStopMask;
    Adapter->AddbaStartMask = 0;
    Adapter->AddbaStopMask = 0;
    RtlCopyMemory(Requests, Adapter->AddbaRequest, sizeof(Requests));
    Associated = Adapter->LinkState == IwlLinkAssociated && !Adapter->Halting;
    RtlCopyMemory(Bssid, Adapter->Target.Bssid, IWL_ADDRESS_LENGTH);
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    ASSERT((StartMask & StopMask) == 0);

    for (Tid = 0; Tid < IWL_RX_BA_MAX_TID; Tid++)
    {
        if (StopMask & (1UL << Tid))
            IwlRxBaStop(Adapter, Tid, TRUE);
        else if ((StartMask & (1UL << Tid)) && Associated)
            IwlRxBaStart(Adapter, Tid, &Requests[Tid], Bssid);
    }

    IwlRxBaFlush(Adapter);
}
