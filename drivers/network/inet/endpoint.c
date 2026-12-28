/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Transport file contexts, dual-stack opens and kernel requests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <dispatch.h>
#include <datagram.h>

static BOOLEAN
ValidateAddress(PTA_IP_ADDRESS Address, ULONG Size)
{
    ULONG Offset = FIELD_OFFSET(TA_IP_ADDRESS, Address[0].Address);
    USHORT Length;
    PTA_ADDRESS Extra;

    if (Size < Offset)
        return FALSE;
    Length = Address->Address[0].AddressLength;
    if (Length > Size - Offset)
        return FALSE;
    if (Address->Address[0].AddressType == TDI_ADDRESS_TYPE_IP)
        return Address->TAAddressCount == 1 && Length >= TDI_ADDRESS_LENGTH_IP;
    if (Address->Address[0].AddressType != TDI_ADDRESS_TYPE_IP6 || Length < TDI_ADDRESS_LENGTH_IP6)
        return FALSE;
    if (Address->TAAddressCount == 1)
        return TRUE;
    Offset += Length;
    if (Address->TAAddressCount != 2 || Size - Offset < FIELD_OFFSET(TA_ADDRESS, Address) + TDI_ADDRESS_LENGTH_IP)
        return FALSE;
    Extra = (PTA_ADDRESS)((PUCHAR)Address + Offset);
    return Extra->AddressType == TDI_ADDRESS_TYPE_IP && Extra->AddressLength >= TDI_ADDRESS_LENGTH_IP &&
           Extra->AddressLength <= Size - Offset - FIELD_OFFSET(TA_ADDRESS, Address) &&
           ((PTDI_ADDRESS_IP)Extra->Address)->in_addr == 0;
}

NTSTATUS
TiGetProtocolNumber(PUNICODE_STRING Name, PULONG Protocol)
{
    ULONG Index, Value = 0;

    ASSERT(Name);
    ASSERT(Protocol);
    if (!Name->Buffer || Name->Length < 2 * sizeof(WCHAR) || Name->Length > Name->MaximumLength ||
        Name->Length % sizeof(WCHAR) || Name->Buffer[0] != OBJ_NAME_PATH_SEPARATOR)
        return STATUS_INVALID_PARAMETER;
    for (Index = 1; Index < Name->Length / sizeof(WCHAR); ++Index)
    {
        WCHAR Digit = Name->Buffer[Index];

        if (Digit < L'0' || Digit > L'9')
            return STATUS_INVALID_PARAMETER;
        Value = Value * 10 + (Digit - L'0');
        if (Value > MAXUCHAR)
            return STATUS_INVALID_PARAMETER;
    }
    *Protocol = Value;
    return STATUS_SUCCESS;
}

static NTSTATUS
OpenEndpoint(PDEVICE_OBJECT Device, PIRP Irp, PTDI_REQUEST Request, PULONG Kind)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Length = Stack->Parameters.Create.EaLength;
    PFILE_FULL_EA_INFORMATION Attributes = Irp->AssociatedIrp.SystemBuffer;
    ULONG Offset = FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName);
    ULONG Protocol;
    USHORT Share = Stack->Parameters.Create.ShareAccess;
    PUCHAR Value;

    if (!Length)
    {
        *Kind = TDI_CONTROL_CHANNEL_FILE;
        return FileOpenControlChannel(Request);
    }
    if (!Attributes || Length < Offset || Attributes->EaNameLength + 1U > Length - Offset)
        return STATUS_INVALID_EA_NAME;
    Offset += Attributes->EaNameLength + 1;
    if (Attributes->EaValueLength > Length - Offset || Attributes->EaName[Attributes->EaNameLength])
        return STATUS_EA_LIST_INCONSISTENT;
    Value = (PUCHAR)Attributes + Offset;
    if (Attributes->EaNameLength == TDI_CONNECTION_CONTEXT_LENGTH &&
        RtlEqualMemory(Attributes->EaName, TdiConnectionContext, TDI_CONNECTION_CONTEXT_LENGTH))
    {
        UNICODE_STRING Suffix = RTL_CONSTANT_STRING(L"\\262");
        NTSTATUS Status;
        PVOID Client;

        if (Device != TCPDeviceObject || Attributes->EaValueLength != sizeof(Client))
            return STATUS_INVALID_PARAMETER;
        RtlCopyMemory(&Client, Value, sizeof(Client));
        *Kind = TDI_CONNECTION_FILE;
        Status = FileOpenConnection(Request, Client);
        if (NT_SUCCESS(Status))
        {
            PCONNECTION_ENDPOINT Connection = Request->Handle.ConnectionContext;

            ASSERT(Connection != NULL);
            WriteBooleanRelease(&Connection->Multipath, RtlEqualUnicodeString(&Stack->FileObject->FileName, &Suffix, FALSE));
        }
        return Status;
    }
    if (Attributes->EaNameLength != TDI_TRANSPORT_ADDRESS_LENGTH ||
        !RtlEqualMemory(Attributes->EaName, TdiTransportAddress, TDI_TRANSPORT_ADDRESS_LENGTH))
        return STATUS_NONEXISTENT_EA_ENTRY;
    if (!ValidateAddress((PTA_IP_ADDRESS)Value, Attributes->EaValueLength))
        return STATUS_INVALID_ADDRESS;
    if (Device == TCPDeviceObject)
        Protocol = IPPROTO_TCP;
    else if (Device == UDPDeviceObject)
        Protocol = IPPROTO_UDP;
    else if (Device == RawIPDeviceObject)
    {
        NTSTATUS Status = TiGetProtocolNumber(&Stack->FileObject->FileName, &Protocol);

        if (!NT_SUCCESS(Status) || Protocol > MAXUCHAR)
            return STATUS_INVALID_PARAMETER;
    }
    else
        return STATUS_INVALID_DEVICE_REQUEST;
    *Kind = TDI_TRANSPORT_ADDRESS_FILE;
    return FileOpenAddress(Request, (PTA_IP_ADDRESS)Value, (USHORT)Protocol, Device == RawIPDeviceObject, !!(Share & FILE_SHARE_WRITE), Share == 0, NULL);
}

static NTSTATUS
Create(PDEVICE_OBJECT Device, PIRP Irp, PFILE_OBJECT File)
{
    TDI_REQUEST Request = {0};
    PTRANSPORT_CONTEXT Context;
    NTSTATUS Status;
    ULONG Kind = 0;

    Context = ExAllocatePoolZero(NonPagedPool, sizeof(*Context), TRANS_CONTEXT_TAG);
    if (!Context)
        return STATUS_INSUFFICIENT_RESOURCES;
    KeInitializeEvent(&Context->CleanupEvent, NotificationEvent, FALSE);
    Status = OpenEndpoint(Device, Irp, &Request, &Kind);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Context, TRANS_CONTEXT_TAG);
        return Status;
    }
    C_ASSERT(sizeof(Context->Handle) == sizeof(Request.Handle));
    RtlCopyMemory(&Context->Handle, &Request.Handle, sizeof(Context->Handle));
    File->FsContext = Context;
    File->FsContext2 = UlongToPtr(Kind);
    Irp->IoStatus.Information = FILE_OPENED;
    return STATUS_SUCCESS;
}

static NTSTATUS
Close(PFILE_OBJECT File)
{
    PTRANSPORT_CONTEXT Context = File->FsContext;
    TDI_REQUEST Request = {0};
    NTSTATUS Status;

    if (!Context)
        return STATUS_SUCCESS;
    RtlCopyMemory(&Request.Handle, &Context->Handle, sizeof(Request.Handle));
    switch (PtrToUlong(File->FsContext2))
    {
        case TDI_TRANSPORT_ADDRESS_FILE:
            Status = FileCloseAddress(&Request);
            break;
        case TDI_CONNECTION_FILE:
            Status = FileCloseConnection(&Request);
            break;
        case TDI_CONTROL_CHANNEL_FILE:
            IGMPLeaveAllGroups(File);
            LibIP6LeaveAllGroups(File);
            Status = FileCloseControlChannel(&Request);
            break;
        default:
            ASSERT(FALSE);
            Status = STATUS_INVALID_HANDLE;
            break;
    }
    File->FsContext = File->FsContext2 = NULL;
    ExFreePoolWithTag(Context, TRANS_CONTEXT_TAG);
    return Status;
}

NTSTATUS NTAPI
InetFile(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT File = Stack->FileObject;
    NTSTATUS Status;
    KIRQL Irql;
    PTRANSPORT_CONTEXT Transport;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Irp->IoStatus.Information = 0;
    if (!File)
        return IRPFinish(Irp, STATUS_INVALID_HANDLE);
    switch (Stack->MajorFunction)
    {
        case IRP_MJ_CREATE:
            Status = Create(Device, Irp, File);
            break;
        case IRP_MJ_CLEANUP:
            IoAcquireCancelSpinLock(&Irql);
            Transport = File->FsContext;
            if (Transport)
                Transport->CancelIrps = TRUE;
            IoReleaseCancelSpinLock(Irql);
            if (Transport && PtrToUlong(File->FsContext2) == TDI_CONNECTION_FILE)
                TCPCleanup(Transport->Handle.ConnectionContext);
            else if (Transport && PtrToUlong(File->FsContext2) == TDI_TRANSPORT_ADDRESS_FILE)
                DGCloseReceivers(Transport->Handle.AddressHandle, File);
            Status = STATUS_SUCCESS;
            break;
        case IRP_MJ_CLOSE:
            Status = Close(File);
            break;
        default:
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }
    return IRPFinish(Irp, Status);
}

NTSTATUS NTAPI
InetInternal(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = STATUS_INVALID_DEVICE_REQUEST;

    Irp->IoStatus.Information = 0;
    if (!Stack->FileObject || !Stack->FileObject->FsContext)
        return IRPFinish(Irp, STATUS_INVALID_HANDLE);
    switch (Stack->MinorFunction)
    {
        case TDI_ASSOCIATE_ADDRESS: Status = DispTdiAssociateAddress(Irp); break;
        case TDI_DISASSOCIATE_ADDRESS: Status = DispTdiDisassociateAddress(Irp); break;
        case TDI_CONNECT: Status = DispTdiConnect(Irp); break;
        case TDI_LISTEN: Status = DispTdiListen(Irp); break;
        case TDI_ACCEPT: Status = DispTdiAccept(Irp); break;
        case TDI_DISCONNECT: Status = DispTdiDisconnect(Irp); break;
        case TDI_SEND: Status = DispTdiSend(Irp); break;
        case TDI_RECEIVE: Status = DispTdiReceive(Irp); break;
        case TDI_SEND_DATAGRAM:
            /* AFD transfers ownership to its completion routine even for inline sends. */
            IoMarkIrpPending(Irp);
            Status = DispTdiSendDatagram(Irp);
            if (Status != STATUS_PENDING)
                IRPFinish(Irp, Status);
            return STATUS_PENDING;
        case TDI_RECEIVE_DATAGRAM: Status = DispTdiReceiveDatagram(Irp); break;
        case TDI_SET_EVENT_HANDLER: Status = DispTdiSetEventHandler(Irp); break;
        case TDI_QUERY_INFORMATION: Status = DispTdiQueryInformation(Device, Irp); break;
        case TDI_SET_INFORMATION: Status = DispTdiSetInformation(Irp); break;
    }
    if (Status == STATUS_PENDING)
        return Status;
    return IRPFinish(Irp, Status);
}
