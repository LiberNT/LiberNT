/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Receive datagrams: from the transport into the queue of the socket, and from there into requests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "receive.h"

/* The buffers of a request behind those for the data */
#define BUFFER_ADDRESS        0
#define BUFFER_ADDRESS_LENGTH 1
#define BUFFER_CONTROL        2
#define BUFFER_CONTROL_LENGTH 3
#define BUFFER_FLAGS          4

#define CMSG32_SPACE(Length) (AFD_CMSG32_HEADER_LENGTH + ALIGN_UP_BY(Length, sizeof(ULONG)))

NTSTATUS
AfdRearmDatagram(PAFD_FCB FCB)
{
    NTSTATUS Status = STATUS_SUCCESS;

    /* A transport that completes a receive at once comes back here, that only asks for another round */
    FCB->ReceiveRepostPending = TRUE;
    if (FCB->ReceiveRepostActive)
        return STATUS_SUCCESS;

    FCB->ReceiveRepostActive = TRUE;
    while (NT_SUCCESS(Status) && FCB->ReceiveRepostPending)
    {
        FCB->ReceiveRepostPending = FALSE;
        if (!(FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS) || FCB->CleanedUp || FCB->SharedData.State == SOCKET_STATE_CLOSED ||
            FCB->ReceiveIrp.InFlightRequest || !FCB->AddressFile.Object || !FCB->AddressFrom ||
            !FCB->Recv.Window)
            break;

        FCB->AddressFrom->Options = FCB->RecvControl;
        FCB->AddressFrom->OptionsLength = FCB->RecvControl ? AFD_RECV_CONTROL_SIZE : 0;
        Status = TdiReceiveDatagram(&FCB->ReceiveIrp.InFlightRequest, FCB->AddressFile.Object, 0, FCB->Recv.Window,
                                    FCB->ReceiveWindowAllocationSize, FCB->AddressFrom, PacketSocketRecvComplete, FCB);
    }
    FCB->ReceiveRepostPending = FALSE;
    FCB->ReceiveRepostActive = FALSE;
    return NT_SUCCESS(Status) ? STATUS_SUCCESS : Status;
}

static VOID
AfdReportDatagrams(PAFD_FCB FCB)
{
    if (IsListEmpty(&FCB->DatagramList))
    {
        FCB->PollState &= ~AFD_EVENT_RECEIVE;
        return;
    }
    FCB->PollState |= AFD_EVENT_RECEIVE;
    FCB->PollStatus[FD_READ_BIT] = CONTAINING_RECORD(FCB->DatagramList.Flink, AFD_STORED_DATAGRAM, ListEntry)->Status;
    PollReeval(FCB->DeviceExt, FCB->FileObject);
}

/* Returns the room that all control data needs, and copies it if there is that much */
static UINT
AfdCopyControlData(PUCHAR Destination, UINT Room, const UCHAR *Source, UINT Length, BOOLEAN Is32Bit)
{
    const TDI_CMSGHDR *Header;
    UINT Offset, Data, Space, Required = 0, Pass;
    ULONG Header32[3];

    C_ASSERT(sizeof(Header32) == AFD_CMSG32_HEADER_LENGTH);
    for (Pass = 0; Pass < 2; Pass++)
    {
        if (Pass && (!Destination || Required > Room))
            break;
        Required = 0;
        for (Offset = 0; Length - Offset >= TDI_CMSG_LEN(0); Offset += (UINT)TDI_CMSG_SPACE(Data))
        {
            Header = (const TDI_CMSGHDR *)(Source + Offset);
            if (Header->cmsg_len < TDI_CMSG_LEN(0) || Header->cmsg_len > Length - Offset)
                break;
            Data = (UINT)(Header->cmsg_len - TDI_CMSG_LEN(0));
            Space = (UINT)(Is32Bit ? CMSG32_SPACE(Data) : TDI_CMSG_SPACE(Data));
            if (Pass)
            {
                RtlZeroMemory(Destination + Required, Space);
                if (Is32Bit)
                {
                    Header32[0] = AFD_CMSG32_HEADER_LENGTH + Data;
                    Header32[1] = Header->cmsg_level;
                    Header32[2] = Header->cmsg_type;
                    RtlCopyMemory(Destination + Required, Header32, sizeof(Header32));
                    RtlCopyMemory(Destination + Required + sizeof(Header32), TDI_CMSG_DATA(Header), Data);
                }
                else
                {
                    RtlCopyMemory(Destination + Required, Header, Header->cmsg_len);
                }
            }
            Required += Space;
            if (TDI_CMSG_SPACE(Data) > Length - Offset)
                break;
        }
    }
    return Required;
}

static VOID
AfdPutNumber(PAFD_MAPBUF Map, ULONG Number)
{
    if (Map->Mdl)
        RtlCopyMemory(Map->BufferAddress, &Number, sizeof(Number));
}

/* Gives the oldest datagram, and removes it unless the request only looks */
static NTSTATUS
AfdGiveDatagram(PAFD_FCB FCB, PIRP Irp)
{
    PAFD_STORED_DATAGRAM Datagram = CONTAINING_RECORD(FCB->DatagramList.Flink, AFD_STORED_DATAGRAM, ListEntry);
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PAFD_RECV_INFO Request = GetLockedData(Irp, IrpSp);
    const BOOLEAN Extra = CheckUnlockExtraBuffers(FCB, IrpSp);
    const UINT Total = Request->BufferCount + (Extra ? EXTRA_LOCK_BUFFERS : 0);
    PAFD_WSABUF ExtraBuffers = Request->BufferArray + Request->BufferCount;
    PAFD_MAPBUF Map = (PAFD_MAPBUF)(Request->BufferArray + Total), ExtraMap = Map + Request->BufferCount;
    PTA_ADDRESS From = &Datagram->Address->Address[0];
    NTSTATUS Status = Datagram->Status;
    UINT Copied, Length, Room;
    ULONG Flags = 0;

    if (!AfdMapBuffers(Map, Total))
        return STATUS_INSUFFICIENT_RESOURCES;

    Copied = AfdCopyToBuffers(Request->BufferArray, Map, Request->BufferCount, 0, Datagram->Buffer, Datagram->Len);
    if (Copied != Datagram->Len)
        Flags |= MSG_TRUNC;

    if (Extra && ExtraMap[BUFFER_ADDRESS].Mdl && ExtraMap[BUFFER_ADDRESS_LENGTH].Mdl)
    {
        Length = min(From->AddressLength + sizeof(From->AddressType), ExtraBuffers[BUFFER_ADDRESS].len);
        RtlCopyMemory(ExtraMap[BUFFER_ADDRESS].BufferAddress, &From->AddressType, Length);
        AfdPutNumber(&ExtraMap[BUFFER_ADDRESS_LENGTH], Length);
    }
    if (Extra && AfdIsRecvMsgRequest(Irp, IrpSp))
    {
        Room = ExtraMap[BUFFER_CONTROL].Mdl ? ExtraBuffers[BUFFER_CONTROL].len : 0;
        Length = AfdCopyControlData(ExtraMap[BUFFER_CONTROL].BufferAddress, Room, Datagram->Control, Datagram->ControlLen,
                                    AfdIs32bitIoctl(Irp));
        if (Length > Room)
            Flags |= MSG_CTRUNC;
        AfdPutNumber(&ExtraMap[BUFFER_CONTROL_LENGTH], Length);
        AfdPutNumber(&ExtraMap[BUFFER_FLAGS], Flags);
    }

    /* A datagram with a status of its own reports one that the socket sent and nobody took */
    if (NT_SUCCESS(Status) && Flags)
        Status = STATUS_BUFFER_OVERFLOW;
    Irp->IoStatus.Information = Copied;

    if (!(Request->TdiFlags & TDI_RECEIVE_PEEK))
    {
        RemoveEntryList(&Datagram->ListEntry);
        FCB->Recv.Content -= Datagram->Len;
        ExFreePoolWithTag(Datagram->Address, TAG_AFD_TRANSPORT_ADDRESS);
        ExFreePoolWithTag(Datagram, TAG_AFD_STORED_DATAGRAM);
    }
    return Status;
}

static BOOLEAN
AfdComesFromPeer(PTRANSPORT_ADDRESS Peer, PTRANSPORT_ADDRESS From)
{
    PTA_ADDRESS PeerAddress = &Peer->Address[0], FromAddress = &From->Address[0];
    PTDI_ADDRESS_IP PeerIp = (PTDI_ADDRESS_IP)PeerAddress->Address, FromIp = (PTDI_ADDRESS_IP)FromAddress->Address;

    if (!Peer->TAAddressCount)
        return TRUE;
    if (PeerAddress->AddressType != FromAddress->AddressType)
        return FALSE;
    if (PeerAddress->AddressType == TDI_ADDRESS_TYPE_IP)
        return PeerIp->in_addr == FromIp->in_addr && PeerIp->sin_port == FromIp->sin_port;
    return PeerAddress->AddressLength == FromAddress->AddressLength &&
           RtlEqualMemory(PeerAddress->Address, FromAddress->Address, PeerAddress->AddressLength);
}

static PAFD_STORED_DATAGRAM
AfdCopyDatagram(PAFD_FCB FCB, NTSTATUS Status, UINT Length)
{
    PTDI_CONNECTION_INFORMATION From = FCB->AddressFrom;
    UINT ControlOffset = ALIGN_UP_BY(FIELD_OFFSET(AFD_STORED_DATAGRAM, Buffer) + Length, MAX_NATURAL_ALIGNMENT), ControlLength = 0;
    PAFD_STORED_DATAGRAM Datagram;

    if (FCB->RecvControl && From->Options == FCB->RecvControl && From->OptionsLength > 0 && From->OptionsLength <= AFD_RECV_CONTROL_SIZE)
        ControlLength = From->OptionsLength;

    Datagram = ExAllocatePoolWithTag(NonPagedPool, ControlOffset + ControlLength, TAG_AFD_STORED_DATAGRAM);
    if (!Datagram)
        return NULL;
    Datagram->Address = TaCopyTransportAddress(From->RemoteAddress);
    if (!Datagram->Address)
    {
        ExFreePoolWithTag(Datagram, TAG_AFD_STORED_DATAGRAM);
        return NULL;
    }
    Datagram->Status = Status;
    Datagram->Len = Length;
    Datagram->ControlLen = ControlLength;
    Datagram->Control = (PUCHAR)Datagram + ControlOffset;
    RtlCopyMemory(Datagram->Buffer, FCB->Recv.Window, Length);
    RtlCopyMemory(Datagram->Control, FCB->RecvControl, ControlLength);
    return Datagram;
}

/* A datagram for which there is no room, or no memory, is lost */
static VOID
AfdStoreDatagram(PAFD_FCB FCB, NTSTATUS Status, ULONG_PTR Length)
{
    PTRANSPORT_ADDRESS From = FCB->AddressFrom->RemoteAddress;
    PAFD_STORED_DATAGRAM Datagram;

    if (FCB->RemoteAddress && From && !AfdComesFromPeer(FCB->RemoteAddress, From))
        return;
    if (Length > FCB->ReceiveWindowAllocationSize || Length > MAXULONG - FCB->Recv.Content ||
        (FCB->Recv.Size ? FCB->Recv.Content >= FCB->Recv.Size : !IsListEmpty(&FCB->DatagramList)))
        return;

    /* One report in the queue is enough to fail the next receive */
    if (!NT_SUCCESS(Status) && !IsListEmpty(&FCB->DatagramList) &&
        !NT_SUCCESS(CONTAINING_RECORD(FCB->DatagramList.Blink, AFD_STORED_DATAGRAM, ListEntry)->Status))
        return;

    Datagram = AfdCopyDatagram(FCB, Status, (UINT)Length);
    if (!Datagram)
        return;
    FCB->Recv.Content += Datagram->Len;
    InsertTailList(&FCB->DatagramList, &Datagram->ListEntry);
}

/* Called with the socket locked, and unlocks it */
static VOID
AfdDatagramArrived(PAFD_FCB FCB, PIRP TransportIrp)
{
    NTSTATUS Status = TransportIrp->IoStatus.Status;
    PIRP Irp;

    ASSERT(FCB->ReceiveIrp.InFlightRequest == TransportIrp);
    FCB->ReceiveIrp.InFlightRequest = NULL;

    if (FCB->SharedData.State == SOCKET_STATE_CLOSED)
    {
        AfdFailWaiting(FCB, FUNCTION_RECV, STATUS_FILE_CLOSED);
    }
    else
    {
        if (Status == STATUS_SUCCESS || Status == STATUS_PORT_UNREACHABLE)
        {
            AfdStoreDatagram(FCB, Status, TransportIrp->IoStatus.Information);
            while (!IsListEmpty(&FCB->DatagramList) && (Irp = AfdTakeWaiting(FCB, FUNCTION_RECV)) != NULL)
            {
                Status = AfdGiveDatagram(FCB, Irp);
                AfdFinishReceive(FCB, Irp, Status, Irp->IoStatus.Information);
            }
            AfdReportDatagrams(FCB);
            AfdTryApplyPendingReceiveWindow(FCB);
            Status = AfdRearmDatagram(FCB);
        }
        else if (Status == STATUS_CANCELLED && TransportIrp->Cancel && FCB->ReceiveShutdown)
        {
            /* The shutdown refuses new receives only: those that wait go on, and datagrams are still stored */
            Status = AfdRearmDatagram(FCB);
        }

        /* Nothing is under way that could complete them, the next receive asks again */
        if (!NT_SUCCESS(Status))
            AfdFailWaiting(FCB, FUNCTION_RECV, Status);
    }

    if (FCB->TdiRundownEvent)
        AfdSignalTdiRundown(FCB);
    SocketStateUnlock(FCB);
}

static IO_WORKITEM_ROUTINE AfdDatagramArrivedLater;
static VOID NTAPI
AfdDatagramArrivedLater(PDEVICE_OBJECT DeviceObject, PVOID Context)
{
    PAFD_FCB FCB = Context;
    PIRP Irp;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (!SocketAcquireStateLock(FCB))
        return;

    Irp = FCB->ReceiveIrp.InFlightRequest;
    AfdDatagramArrived(FCB, Irp);
    IoFreeIrp(Irp);
}

NTSTATUS NTAPI
PacketSocketRecvComplete(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    PAFD_FCB FCB = Context;
    LARGE_INTEGER NoWait;

    UNREFERENCED_PARAMETER(DeviceObject);

    /* A datagram to the same machine arrives while its sender has locks, so waiting here could close a circle */
    NoWait.QuadPart = 0;
    if (KeGetCurrentIrql() == PASSIVE_LEVEL &&
        KeWaitForSingleObject(&FCB->Mutex, Executive, KernelMode, FALSE, &NoWait) == STATUS_SUCCESS)
    {
        AfdDatagramArrived(FCB, Irp);
        return STATUS_SUCCESS;
    }

    IoQueueWorkItem(FCB->ReceiveWorkItem, AfdDatagramArrivedLater, DelayedWorkQueue, FCB);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* The buffers of the request are locked, and the socket, which this unlocks */
static NTSTATUS
AfdReceiveDatagram(PAFD_FCB FCB, PIRP Irp, PAFD_RECV_INFO Request, BOOLEAN Extra)
{
    NTSTATUS Status = STATUS_SUCCESS;

    Irp->IoStatus.Information = 0;
    if (FCB->ReceiveShutdown)
        Status = STATUS_END_OF_FILE;
    else if (IsListEmpty(&FCB->DatagramList))
        Status = AfdRearmDatagram(FCB);

    if (NT_SUCCESS(Status))
    {
        if (!IsListEmpty(&FCB->DatagramList))
        {
            Status = AfdGiveDatagram(FCB, Irp);
            (void)AfdRearmDatagram(FCB);
        }
        else if (AfdMayWait(FCB, Request))
        {
            AfdReportDatagrams(FCB);
            AfdQueueReceive(FCB, Irp, FUNCTION_RECV);
            SocketStateUnlock(FCB);
            return STATUS_PENDING;
        }
        else
        {
            Status = STATUS_CANT_WAIT;
        }
        AfdReportDatagrams(FCB);
    }

    UnlockBuffers(Request->BufferArray, Request->BufferCount, Extra);
    return UnlockAndMaybeComplete(FCB, Status, Irp, (UINT)Irp->IoStatus.Information);
}

/* recv, without a place for the address. Called with the socket locked, and unlocks it */
NTSTATUS
AfdReceiveConnectedDatagram(PAFD_FCB FCB, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    KPROCESSOR_MODE LockMode;
    PAFD_RECV_INFO Request;

    FCB->EventSelectDisabled &= ~AFD_EVENT_RECEIVE;
    Request = LockRequest(Irp, IrpSp, FALSE, &LockMode);
    if (!Request)
        return UnlockAndMaybeComplete(FCB, STATUS_NO_MEMORY, Irp, 0);

    Request->BufferArray = LockBuffers(Request->BufferArray, Request->BufferCount, NULL, NULL, TRUE, FALSE, LockMode, AfdIs32bitIoctl(Irp));
    if (!Request->BufferArray)
        return UnlockAndMaybeComplete(FCB, STATUS_ACCESS_VIOLATION, Irp, 0);
    return AfdReceiveDatagram(FCB, Irp, Request, FALSE);
}

/* recvfrom and WSARecvMsg */
NTSTATUS NTAPI
AfdPacketSocketReadData(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    PAFD_RECV_INFO_UDP Request;
    KPROCESSOR_MODE LockMode;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);

    FCB->EventSelectDisabled &= ~AFD_EVENT_RECEIVE;
    if (FCB->SharedData.State != SOCKET_STATE_BOUND)
        return UnlockAndMaybeComplete(FCB, STATUS_INVALID_PARAMETER, Irp, 0);
    if (FCB->ReceiveShutdown)
        return UnlockAndMaybeComplete(FCB, STATUS_END_OF_FILE, Irp, 0);

    Request = LockRequest(Irp, IrpSp, FALSE, &LockMode);
    if (!Request)
        return UnlockAndMaybeComplete(FCB, STATUS_NO_MEMORY, Irp, 0);

    Request->BufferArray = LockBuffers(Request->BufferArray, Request->BufferCount, Request->Address, Request->AddressLength, TRUE, TRUE,
                                       LockMode, AfdIs32bitIoctl(Irp));
    if (!Request->BufferArray)
        return UnlockAndMaybeComplete(FCB, STATUS_ACCESS_VIOLATION, Irp, 0);
    if (AfdIsRecvMsgRequest(Irp, IrpSp) &&
        !AfdLockMessageBuffers(Request->BufferArray, Request->BufferCount, (PAFD_RECV_MSG_INFO)Request, LockMode))
    {
        UnlockBuffers(Request->BufferArray, Request->BufferCount, TRUE);
        return UnlockAndMaybeComplete(FCB, STATUS_ACCESS_VIOLATION, Irp, 0);
    }
    return AfdReceiveDatagram(FCB, Irp, (PAFD_RECV_INFO)Request, TRUE);
}
