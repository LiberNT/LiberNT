/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Create a socket, take it away from its transport and free it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "connection.h"
#include "endpoint.h"
#include "usermemory.h"

#define AFD_SEND_WINDOW 0x10000

ULONG AfdReceiveWindowSize = 0x40000;
ULONG AfdReportedReceiveWindowSize = 0x10000;

static NTSTATUS
AfdComplete(PIRP Irp, NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
    return Status;
}

/* The name of the transport is a counted string, and its terminator is part of the attribute */
static NTSTATUS
AfdFindCreatePacket(PFILE_FULL_EA_INFORMATION Attribute, PAFD_CREATE_PACKET *Found)
{
    const ULONG Fixed = FIELD_OFFSET(AFD_CREATE_PACKET, TransportName) + sizeof(WCHAR);
    PAFD_CREATE_PACKET Packet;

    *Found = NULL;
    if (!Attribute)
        return STATUS_SUCCESS;
    if (Attribute->EaValueLength < Fixed)
        return STATUS_ACCESS_VIOLATION;

    Packet = (PAFD_CREATE_PACKET)(Attribute->EaName + Attribute->EaNameLength + 1);
    if (!Packet->SizeOfTransportName || Packet->SizeOfTransportName > Attribute->EaValueLength - Fixed)
        return STATUS_ACCESS_VIOLATION;
    if (Packet->SizeOfTransportName % sizeof(WCHAR))
        return STATUS_INVALID_PARAMETER;
    *Found = Packet;
    return STATUS_SUCCESS;
}

static VOID
AfdFreeIfSet(PVOID Block, ULONG Tag)
{
    if (Block)
        ExFreePoolWithTag(Block, Tag);
}

static VOID
AfdFreeSocket(PAFD_FCB FCB)
{
    if (FCB->EventSelect)
        ObDereferenceObject(FCB->EventSelect);

    if (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS)
        AfdFreeIfSet(FCB->Recv.Window, TAG_AFD_DATA_BUFFER);
    else if (FCB->Recv.Window)
        AfdFreeWindow(FCB->Recv.Window);
    if (FCB->Send.Window)
        AfdFreeWindow(FCB->Send.Window);
    if (FCB->PendingSendWindow)
        AfdFreeWindow(FCB->PendingSendWindow);

    AfdFreeIfSet(FCB->Context, TAG_AFD_SOCKET_CONTEXT);
    AfdFreeIfSet(FCB->AddressFrom, TAG_AFD_TDI_CONNECTION_INFORMATION);
    AfdFreeIfSet(FCB->RecvControl, TAG_AFD_DATA_BUFFER);
    AfdFreeIfSet(FCB->SendDatagramBuffer, TAG_AFD_DATA_BUFFER);
    AfdFreeIfSet(FCB->ConnectCallInfo, TAG_AFD_TDI_CONNECTION_INFORMATION);
    AfdFreeIfSet(FCB->ConnectReturnInfo, TAG_AFD_TDI_CONNECTION_INFORMATION);
    AfdFreeIfSet(FCB->ListenIrp.ConnectionCallInfo, TAG_AFD_TDI_CONNECTION_INFORMATION);
    AfdFreeIfSet(FCB->ListenIrp.ConnectionReturnInfo, TAG_AFD_TDI_CONNECTION_INFORMATION);
    AfdFreeIfSet(FCB->ConnectData, TAG_AFD_CONNECT_DATA);
    AfdFreeIfSet(FCB->ConnectOptions, TAG_AFD_CONNECT_OPTIONS);
    AfdFreeIfSet(FCB->DisconnectData, TAG_AFD_DISCONNECT_DATA);
    AfdFreeIfSet(FCB->DisconnectOptions, TAG_AFD_DISCONNECT_OPTIONS);
    AfdFreeIfSet(FCB->LocalAddress, TAG_AFD_TRANSPORT_ADDRESS);
    AfdFreeIfSet(FCB->RemoteAddress, TAG_AFD_TRANSPORT_ADDRESS);
    AfdFreeIfSet(FCB->OnConnectSendBuffer, TAG_AFD_SUPER_CONNECT_BUFFER);
    AfdFreeIfSet(FCB->TdiDeviceName.Buffer, TAG_AFD_TRANSPORT_ADDRESS);
    if (FCB->ReceiveWorkItem)
        IoFreeWorkItem(FCB->ReceiveWorkItem);
    if (FCB->DisconnectWorkItem)
        IoFreeWorkItem(FCB->DisconnectWorkItem);
    ExFreePoolWithTag(FCB, TAG_AFD_FCB);
}

static VOID
AfdInitializeSocket(PAFD_FCB FCB, PDEVICE_OBJECT DeviceObject, PFILE_OBJECT FileObject, PAFD_CREATE_PACKET Packet)
{
    UINT Function;

    RtlZeroMemory(FCB, sizeof(*FCB));
    FCB->SharedData.State = SOCKET_STATE_CREATED;
    FCB->FileObject = FileObject;
    FCB->DeviceExt = DeviceObject->DeviceExtension;
    FCB->QosDscp = QOS_MARK_UNMARKED;
    FCB->AddressFile.Handle = FCB->Connection.Handle = INVALID_HANDLE_VALUE;
    FCB->Recv.Size = AfdReceiveWindowSize;
    FCB->ReportedReceiveWindowSize = AfdReportedReceiveWindowSize;
    FCB->Send.Size = AFD_SEND_WINDOW;
    if (Packet)
    {
        /* TODO: the type of the group */
        FCB->Flags = Packet->EndpointFlags;
        FCB->GroupID = Packet->GroupID;
    }

    KeInitializeMutex(&FCB->Mutex, 0);
    KeInitializeTimer(&FCB->DisconnectTimer);
    KeInitializeDpc(&FCB->DisconnectDpc, AfdDrainTimeout, FCB);
    for (Function = 0; Function < MAX_FUNCTIONS; Function++)
        InitializeListHead(&FCB->PendingIrpList[Function]);
    InitializeListHead(&FCB->DatagramList);
    InitializeListHead(&FCB->PendingConnections);
    InitializeListHead(&FCB->AddressListChangeEntry);

    /* Nothing holds a datagram back */
    if (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS)
        FCB->PollState = AFD_EVENT_SEND;
}

static BOOLEAN
AfdAllocateParts(PAFD_FCB FCB, PDEVICE_OBJECT DeviceObject, PAFD_CREATE_PACKET Packet)
{
    FCB->DisconnectWorkItem = IoAllocateWorkItem(DeviceObject);
    if (!FCB->DisconnectWorkItem)
        return FALSE;

    if (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS)
    {
        FCB->ReceiveWorkItem = IoAllocateWorkItem(DeviceObject);
        if (!FCB->ReceiveWorkItem)
            return FALSE;
    }
    if (Packet)
    {
        FCB->TdiDeviceName.Buffer = ExAllocatePoolWithTag(NonPagedPoolNx, Packet->SizeOfTransportName, TAG_AFD_TRANSPORT_ADDRESS);
        if (!FCB->TdiDeviceName.Buffer)
            return FALSE;
        FCB->TdiDeviceName.Length = FCB->TdiDeviceName.MaximumLength = (USHORT)Packet->SizeOfTransportName;
        RtlCopyMemory(FCB->TdiDeviceName.Buffer, Packet->TransportName, Packet->SizeOfTransportName);
    }
    return TRUE;
}

/* Without a packet the handle is for requests that need no transport */
NTSTATUS
AfdCreateSocket(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PAFD_CREATE_PACKET Packet;
    NTSTATUS Status;
    PAFD_FCB FCB;

    FileObject->Flags |= FO_NAMED_PIPE;
    Status = AfdFindCreatePacket(Irp->AssociatedIrp.SystemBuffer, &Packet);
    if (!NT_SUCCESS(Status))
        return AfdComplete(Irp, Status);

    FCB = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*FCB), TAG_AFD_FCB);
    if (!FCB)
        return AfdComplete(Irp, STATUS_NO_MEMORY);
    AfdInitializeSocket(FCB, DeviceObject, FileObject, Packet);
    if (!AfdAllocateParts(FCB, DeviceObject, Packet))
    {
        AfdFreeSocket(FCB);
        return AfdComplete(Irp, STATUS_NO_MEMORY);
    }
    FileObject->FsContext = FCB;
    return AfdComplete(Irp, STATUS_SUCCESS);
}

static VOID
AfdFreeQueues(PAFD_FCB FCB)
{
    PAFD_STORED_DATAGRAM Datagram;

    while (!IsListEmpty(&FCB->DatagramList))
    {
        Datagram = CONTAINING_RECORD(RemoveHeadList(&FCB->DatagramList), AFD_STORED_DATAGRAM, ListEntry);
        ExFreePoolWithTag(Datagram->Address, TAG_AFD_TRANSPORT_ADDRESS);
        ExFreePoolWithTag(Datagram, TAG_AFD_STORED_DATAGRAM);
    }
}

VOID
AfdCloseTransportFile(PAFD_TDI_OBJECT File)
{
    if (File->Object)
        ObDereferenceObject(File->Object);
    if (File->Handle != INVALID_HANDLE_VALUE)
        ZwClose(File->Handle);
    File->Object = NULL;
    File->Handle = INVALID_HANDLE_VALUE;
}

VOID
AfdCloseConnection(PAFD_TDI_OBJECT Connection)
{
    if (Connection->Object)
        TdiDisassociateAddressFile(Connection->Object);
    AfdCloseTransportFile(Connection);
}

/* Ends every request that the transport has, and closes its files. The socket is not locked */
static VOID
AfdRundownTransport(PAFD_FCB FCB)
{
    PAFD_IN_FLIGHT_REQUEST Requests[IN_FLIGHT_REQUESTS] = { &FCB->ListenIrp, &FCB->ReceiveIrp, &FCB->SendIrp, &FCB->ConnectIrp,
                                                            &FCB->DisconnectIrp };
    BOOLEAN Wait = FALSE;
    KEVENT Done;
    ULONG Index;

    if (!SocketAcquireStateLock(FCB))
        return;
    if (FCB->SharedData.State == SOCKET_STATE_CLOSED)
    {
        SocketStateUnlock(FCB);
        return;
    }
    FCB->SharedData.State = SOCKET_STATE_CLOSED;
    KeInitializeEvent(&Done, NotificationEvent, FALSE);
    FCB->TdiRundownEvent = &Done;

    for (Index = 0; Index < RTL_NUMBER_OF(Requests); Index++)
    {
        if (Requests[Index]->InFlightRequest)
        {
            Wait = TRUE;
            IoCancelIrp(Requests[Index]->InFlightRequest);
        }
    }
    AfdAnswerPolls(FCB);

    /* A listening address does not close as long as it has connections */
    while (!IsListEmpty(&FCB->PendingConnections))
        AfdFreeQueuedConnection(CONTAINING_RECORD(RemoveHeadList(&FCB->PendingConnections), AFD_TDI_OBJECT_QELT, ListEntry), TRUE);
    SocketStateUnlock(FCB);

    if (Wait)
        KeWaitForSingleObject(&Done, Executive, KernelMode, FALSE, NULL);

    if (!SocketAcquireStateLock(FCB))
        return;
    FCB->TdiRundownEvent = NULL;
    AfdFreeQueues(FCB);
    SocketStateUnlock(FCB);

    AfdCloseConnection(&FCB->Connection);
    AfdCloseTransportFile(&FCB->AddressFile);
}

/* The last handle is gone. Only a connection can still have something to do, all other sockets give their address back now */
NTSTATUS
AfdCleanupSocket(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    BOOLEAN Connected;
    UINT Function;

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);

    FCB->CleanedUp = TRUE;
    Connected = AfdStreamConnected(FCB);
    if (Connected)
        AfdCloseStream(FCB);
    for (Function = 0; Function < MAX_FUNCTIONS; Function++)
        AfdCancelWaiting(FCB, Function);
    AfdAnswerPolls(FCB);
    SocketStateUnlock(FCB);

    AfdCancelSuperAcceptFor(IrpSp->FileObject);
    if (!Connected)
        AfdRundownTransport(FCB);
    return AfdComplete(Irp, STATUS_SUCCESS);
}

NTSTATUS
AfdCloseSocket(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;

    if (FCB)
    {
        AfdForgetAddressList(FCB);
        AfdRundownTransport(FCB);
        KeFlushQueuedDpcs();
        IrpSp->FileObject->FsContext = NULL;
        AfdFreeSocket(FCB);
    }
    return AfdComplete(Irp, STATUS_SUCCESS);
}

static NTSTATUS
AfdOpenTransportFile(PFILE_OBJECT File, KPROCESSOR_MODE Mode, PHANDLE Handle)
{
    if (!File)
        return STATUS_SUCCESS;
    return ObOpenObjectByPointer(File, Mode == KernelMode ? OBJ_KERNEL_HANDLE : 0, NULL, GENERIC_READ | GENERIC_WRITE, *IoFileObjectType,
                                 KernelMode, Handle);
}

static NTSTATUS
AfdReturnHandles(PIRP Irp, HANDLE Address, HANDLE Connection)
{
    AFD_TDI_HANDLE_DATA32 Handles32 = { HandleToUlong(Address), HandleToUlong(Connection) };
    AFD_TDI_HANDLE_DATA Handles = { Address, Connection };

    if (AfdIs32bitIoctl(Irp))
        return AfdWriteOutput(Irp, &Handles32, sizeof(Handles32));
    return AfdWriteOutput(Irp, &Handles, sizeof(Handles));
}

/* The handles that the driver keeps are its own. The caller gets new ones, which it closes itself */
NTSTATUS
AfdGetTdiHandles(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    const ULONG Size = AfdIs32bitIoctl(Irp) ? sizeof(AFD_TDI_HANDLE_DATA32) : sizeof(AFD_TDI_HANDLE_DATA);
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    HANDLE Address = NULL, Connection = NULL;
    NTSTATUS Status = STATUS_SUCCESS;
    PULONG Request;
    ULONG Which;

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);
    if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(ULONG) ||
        IrpSp->Parameters.DeviceIoControl.OutputBufferLength < Size)
        return UnlockAndMaybeComplete(FCB, STATUS_BUFFER_TOO_SMALL, Irp, 0);
    Request = LockRequest(Irp, IrpSp, FALSE, NULL);
    if (!Request)
        return UnlockAndMaybeComplete(FCB, STATUS_NO_MEMORY, Irp, 0);
    Which = *Request;
    if (!Which || (Which & ~(AFD_ADDRESS_HANDLE | AFD_CONNECTION_HANDLE)))
        return UnlockAndMaybeComplete(FCB, STATUS_INVALID_PARAMETER, Irp, 0);

    ASSERT(IoGetRequestorProcess(Irp) == PsGetCurrentProcess());
    if (Which & AFD_ADDRESS_HANDLE)
        Status = AfdOpenTransportFile(FCB->AddressFile.Object, Irp->RequestorMode, &Address);
    if (NT_SUCCESS(Status) && (Which & AFD_CONNECTION_HANDLE))
        Status = AfdOpenTransportFile(FCB->Connection.Object, Irp->RequestorMode, &Connection);
    if (NT_SUCCESS(Status))
        Status = AfdReturnHandles(Irp, Address, Connection);
    if (!NT_SUCCESS(Status))
    {
        if (Address)
            ZwClose(Address);
        if (Connection)
            ZwClose(Connection);
        return UnlockAndMaybeComplete(FCB, Status, Irp, 0);
    }
    return UnlockAndMaybeComplete(FCB, STATUS_SUCCESS, Irp, Size);
}

/* Only a hint. Both settings use the ordinary path, so that filters see the traffic of the machine with itself */
NTSTATUS
AfdSetLoopbackFastPath(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);

    if (FCB->CleanedUp || FCB->SharedData.State == SOCKET_STATE_CLOSED)
        Status = STATUS_FILE_CLOSED;
    else if ((FCB->Flags & (AFD_ENDPOINT_CONNECTIONLESS | AFD_ENDPOINT_RAW)) || FCB->SharedData.State == SOCKET_STATE_CONNECTED)
        Status = STATUS_NOT_IMPLEMENTED;
    else if (!IrpSp->Parameters.DeviceIoControl.InputBufferLength || !Irp->AssociatedIrp.SystemBuffer)
        Status = STATUS_INVALID_PARAMETER;
    return UnlockAndMaybeComplete(FCB, Status, Irp, 0);
}
