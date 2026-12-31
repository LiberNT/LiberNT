/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Accept in two steps: the program is told of a connection, then names the socket for it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "accept.h"
#include "receive.h"

static BOOLEAN
AfdIsNewSocket(PAFD_FCB New)
{
    return New && New->SharedData.State == SOCKET_STATE_CREATED && !(New->Flags & AFD_ENDPOINT_CONNECTIONLESS) &&
           !New->Connection.Object && !New->SuperAcceptIrp && !New->CleanedUp;
}

/* Looks before it waits for the lock too: two listeners that accept into each other would never get it */
BOOLEAN
AfdLockNewSocket(PAFD_FCB New)
{
    if (!AfdIsNewSocket(New) || !SocketAcquireStateLock(New))
        return FALSE;
    if (AfdIsNewSocket(New))
        return TRUE;
    SocketStateUnlock(New);
    return FALSE;
}

/* Both are locked. Without memory for the addresses the connection stays in the queue. If it fails later, it goes away with the socket */
NTSTATUS
AfdTakeConnection(PAFD_FCB New, PAFD_TDI_OBJECT_QELT Connection)
{
    PTRANSPORT_ADDRESS Peer = Connection->ConnInfo->RemoteAddress, Address;
    PTDI_CONNECTION_INFORMATION Call = NULL, Return = NULL;
    NTSTATUS Status;

    Address = TaCopyTransportAddress(Peer);
    Status = Address ? TdiBuildConnectionInfo(&Call, Peer) : STATUS_NO_MEMORY;
    if (NT_SUCCESS(Status))
        Status = TdiBuildConnectionInfo(&Return, Peer);
    if (!NT_SUCCESS(Status))
    {
        if (Address)
            ExFreePoolWithTag(Address, TAG_AFD_TRANSPORT_ADDRESS);
        if (Call)
            ExFreePoolWithTag(Call, TAG_AFD_TDI_CONNECTION_INFORMATION);
        return Status;
    }

    ASSERT(!New->RemoteAddress && !New->ConnectCallInfo && !New->ConnectReturnInfo);
    New->RemoteAddress = Address;
    New->ConnectCallInfo = Call;
    New->ConnectReturnInfo = Return;
    New->Connection = Connection->Object;
    RemoveEntryList(&Connection->ListEntry);
    AfdFreeQueuedConnection(Connection, FALSE);
    return MakeSocketIntoConnection(New);
}

static NTSTATUS
AfdTellConnection(PAFD_FCB FCB, PIRP Irp)
{
    PAFD_TDI_OBJECT_QELT Connection = AfdFirstConnection(FCB);
    PTRANSPORT_ADDRESS Peer = Connection->ConnInfo->RemoteAddress;
    PAFD_RECEIVED_ACCEPT_DATA Answer = Irp->AssociatedIrp.SystemBuffer;
    ULONG AddressLength = TaLengthOfTransportAddress(Peer);
    ULONG Length = FIELD_OFFSET(AFD_RECEIVED_ACCEPT_DATA, Address) + AddressLength;
    NTSTATUS Status = STATUS_BUFFER_TOO_SMALL;

    if (IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength >= Length)
    {
        Answer->SequenceNumber = Connection->Seq;
        RtlCopyMemory(&Answer->Address, Peer, AddressLength);
        Status = STATUS_SUCCESS;
    }
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = NT_SUCCESS(Status) ? Length : 0;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
    return Status;
}

/* The oldest request first. A connection that an accept was told of is still in the queue, so nobody else may be served then */
VOID
AfdServeWaitingAccepts(PAFD_FCB FCB)
{
    PIRP Irp;

    /* FIXME: two accepts that wait at the same time can be told of the same connection, one of them fails later */
    while (AfdFirstConnection(FCB) && (Irp = AfdTakeWaiting(FCB, FUNCTION_PREACCEPT)) != NULL)
    {
        if (AfdIsSuperAccept(Irp))
            AfdServeSuperAccept(FCB, Irp);
        else if (NT_SUCCESS(AfdTellConnection(FCB, Irp)))
            break;
    }
}

NTSTATUS
AfdWaitForListen(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);
    if (FCB->SharedData.State != SOCKET_STATE_LISTENING || FCB->CleanedUp)
        return UnlockAndMaybeComplete(FCB, STATUS_INVALID_PARAMETER, Irp, 0);
    if (AfdFirstConnection(FCB))
    {
        Status = AfdTellConnection(FCB, Irp);
        SocketStateUnlock(FCB);
        return Status;
    }
    if (FCB->NonBlocking)
        return UnlockAndMaybeComplete(FCB, STATUS_CANT_WAIT, Irp, 0);
    return LeaveIrpUntilLater(FCB, Irp, FUNCTION_PREACCEPT);
}

static NTSTATUS
AfdAcceptInto(PAFD_FCB FCB, PAFD_TDI_OBJECT_QELT Connection, PFILE_OBJECT File, PDEVICE_OBJECT DeviceObject)
{
    PAFD_FCB New;
    NTSTATUS Status;

    if (File->DeviceObject != DeviceObject)
        return STATUS_INVALID_HANDLE;
    New = File->FsContext;
    if (!AfdLockNewSocket(New))
        return STATUS_INVALID_PARAMETER;
    Status = AfdTakeConnection(New, Connection);
    SocketStateUnlock(New);
    AfdReportConnections(FCB);
    return Status;
}

NTSTATUS
AfdAccept(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    PAFD_ACCEPT_DATA Request = Irp->AssociatedIrp.SystemBuffer;
    PAFD_ACCEPT_DATA32 Request32 = Irp->AssociatedIrp.SystemBuffer;
    const BOOLEAN Is32Bit = AfdIs32bitIoctl(Irp);
    PAFD_TDI_OBJECT_QELT Connection;
    PFILE_OBJECT File = NULL;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);
    if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < (Is32Bit ? sizeof(*Request32) : sizeof(*Request)))
        return UnlockAndMaybeComplete(FCB, STATUS_INVALID_PARAMETER, Irp, 0);

    FCB->EventSelectDisabled &= ~AFD_EVENT_ACCEPT;
    Connection = AfdFindConnection(FCB, Is32Bit ? Request32->SequenceNumber : Request->SequenceNumber);
    if (Connection)
        Status = ObReferenceObjectByHandle(Is32Bit ? UlongToHandle(Request32->ListenHandle) : Request->ListenHandle, 0, *IoFileObjectType,
                                           Irp->RequestorMode, (PVOID *)&File, NULL);
    if (File)
        Status = AfdAcceptInto(FCB, Connection, File, DeviceObject);
    Status = UnlockAndMaybeComplete(FCB, Status, Irp, 0);

    /* This may close the socket, which has to wait for its transport */
    if (File)
        ObDereferenceObject(File);
    return Status;
}
