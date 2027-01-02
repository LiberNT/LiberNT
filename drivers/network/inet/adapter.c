/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NDIS 6 Ethernet protocol registration, packet queues and binding rundown
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <lan.h>
#include <receive.h>
#include <arp.h>
#include <router.h>
#include "ethernet.h"

typedef struct _INET_OID
{
    NDIS_OID_REQUEST Request;
    KEVENT Done;
    NDIS_STATUS Status;
} INET_OID, *PINET_OID;

typedef struct _INET_TRANSMIT
{
    PNDIS_PACKET Packet;
    PMDL Mdl;
    UINT Length;
    ETH_HEADER Header;
    UCHAR Padding[ANYSIZE_ARRAY];
} INET_TRANSMIT, *PINET_TRANSMIT;

typedef struct _INET_RECEIVE
{
    struct _INET_RECEIVE *Next;
    PIP_INTERFACE Interface;
    USHORT Type;
    IP_PACKET Packet;
} INET_RECEIVE, *PINET_RECEIVE;

static NDIS_HANDLE Protocol;
C_ASSERT(sizeof(ETH_HEADER) == 14);

static VOID NTAPI
OidComplete(NDIS_HANDLE Context, PNDIS_OID_REQUEST Request, NDIS_STATUS Status)
{
    PINET_OID Operation = CONTAINING_RECORD(Request, INET_OID, Request);

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    Operation->Status = Status;
    KeSetEvent(&Operation->Done, IO_NO_INCREMENT, FALSE);
}

static NDIS_STATUS
SubmitOid(PLAN_ADAPTER Adapter, NDIS_REQUEST_TYPE Type, NDIS_OID Oid, PVOID Buffer, UINT Length, PUINT Written)
{
    INET_OID Operation = {0};
    PNDIS_OID_REQUEST Request = &Operation.Request;
    NDIS_STATUS Status;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    if (!ExAcquireRundownProtection(&Adapter->RequestRundown))
        return NDIS_STATUS_ADAPTER_REMOVED;
    KeInitializeEvent(&Operation.Done, NotificationEvent, FALSE);
    Request->Header.Type = NDIS_OBJECT_TYPE_OID_REQUEST;
    Request->Header.Revision = NDIS_OID_REQUEST_REVISION_1;
    Request->Header.Size = NDIS_SIZEOF_OID_REQUEST_REVISION_1;
    Request->RequestType = Type;
    Request->RequestId = &Operation;
    if (Type == NdisRequestSetInformation)
    {
        Request->DATA.SET_INFORMATION.Oid = Oid;
        Request->DATA.SET_INFORMATION.InformationBuffer = Buffer;
        Request->DATA.SET_INFORMATION.InformationBufferLength = Length;
    }
    else
    {
        ASSERT(Type == NdisRequestQueryInformation);
        Request->DATA.QUERY_INFORMATION.Oid = Oid;
        Request->DATA.QUERY_INFORMATION.InformationBuffer = Buffer;
        Request->DATA.QUERY_INFORMATION.InformationBufferLength = Length;
    }
    Status = NdisOidRequest(Adapter->NdisHandle, Request);
    if (Status == NDIS_STATUS_PENDING)
    {
        KeWaitForSingleObject(&Operation.Done, Executive, KernelMode, FALSE, NULL);
        Status = Operation.Status;
    }
    if (Written && Status == NDIS_STATUS_SUCCESS)
    {
        ASSERT(Type == NdisRequestQueryInformation);
        *Written = Request->DATA.QUERY_INFORMATION.BytesWritten;
    }
    ExReleaseRundownProtection(&Adapter->RequestRundown);
    return Status;
}

NDIS_STATUS
NDISCall(PLAN_ADAPTER Adapter, NDIS_REQUEST_TYPE Type, NDIS_OID Oid, PVOID Buffer, UINT Length)
{
    return SubmitOid(Adapter, Type, Oid, Buffer, Length, NULL);
}

VOID
IPQueryInterfaceErrors(PIP_INTERFACE Interface, PULONG64 InErrors, PULONG64 OutErrors)
{
    NDIS_STATISTICS_INFO Statistics = {0};
    UINT Written = 0;
    NDIS_STATUS Status;

    ASSERT(Interface != NULL);
    ASSERT(InErrors != NULL);
    ASSERT(OutErrors != NULL);
    *InErrors = ReadULongAcquire((const volatile ULONG *)&Interface->Stats.InErrors);
    *OutErrors = ReadULongAcquire((const volatile ULONG *)&Interface->Stats.OutErrors);
    if (Interface == Loopback || !Interface->Context || KeGetCurrentIrql() != PASSIVE_LEVEL)
        return;

    Status = SubmitOid(Interface->Context, NdisRequestQueryInformation, OID_GEN_STATISTICS, &Statistics, sizeof(Statistics), &Written);
    if (Status != NDIS_STATUS_SUCCESS || Written < NDIS_SIZEOF_STATISTICS_INFO_REVISION_1 ||
        Written > sizeof(Statistics) || Statistics.Header.Type != NDIS_OBJECT_TYPE_DEFAULT ||
        Statistics.Header.Revision < NDIS_STATISTICS_INFO_REVISION_1 ||
        Statistics.Header.Size < NDIS_SIZEOF_STATISTICS_INFO_REVISION_1 || Statistics.Header.Size > Written)
        return;
    if (Statistics.SupportedStatistics & NDIS_STATISTICS_FLAGS_VALID_RCV_ERROR)
        *InErrors = Statistics.ifInErrors;
    if (Statistics.SupportedStatistics & NDIS_STATISTICS_FLAGS_VALID_XMIT_ERROR)
        *OutErrors = Statistics.ifOutErrors;
}

NTSTATUS
TcpipLanGetDwordOid(PIP_INTERFACE Interface, NDIS_OID Oid, PULONG Value)
{
    if (!Interface || !Value || !Interface->Context)
        return STATUS_INVALID_PARAMETER;
    *Value = 0;
    return NDISCall(Interface->Context, NdisRequestQueryInformation, Oid, Value, sizeof(*Value));
}

static VOID
ReleaseSend(PLAN_ADAPTER Adapter)
{
    KIRQL Irql;

    KeAcquireSpinLock(&Adapter->Lock, &Irql);
    ASSERT(Adapter->PendingSends > 0);
    if (!--Adapter->PendingSends)
        KeSetEvent(&Adapter->SendsDoneEvent, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&Adapter->Lock, Irql);
}

static VOID NTAPI
CompleteSends(NDIS_HANDLE Context, PNET_BUFFER_LIST Lists, ULONG Flags)
{
    PLAN_ADAPTER Adapter = Context;
    PIP_INTERFACE Interface = Adapter->Context;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Interface);
    while (Lists)
    {
        PNET_BUFFER_LIST Current = Lists;
        PINET_TRANSMIT Send = NET_BUFFER_LIST_PROTOCOL_RESERVED(Current)[0];
        PNDIS_PACKET Packet = Send->Packet;
        NDIS_STATUS Status = NET_BUFFER_LIST_STATUS(Current);

        Lists = NET_BUFFER_LIST_NEXT_NBL(Current);
        NET_BUFFER_LIST_NEXT_NBL(Current) = NULL;
        if (Status == NDIS_STATUS_SUCCESS)
        {
            InterlockedAdd64(&Interface->Stats.OutBytes, Send->Length);
            if (Send->Header.DstAddr[0] & 1)
                InterlockedIncrement((PLONG)&Interface->Stats.OutNUnicast);
            else
                InterlockedIncrement((PLONG)&Interface->Stats.OutUnicast);
        }
        else
            InterlockedIncrement((PLONG)&Interface->Stats.OutErrors);
        NdisFreeNetBufferList(Current);
        Send->Mdl->Next = NULL;
        NdisFreeMdl(Send->Mdl);
        ExFreePoolWithTag(Send, PACKET_BUFFER_TAG);
        PC(Packet)->DLComplete(PC(Packet)->Context, Packet, Status);
        ReleaseSend(Adapter);
    }
}

static VOID
Transmit(PVOID Context, PNDIS_PACKET Packet, UINT Offset, PVOID Address, USHORT Type)
{
    PLAN_ADAPTER Adapter = Context;
    PIP_INTERFACE Interface;
    PINET_TRANSMIT Send;
    PNET_BUFFER_LIST List;
    PMDL Payload;
    UINT Length, HeaderLength;
    NDIS_STATUS Status = NDIS_STATUS_RESOURCES;
    KIRQL Irql;
    ULONG Flags;
    USHORT ProtocolType;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(PC(Packet)->DLComplete);
    KeAcquireSpinLock(&Adapter->Lock, &Irql);
    Interface = Adapter->Context;
    if (!Interface || Adapter->Closing || Adapter->Paused || Adapter->State != LAN_STATE_STARTED)
    {
        KeReleaseSpinLock(&Adapter->Lock, Irql);
        PC(Packet)->DLComplete(PC(Packet)->Context, Packet, NDIS_STATUS_PAUSED);
        return;
    }
    if (!Adapter->PendingSends++)
        KeClearEvent(&Adapter->SendsDoneEvent);
    KeReleaseSpinLock(&Adapter->Lock, Irql);
    NdisQueryPacket(Packet, NULL, NULL, &Payload, &Length);
    if (!Payload || Length <= Offset || Length - Offset > Adapter->MTU || Type > LAN_PROTO_ARP)
    {
        Status = NDIS_STATUS_INVALID_PACKET;
        goto Fail;
    }
    Length -= Offset;
    ProtocolType = Type == LAN_PROTO_IPv4 ? ETYPE_IPv4 : Type == LAN_PROTO_IPv6 ? ETYPE_IPv6 : ETYPE_ARP;
    Send = ExAllocatePoolZero(NonPagedPool, sizeof(*Send) + (Offset || Length < 46 ? max(46, Length) : 0), PACKET_BUFFER_TAG);
    if (!Send)
        goto Fail;
    C_ASSERT(FIELD_OFFSET(INET_TRANSMIT, Padding) == FIELD_OFFSET(INET_TRANSMIT, Header) + sizeof(ETH_HEADER));
    Send->Packet = Packet;
    Send->Length = sizeof(ETH_HEADER) + max(46, Length);
    Send->Header.EType = ProtocolType;
    if (Address)
        RtlCopyMemory(Send->Header.DstAddr, Address, IEEE_802_ADDR_LENGTH);
    else
        RtlFillMemory(Send->Header.DstAddr, IEEE_802_ADDR_LENGTH, 0xff);
    RtlCopyMemory(Send->Header.SrcAddr, Adapter->HWAddress, IEEE_802_ADDR_LENGTH);
    HeaderLength = sizeof(ETH_HEADER);
    if (Offset || Length < 46)
    {
        if (CopyPacketToBuffer((PCHAR)Send->Padding, Packet, Offset, Length) != Length)
            goto Free;
        HeaderLength = Send->Length;
        Payload = NULL;
    }
    Send->Mdl = NdisAllocateMdl(Adapter->NdisHandle, &Send->Header, HeaderLength);
    if (!Send->Mdl)
        goto Free;
    Send->Mdl->Next = Payload;
    List = NdisAllocateNetBufferAndNetBufferList(Adapter->NblPool, 0, 0, Send->Mdl, 0, Send->Length);
    if (!List)
    {
        Send->Mdl->Next = NULL;
        NdisFreeMdl(Send->Mdl);
        goto Free;
    }
    NET_BUFFER_LIST_PROTOCOL_RESERVED(List)[0] = Send;
    List->SourceHandle = Adapter->NdisHandle;
    Flags = KeGetCurrentIrql() == DISPATCH_LEVEL ? NDIS_SEND_FLAGS_DISPATCH_LEVEL : 0;
    NdisSendNetBufferLists(Adapter->NdisHandle, List, NDIS_DEFAULT_PORT_NUMBER, Flags);
    return;

Free:
    ExFreePoolWithTag(Send, PACKET_BUFFER_TAG);
Fail:
    InterlockedIncrement((PLONG)&Interface->Stats.OutDiscarded);
    PC(Packet)->DLComplete(PC(Packet)->Context, Packet, Status);
    ReleaseSend(Adapter);
}

static VOID
Deliver(PVOID Context)
{
    PINET_RECEIVE Batch = Context;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    while (Batch)
    {
        PINET_RECEIVE Item = Batch;
        PIP_INTERFACE Interface = Item->Interface;

        Batch = Item->Next;
        if (!ReadBooleanAcquire(&Interface->Registered))
            Item->Packet.Free(&Item->Packet);
        else if (Item->Type == ETYPE_ARP)
            ARPReceive(Interface, &Item->Packet);
        else
            IPReceive(Interface, &Item->Packet);
        IPDereferenceInterface(Interface);
        ExFreePoolWithTag(Item, PACKET_BUFFER_TAG);
    }
}

static PINET_RECEIVE
CaptureFrame(PIP_INTERFACE Interface, PNET_BUFFER Buffer, BOOLEAN AllowInline)
{
    ULONG Length = NET_BUFFER_DATA_LENGTH(Buffer);
    PINET_RECEIVE Item;
    PUCHAR Frame;
    UINT Available;
    PCHAR Data;
    USHORT Type = 0;
    UINT Offset = sizeof(ETH_HEADER);

    if (Length <= Offset || Length > Interface->LinkMTU + Offset + 4)
        goto Drop;
    Frame = NdisGetDataBuffer(Buffer, Length, NULL, 1, 0);
    if (Frame)
        RtlCopyMemory(&Type, Frame + FIELD_OFFSET(ETH_HEADER, EType), sizeof(Type));
    /* Do not overtake an earlier frame awaiting delivery in this batch. */
    if (AllowInline && Frame && Type == ETYPE_IPv4 &&
        IPTryReceiveTcp(Interface, Frame + Offset, Length - Offset))
    {
        Item = NULL;
        goto Count;
    }

    Item = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Item), PACKET_BUFFER_TAG);
    if (!Item)
        goto Drop;
    IPInitializePacket(&Item->Packet, 0);
    if (AllocatePacketWithBuffer(&Item->Packet.NdisPacket, NULL, Length) != NDIS_STATUS_SUCCESS)
        goto Free;
    GetDataPtr(Item->Packet.NdisPacket, 0, &Data, &Available);
    if (!Data || Available < Length)
        goto Free;
    if (!Frame)
        Frame = NdisGetDataBuffer(Buffer, Length, Data, 1, 0);
    if (!Frame)
        goto Free;
    if ((PCHAR)Frame != Data)
        RtlCopyMemory(Data, Frame, Length);
    RtlCopyMemory(&Type, Data + FIELD_OFFSET(ETH_HEADER, EType), sizeof(Type));
    if (Type == WH2N(0x8100) && Length > Offset + 4)
    {
        RtlCopyMemory(&Type, Data + Offset + 2, sizeof(Type));
        Offset += 4;
    }
    if (Type != ETYPE_IPv4 && Type != ETYPE_IPv6 && Type != ETYPE_ARP)
    {
        InterlockedIncrement((PLONG)&Interface->Stats.InDiscardedUnknownProto);
        goto Free;
    }
    if ((Type == ETYPE_IPv4 && ((UCHAR)Data[Offset] >> 4) != 4) ||
        (Type == ETYPE_IPv6 && ((UCHAR)Data[Offset] >> 4) != 6))
    {
        InterlockedIncrement((PLONG)&Interface->Stats.InErrors);
        goto Free;
    }
    if (!IPReferenceInterface(Interface))
        goto Free;
    Item->Interface = Interface;
    Item->Next = NULL;
    Item->Type = Type;
    Item->Packet.Type = Type == ETYPE_IPv6 ? IP_ADDRESS_V6 : IP_ADDRESS_V4;
    Item->Packet.TotalSize = Length;
    Item->Packet.Position = Offset;

Count:
    InterlockedAdd64(&Interface->Stats.InBytes, Length);
    if (Frame[FIELD_OFFSET(ETH_HEADER, DstAddr)] & 1)
        InterlockedIncrement((PLONG)&Interface->Stats.InNUnicast);
    else
        InterlockedIncrement((PLONG)&Interface->Stats.InUnicast);
    return Item;

Free:
    Item->Packet.Free(&Item->Packet);
    ExFreePoolWithTag(Item, PACKET_BUFFER_TAG);
Drop:
    InterlockedIncrement((PLONG)&Interface->Stats.InDiscarded);
    return NULL;
}

static VOID NTAPI
Receive(NDIS_HANDLE Context, PNET_BUFFER_LIST Lists, NDIS_PORT_NUMBER Port, ULONG Count, ULONG Flags)
{
    PLAN_ADAPTER Adapter = Context;
    PIP_INTERFACE Interface = NULL;
    PNET_BUFFER_LIST List;
    PINET_RECEIVE Batch = NULL, *Tail = &Batch;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    KeAcquireSpinLock(&Adapter->Lock, &Irql);
    if (!Adapter->Closing && Adapter->State == LAN_STATE_STARTED && Adapter->Context && IPReferenceInterface(Adapter->Context))
        Interface = Adapter->Context;
    KeReleaseSpinLock(&Adapter->Lock, Irql);
    if (Interface)
    {
        for (List = Lists; List; List = NET_BUFFER_LIST_NEXT_NBL(List))
        {
            PNET_BUFFER Buffer;

            for (Buffer = NET_BUFFER_LIST_FIRST_NB(List); Buffer; Buffer = NET_BUFFER_NEXT_NB(Buffer))
            {
                PINET_RECEIVE Item = CaptureFrame(Interface, Buffer, !Batch);

                if (Item)
                {
                    *Tail = Item;
                    Tail = &Item->Next;
                }
            }
        }
        IPDereferenceInterface(Interface);
    }
    if (NDIS_TEST_RECEIVE_CAN_PEND(Flags))
        NdisReturnNetBufferLists(Adapter->NdisHandle, Lists, NDIS_TEST_RECEIVE_AT_DISPATCH_LEVEL(Flags) ? NDIS_RETURN_FLAGS_DISPATCH_LEVEL : 0);
    if (Batch && !ChewCreate(Deliver, Batch))
    {
        while (Batch)
        {
            PINET_RECEIVE Item = Batch;

            Batch = Item->Next;
            InterlockedIncrement((PLONG)&Item->Interface->Stats.InDiscarded);
            Item->Packet.Free(&Item->Packet);
            IPDereferenceInterface(Item->Interface);
            ExFreePoolWithTag(Item, PACKET_BUFFER_TAG);
        }
    }
}

static VOID NTAPI
RunChanges(PDEVICE_OBJECT Device, PVOID Context)
{
    PLAN_ADAPTER Adapter = Context;
    PIP_INTERFACE Interface;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Device == TCPDeviceObject);
    KeAcquireSpinLock(&Adapter->Lock, &Irql);
    ASSERT(Adapter->ReconfigureActive);
    Interface = Adapter->Context;
    ASSERT(Interface);
    while (Adapter->MediaPending && !Adapter->Closing)
    {
        BOOLEAN Invalidate = Adapter->LostCarrier;
        BOOLEAN Up = Adapter->State == LAN_STATE_STARTED;

        Adapter->MediaPending = FALSE;
        Adapter->LostCarrier = FALSE;
        KeReleaseSpinLock(&Adapter->Lock, Irql);
        TCPUpdateInterfaceLinkStatus(Interface);
        if (Invalidate)
            NBInvalidateNeighborsForInterface(Interface);
        if (Up)
            NBSolicitIncomplete(Interface);
        TiSignalChange();
        KeAcquireSpinLock(&Adapter->Lock, &Irql);
    }
    Adapter->ReconfigureActive = FALSE;
    KeReleaseSpinLock(&Adapter->Lock, Irql);
    ExReleaseRundownProtection(&Adapter->WorkRundown);
}

static VOID
UpdateCarrierLocked(PLAN_ADAPTER Adapter, NDIS_STATUS Status)
{
    BOOLEAN Connected = LANMediaState(Adapter, Status);
    UCHAR State = Connected ? LAN_STATE_STARTED : LAN_STATE_STOPPED;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(!KeTestSpinLock(&Adapter->Lock));
    if (Adapter->State == State || Adapter->Closing)
        return;
    WriteUCharRelease(&Adapter->State, State);
    if (!Adapter->Context)
        return;
    Adapter->MediaPending = TRUE;
    if (!Connected)
        Adapter->LostCarrier = TRUE;
    if (Adapter->ReconfigureActive)
        return;
    if (ExAcquireRundownProtection(&Adapter->WorkRundown))
    {
        Adapter->ReconfigureActive = TRUE;
        IoQueueWorkItem(Adapter->LinkWork, RunChanges, DelayedWorkQueue, Adapter);
    }
}

static VOID NTAPI
LinkStatus(NDIS_HANDLE Context, PNDIS_STATUS_INDICATION Indication)
{
    PLAN_ADAPTER Adapter = Context;
    NDIS_STATUS Status = Indication->StatusCode;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    switch (Indication->StatusCode)
    {
        case NDIS_STATUS_MEDIA_CONNECT:
        case NDIS_STATUS_RESET_END:
        case NDIS_STATUS_MEDIA_DISCONNECT:
        case NDIS_STATUS_RESET_START:
            break;
        case NDIS_STATUS_LINK_STATE:
        {
            PNDIS_LINK_STATE Link = Indication->StatusBuffer;

            if (!Link || Indication->StatusBufferSize < NDIS_SIZEOF_LINK_STATE_REVISION_1 ||
                Link->MediaConnectState == MediaConnectStateUnknown)
                return;
            Status = Link->MediaConnectState == MediaConnectStateConnected ? NDIS_STATUS_MEDIA_CONNECT : NDIS_STATUS_MEDIA_DISCONNECT;
            break;
        }
        default:
            return;
    }
    KeAcquireSpinLock(&Adapter->Lock, &Irql);
    UpdateCarrierLocked(Adapter, Status);
    KeReleaseSpinLock(&Adapter->Lock, Irql);
}

static VOID
Pause(PLAN_ADAPTER Adapter, BOOLEAN Close)
{
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeAcquireSpinLock(&Adapter->Lock, &Irql);
    Adapter->Paused = TRUE;
    if (Close)
        Adapter->Closing = TRUE;
    UpdateCarrierLocked(Adapter, NDIS_STATUS_SUCCESS);
    KeReleaseSpinLock(&Adapter->Lock, Irql);
    KeWaitForSingleObject(&Adapter->SendsDoneEvent, Executive, KernelMode, FALSE, NULL);
}

static NDIS_STATUS NTAPI
BindingEvent(NDIS_HANDLE Context, PNET_PNP_EVENT_NOTIFICATION Notification)
{
    PLAN_ADAPTER Adapter = Context;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Adapter)
        return NDIS_STATUS_SUCCESS;
    switch (Notification->NetPnPEvent.NetEvent)
    {
        case NetEventPause:
            Pause(Adapter, FALSE);
            break;
        case NetEventRestart:
            KeAcquireSpinLock(&Adapter->Lock, &Irql);
            if (!Adapter->Closing)
                Adapter->Paused = FALSE;
            UpdateCarrierLocked(Adapter, NDIS_STATUS_SUCCESS);
            KeReleaseSpinLock(&Adapter->Lock, Irql);
            break;
        default:
            break;
    }
    return NDIS_STATUS_SUCCESS;
}

static VOID NTAPI
Opened(NDIS_HANDLE Context, NDIS_STATUS Status)
{
    PLAN_ADAPTER Adapter = Context;

    Adapter->NdisStatus = Status;
    KeSetEvent(&Adapter->Event, IO_NO_INCREMENT, FALSE);
}

static VOID NTAPI
Closed(NDIS_HANDLE Context)
{
    PLAN_ADAPTER Adapter = Context;

    KeSetEvent(&Adapter->Event, IO_NO_INCREMENT, FALSE);
}

static VOID
CloseBinding(PLAN_ADAPTER Adapter)
{
    NDIS_STATUS Status;
    PIP_INTERFACE Interface;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Pause(Adapter, TRUE);
    ExWaitForRundownProtectionRelease(&Adapter->WorkRundown);
    KeAcquireSpinLock(&Adapter->Lock, &Irql);
    ASSERT(!Adapter->PendingSends);
    ASSERT(!Adapter->ReconfigureActive);
    Interface = Adapter->Context;
    WriteUCharRelease(&Adapter->State, LAN_STATE_STOPPED);
    Adapter->Context = NULL;
    KeReleaseSpinLock(&Adapter->Lock, Irql);
    IoFreeWorkItem(Adapter->LinkWork);
    if (Interface && ReadBooleanAcquire(&Interface->Registered))
    {
        TCPUpdateInterfaceLinkStatus(Interface);
        IPUnregisterInterface(Interface);
    }
    if (Interface)
        IPDestroyInterface(Interface);
    ExWaitForRundownProtectionRelease(&Adapter->RequestRundown);
    if (Adapter->NblPool)
        NdisFreeNetBufferListPool(Adapter->NblPool);
    KeClearEvent(&Adapter->Event);
    Status = NdisCloseAdapterEx(Adapter->NdisHandle);
    if (Status == NDIS_STATUS_PENDING)
        KeWaitForSingleObject(&Adapter->Event, Executive, KernelMode, FALSE, NULL);
    else
        ASSERT(Status == NDIS_STATUS_SUCCESS);
    ExFreePoolWithTag(Adapter, LAN_ADAPTER_TAG);
}

NDIS_STATUS
LANUnregisterAdapter(PLAN_ADAPTER Adapter)
{
    CloseBinding(Adapter);
    return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS NTAPI
Unbind(NDIS_HANDLE UnbindContext, NDIS_HANDLE Context)
{
    return LANUnregisterAdapter(Context);
}

static PKEY_VALUE_PARTIAL_INFORMATION
ReadSetting(HANDLE Key, PCWSTR Name)
{
    UNICODE_STRING ValueName;
    PKEY_VALUE_PARTIAL_INFORMATION Value;
    ULONG Length = 0;
    NTSTATUS Status;

    RtlInitUnicodeString(&ValueName, Name);
    Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, NULL, 0, &Length);
    if ((Status != STATUS_BUFFER_TOO_SMALL && Status != STATUS_BUFFER_OVERFLOW) ||
        Length < FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) || Length > MAXUSHORT)
        return NULL;
    Value = ExAllocatePoolZero(PagedPool, Length + 2 * sizeof(WCHAR), LAN_ADAPTER_TAG);
    if (!Value)
        return NULL;
    Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Value, Length, &Length);
    if (NT_SUCCESS(Status) && Value->DataLength <= Length - FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data))
        return Value;
    ExFreePoolWithTag(Value, LAN_ADAPTER_TAG);
    return NULL;
}

static PWCHAR
StringSetting(PKEY_VALUE_PARTIAL_INFORMATION Value)
{
    if (!Value || (Value->Type != REG_MULTI_SZ && Value->Type != REG_SZ) ||
        Value->DataLength % sizeof(WCHAR))
        return NULL;
    return (PWCHAR)Value->Data;
}

static BOOLEAN
ParseAddress(PCWSTR Text, PULONG Address)
{
    ULONG Result = 0, Part, Octet;

    for (Part = 0; Part < 4; ++Part)
    {
        if (*Text < L'0' || *Text > L'9')
            return FALSE;
        Octet = 0;
        while (*Text >= L'0' && *Text <= L'9')
        {
            Octet = Octet * 10 + (*Text++ - L'0');
            if (Octet > MAXUCHAR)
                return FALSE;
        }
        Result = Result << 8 | Octet;
        if (Part != 3 && *Text++ != L'.')
            return FALSE;
    }
    *Address = DH2N(Result);
    return !*Text;
}

static VOID
ConfigureIPv4(PIP_INTERFACE Interface)
{
    UNICODE_STRING Prefix = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Tcpip\\Parameters\\Interfaces\\");
    UNICODE_STRING Path;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Key;
    PKEY_VALUE_PARTIAL_INFORMATION Dhcp, Addresses, Masks, Gateways;
    PWCHAR Address, Mask, Gateway;
    IP_ADDRESS Default, NextHop;
    ULONG Local, Subnet;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Interface->Name.Length > MAXUSHORT - Prefix.MaximumLength)
        return;
    Path.Length = 0;
    Path.MaximumLength = Prefix.MaximumLength + Interface->Name.Length;
    Path.Buffer = ExAllocatePoolWithTag(PagedPool, Path.MaximumLength, LAN_ADAPTER_TAG);
    if (!Path.Buffer)
        return;
    RtlCopyUnicodeString(&Path, &Prefix);
    Status = RtlAppendUnicodeStringToString(&Path, &Interface->Name);
    if (NT_SUCCESS(Status))
    {
        InitializeObjectAttributes(&Attributes, &Path, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
        Status = ZwOpenKey(&Key, KEY_QUERY_VALUE, &Attributes);
    }
    ExFreePoolWithTag(Path.Buffer, LAN_ADAPTER_TAG);
    if (!NT_SUCCESS(Status))
        return;
    Dhcp = ReadSetting(Key, L"EnableDHCP");
    if (Dhcp)
    {
        BOOLEAN Dynamic = Dhcp->Type == REG_DWORD && Dhcp->DataLength == sizeof(ULONG) && *(PULONG)Dhcp->Data;

        ExFreePoolWithTag(Dhcp, LAN_ADAPTER_TAG);
        if (Dynamic)
        {
            ZwClose(Key);
            return;
        }
    }
    Addresses = ReadSetting(Key, L"IPAddress");
    Masks = ReadSetting(Key, L"SubnetMask");
    Gateways = ReadSetting(Key, L"DefaultGateway");
    ZwClose(Key);
    Address = StringSetting(Addresses);
    Mask = StringSetting(Masks);
    while (Address && *Address && Mask && *Mask)
    {
        if (ParseAddress(Address, &Local) && Local && ParseAddress(Mask, &Subnet))
            IPAddInterfaceAddress(Interface, Local, Subnet, NULL, NULL);
        Address += wcslen(Address) + 1;
        Mask += wcslen(Mask) + 1;
    }
    AddrInitIPv4(&Default, 0);
    Gateway = StringSetting(Gateways);
    while (Gateway && *Gateway)
    {
        if (ParseAddress(Gateway, &Local) && Local)
        {
            AddrInitIPv4(&NextHop, Local);
            RouterCreateRoute(&Default, &Default, &NextHop, Interface, 0);
        }
        Gateway += wcslen(Gateway) + 1;
    }
    if (Addresses)
        ExFreePoolWithTag(Addresses, LAN_ADAPTER_TAG);
    if (Masks)
        ExFreePoolWithTag(Masks, LAN_ADAPTER_TAG);
    if (Gateways)
        ExFreePoolWithTag(Gateways, LAN_ADAPTER_TAG);
}

NDIS_STATUS
LANRegisterAdapter(NDIS_HANDLE BindContext, PNDIS_BIND_PARAMETERS Parameters)
{
    INET_OPEN Open;
    NET_BUFFER_LIST_POOL_PARAMETERS Pool = {0};
    NDIS_MEDIUM Medium = NdisMedium802_3;
    LLIP_BIND_INFO Bind = {0};
    PLAN_ADAPTER Adapter;
    PIP_INTERFACE Interface;
    PNDIS_STRING Name = Parameters->AdapterName;
    USHORT Start, Length;
    KIRQL Irql;
    NDIS_STATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Parameters->MediaType != Medium || Parameters->MacAddressLength != IEEE_802_ADDR_LENGTH ||
        !Parameters->MtuSize || Parameters->MtuSize > MAXUSHORT)
        return NDIS_STATUS_UNSUPPORTED_MEDIA;
    if (!Name || !Name->Buffer || !Name->Length || Name->Length > Name->MaximumLength ||
        Name->Length % sizeof(WCHAR) || Name->Length > MAXUSHORT - sizeof(WCHAR))
        return NDIS_STATUS_INVALID_PARAMETER;
    Start = Name->Length / sizeof(WCHAR);
    while (Start && Name->Buffer[Start - 1] != L'\\')
        --Start;
    Length = Name->Length - Start * sizeof(WCHAR);
    if (!Length)
        return NDIS_STATUS_INVALID_PARAMETER;
    Adapter = ExAllocatePoolZero(NonPagedPool, sizeof(*Adapter) + Length + sizeof(WCHAR), LAN_ADAPTER_TAG);
    if (!Adapter)
        return NDIS_STATUS_RESOURCES;
    KeInitializeSpinLock(&Adapter->Lock);
    KeInitializeEvent(&Adapter->Event, NotificationEvent, FALSE);
    KeInitializeEvent(&Adapter->SendsDoneEvent, NotificationEvent, TRUE);
    ExInitializeRundownProtection(&Adapter->WorkRundown);
    ExInitializeRundownProtection(&Adapter->RequestRundown);
    Adapter->LinkWork = IoAllocateWorkItem(TCPDeviceObject);
    if (!Adapter->LinkWork)
    {
        ExFreePoolWithTag(Adapter, LAN_ADAPTER_TAG);
        return NDIS_STATUS_RESOURCES;
    }
    Adapter->MediaConnected = Parameters->MediaConnectState != MediaConnectStateDisconnected;
    Adapter->State = LAN_STATE_OPENING;
    Adapter->Paused = TRUE;
    Adapter->Media = Medium;
    Adapter->MTU = Parameters->MtuSize;
    Adapter->HeaderSize = sizeof(ETH_HEADER);
    Adapter->MinFrameSize = 60;
    Adapter->MaxPacketSize = Adapter->MTU + Adapter->HeaderSize;
    Adapter->HWAddressLength = IEEE_802_ADDR_LENGTH;
    RtlCopyMemory(Adapter->HWAddress, Parameters->CurrentMacAddress, IEEE_802_ADDR_LENGTH);
    Adapter->LinkSpeed = Parameters->XmitLinkSpeed;
    if (Adapter->LinkSpeed == NDIS_LINK_SPEED_UNKNOWN || !Adapter->LinkSpeed)
        Adapter->LinkSpeed = Parameters->MaxXmitLinkSpeed;
    if (Adapter->LinkSpeed == NDIS_LINK_SPEED_UNKNOWN)
        Adapter->LinkSpeed = 0;
    Adapter->Speed = (UINT)min(Adapter->LinkSpeed, MAXULONG);
    LANPrepareOpen(&Open, Name);
    Status = NdisOpenAdapterEx(Protocol, Adapter, &Open.Parameters, BindContext, &Adapter->NdisHandle);
    if (Status == NDIS_STATUS_PENDING)
    {
        KeWaitForSingleObject(&Adapter->Event, Executive, KernelMode, FALSE, NULL);
        Status = Adapter->NdisStatus;
    }
    if (Status != NDIS_STATUS_SUCCESS)
    {
        IoFreeWorkItem(Adapter->LinkWork);
        ExFreePoolWithTag(Adapter, LAN_ADAPTER_TAG);
        return Status;
    }
    Pool.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Pool.Header.Revision = NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    Pool.Header.Size = NDIS_SIZEOF_NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    Pool.ProtocolId = NDIS_PROTOCOL_ID_TCP_IP;
    Pool.fAllocateNetBuffer = TRUE;
    Pool.PoolTag = LAN_ADAPTER_TAG;
    Adapter->NblPool = NdisAllocateNetBufferListPool(Protocol, &Pool);
    if (!Adapter->NblPool)
    {
        Status = NDIS_STATUS_RESOURCES;
        goto Fail;
    }
    Adapter->PacketFilter = NDIS_PACKET_TYPE_DIRECTED | NDIS_PACKET_TYPE_BROADCAST | NDIS_PACKET_TYPE_MULTICAST;
    Status = NDISCall(Adapter, NdisRequestSetInformation, OID_GEN_CURRENT_PACKET_FILTER, &Adapter->PacketFilter, sizeof(Adapter->PacketFilter));
    if (Status != NDIS_STATUS_SUCCESS)
        goto Fail;
    {
        static const UCHAR AllHostsMac[IEEE_802_ADDR_LENGTH] = {0x01, 0x00, 0x5E, 0x00, 0x00, 0x01};
        NDIS_STATUS McastStatus = LANUpdateMulticastList(Adapter, AllHostsMac, TRUE);

        if (McastStatus != NDIS_STATUS_SUCCESS &&
            McastStatus != NDIS_STATUS_NOT_SUPPORTED &&
            McastStatus != NDIS_STATUS_INVALID_OID)
        {
            Status = McastStatus;
            goto Fail;
        }
    }
    Bind.Context = Adapter;
    Bind.HeaderSize = Adapter->HeaderSize;
    Bind.MinFrameSize = Adapter->MinFrameSize;
    Bind.MTU = Adapter->MTU;
    Bind.Address = Adapter->HWAddress;
    Bind.AddressLength = Adapter->HWAddressLength;
    Bind.Transmit = Transmit;
    Interface = IPCreateInterface(&Bind);
    if (!Interface)
    {
        Status = NDIS_STATUS_RESOURCES;
        goto Fail;
    }
    Interface->Name.Buffer = (PWCHAR)(Adapter + 1);
    Interface->Name.Length = Length;
    Interface->Name.MaximumLength = Length + sizeof(WCHAR);
    RtlCopyMemory(Interface->Name.Buffer, Name->Buffer + Start, Length);
    Interface->PhysicalMedium = Parameters->PhysicalMediumType;
    Interface->Wireless = Parameters->PhysicalMediumType == NdisPhysicalMediumWirelessLan ||
                          Parameters->PhysicalMediumType == NdisPhysicalMediumNative802_11;
    Interface->HalfDuplex = Parameters->MediaDuplexState == MediaDuplexStateHalf;
    Interface->TransmitLinkSpeed = Adapter->LinkSpeed;
    Interface->Speed = Adapter->Speed;
    KeAcquireSpinLock(&Adapter->Lock, &Irql);
    ASSERT(Adapter->Paused);
    UpdateCarrierLocked(Adapter, NDIS_STATUS_SUCCESS);
    Adapter->Context = Interface;
    KeReleaseSpinLock(&Adapter->Lock, Irql);
    if (!IPRegisterInterface(Interface))
    {
        Status = NDIS_STATUS_FAILURE;
        goto Fail;
    }
    TCPUpdateInterfaceIPInformation(Interface);
    TCPUpdateInterfaceLinkStatus(Interface);
    ConfigureIPv4(Interface);
    TiSignalChange();
    return NDIS_STATUS_SUCCESS;

Fail:
    CloseBinding(Adapter);
    return Status;
}

static NDIS_STATUS NTAPI
BindAdapter(NDIS_HANDLE Driver, NDIS_HANDLE Context, PNDIS_BIND_PARAMETERS Parameters)
{
    return LANRegisterAdapter(Context, Parameters);
}

NTSTATUS
LANRegisterProtocol(PNDIS_STRING Name)
{
    NDIS_PROTOCOL_DRIVER_CHARACTERISTICS Driver = {0};

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Protocol);
    Driver.Header.Type = NDIS_OBJECT_TYPE_PROTOCOL_DRIVER_CHARACTERISTICS;
    Driver.Header.Revision = NDIS_PROTOCOL_DRIVER_CHARACTERISTICS_REVISION_1;
    Driver.Header.Size = NDIS_SIZEOF_PROTOCOL_DRIVER_CHARACTERISTICS_REVISION_1;
    Driver.MajorNdisVersion = NDIS_VERSION_MAJOR;
    Driver.MinorNdisVersion = NDIS_VERSION_MINOR;
    Driver.MajorDriverVersion = 1;
    Driver.Name = *Name;
    Driver.BindAdapterHandlerEx = BindAdapter;
    Driver.UnbindAdapterHandlerEx = Unbind;
    Driver.OpenAdapterCompleteHandlerEx = Opened;
    Driver.CloseAdapterCompleteHandlerEx = Closed;
    Driver.NetPnPEventHandler = BindingEvent;
    Driver.OidRequestCompleteHandler = OidComplete;
    Driver.StatusHandlerEx = LinkStatus;
    Driver.ReceiveNetBufferListsHandler = Receive;
    Driver.SendNetBufferListsCompleteHandler = CompleteSends;
    return NdisRegisterProtocolDriver(NULL, &Driver, &Protocol);
}

VOID NTAPI
LANUnregisterProtocol(VOID)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Protocol)
    {
        NdisDeregisterProtocolDriver(Protocol);
        Protocol = NULL;
    }
}
