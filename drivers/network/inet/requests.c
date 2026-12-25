/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Transport IRP ownership, data transfers and kernel endpoint requests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <dispatch.h>
#include <datagram.h>

NTSTATUS
IRPFinish(PIRP Irp, NTSTATUS Status)
{
    ASSERT(Status != STATUS_PENDING);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
    return Status;
}

static VOID
CompleteTransfer(PVOID Context, NTSTATUS Status, ULONG Count)
{
    PIRP Irp = Context;

    ASSERT(!Irp->CancelRoutine);
    Irp->IoStatus.Information = Count;
    IRPFinish(Irp, Status);
}

static PVOID
Endpoint(PIRP Irp, ULONG Kind)
{
    PFILE_OBJECT Object = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PTRANSPORT_CONTEXT Transport = Object->FsContext;

    if (!Transport || PtrToUlong(Object->FsContext2) != Kind)
        return NULL;
    return Kind == TDI_CONNECTION_FILE ? Transport->Handle.ConnectionContext : Transport->Handle.AddressHandle;
}

NTSTATUS
DispTdiAssociateAddress(PIRP Irp)
{
    PCONNECTION_ENDPOINT Connection = Endpoint(Irp, TDI_CONNECTION_FILE);
    PTDI_REQUEST_KERNEL_ASSOCIATE Parameters = (PVOID)&IoGetCurrentIrpStackLocation(Irp)->Parameters;
    PFILE_OBJECT Object;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Connection)
        return STATUS_INVALID_HANDLE;
    Status = ObReferenceObjectByHandle(Parameters->AddressHandle, 0, *IoFileObjectType, Irp->RequestorMode, (PVOID *)&Object, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = STATUS_INVALID_HANDLE;
    if (Object->DeviceObject == TCPDeviceObject && PtrToUlong(Object->FsContext2) == TDI_TRANSPORT_ADDRESS_FILE && Object->FsContext)
    {
        PTRANSPORT_CONTEXT Transport = Object->FsContext;
        PADDRESS_FILE File = Transport->Handle.AddressHandle;

        if (AddrFileReferenceByPointer(File))
        {
            Status = TCPAssociate(Connection, File);
            DereferenceObject(File);
        }
    }
    ObDereferenceObject(Object);
    return Status;
}

NTSTATUS
DispTdiConnect(PIRP Irp)
{
    PCONNECTION_ENDPOINT Connection = Endpoint(Irp, TDI_CONNECTION_FILE);
    PTDI_REQUEST_KERNEL Parameters = (PVOID)&IoGetCurrentIrpStackLocation(Irp)->Parameters;

    if (!Connection)
        return STATUS_INVALID_HANDLE;
    return TCPConnect(Connection, Parameters->RequestConnectionInformation, Parameters->ReturnConnectionInformation, CompleteTransfer, Irp);
}

NTSTATUS
DispTdiDisconnect(PIRP Irp)
{
    PCONNECTION_ENDPOINT Connection = Endpoint(Irp, TDI_CONNECTION_FILE);
    PTDI_REQUEST_KERNEL Parameters = (PVOID)&IoGetCurrentIrpStackLocation(Irp)->Parameters;

    if (!Connection)
        return STATUS_INVALID_HANDLE;
    return TCPDisconnect(Connection, (UINT)Parameters->RequestFlags, Parameters->RequestSpecific,
                         Parameters->RequestConnectionInformation, Parameters->ReturnConnectionInformation, CompleteTransfer, Irp);
}

NTSTATUS
DispTdiListen(PIRP Irp)
{
    PCONNECTION_ENDPOINT Connection = Endpoint(Irp, TDI_CONNECTION_FILE);

    if (!Connection)
        return STATUS_INVALID_HANDLE;
    return TCPPostListen(Connection, (PVOID)&IoGetCurrentIrpStackLocation(Irp)->Parameters, CompleteTransfer, Irp);
}

NTSTATUS
DispTdiAccept(PIRP Irp)
{
    PCONNECTION_ENDPOINT Connection = Endpoint(Irp, TDI_CONNECTION_FILE);
    TA_IP6_ADDRESS Peer;

    if (!Connection)
        return STATUS_INVALID_HANDLE;
    return TCPGetSockAddress(Connection, (PTRANSPORT_ADDRESS)&Peer, sizeof(Peer), TRUE);
}

NTSTATUS
DispTdiSend(PIRP Irp)
{
    PCONNECTION_ENDPOINT Connection = Endpoint(Irp, TDI_CONNECTION_FILE);
    PTDI_REQUEST_KERNEL_SEND Parameters = (PVOID)&IoGetCurrentIrpStackLocation(Irp)->Parameters;
    NTSTATUS Status;
    PCHAR Data;
    ULONG Count = 0;

    if (!Connection)
        return STATUS_INVALID_HANDLE;
    Status = MapTransferBuffer(Irp->MdlAddress, Parameters->SendLength, &Data);
    if (NT_SUCCESS(Status))
        Status = TCPSendData(Connection, Data, Parameters->SendLength, &Count, Parameters->SendFlags, CompleteTransfer, Irp);
    if (Status != STATUS_PENDING)
        Irp->IoStatus.Information = Count;
    return Status;
}

NTSTATUS
DispTdiReceive(PIRP Irp)
{
    PCONNECTION_ENDPOINT Connection = Endpoint(Irp, TDI_CONNECTION_FILE);
    PTDI_REQUEST_KERNEL_RECEIVE Parameters = (PVOID)&IoGetCurrentIrpStackLocation(Irp)->Parameters;
    NTSTATUS Status;
    ULONG Count = 0;

    if (!Connection)
        return STATUS_INVALID_HANDLE;
    if (Parameters->ReceiveLength && (!Irp->MdlAddress || Parameters->ReceiveLength > MmGetMdlByteCount(Irp->MdlAddress)))
        return STATUS_INVALID_BUFFER_SIZE;
    Status = TCPReceiveData(Connection, Irp->MdlAddress, Parameters->ReceiveLength, &Count, Parameters->ReceiveFlags, CompleteTransfer, Irp);
    if (Status != STATUS_PENDING)
        Irp->IoStatus.Information = Count;
    return Status;
}

NTSTATUS
DispTdiSendDatagram(PIRP Irp)
{
    PADDRESS_FILE File = Endpoint(Irp, TDI_TRANSPORT_ADDRESS_FILE);
    PTDI_REQUEST_KERNEL_SENDDG Parameters = (PVOID)&IoGetCurrentIrpStackLocation(Irp)->Parameters;
    PTDI_CONNECTION_INFORMATION Info = Parameters->SendDatagramInformation;
    PTRANSPORT_ADDRESS Remote;
    NTSTATUS Status;
    PCHAR Data;
    ULONG Count = 0;
    ULONG Header = FIELD_OFFSET(TRANSPORT_ADDRESS, Address[0].Address);

    if (!File || !File->Send)
        return STATUS_INVALID_HANDLE;
    if (!Info || !Info->RemoteAddress || Info->RemoteAddressLength < (LONG)Header)
        return STATUS_INVALID_ADDRESS;
    Remote = Info->RemoteAddress;
    if (Remote->TAAddressCount != 1 || Remote->Address[0].AddressLength > (ULONG)Info->RemoteAddressLength - Header)
        return STATUS_INVALID_ADDRESS;
    Status = MapTransferBuffer(Irp->MdlAddress, Parameters->SendLength, &Data);
    if (NT_SUCCESS(Status))
        Status = File->Send(File, Info, Data, Parameters->SendLength, &Count);
    ASSERT(Status != STATUS_PENDING);
    Irp->IoStatus.Information = Count;
    return Status;
}

static VOID
CompleteDatagram(PVOID Context, NDIS_STATUS Status, ULONG Count)
{
    CompleteTransfer(Context, (NTSTATUS)Status, Count);
}

NTSTATUS
DispTdiReceiveDatagram(PIRP Irp)
{
    PADDRESS_FILE File = Endpoint(Irp, TDI_TRANSPORT_ADDRESS_FILE);
    PTDI_REQUEST_KERNEL_RECEIVEDG Parameters = (PVOID)&IoGetCurrentIrpStackLocation(Irp)->Parameters;
    NTSTATUS Status;
    ULONG Count = 0;
    PCHAR Data;

    if (!File || !File->Send)
        return STATUS_INVALID_HANDLE;
    Status = MapTransferBuffer(Irp->MdlAddress, Parameters->ReceiveLength, &Data);
    if (NT_SUCCESS(Status))
        Status = DGReceiveDatagram(File, Parameters->ReceiveDatagramInformation, Data, Parameters->ReceiveLength,
                                   Parameters->ReceiveFlags, Parameters->ReturnDatagramInformation, &Count, CompleteDatagram, Irp, Irp);
    if (Status != STATUS_PENDING)
        Irp->IoStatus.Information = Count;
    return Status;
}

static NTSTATUS
ReturnInfo(PIRP Irp, PVOID Data, ULONG Length)
{
    if (!Irp->MdlAddress || MmGetMdlByteCount(Irp->MdlAddress) < Length)
        return STATUS_BUFFER_TOO_SMALL;
    if (CopyBufferToBufferChain(Irp->MdlAddress, 0, Data, Length) != Length)
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp->IoStatus.Information = Length;
    return STATUS_SUCCESS;
}

static NTSTATUS
LocalAddress(PIRP Irp)
{
    struct
    {
        ULONG ActivityCount;
        TA_IP6_ADDRESS Storage;
    } Row = {0};
    PTRANSPORT_ADDRESS Address = (PTRANSPORT_ADDRESS)&Row.Storage;
    PADDRESS_FILE File = Endpoint(Irp, TDI_TRANSPORT_ADDRESS_FILE);
    PCONNECTION_ENDPOINT Connection = Endpoint(Irp, TDI_CONNECTION_FILE);
    NTSTATUS Status;
    ULONG Length;

    C_ASSERT(FIELD_OFFSET(TDI_ADDRESS_INFO, Address) == FIELD_OFFSET(TDI_ADDRESS_INFO, ActivityCount) + sizeof(ULONG));
    C_ASSERT(sizeof(Row.Storage) >= sizeof(TA_IP_ADDRESS));
    if (Connection)
        Status = TCPGetSockAddress(Connection, Address, sizeof(Row.Storage), FALSE);
    else if (File)
    {
        IP_ADDRESS Local;
        USHORT Port;

        LockObject(File);
        Local = File->Address;
        Port = File->Port;
        if (File->Family == TDI_ADDRESS_TYPE_IP6)
            TCPMapToDualStack(&Local);
        UnlockObject(File);
        Status = AddrBuildTransportAddress(&Local, Port, Address, sizeof(Row.Storage));
    }
    else
        return STATUS_INVALID_HANDLE;
    if (!NT_SUCCESS(Status))
        return Status;
    Length = FIELD_OFFSET(TDI_ADDRESS_INFO, Address) + (Address->Address[0].AddressType == TDI_ADDRESS_TYPE_IP6 ? sizeof(TA_IP6_ADDRESS) : sizeof(TA_IP_ADDRESS));
    return ReturnInfo(Irp, &Row, Length);
}

NTSTATUS
DispTdiQueryInformation(PDEVICE_OBJECT Device, PIRP Irp)
{
    PTDI_REQUEST_KERNEL_QUERY_INFORMATION Query = (PVOID)&IoGetCurrentIrpStackLocation(Irp)->Parameters;
    TDI_PROVIDER_INFO Provider = {0};
    TDI_CONNECTION_INFO Data = {0};
    PCONNECTION_ENDPOINT Connection;
    NTSTATUS Status;
    ULONG Datagram = MAXUSHORT - sizeof(IPv4_HEADER);

    if (Device == IPDeviceObject)
        return STATUS_NOT_IMPLEMENTED;
    if (Device == UDPDeviceObject)
        Datagram -= sizeof(UDP_HEADER);
    switch (Query->QueryType)
    {
        case TDI_QUERY_PROVIDER_INFO:
            Provider.Version = 2;
            Provider.MaxSendSize = 0x3fffffff;
            Provider.MaxDatagramSize = Datagram;
            Provider.ServiceFlags = TDI_SERVICE_CONNECTION_MODE | TDI_SERVICE_ORDERLY_RELEASE |
                                    TDI_SERVICE_CONNECTIONLESS_MODE | TDI_SERVICE_ERROR_FREE_DELIVERY |
                                    TDI_SERVICE_BROADCAST_SUPPORTED | TDI_SERVICE_DELAYED_ACCEPTANCE |
                                    TDI_SERVICE_EXPEDITED_DATA | TDI_SERVICE_NO_ZERO_LENGTH |
                                    TDI_SERVICE_DGRAM_CONNECTION | TDI_SERVICE_FORCE_ACCESS_CHECK |
                                    TDI_SERVICE_DIRECT_ACCEPT | TDI_SERVICE_ADDRESS_SECURITY;
            if (Device == TCPDeviceObject)
                Provider.ServiceFlags |= TDI_SERVICE_NO_PUSH;
            Provider.MinimumLookaheadData = 1;
            Provider.MaximumLookaheadData = MAXUSHORT;
            return ReturnInfo(Irp, &Provider, sizeof(Provider));
        case TDI_QUERY_ADDRESS_INFO:
            return LocalAddress(Irp);
        case TDI_QUERY_CONNECTION_INFO:
            Connection = Endpoint(Irp, TDI_CONNECTION_FILE);
            if (!Connection)
                return STATUS_INVALID_HANDLE;
            Status = TCPGetSocketStatus(Connection, &Data.State);
            if (!NT_SUCCESS(Status))
                return Status;
            return ReturnInfo(Irp, &Data, sizeof(Data));
        case TDI_QUERY_MAX_DATAGRAM_INFO:
            return ReturnInfo(Irp, &Datagram, sizeof(Datagram));
        default:
            return STATUS_NOT_SUPPORTED;
    }
}

NTSTATUS
DispTdiSetEventHandler(PIRP Irp)
{
    PADDRESS_FILE File = Endpoint(Irp, TDI_TRANSPORT_ADDRESS_FILE);
    PTDI_REQUEST_KERNEL_SET_EVENT Event = (PVOID)&IoGetCurrentIrpStackLocation(Irp)->Parameters;
    BOOLEAN Register = Event->EventHandler != NULL;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!File || Irp->RequestorMode != KernelMode)
        return STATUS_INVALID_HANDLE;
    LockObject(File);
    if (!File->Sharers)
        Status = STATUS_FILE_CLOSED;
    else if (Event->EventType == TDI_EVENT_RECEIVE_DATAGRAM && File->Send)
    {
        File->ReceiveDatagramHandler = Event->EventHandler;
        File->ReceiveDatagramHandlerContext = Event->EventContext;
        File->RegisteredReceiveDatagramHandler = Register;
    }
    else if (Event->EventType == TDI_EVENT_ERROR)
    {
        File->ErrorHandler = Event->EventHandler;
        File->ErrorHandlerContext = Event->EventContext;
        File->RegisteredErrorHandler = Register;
        File->ErrorHandlerOwner = Register ? IoGetCurrentIrpStackLocation(Irp)->FileObject : NULL;
    }
    else
        Status = STATUS_NOT_SUPPORTED;
    UnlockObject(File);
    return Status;
}

NTSTATUS
DispTdiDisassociateAddress(PIRP Irp)
{
    PCONNECTION_ENDPOINT Connection = Endpoint(Irp, TDI_CONNECTION_FILE);

    if (!Connection)
        return STATUS_INVALID_HANDLE;
    return TCPDisassociate(Connection);
}

NTSTATUS
DispTdiSetInformation(PIRP Irp)
{
    UNREFERENCED_PARAMETER(Irp);
    return STATUS_NOT_SUPPORTED;
}
