/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Accept into a socket that is named beforehand, with the addresses and the first data in one buffer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "accept.h"
#include "usermemory.h"

/* What the driver keeps of a request while it waits: the buffer of the program, locked, and the socket that was reserved */
typedef struct _AFD_WANTED_CONNECTION
{
    PMDL Buffer;
    PFILE_OBJECT File;
    ULONG DataLength, LocalLength, RemoteLength;
} AFD_WANTED_CONNECTION, *PAFD_WANTED_CONNECTION;

static PAFD_WANTED_CONNECTION
AfdWantedOf(PIRP Irp)
{
    ASSERT(Irp->Tail.Overlay.DriverContext[0]);
    return Irp->Tail.Overlay.DriverContext[0];
}

/* Less than the head of an address is never enough for the remote one */
#define LEAST_REMOTE_LENGTH FIELD_OFFSET(TRANSPORT_ADDRESS, Address[0].Address)

static DRIVER_CANCEL AfdCancelAcceptData;

BOOLEAN
AfdIsSuperAccept(PIRP Irp)
{
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);

    return IrpSp->MajorFunction == IRP_MJ_DEVICE_CONTROL && IrpSp->Parameters.DeviceIoControl.IoControlCode == IOCTL_AFD_SUPER_ACCEPT;
}

/* Gives everything back that the request has. The listener may be locked, and a close waits for the transport */
VOID
AfdSuperAcceptRelease(PIRP Irp)
{
    PAFD_WANTED_CONNECTION Wanted = AfdWantedOf(Irp);
    PFILE_OBJECT Listener = NULL;
    PAFD_FCB New;

    if (Wanted->File)
    {
        New = Wanted->File->FsContext;
        if (SocketAcquireStateLock(New))
        {
            if (New->SuperAcceptIrp == Irp)
            {
                Listener = New->SuperAcceptListener;
                New->SuperAcceptIrp = NULL;
                New->SuperAcceptListener = NULL;
            }
            SocketStateUnlock(New);
        }
        if (Listener)
            ObDereferenceObjectDeferDelete(Listener);
        ObDereferenceObjectDeferDelete(Wanted->File);
    }
    AfdUnlockMemory(&Wanted->Buffer);
    ExFreePoolWithTag(Wanted, TAG_AFD_ACCEPT_QUEUE);
    Irp->Tail.Overlay.DriverContext[0] = NULL;
}

VOID
AfdCompleteAcceptData(PIRP Irp, NTSTATUS Status, ULONG_PTR Information)
{
    AfdSuperAcceptRelease(Irp);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
}

/* The data comes before the addresses in the buffer. Tells how much of it the request has taken */
ULONG
AfdGiveFirstData(PIRP Irp, const VOID *Data, ULONG Length)
{
    PAFD_WANTED_CONNECTION Wanted = AfdWantedOf(Irp);

    Length = min(Length, Wanted->DataLength);
    RtlCopyMemory(Wanted->Buffer->MappedSystemVa, Data, Length);
    return Length;
}

/* The request waits in the list of the new socket, which has its connection already */
static VOID NTAPI
AfdCancelAcceptData(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PAFD_FCB New = AfdWantedOf(Irp)->File->FsContext;
    NTSTATUS Status = STATUS_CANCELLED;

    UNREFERENCED_PARAMETER(DeviceObject);

    IoReleaseCancelSpinLock(Irp->CancelIrql);
    if (SocketAcquireStateLock(New))
    {
        RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
        if (New->CleanedUp)
            Status = STATUS_CONNECTION_ABORTED;
        SocketStateUnlock(New);
    }
    AfdCompleteAcceptData(Irp, Status, 0);
}

/* The new socket is locked. Its data may be there already */
static VOID
AfdAwaitFirstData(PAFD_FCB New, PIRP Irp)
{
    InsertTailList(&New->PendingIrpList[FUNCTION_ACCEPT], &Irp->Tail.Overlay.ListEntry);
    (void)IoSetCancelRoutine(Irp, AfdCancelAcceptData);
    if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL))
    {
        RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
        AfdCompleteAcceptData(Irp, STATUS_CANCELLED, 0);
        return;
    }
    AfdSatisfyAcceptData(New);
}

/* The address begins with its area and the last two bytes of the area are its length. The library looks for it there */
static NTSTATUS
AfdWriteAddress(PUCHAR Area, ULONG Length, const TRANSPORT_ADDRESS *Address)
{
    const USHORT Size = Address->Address[0].AddressLength + sizeof(Address->Address[0].AddressType);

    if (Length < FIELD_OFFSET(TRANSPORT_ADDRESS, Address[0].Address) + (ULONG)Address->Address[0].AddressLength)
        return STATUS_BUFFER_TOO_SMALL;
    RtlCopyMemory(Area, &Address->Address[0].AddressType, Size);
    RtlCopyMemory(Area + Length - sizeof(Size), &Size, sizeof(Size));
    return STATUS_SUCCESS;
}

/* Asks the transport, because the listener need not have a certain address of its own */
static NTSTATUS
AfdWriteLocalAddress(PUCHAR Area, ULONG Length, ULONG Type, PFILE_OBJECT Connection)
{
    const ULONG Room = TaLengthOfTransportAddressByType(Type);
    PTDI_ADDRESS_INFO Info;
    NTSTATUS Status;
    PMDL Mdl;

    Info = ExAllocatePoolWithTag(NonPagedPool, FIELD_OFFSET(TDI_ADDRESS_INFO, Address) + Room, TAG_AFD_TRANSPORT_ADDRESS);
    if (!Info)
        return STATUS_NO_MEMORY;
    RtlZeroMemory(Info, FIELD_OFFSET(TDI_ADDRESS_INFO, Address) + Room);
    Mdl = IoAllocateMdl(Info, FIELD_OFFSET(TDI_ADDRESS_INFO, Address) + Room, FALSE, FALSE, NULL);
    if (!Mdl)
    {
        ExFreePoolWithTag(Info, TAG_AFD_TRANSPORT_ADDRESS);
        return STATUS_NO_MEMORY;
    }
    MmBuildMdlForNonPagedPool(Mdl);

    Status = TdiQueryInformation(Connection, TDI_QUERY_ADDRESS_INFO, Mdl);
    if (NT_SUCCESS(Status) && !TaIsValidTransportAddress(&Info->Address, Room))
        Status = STATUS_INVALID_ADDRESS;
    if (NT_SUCCESS(Status))
        Status = AfdWriteAddress(Area, Length, &Info->Address);
    ExFreePoolWithTag(Info, TAG_AFD_TRANSPORT_ADDRESS);
    return Status;
}

/* A connection that does not fit, or for which there is no memory, stays for the next request */
VOID
AfdServeSuperAccept(PAFD_FCB FCB, PIRP Irp)
{
    PAFD_TDI_OBJECT_QELT Connection = AfdFirstConnection(FCB);
    PAFD_WANTED_CONNECTION Wanted = AfdWantedOf(Irp);
    PUCHAR Area = (PUCHAR)Wanted->Buffer->MappedSystemVa + Wanted->DataLength;
    PAFD_FCB New = Wanted->File->FsContext;
    NTSTATUS Status;

    Status = AfdWriteAddress(Area + Wanted->LocalLength, Wanted->RemoteLength, Connection->ConnInfo->RemoteAddress);
    if (NT_SUCCESS(Status) && Wanted->LocalLength)
        Status = AfdWriteLocalAddress(Area, Wanted->LocalLength, FCB->LocalAddress->Address[0].AddressType, Connection->Object.Object);
    if (!NT_SUCCESS(Status))
    {
        if (Status != STATUS_BUFFER_TOO_SMALL && Status != STATUS_NO_MEMORY && Status != STATUS_INSUFFICIENT_RESOURCES)
            AfdDropConnection(Connection);
        AfdCompleteAcceptData(Irp, Status, 0);
        return;
    }

    if (!SocketAcquireStateLock(New))
    {
        AfdCompleteAcceptData(Irp, STATUS_FILE_CLOSED, 0);
        return;
    }
    Status = New->CleanedUp ? STATUS_CANCELLED : AfdTakeConnection(New, Connection);
    if (NT_SUCCESS(Status) && Wanted->DataLength)
    {
        AfdAwaitFirstData(New, Irp);
        SocketStateUnlock(New);
        return;
    }
    SocketStateUnlock(New);
    AfdCompleteAcceptData(Irp, Status, 0);
}

/* The numbers are in the output buffer, because the input buffer is the one for the data */
static NTSTATUS
AfdReadSuperAccept(PIRP Irp, PIO_STACK_LOCATION IrpSp, PAFD_SUPER_ACCEPT_INFO Request)
{
    const BOOLEAN Is32Bit = AfdIs32bitIoctl(Irp);
    AFD_SUPER_ACCEPT_INFO32 Request32 = { 0 };
    NTSTATUS Status;

    if (!Irp->UserBuffer || IrpSp->Parameters.DeviceIoControl.OutputBufferLength < (Is32Bit ? sizeof(Request32) : sizeof(*Request)))
        return STATUS_INVALID_PARAMETER;
    if (!Is32Bit)
        return AfdReadMemory(Request, Irp->UserBuffer, sizeof(*Request), Irp->RequestorMode);

    Status = AfdReadMemory(&Request32, Irp->UserBuffer, sizeof(Request32), Irp->RequestorMode);
    Request->AcceptHandle = UlongToHandle(Request32.AcceptHandle);
    Request->ReceiveDataLength = Request32.ReceiveDataLength;
    Request->LocalAddressLength = Request32.LocalAddressLength;
    Request->RemoteAddressLength = Request32.RemoteAddressLength;
    return Status;
}

/* One after the other, because their sum may be more than a ULONG holds */
static BOOLEAN
AfdPartsFit(const AFD_SUPER_ACCEPT_INFO *Request, ULONG Length)
{
    if (Request->RemoteAddressLength < LEAST_REMOTE_LENGTH || Length < Request->ReceiveDataLength)
        return FALSE;
    Length -= Request->ReceiveDataLength;
    if (Length < Request->LocalAddressLength)
        return FALSE;
    return Length - Request->LocalAddressLength >= Request->RemoteAddressLength;
}

/* From now on the socket is for this request only */
static NTSTATUS
AfdReserveSocket(PDEVICE_OBJECT DeviceObject, PIRP Irp, PFILE_OBJECT Listener, HANDLE Handle, PFILE_OBJECT *File)
{
    NTSTATUS Status;
    PAFD_FCB New;

    Status = ObReferenceObjectByHandle(Handle, 0, *IoFileObjectType, Irp->RequestorMode, (PVOID *)File, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    New = (*File)->FsContext;
    if ((*File)->DeviceObject != DeviceObject)
        Status = STATUS_INVALID_HANDLE;
    else if (!AfdLockNewSocket(New))
        Status = STATUS_INVALID_PARAMETER;
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(*File);
        *File = NULL;
        return Status;
    }
    ObReferenceObject(Listener);
    New->SuperAcceptListener = Listener;
    New->SuperAcceptIrp = Irp;
    SocketStateUnlock(New);
    return STATUS_SUCCESS;
}

static NTSTATUS
AfdCaptureSuperAccept(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp, const AFD_SUPER_ACCEPT_INFO *Request)
{
    PAFD_WANTED_CONNECTION Wanted;
    NTSTATUS Status;

    Wanted = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Wanted), TAG_AFD_ACCEPT_QUEUE);
    if (!Wanted)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Wanted, sizeof(*Wanted));
    Wanted->DataLength = Request->ReceiveDataLength;
    Wanted->LocalLength = Request->LocalAddressLength;
    Wanted->RemoteLength = Request->RemoteAddressLength;
    Irp->Tail.Overlay.DriverContext[0] = Wanted;

    Status = AfdLockMemory(IrpSp->Parameters.DeviceIoControl.Type3InputBuffer, IrpSp->Parameters.DeviceIoControl.InputBufferLength,
                           Irp->RequestorMode, IoWriteAccess, &Wanted->Buffer);
    if (NT_SUCCESS(Status))
        Status = AfdReserveSocket(DeviceObject, Irp, IrpSp->FileObject, Request->AcceptHandle, &Wanted->File);
    if (!NT_SUCCESS(Status))
        AfdSuperAcceptRelease(Irp);
    return Status;
}

NTSTATUS
AfdSuperAccept(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    AFD_SUPER_ACCEPT_INFO Request;
    NTSTATUS Status;

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);

    Status = AfdReadSuperAccept(Irp, IrpSp, &Request);
    if (NT_SUCCESS(Status) && (FCB->SharedData.State != SOCKET_STATE_LISTENING || FCB->CleanedUp))
        Status = STATUS_INVALID_PARAMETER;
    if (NT_SUCCESS(Status) && !AfdPartsFit(&Request, IrpSp->Parameters.DeviceIoControl.InputBufferLength))
        Status = STATUS_BUFFER_TOO_SMALL;
    if (NT_SUCCESS(Status))
        Status = AfdCaptureSuperAccept(DeviceObject, Irp, IrpSp, &Request);
    if (!NT_SUCCESS(Status))
        return UnlockAndMaybeComplete(FCB, Status, Irp, 0);

    if (!AfdFirstConnection(FCB))
        return LeaveIrpUntilLater(FCB, Irp, FUNCTION_PREACCEPT);
    IoMarkIrpPending(Irp);
    AfdServeSuperAccept(FCB, Irp);
    AfdReportConnections(FCB);
    SocketStateUnlock(FCB);
    return STATUS_PENDING;
}

/* The socket goes away before a connection came. Its request waits in the list of the listener */
VOID
AfdCancelSuperAcceptFor(PFILE_OBJECT File)
{
    PAFD_FCB New = File->FsContext, FCB;
    PFILE_OBJECT Listener;
    PLIST_ENTRY List, Entry;
    PIRP Irp;

    if (!SocketAcquireStateLock(New))
        return;
    Listener = New->SuperAcceptListener;
    if (Listener)
        ObReferenceObject(Listener);
    SocketStateUnlock(New);
    if (!Listener)
        return;

    FCB = Listener->FsContext;
    if (SocketAcquireStateLock(FCB))
    {
        List = &FCB->PendingIrpList[FUNCTION_PREACCEPT];
        for (Entry = List->Flink; Entry != List; Entry = Entry->Flink)
        {
            Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
            if (AfdIsSuperAccept(Irp) && AfdWantedOf(Irp)->File == File)
            {
                IoCancelIrp(Irp);
                break;
            }
        }
        SocketStateUnlock(FCB);
    }
    ObDereferenceObject(Listener);
}
