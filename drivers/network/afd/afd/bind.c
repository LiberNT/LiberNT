/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS kernel
 * FILE:             drivers/net/afd/afd/bind.c
 * PURPOSE:          Ancillary functions driver
 * PROGRAMMER:       Art Yerkes (ayerkes@speakeasy.net)
 * UPDATE HISTORY:
 * 20040708 Created
 * COPYRIGHT:        Copyright 2026 LiberNT
 */

#include "afd.h"
#include "endpoint.h"
#include "usermemory.h"

/* The transport writes to both blocks at DISPATCH_LEVEL */
static NTSTATUS
AfdPrepareDatagrams(PAFD_FCB FCB)
{
    if (!FCB->Recv.Window)
    {
        FCB->Recv.Window = ExAllocatePoolWithTag(NonPagedPool, AfdReceiveWindowSize, TAG_AFD_DATA_BUFFER);
        FCB->ReceiveWindowAllocationSize = FCB->Recv.Window ? AfdReceiveWindowSize : 0;
    }
    if (!FCB->RecvControl)
        FCB->RecvControl = ExAllocatePoolWithTag(NonPagedPool, AFD_RECV_CONTROL_SIZE, TAG_AFD_DATA_BUFFER);
    return FCB->Recv.Window && FCB->RecvControl ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

static NTSTATUS
AfdOpenAddressFile(PAFD_FCB FCB, PTRANSPORT_ADDRESS Address, ULONG ShareType)
{
    NTSTATUS Status;

    if (!FCB->TdiDeviceName.Length)
        return STATUS_NO_SUCH_DEVICE;
    FCB->LocalAddress = TaCopyTransportAddress(Address);
    if (!FCB->LocalAddress)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = TdiBuildConnectionInfo(&FCB->AddressFrom, Address);
    if (NT_SUCCESS(Status))
        Status = TdiOpenAddressFile(&FCB->TdiDeviceName, Address, ShareType, &FCB->AddressFile.Handle, &FCB->AddressFile.Object);

    if (NT_SUCCESS(Status) && FCB->QosDscp != QOS_MARK_UNMARKED && !NT_SUCCESS(AfdApplyQosMarking(FCB)))
        AFD_DbgPrint(MIN_TRACE, ("the packets of socket %p are not marked\n", FCB));
    return Status;
}

static VOID
AfdForgetAddress(PAFD_FCB FCB)
{
    AfdCloseTransportFile(&FCB->AddressFile);
    if (FCB->AddressFrom)
        ExFreePoolWithTag(FCB->AddressFrom, TAG_AFD_TDI_CONNECTION_INFORMATION);
    if (FCB->LocalAddress)
        ExFreePoolWithTag(FCB->LocalAddress, TAG_AFD_TRANSPORT_ADDRESS);
    FCB->AddressFrom = NULL;
    FCB->LocalAddress = NULL;
}

/* A socket that cannot be bound stays as it was. With UserHandle the program gets the address too */
static NTSTATUS
AfdBindTo(PAFD_FCB FCB, PTRANSPORT_ADDRESS Address, ULONG ShareType, PHANDLE UserHandle)
{
    const BOOLEAN Datagrams = (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS) != 0;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    ASSERT(FCB->SharedData.State == SOCKET_STATE_CREATED && !FCB->AddressFile.Object && !FCB->LocalAddress);
    Status = Datagrams ? AfdPrepareDatagrams(FCB) : STATUS_SUCCESS;
    if (NT_SUCCESS(Status))
        Status = AfdOpenAddressFile(FCB, Address, ShareType);
    if (NT_SUCCESS(Status) && UserHandle)
        Status = ObOpenObjectByPointer(FCB->AddressFile.Object, 0, NULL, GENERIC_READ | GENERIC_WRITE, *IoFileObjectType, KernelMode,
                                       &Handle);
    if (NT_SUCCESS(Status) && Datagrams)
        Status = AfdApplyDatagramReceiveWindow(FCB);
    if (NT_SUCCESS(Status) && Datagrams)
        Status = AfdRearmDatagram(FCB);

    if (!NT_SUCCESS(Status))
    {
        if (Handle)
            ZwClose(Handle);
        AfdForgetAddress(FCB);
        return Status;
    }
    FCB->SharedData.State = SOCKET_STATE_BOUND;
    if (UserHandle)
        *UserHandle = Handle;
    return STATUS_SUCCESS;
}

NTSTATUS
AfdBindToAny(PAFD_FCB FCB, USHORT AddressType)
{
    PTRANSPORT_ADDRESS Address = TaBuildNullTransportAddress(AddressType);
    NTSTATUS Status;

    if (!Address)
        return TaLengthOfTransportAddressByType(AddressType) ? STATUS_INSUFFICIENT_RESOURCES : STATUS_INVALID_PARAMETER;
    Status = AfdBindTo(FCB, Address, AFD_SHARE_WILDCARD, NULL);
    ExFreePoolWithTag(Address, TAG_AFD_TRANSPORT_ADDRESS);
    return Status;
}

/* A socket for both IP families has a second address with its IPv4 port */
static BOOLEAN
AfdIsBindRequest(PAFD_BIND_DATA Request, ULONG Length)
{
    const ULONG Header = FIELD_OFFSET(AFD_BIND_DATA, Address);

    return Length >= Header && TaIsValidTransportAddress(&Request->Address, Length - Header) &&
           (Request->Address.TAAddressCount == 1 || Request->Address.TAAddressCount == 2) && Request->ShareType <= AFD_SHARE_EXCLUSIVE;
}

/* The library finds the handle of the address in the information of the request, with that it sets options of the transport */
NTSTATUS
AfdBindSocket(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    PAFD_BIND_DATA Request;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);

    Status = AfdReadInput(Irp, IrpSp, TAG_AFD_TRANSPORT_ADDRESS, (PVOID *)&Request);
    if (!NT_SUCCESS(Status))
        return UnlockAndMaybeComplete(FCB, Status, Irp, 0);

    if (!AfdIsBindRequest(Request, IrpSp->Parameters.DeviceIoControl.InputBufferLength) || FCB->SuperAcceptIrp)
        Status = STATUS_INVALID_PARAMETER;
    else if (FCB->SharedData.State != SOCKET_STATE_CREATED || FCB->AddressFile.Object)
        Status = STATUS_ADDRESS_ALREADY_ASSOCIATED;
    else
        Status = AfdBindTo(FCB, &Request->Address, Request->ShareType, Irp->RequestorMode == KernelMode ? NULL : &Handle);
    ExFreePoolWithTag(Request, TAG_AFD_TRANSPORT_ADDRESS);
    return UnlockAndMaybeComplete(FCB, Status, Irp, (UINT)(ULONG_PTR)Handle);
}
