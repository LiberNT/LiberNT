/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS kernel
 * FILE:             drivers/net/afd/afd/connect.c
 * PURPOSE:          Ancillary functions driver
 * PROGRAMMER:       Art Yerkes (ayerkes@speakeasy.net)
 * UPDATE HISTORY:
 * 20040708 Created
 * COPYRIGHT:        Copyright 2026 LiberNT
 */

#include "afd.h"
#include "endpoint.h"
#include "receive.h"
#include "send.h"
#include "usermemory.h"
#include <ws2ipdef.h>
#define IPHLPAPI_DLL_LINKAGE
#include <netioapi.h>

/* Addresses of both IP families look the same to the transport and to the routes behind the family */
C_ASSERT(sizeof(TDI_ADDRESS_IP) == sizeof(SOCKADDR_IN) - sizeof(ADDRESS_FAMILY));
C_ASSERT(sizeof(TDI_ADDRESS_IP6) == sizeof(SOCKADDR_IN6) - sizeof(ADDRESS_FAMILY));
C_ASSERT(FIELD_OFFSET(TDI_ADDRESS_IP6, sin6_scope_id) == FIELD_OFFSET(SOCKADDR_IN6, sin6_scope_id) - sizeof(ADDRESS_FAMILY));

static IO_COMPLETION_ROUTINE AfdConnectDone;

VOID
AfdForgetPeer(PAFD_FCB FCB)
{
    AfdFreeIfSet(FCB->RemoteAddress, TAG_AFD_TRANSPORT_ADDRESS);
    FCB->RemoteAddress = NULL;
    FCB->ConnectedSourceAddress = FCB->ConnectedSourceScope = 0;
    RtlZeroMemory(FCB->ConnectedSource6, sizeof(FCB->ConnectedSource6));
}

NTSTATUS
AfdSetPeer(PAFD_FCB FCB, PTRANSPORT_ADDRESS Address)
{
    PTDI_CONNECTION_INFORMATION Call = NULL, Return = NULL;
    PTRANSPORT_ADDRESS Copy = TaCopyTransportAddress(Address);
    NTSTATUS Status = Copy ? TdiBuildConnectionInfo(&Call, Address) : STATUS_INSUFFICIENT_RESOURCES;

    if (NT_SUCCESS(Status))
        Status = TdiBuildConnectionInfo(&Return, Address);
    if (!NT_SUCCESS(Status))
    {
        AfdFreeIfSet(Copy, TAG_AFD_TRANSPORT_ADDRESS);
        AfdFreeIfSet(Call, TAG_AFD_TDI_CONNECTION_INFORMATION);
        return Status;
    }

    AfdForgetPeer(FCB);
    AfdFreeIfSet(FCB->ConnectCallInfo, TAG_AFD_TDI_CONNECTION_INFORMATION);
    AfdFreeIfSet(FCB->ConnectReturnInfo, TAG_AFD_TDI_CONNECTION_INFORMATION);
    FCB->RemoteAddress = Copy;
    FCB->ConnectCallInfo = Call;
    FCB->ConnectReturnInfo = Return;
    return STATUS_SUCCESS;
}

/* The connection of an attempt that has failed is still there, its transport could not be asked to close it while it answered */
NTSTATUS
AfdOpenConnection(PAFD_FCB FCB)
{
    NTSTATUS Status;

    AfdCloseConnection(&FCB->Connection);
    Status = TdiOpenConnectionEndpointFile(&FCB->TdiDeviceName, &FCB->Connection.Handle, &FCB->Connection.Object);
    if (NT_SUCCESS(Status))
        Status = TdiAssociateAddressFile(FCB->AddressFile.Handle, FCB->Connection.Object);
    if (!NT_SUCCESS(Status))
    {
        AfdCloseConnection(&FCB->Connection);
        return Status;
    }

    if (FCB->QosDscp != QOS_MARK_UNMARKED && !NT_SUCCESS(AfdApplyQosMarking(FCB)))
        AFD_DbgPrint(MIN_TRACE, ("the connection of socket %p is not marked\n", FCB));
    return STATUS_SUCCESS;
}

/* The receive window leaves room to grow after a program has set a small one */
NTSTATUS
AfdStartStream(PAFD_FCB FCB)
{
    const ULONG Capacity = max(FCB->Recv.Size, AfdReceiveWindowSize);

    ASSERT(!FCB->Recv.Window && !FCB->Send.Window);
    FCB->Recv.Window = AfdAllocateWindow(Capacity);
    FCB->Send.Window = AfdAllocateWindow(FCB->Send.Size * 2);
    if (!FCB->Recv.Window || !FCB->Send.Window)
    {
        if (FCB->Recv.Window)
            AfdFreeWindow(FCB->Recv.Window);
        if (FCB->Send.Window)
            AfdFreeWindow(FCB->Send.Window);
        FCB->Recv.Window = FCB->Send.Window = NULL;
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    FCB->ReceiveWindowAllocationSize = Capacity;
    FCB->SharedData.State = SOCKET_STATE_CONNECTED;
    FCB->PollState |= AFD_EVENT_CONNECT | AFD_EVENT_SEND;
    FCB->PollStatus[FD_CONNECT_BIT] = FCB->PollStatus[FD_WRITE_BIT] = STATUS_SUCCESS;
    AfdAdvanceStream(FCB);
    PollReeval(FCB->DeviceExt, FCB->FileObject);
    return STATUS_SUCCESS;
}

/* A socket that was bound to no address of its own is found under the one that leads to the peer */
static VOID
AfdFindSource(PAFD_FCB FCB, const TA_ADDRESS *Peer)
{
    SOCKADDR_INET Destination = { { 0 } }, Source;
    MIB_IPFORWARD_ROW2 Route;

    if (Peer->AddressType != TDI_ADDRESS_TYPE_IP && Peer->AddressType != TDI_ADDRESS_TYPE_IP6)
        return;
    Destination.si_family = Peer->AddressType;
    RtlCopyMemory((PUCHAR)&Destination + sizeof(ADDRESS_FAMILY), Peer->Address,
                  min(Peer->AddressLength, sizeof(Destination) - sizeof(ADDRESS_FAMILY)));
    if (!NT_SUCCESS(GetBestRoute2(NULL, 0, NULL, &Destination, 0, &Route, &Source)) || Source.si_family != Peer->AddressType)
        return;

    if (Source.si_family == AF_INET)
    {
        FCB->ConnectedSourceAddress = Source.Ipv4.sin_addr.s_addr;
        return;
    }
    RtlCopyMemory(FCB->ConnectedSource6, &Source.Ipv6.sin6_addr, sizeof(FCB->ConnectedSource6));
    FCB->ConnectedSourceScope = Source.Ipv6.sin6_scope_id;
}

static BOOLEAN
AfdIsNobody(const TA_ADDRESS *Address)
{
    static const USHORT Zero[8];
    const TDI_ADDRESS_IP6 *Ip6 = (const TDI_ADDRESS_IP6 *)Address->Address;
    const TDI_ADDRESS_IP *Ip = (const TDI_ADDRESS_IP *)Address->Address;

    if (Address->AddressType == TDI_ADDRESS_TYPE_IP)
        return Address->AddressLength >= sizeof(*Ip) && !Ip->sin_port && !Ip->in_addr;
    if (Address->AddressType == TDI_ADDRESS_TYPE_IP6)
        return Address->AddressLength >= sizeof(*Ip6) && !Ip6->sin6_port && RtlEqualMemory(Ip6->sin6_addr, Zero, sizeof(Zero));
    return Address->AddressType == AF_UNSPEC;
}

static BOOLEAN
AfdFitsItsType(PTRANSPORT_ADDRESS Address)
{
    return TaLengthOfTransportAddress(Address) <= TaLengthOfTransportAddressByType(Address->Address[0].AddressType);
}

static NTSTATUS
AfdNamePeer(PAFD_FCB FCB, PTRANSPORT_ADDRESS Address)
{
    PTRANSPORT_ADDRESS Copy;

    if (FCB->SharedData.State != SOCKET_STATE_BOUND)
        return STATUS_INVALID_PARAMETER;
    if (AfdIsNobody(&Address->Address[0]))
    {
        AfdForgetPeer(FCB);
        return STATUS_SUCCESS;
    }
    if (!AfdFitsItsType(Address))
        return STATUS_INVALID_PARAMETER;
    Copy = TaCopyTransportAddress(Address);
    if (!Copy)
        return STATUS_INSUFFICIENT_RESOURCES;
    AfdForgetPeer(FCB);
    FCB->RemoteAddress = Copy;
    AfdFindSource(FCB, &Copy->Address[0]);
    return STATUS_SUCCESS;
}

static BOOLEAN
AfdBringsData(PIO_STACK_LOCATION IrpSp)
{
    return IrpSp->Parameters.DeviceIoControl.IoControlCode == IOCTL_AFD_SUPER_CONNECT;
}

/* The library tells a program from the first two errors what has become of its earlier connect */
static NTSTATUS
AfdMayConnect(PAFD_FCB FCB, BOOLEAN WithData)
{
    if (FCB->SharedData.State == SOCKET_STATE_CONNECTED)
        return STATUS_CONNECTION_ACTIVE;
    if (FCB->SharedData.State == SOCKET_STATE_CONNECTING && !WithData)
        return STATUS_ADDRESS_ALREADY_ASSOCIATED;
    if (FCB->SharedData.State != SOCKET_STATE_BOUND || FCB->SuperAcceptIrp || FCB->DisconnectIrp.InFlightRequest)
        return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

/* The request waits in its list until the transport has answered, also when it is cancelled. That way there is only one attempt at a
   time, and the program knows the state of the socket when its request ends */
static VOID
AfdEndConnect(PAFD_FCB FCB, NTSTATUS Status)
{
    PIRP Irp = CONTAINING_RECORD(RemoveHeadList(&FCB->PendingIrpList[FUNCTION_CONNECT]), IRP, Tail.Overlay.ListEntry);
    const BOOLEAN Answered = NT_SUCCESS(Status);
    KIRQL OldIrql;

    ASSERT(IsListEmpty(&FCB->PendingIrpList[FUNCTION_CONNECT]) && !FCB->ConnectIrp.InFlightRequest);

    /* A cancel routine that has begun to run has read what it needs of the request when it gives the lock back */
    IoAcquireCancelSpinLock(&OldIrql);
    (void)IoSetCancelRoutine(Irp, NULL);
    IoReleaseCancelSpinLock(OldIrql);

    if (FCB->SharedData.State == SOCKET_STATE_CLOSED)
    {
        AfdEndRequest(FCB, Irp, STATUS_FILE_CLOSED);
        return;
    }
    AfdTakeBytes(FCB, FALSE);
    if (Answered)
        Status = AfdStartStream(FCB);
    if (NT_SUCCESS(Status))
    {
        if (AfdBringsData(IoGetCurrentIrpStackLocation(Irp)))
            AfdSendWithConnect(FCB, Irp);
        else
            AfdEndRequest(FCB, Irp, STATUS_SUCCESS);
        return;
    }

    if (Answered)
        AfdResetPeer(FCB);
    else if (Irp->Cancel)
        Status = STATUS_CANCELLED;
    AfdForgetPeer(FCB);
    FCB->SharedData.State = SOCKET_STATE_BOUND;
    FCB->PollState |= AFD_EVENT_CONNECT_FAIL;
    FCB->PollStatus[FD_CONNECT_BIT] = Status;
    PollReeval(FCB->DeviceExt, FCB->FileObject);
    AfdEndRequest(FCB, Irp, Status);
}

/* The request may have the last reference to the socket */
static NTSTATUS NTAPI
AfdConnectDone(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    PAFD_FCB FCB = Context;
    PFILE_OBJECT FileObject = FCB->FileObject;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (!SocketAcquireStateLock(FCB))
        return STATUS_FILE_CLOSED;

    ASSERT(FCB->ConnectIrp.InFlightRequest == Irp);
    ObReferenceObject(FileObject);
    FCB->ConnectIrp.InFlightRequest = NULL;
    AfdEndConnect(FCB, Irp->IoStatus.Status);
    AfdSignalTdiRundown(FCB);
    SocketStateUnlock(FCB);
    ObDereferenceObjectDeferDelete(FileObject);
    return STATUS_SUCCESS;
}

/* FALSE if the transport does not try any more. One that does not look at the cancel flag gives up when the connection is reset */
BOOLEAN
AfdStopConnecting(PAFD_FCB FCB)
{
    if (!FCB->ConnectIrp.InFlightRequest)
        return FALSE;
    IoCancelIrp(FCB->ConnectIrp.InFlightRequest);
    if (FCB->ConnectIrp.InFlightRequest)
        AfdResetPeer(FCB);
    return TRUE;
}

static NTSTATUS
AfdStartConnect(PAFD_FCB FCB, PIRP Irp)
{
    NTSTATUS Status = QueueUserModeIrp(FCB, Irp, FUNCTION_CONNECT);

    if (Status != STATUS_PENDING)
    {
        AfdForgetPeer(FCB);
        return Status;
    }

    FCB->SharedData.State = SOCKET_STATE_CONNECTING;
    FCB->PollState &= ~(AFD_EVENT_CONNECT | AFD_EVENT_CONNECT_FAIL);
    FCB->EventSelectDisabled &= ~(AFD_EVENT_CONNECT | AFD_EVENT_CONNECT_FAIL);
    FCB->PollStatus[FD_CONNECT_BIT] = STATUS_SUCCESS;
    AfdOfferBytes(FCB, FALSE);
    Status = TdiConnect(&FCB->ConnectIrp.InFlightRequest, FCB->Connection.Object, FCB->ConnectCallInfo, FCB->ConnectReturnInfo,
                        AfdConnectDone, FCB);

    /* The transport was not asked */
    if (FCB->SharedData.State == SOCKET_STATE_CONNECTING && !FCB->ConnectIrp.InFlightRequest)
        AfdEndConnect(FCB, Status);
    return STATUS_PENDING;
}

static NTSTATUS
AfdPrepareConnect(PAFD_FCB FCB, PIRP Irp, PTRANSPORT_ADDRESS Address, BOOLEAN WithData)
{
    PAFD_OUTGOING Data = NULL;
    NTSTATUS Status = AfdMayConnect(FCB, WithData);

    if (NT_SUCCESS(Status) && !AfdFitsItsType(Address))
        Status = STATUS_INVALID_PARAMETER;
    if (!NT_SUCCESS(Status))
        return Status;

    Status = AfdSetPeer(FCB, Address);
    if (NT_SUCCESS(Status) && WithData)
        Status = AfdCaptureBuffer(Irp, Irp->UserBuffer,
                                  Irp->UserBuffer ? IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength : 0,
                                  &Data);
    if (NT_SUCCESS(Status))
    {
        Status = AfdOpenConnection(FCB);
        if (!NT_SUCCESS(Status) && Data)
            AfdReleaseSend(Irp);
    }
    if (!NT_SUCCESS(Status))
        AfdForgetPeer(FCB);
    return Status;
}

static NTSTATUS
AfdReadAddress(PIRP Irp, PIO_STACK_LOCATION IrpSp, PVOID *Request, PTRANSPORT_ADDRESS *Address)
{
    const ULONG Offset = AfdBringsData(IrpSp) ? FIELD_OFFSET(AFD_SUPER_CONNECT_INFO, RemoteAddress)
                                              : FIELD_OFFSET(AFD_CONNECT_INFO, RemoteAddress);
    const ULONG Length = IrpSp->Parameters.DeviceIoControl.InputBufferLength;
    NTSTATUS Status = AfdReadInput(Irp, IrpSp, TAG_AFD_TRANSPORT_ADDRESS, Request);

    if (!NT_SUCCESS(Status))
        return Status;
    *Address = (PTRANSPORT_ADDRESS)((PUCHAR)*Request + Offset);
    if (Length >= Offset && TaIsValidTransportAddress(*Address, Length - Offset) && (*Address)->TAAddressCount == 1)
        return STATUS_SUCCESS;
    ExFreePoolWithTag(*Request, TAG_AFD_TRANSPORT_ADDRESS);
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS
AfdConnect(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PAFD_FCB FCB = FileObject->FsContext;
    const BOOLEAN WithData = AfdBringsData(IrpSp);
    PTRANSPORT_ADDRESS Address;
    BOOLEAN Datagrams;
    NTSTATUS Status;
    PVOID Request;

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);

    Datagrams = (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS) != 0;
    Status = AfdReadAddress(Irp, IrpSp, &Request, &Address);
    if (!NT_SUCCESS(Status))
        return UnlockAndMaybeComplete(FCB, Status, Irp, 0);

    /* The library binds a socket before it connects it, a driver need not */
    if (!WithData && Irp->RequestorMode == KernelMode && FCB->SharedData.State == SOCKET_STATE_CREATED && !FCB->SuperAcceptIrp)
        Status = AfdBindToAny(FCB, Address->Address[0].AddressType);
    if (NT_SUCCESS(Status) && !Datagrams)
        Status = AfdPrepareConnect(FCB, Irp, Address, WithData);
    else if (NT_SUCCESS(Status))
        Status = WithData ? STATUS_INVALID_PARAMETER : AfdNamePeer(FCB, Address);
    ExFreePoolWithTag(Request, TAG_AFD_TRANSPORT_ADDRESS);
    if (!NT_SUCCESS(Status) || Datagrams)
        return UnlockAndMaybeComplete(FCB, Status, Irp, 0);

    ObReferenceObject(FileObject);
    Status = AfdStartConnect(FCB, Irp);
    SocketStateUnlock(FCB);
    ObDereferenceObject(FileObject);
    return Status;
}
