/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Datagram receive queues, ancillary data and event indications
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Original file: drivers/network/tcpip/ip/transport/datagram/datagram.c
 * COPYRIGHT:   See COPYING in the top level directory
 * PROGRAMMERS: Casper S. Hornstrup (chorns@users.sourceforge.net)
 */

#include "precomp.h"
#include "udpqueue.h"

typedef struct _DATAGRAM_INFO
{
    IP_ADDRESS SrcAddress;
    IP_ADDRESS DstAddress;
    USHORT SrcPort;
    BOOLEAN PacketIsV4;
    UCHAR Ttl;
    UCHAR Tos;
    ULONG InterfaceIndex;
} DATAGRAM_INFO, *PDATAGRAM_INFO;

typedef struct _DATAGRAM_QUEUED_DATA
{
    LIST_ENTRY ListEntry;
    DATAGRAM_INFO Info;
    NTSTATUS Status;
    ULONG DataSize;
    ULONG Charge;
    UCHAR Data[ANYSIZE_ARRAY];
} DATAGRAM_QUEUED_DATA, *PDATAGRAM_QUEUED_DATA;

static ULONG
DGAppendControl(
    PUCHAR Buffer,
    ULONG BufferLength,
    LONG Level,
    LONG Type,
    PVOID Data,
    ULONG DataLength)
{
    if (TDI_CMSG_SPACE(DataLength) > BufferLength)
        return 0;

    RtlZeroMemory(Buffer, TDI_CMSG_SPACE(DataLength));
    TDI_INIT_CMSGHDR(Buffer, Level, Type, DataLength);
    RtlCopyMemory(TDI_CMSG_DATA(Buffer), Data, DataLength);
    return TDI_CMSG_SPACE(DataLength);
}

static ULONG
DGBuildControlData(
    PADDRESS_FILE AddrFile,
    PDATAGRAM_INFO Info,
    PUCHAR Buffer,
    ULONG BufferLength)
{
    PIP_ADDRESS DstAddress = &Info->DstAddress;
    ULONG Written = 0;
    ULONG PktInfo[2];
    UCHAR PktInfo6[sizeof(IPv6_RAW_ADDRESS) + sizeof(ULONG)];
    INT Value;

    if (!Buffer)
        return 0;

    if (!Info->PacketIsV4 && DstAddress->Type == IP_ADDRESS_V6)
    {
        if (AddrFile->RecvPktInfo6)
        {
            C_ASSERT(sizeof(PktInfo6) == 20);
            RtlCopyMemory(PktInfo6, DstAddress->Address.IPv6Address, sizeof(IPv6_RAW_ADDRESS));
            RtlCopyMemory(PktInfo6 + sizeof(IPv6_RAW_ADDRESS), &Info->InterfaceIndex, sizeof(ULONG));
            Written += DGAppendControl(Buffer + Written, BufferLength - Written,
                                       WS_IPPROTO_IPV6, WS_IPV6_PKTINFO, PktInfo6, sizeof(PktInfo6));
        }

        if (AddrFile->RecvEcn6)
        {
            Value = Info->Tos & 3;
            Written += DGAppendControl(Buffer + Written, BufferLength - Written,
                                       WS_IPPROTO_IPV6, WS_IPV6_ECN, &Value, sizeof(Value));
        }

        if (AddrFile->RecvHopLimit6)
        {
            Value = Info->Ttl;
            Written += DGAppendControl(Buffer + Written, BufferLength - Written,
                                       WS_IPPROTO_IPV6, WS_IPV6_HOPLIMIT, &Value, sizeof(Value));
        }

        if (AddrFile->RecvTclass6)
        {
            Value = Info->Tos;
            Written += DGAppendControl(Buffer + Written, BufferLength - Written,
                                       WS_IPPROTO_IPV6, WS_IPV6_TCLASS, &Value, sizeof(Value));
        }

        return Written;
    }

    if (!Info->PacketIsV4 || DstAddress->Type != IP_ADDRESS_V4)
        return 0;

    if (AddrFile->RecvPktInfo)
    {
        PktInfo[0] = DstAddress->Address.IPv4Address;
        PktInfo[1] = Info->InterfaceIndex;
        Written += DGAppendControl(Buffer + Written, BufferLength - Written,
                                   WS_IPPROTO_IP, WS_IP_PKTINFO, PktInfo, sizeof(PktInfo));
    }

    if (AddrFile->RecvTtl)
    {
        Value = Info->Ttl;
        Written += DGAppendControl(Buffer + Written, BufferLength - Written,
                                   WS_IPPROTO_IP, WS_IP_TTL, &Value, sizeof(Value));
    }

    if (AddrFile->RecvTos)
    {
        Value = Info->Tos;
        Written += DGAppendControl(Buffer + Written, BufferLength - Written,
                                   WS_IPPROTO_IP, WS_IP_TOS, &Value, sizeof(Value));
    }

    if (AddrFile->RecvEcn)
    {
        Value = Info->Tos & 3;
        Written += DGAppendControl(Buffer + Written, BufferLength - Written,
                                   WS_IPPROTO_IP, WS_IP_ECN, &Value, sizeof(Value));
    }

    if (AddrFile->RecvDstAddr)
    {
        Written += DGAppendControl(Buffer + Written, BufferLength - Written,
                                   WS_IPPROTO_IP, WS_IP_RECVDSTADDR,
                                   &DstAddress->Address.IPv4Address, sizeof(IPv4_RAW_ADDRESS));
    }

    return Written;
}

static ULONG
DGCopyDatagram(PADDRESS_FILE File, PDATAGRAM_INFO Info, PVOID Data, ULONG Size,
               PCHAR Buffer, ULONG Capacity, PTDI_CONNECTION_INFORMATION Result)
{
    ULONG Copied = min(Size, Capacity);
    IP_ADDRESS Source = Info->SrcAddress;

    ASSERT_TCPIP_OBJECT_LOCKED(File);
    ASSERT(!Copied || Data);
    ASSERT(!Copied || Buffer);
    if (Copied)
        RtlCopyMemory(Buffer, Data, Copied);
    if (!Result)
        return Copied;
    if (Source.Type == IP_ADDRESS_V4 && File->Family == TDI_ADDRESS_TYPE_IP6)
        TCPMapToDualStack(&Source);
    if (Result->RemoteAddress && Result->RemoteAddressLength > 0)
        AddrBuildTransportAddress(&Source, Info->SrcPort, Result->RemoteAddress, Result->RemoteAddressLength);
    if (Result->Options)
        Result->OptionsLength = DGBuildControlData(File, Info, Result->Options, max(Result->OptionsLength, 0));
    return Copied;
}

static BOOLEAN
MatchesSource(PDATAGRAM_RECEIVE_REQUEST Request, PDATAGRAM_INFO Info)
{
    if (Request->RemotePort && Request->RemotePort != Info->SrcPort)
        return FALSE;
    return !Request->RemoteAddress.Type || AddrIsUnspecified(&Request->RemoteAddress) ||
           AddrIsEqual(&Request->RemoteAddress, &Info->SrcAddress);
}

static VOID NTAPI
CancelReceiveWorker(PDEVICE_OBJECT Device, PVOID Context)
{
    PDATAGRAM_RECEIVE_REQUEST Request = Context;
    PADDRESS_FILE File = Request->File;

    UNREFERENCED_PARAMETER(Device);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    LockObject(File);
    RemoveEntryList(&Request->ListEntry);
    UnlockObject(File);
    IoFreeWorkItem(Request->Work);
    Request->Complete(Request->Context, STATUS_CANCELLED, 0);
    DereferenceObject(File);
    ExFreePoolWithTag(Request, DATAGRAM_RECV_TAG);
}

static VOID NTAPI
CancelReceive(PDEVICE_OBJECT Device, PIRP Irp)
{
    PDATAGRAM_RECEIVE_REQUEST Request = Irp->Tail.Overlay.DriverContext[0];

    UNREFERENCED_PARAMETER(Device);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Request->Irp == Irp);
    Irp->Tail.Overlay.DriverContext[0] = Request->SavedContext;
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    IoQueueWorkItem(Request->Work, CancelReceiveWorker, DelayedWorkQueue, Request);
}

static PDATAGRAM_RECEIVE_REQUEST
TakeReceiver(PADDRESS_FILE File, PDATAGRAM_INFO Info, PFILE_OBJECT Owner)
{
    PLIST_ENTRY Link;
    PDATAGRAM_RECEIVE_REQUEST Request;
    KIRQL Irql;

    ASSERT_TCPIP_OBJECT_LOCKED(File);
    for (Link = File->ReceiveQueue.Flink; Link != &File->ReceiveQueue; Link = Link->Flink)
    {
        Request = CONTAINING_RECORD(Link, DATAGRAM_RECEIVE_REQUEST, ListEntry);
        if (Owner && IoGetCurrentIrpStackLocation(Request->Irp)->FileObject != Owner)
            continue;
        if (Info && !MatchesSource(Request, Info))
            continue;
        IoAcquireCancelSpinLock(&Irql);
        if (IoSetCancelRoutine(Request->Irp, NULL))
        {
            Request->Irp->Tail.Overlay.DriverContext[0] = Request->SavedContext;
            IoReleaseCancelSpinLock(Irql);
            RemoveEntryList(Link);
            return Request;
        }
        IoReleaseCancelSpinLock(Irql);
    }
    return NULL;
}

static VOID
CompleteReceive(PDATAGRAM_RECEIVE_REQUEST Request, NTSTATUS Status, ULONG Bytes)
{
    DATAGRAM_COMPLETION_ROUTINE Complete = Request->Complete;
    PVOID Context = Request->Context;

    ASSERT(Complete);
    ASSERT(Bytes <= Request->BufferSize);
    IoFreeWorkItem(Request->Work);
    DereferenceObject(Request->File);
    ExFreePoolWithTag(Request, DATAGRAM_RECV_TAG);
    Complete(Context, Status, Bytes);
}

VOID
DGCloseReceivers(PADDRESS_FILE File, PFILE_OBJECT Owner)
{
    PDATAGRAM_RECEIVE_REQUEST Request;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    LockObject(File);
    ASSERT(Owner || !File->Sharers);
    while ((Request = TakeReceiver(File, NULL, Owner)) != NULL)
    {
        UnlockObject(File);
        CompleteReceive(Request, STATUS_CANCELLED, 0);
        LockObject(File);
    }
    UnlockObject(File);
}

static VOID
DGQueueDatagram(
    PADDRESS_FILE AddrFile,
    PDATAGRAM_INFO Info,
    PVOID Data,
    ULONG DataSize)
{
    PDATAGRAM_QUEUED_DATA Queued;

    ULONG AllocationSize, Charge;

    ASSERT_TCPIP_OBJECT_LOCKED(AddrFile);
    if (DataSize > MAXULONG - FIELD_OFFSET(DATAGRAM_QUEUED_DATA, Data))
        return;
    AllocationSize = FIELD_OFFSET(DATAGRAM_QUEUED_DATA, Data) + DataSize;
    Charge = DataSize;
    if (AddrFile->Protocol == IPPROTO_UDP)
    {
        Charge = UDPReceiveCharge(DataSize);
        if (!UDPChargeReceiveQueue(&AddrFile->QueuedBytes,
                                   ReadULongNoFence(&AddrFile->ReceiveWindow), Charge))
            return;
    }
    else
    {
        if (Charge > DG_QUEUE_LIMIT - AddrFile->QueuedBytes)
            return;
        AddrFile->QueuedBytes += Charge;
    }

    Queued = ExAllocatePoolWithTag(NonPagedPool, AllocationSize, DATAGRAM_QUEUE_TAG);
    if (!Queued)
    {
        AddrFile->QueuedBytes -= Charge;
        return;
    }
    Queued->Charge = Charge;
    Queued->Info = *Info;
    Queued->Status = STATUS_SUCCESS;
    Queued->DataSize = DataSize;
    if (DataSize)
        RtlCopyMemory(Queued->Data, Data, DataSize);
    InsertTailList(&AddrFile->DatagramQueue, &Queued->ListEntry);
}

VOID
DGFreeQueuedDatagrams(
    PADDRESS_FILE AddrFile)
{
    PDATAGRAM_QUEUED_DATA Queued;

    while (!IsListEmpty(&AddrFile->DatagramQueue))
    {
        Queued = CONTAINING_RECORD(RemoveHeadList(&AddrFile->DatagramQueue),
                                   DATAGRAM_QUEUED_DATA, ListEntry);
        ASSERT(AddrFile->QueuedBytes >= Queued->Charge);
        AddrFile->QueuedBytes -= Queued->Charge;
        ExFreePoolWithTag(Queued, DATAGRAM_QUEUE_TAG);
    }
}

VOID
DGDeliverError(
    PADDRESS_FILE AddrFile,
    PIP_ADDRESS RemoteAddress,
    USHORT RemotePort,
    NTSTATUS Status)
{
    PDATAGRAM_RECEIVE_REQUEST Current;
    PDATAGRAM_QUEUED_DATA Queued;
    DATAGRAM_INFO Info;

    ASSERT(!NT_SUCCESS(Status));

    RtlZeroMemory(&Info, sizeof(Info));
    Info.SrcAddress = *RemoteAddress;
    Info.SrcPort = RemotePort;

    LockObject(AddrFile);

    if (AddrFile->NoPortUnreachable)
    {
        UnlockObject(AddrFile);
        return;
    }


    Current = TakeReceiver(AddrFile, &Info, NULL);
    if (Current)
    {
        DGCopyDatagram(AddrFile, &Info, NULL, 0, Current->Buffer, Current->BufferSize, Current->ReturnInfo);
        UnlockObject(AddrFile);
        CompleteReceive(Current, Status, 0);
        return;
    }
    if (!AddrFile->RegisteredReceiveDatagramHandler &&
        (IsListEmpty(&AddrFile->DatagramQueue) ||
         NT_SUCCESS(CONTAINING_RECORD(AddrFile->DatagramQueue.Blink, DATAGRAM_QUEUED_DATA, ListEntry)->Status)))
    {
        Queued = ExAllocatePoolWithTag(NonPagedPool, FIELD_OFFSET(DATAGRAM_QUEUED_DATA, Data), DATAGRAM_QUEUE_TAG);
        if (Queued)
        {
            Queued->Info = Info;
            Queued->Status = Status;
            Queued->DataSize = 0;
            Queued->Charge = 0;
            InsertTailList(&AddrFile->DatagramQueue, &Queued->ListEntry);
        }
    }

    UnlockObject(AddrFile);
}

VOID
DGDeliverData(PADDRESS_FILE AddrFile, PIP_ADDRESS SrcAddress, PIP_ADDRESS DstAddress,
              USHORT SrcPort, USHORT DstPort, PIP_PACKET IPPacket, UINT DataSize, ULONG InterfaceIndex)
{
    DATAGRAM_INFO Info = {0};
    PDATAGRAM_RECEIVE_REQUEST Request;
    PTDI_IND_RECEIVE_DATAGRAM Indicate = NULL;
    PVOID Context = NULL;
    PVOID Data;
    LIST_ENTRY Ready;
    ULONG Copied;
    BOOLEAN Consumed = FALSE;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(AddrFile);
    ASSERT(IPPacket);
    if (DataSize > IPPacket->TotalSize || (IPPacket->Type == IP_ADDRESS_V4 &&
        (!IPPacket->Header || IPPacket->HeaderSize < sizeof(IPv4_HEADER))))
        return;
    Info.SrcAddress = *SrcAddress;
    Info.DstAddress = *DstAddress;
    Info.SrcPort = SrcPort;
    Info.PacketIsV4 = IPPacket->Type == IP_ADDRESS_V4;
    if (Info.PacketIsV4)
    {
        Info.Ttl = ((PIPv4_HEADER)IPPacket->Header)->Ttl;
        Info.Tos = ((PIPv4_HEADER)IPPacket->Header)->Tos;
    }
    else if (IPPacket->Type == IP_ADDRESS_V6 && IPPacket->HeaderSize >= sizeof(IPv6_HEADER))
    {
        Info.Ttl = ((PIPv6_HEADER)IPPacket->Header)->HopLimit;
        Info.Tos = (UCHAR)(DN2H(((PIPv6_HEADER)IPPacket->Header)->VTF) >> 20);
    }
    else
    {
        Info.Ttl = 0;
        Info.Tos = 0;
    }
    Info.InterfaceIndex = InterfaceIndex;

    InitializeListHead(&Ready);
    LockObject(AddrFile);
    if ((AddrFile->Protocol == IPPROTO_UDP && !AddrFile->Sharers) ||
        DstPort != AddrFile->Port || !AddrFileReceiveMatch(AddrFile, DstAddress))
    {
        UnlockObject(AddrFile);
        return;
    }
    Data = AddrFile->Protocol == IPPROTO_UDP && !AddrFile->Raw ? IPPacket->Data : IPPacket->Header;
    ASSERT(!DataSize || Data);
    while (!Consumed && (Request = TakeReceiver(AddrFile, &Info, NULL)) != NULL)
    {
        DGCopyDatagram(AddrFile, &Info, Data, DataSize, Request->Buffer, Request->BufferSize, Request->ReturnInfo);
        InsertTailList(&Ready, &Request->ListEntry);
        Consumed = !Request->Peek;
    }
    if (!Consumed)
    {
        if (IsListEmpty(&Ready) && AddrFile->RegisteredReceiveDatagramHandler &&
            ExAcquireRundownProtection(&AddrFile->ReceiveDatagramRundown))
        {
            Indicate = AddrFile->ReceiveDatagramHandler;
            ASSERT(Indicate);
            Context = AddrFile->ReceiveDatagramHandlerContext;
        }
        else
            DGQueueDatagram(AddrFile, &Info, Data, DataSize);
    }
    UnlockObject(AddrFile);

    if (Indicate)
    {
        ULONG Taken = 0;
        PIRP Next = NULL;
        ULONG AddressSize = Info.PacketIsV4 ? sizeof(IPv4_RAW_ADDRESS) : sizeof(IPv6_RAW_ADDRESS);
        ULONG Extra = Info.PacketIsV4 ? IPPacket->HeaderSize - sizeof(IPv4_HEADER) : 0;
        PUCHAR Options = Extra ? (PUCHAR)IPPacket->Header + sizeof(IPv4_HEADER) : NULL;

        Indicate(Context, AddressSize, &Info.SrcAddress.Address, Extra, Options, TDI_RECEIVE_ENTIRE_MESSAGE, DataSize, DataSize, &Taken, Data, &Next);
        ExReleaseRundownProtection(&AddrFile->ReceiveDatagramRundown);
    }
    while (!IsListEmpty(&Ready))
    {
        Request = CONTAINING_RECORD(RemoveHeadList(&Ready), DATAGRAM_RECEIVE_REQUEST, ListEntry);
        Copied = min(Request->BufferSize, DataSize);
        CompleteReceive(Request, Copied < DataSize ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS, Copied);
    }
}

NTSTATUS
DGReceiveDatagram(PADDRESS_FILE File, PTDI_CONNECTION_INFORMATION Filter, PCHAR Buffer,
                  ULONG Length, ULONG Flags, PTDI_CONNECTION_INFORMATION Result, PULONG Bytes,
                  PDATAGRAM_COMPLETION_ROUTINE Complete, PVOID Context, PIRP Irp)
{
    DATAGRAM_RECEIVE_REQUEST Receive = {0};
    PDATAGRAM_RECEIVE_REQUEST Pending;
    PDATAGRAM_QUEUED_DATA Packet;
    PTRANSPORT_ADDRESS Source;
    PTRANSPORT_CONTEXT Transport;
    PLIST_ENTRY Link;
    NTSTATUS Status;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(Bytes);
    *Bytes = 0;
    if (!File || !Complete || !Irp || (Length && !Buffer))
        return STATUS_INVALID_PARAMETER;
    if (Filter && Filter != Result && Filter->RemoteAddress)
    {
        Source = Filter->RemoteAddress;
        if (Filter->RemoteAddressLength < (LONG)FIELD_OFFSET(TRANSPORT_ADDRESS, Address[0].Address) ||
            Source->Address[0].AddressLength > (ULONG)Filter->RemoteAddressLength - FIELD_OFFSET(TRANSPORT_ADDRESS, Address[0].Address))
            return STATUS_INVALID_ADDRESS;
        Status = AddrBuildAddress(Source, &Receive.RemoteAddress, &Receive.RemotePort);
        if (!NT_SUCCESS(Status))
            return Status;
        if (Receive.RemoteAddress.Type == IP_ADDRESS_V6)
            TCPUnmapFromDualStack(&Receive.RemoteAddress);
    }
    Receive.Peek = (Flags & TDI_RECEIVE_PEEK) != 0;
    LockObject(File);
    if (!File->Sharers || Irp->Cancel)
    {
        UnlockObject(File);
        return STATUS_CANCELLED;
    }
    for (Link = File->DatagramQueue.Flink; Link != &File->DatagramQueue; Link = Link->Flink)
    {
        Packet = CONTAINING_RECORD(Link, DATAGRAM_QUEUED_DATA, ListEntry);
        if (!MatchesSource(&Receive, &Packet->Info))
            continue;
        *Bytes = DGCopyDatagram(File, &Packet->Info, Packet->Data, Packet->DataSize, Buffer, Length, Result);
        Status = Packet->DataSize > Length ? STATUS_BUFFER_OVERFLOW : Packet->Status;
        if (!Receive.Peek || !NT_SUCCESS(Packet->Status))
        {
            RemoveEntryList(Link);
            ASSERT(File->QueuedBytes >= Packet->Charge);
            File->QueuedBytes -= Packet->Charge;
            ExFreePoolWithTag(Packet, DATAGRAM_QUEUE_TAG);
        }
        UnlockObject(File);
        return Status;
    }

    Pending = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Pending), DATAGRAM_RECV_TAG);
    if (!Pending)
    {
        UnlockObject(File);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    *Pending = Receive;
    Pending->Buffer = Buffer;
    Pending->BufferSize = Length;
    Pending->ReturnInfo = Result;
    Pending->Complete = Complete;
    Pending->Context = Context;
    Pending->Irp = Irp;
    Pending->File = File;
    Pending->Work = IoAllocateWorkItem(TCPDeviceObject);
    if (!Pending->Work)
    {
        ExFreePoolWithTag(Pending, DATAGRAM_RECV_TAG);
        UnlockObject(File);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    IoAcquireCancelSpinLock(&Irql);
    Transport = IoGetCurrentIrpStackLocation(Irp)->FileObject->FsContext;
    if (Irp->Cancel || !Transport || Transport->CancelIrps)
    {
        IoReleaseCancelSpinLock(Irql);
        IoFreeWorkItem(Pending->Work);
        ExFreePoolWithTag(Pending, DATAGRAM_RECV_TAG);
        UnlockObject(File);
        return STATUS_CANCELLED;
    }
    ASSERT(!Irp->CancelRoutine);
    ReferenceObject(File);
    Pending->SavedContext = Irp->Tail.Overlay.DriverContext[0];
    Irp->Tail.Overlay.DriverContext[0] = Pending;
    IoMarkIrpPending(Irp);
    InsertTailList(&File->ReceiveQueue, &Pending->ListEntry);
    IoSetCancelRoutine(Irp, CancelReceive);
    IoReleaseCancelSpinLock(Irql);
    UnlockObject(File);
    return STATUS_PENDING;
}
