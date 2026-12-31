/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS kernel
 * FILE:             drivers/net/afd/afd/info.c
 * PURPOSE:          Ancillary functions driver
 * PROGRAMMER:       Art Yerkes (ayerkes@speakeasy.net)
 * UPDATE HISTORY:
 * 20040708 Created
 * COPYRIGHT:        Copyright 2026 LiberNT
 */

#include "afd.h"
#include <tdiinfo.h>

#define AFD_DEFAULT_SEND_WINDOW 0x10000

/* What a request must hold, the padding behind it is not part of it */
#define AFD_INFO_LENGTH FIELD_OFFSET(AFD_INFO, Padding)
C_ASSERT(AFD_INFO_LENGTH == 16);

static NTSTATUS
AfdFinish(PIRP Irp, NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static NTSTATUS
AfdReadInfo(PIRP Irp, PIO_STACK_LOCATION IrpSp, PAFD_INFO Info)
{
    PVOID Source = IrpSp->Parameters.DeviceIoControl.Type3InputBuffer;
    NTSTATUS Status = STATUS_SUCCESS;

    if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < AFD_INFO_LENGTH)
        return STATUS_BUFFER_TOO_SMALL;

    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
            ProbeForRead(Source, AFD_INFO_LENGTH, sizeof(ULONG));
        RtlCopyMemory(Info, Source, AFD_INFO_LENGTH);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status == STATUS_DATATYPE_MISALIGNMENT ? STATUS_DATATYPE_MISALIGNMENT_ERROR : Status;
}

static NTSTATUS
AfdWriteOutput(PIRP Irp, const VOID *Source, ULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
            ProbeForWrite(Irp->UserBuffer, Length, sizeof(UCHAR));
        RtlCopyMemory(Irp->UserBuffer, Source, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

/* A transport without the option keeps its own limit */
NTSTATUS
AfdApplyDatagramReceiveWindow(PAFD_FCB FCB)
{
    static const UNICODE_STRING Udp = RTL_CONSTANT_STRING(L"\\Device\\Udp");
    static const UNICODE_STRING Udp6 = RTL_CONSTANT_STRING(L"\\Device\\Udp6");
    NTSTATUS Status;

    if (!FCB->AddressFile.Object)
        return STATUS_SUCCESS;
    if (!RtlEqualUnicodeString(&FCB->TdiDeviceName, &Udp, TRUE) && !RtlEqualUnicodeString(&FCB->TdiDeviceName, &Udp6, TRUE))
        return STATUS_SUCCESS;

    Status = TdiSetInformationEx(FCB->AddressFile.Object, CL_TL_ENTITY, 0, INFO_CLASS_PROTOCOL, INFO_TYPE_ADDRESS_OBJECT,
                                 AO_OPTION_UDP_RECEIVE_WINDOW, &FCB->Recv.Size, sizeof(FCB->Recv.Size));
    switch (Status)
    {
        case STATUS_INVALID_PARAMETER:
        case STATUS_INVALID_DEVICE_REQUEST:
        case STATUS_NOT_IMPLEMENTED:
        case STATUS_NOT_SUPPORTED:
            return STATUS_SUCCESS;
        default:
            return Status;
    }
}

/* The transport must not be writing to the window. FALSE while more data waits in it than the new size holds */
BOOLEAN
AfdTryApplyPendingReceiveWindow(PAFD_FCB FCB)
{
    UINT Size = FCB->PendingReceiveWindowSize;
    UINT Unread;

    if (!Size)
        return TRUE;
    ASSERT(!FCB->ReceiveIrp.InFlightRequest);

    if (!(FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS))
    {
        ASSERT(Size <= FCB->ReceiveWindowAllocationSize);
        ASSERT(FCB->Recv.BytesUsed <= FCB->Recv.Content && FCB->Recv.Content <= FCB->Recv.Size);
        Unread = FCB->Recv.Content - FCB->Recv.BytesUsed;
        if (Unread > Size)
            return FALSE;
        if (Unread && FCB->Recv.BytesUsed)
            RtlMoveMemory(FCB->Recv.Window, FCB->Recv.Window + FCB->Recv.BytesUsed, Unread);
        FCB->Recv.Content = Unread;
        FCB->Recv.BytesUsed = 0;
    }

    FCB->Recv.Size = Size;
    FCB->PendingReceiveWindowSize = 0;
    return TRUE;
}

static NTSTATUS
AfdSetDatagramReceiveWindow(PAFD_FCB FCB, ULONG Size)
{
    UINT Previous = FCB->Recv.Size;
    NTSTATUS Status;

    FCB->Recv.Size = Size;
    Status = AfdRearmDatagram(FCB);
    if (NT_SUCCESS(Status))
        Status = AfdApplyDatagramReceiveWindow(FCB);
    if (!NT_SUCCESS(Status))
        FCB->Recv.Size = Previous;
    return Status;
}

/* The window never grows beyond its memory, and it does not change while the transport writes to it */
static VOID
AfdSetStreamReceiveWindow(PAFD_FCB FCB, ULONG Size)
{
    if ((LONG)Size <= 0)
        return;

    Size = min(Size, AfdReceiveWindowSize);
    if (!FCB->Recv.Window)
    {
        FCB->Recv.Size = Size;
        return;
    }
    if (FCB->SharedData.State != SOCKET_STATE_CONNECTED)
        return;

    FCB->PendingReceiveWindowSize = Size == FCB->Recv.Size ? 0 : Size;
    if (!FCB->ReceiveIrp.InFlightRequest)
        AfdTryApplyPendingReceiveWindow(FCB);
}

/* The size belongs to a connection: without one it is dropped, with one it is told as it was set */
static NTSTATUS
AfdSetSendWindow(PAFD_FCB FCB, ULONG Size)
{
    BOOLEAN Datagram = (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS) != 0;
    NTSTATUS Status;

    if (!Datagram && FCB->SharedData.State != SOCKET_STATE_CONNECTED)
        return STATUS_SUCCESS;

    /* FIXME: 0 does not turn the buffering of sends off, and a size above the largest window leaves the window as it is */
    Status = AfdSetSendWindowSize(FCB, Size);
    if (NT_SUCCESS(Status) && !Datagram)
    {
        FCB->ToldSendWindowSize = Size;
        FCB->SendWindowSet = TRUE;
    }
    return Status;
}

static ULONG
AfdCountSends(PAFD_FCB FCB)
{
    PLIST_ENTRY Head = &FCB->PendingIrpList[FUNCTION_SEND], Entry;
    ULONG Count = FCB->SendIrp.InFlightRequest ? 1 : 0;

    for (Entry = Head->Flink; Entry != Head; Entry = Entry->Flink)
        Count++;
    return Count;
}

NTSTATUS NTAPI
AfdGetInfo(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    AFD_INFO Info;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (IrpSp->Parameters.DeviceIoControl.OutputBufferLength < AFD_INFO_LENGTH)
        return AfdFinish(Irp, STATUS_BUFFER_TOO_SMALL);
    Status = AfdReadInfo(Irp, IrpSp, &Info);
    if (!NT_SUCCESS(Status))
        return AfdFinish(Irp, Status);

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);

    switch (Info.InformationClass)
    {
        case AFD_INFO_SENDS_IN_PROGRESS:
            Info.Information.Ulong = AfdCountSends(FCB);
            break;
        case AFD_INFO_RECEIVE_WINDOW_SIZE:
            Info.Information.Ulong = AfdReportedReceiveWindowSize;
            break;
        case AFD_INFO_SEND_WINDOW_SIZE:
            Info.Information.Ulong = FCB->SendWindowSet ? FCB->ToldSendWindowSize : AFD_DEFAULT_SEND_WINDOW;
            break;
        case AFD_INFO_GROUP_ID_TYPE:
            Info.Information.LargeInteger.u.LowPart = FCB->GroupID;
            Info.Information.LargeInteger.u.HighPart = FCB->GroupType;
            break;
        case AFD_INFO_RECEIVE_CONTENT_SIZE:
            Info.Information.Ulong = FCB->Recv.Content - FCB->Recv.BytesUsed;
            break;
        default:
            Status = STATUS_INVALID_PARAMETER;
            break;
    }
    if (NT_SUCCESS(Status))
        Status = AfdWriteOutput(Irp, &Info, AFD_INFO_LENGTH);
    return UnlockAndMaybeComplete(FCB, Status, Irp, NT_SUCCESS(Status) ? AFD_INFO_LENGTH : 0);
}

NTSTATUS NTAPI
AfdSetInfo(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    AFD_INFO Info;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);

    Status = AfdReadInfo(Irp, IrpSp, &Info);
    if (!NT_SUCCESS(Status))
        return AfdFinish(Irp, Status);

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);

    switch (Info.InformationClass)
    {
        case AFD_INFO_INLINING_MODE:
            FCB->OobInline = Info.Information.Boolean;
            break;
        case AFD_INFO_BLOCKING_MODE:
            FCB->NonBlocking = Info.Information.Boolean;
            break;
        case AFD_INFO_RECEIVE_WINDOW_SIZE:
            if (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS)
                Status = AfdSetDatagramReceiveWindow(FCB, Info.Information.Ulong);
            else
                AfdSetStreamReceiveWindow(FCB, Info.Information.Ulong);
            break;
        case AFD_INFO_SEND_WINDOW_SIZE:
            Status = AfdSetSendWindow(FCB, Info.Information.Ulong);
            break;
        default:
            Status = STATUS_INVALID_PARAMETER;
            break;
    }
    return UnlockAndMaybeComplete(FCB, Status, Irp, 0);
}

/* A datagram socket that is bound to any address tells the one its datagrams to the peer leave from */
static VOID
AfdTellConnectedSource(PAFD_FCB FCB, PIRP Irp, ULONG Length)
{
    static const USHORT Any[RTL_NUMBER_OF(FCB->ConnectedSource6)];
    const ULONG Header = FIELD_OFFSET(TDI_ADDRESS_INFO, Address.Address[0].Address);
    PTDI_ADDRESS_INFO Info = Irp->UserBuffer;
    PTA_ADDRESS Address = Info->Address.Address;
    PTDI_ADDRESS_IP Ip = (PTDI_ADDRESS_IP)Address->Address;
    PTDI_ADDRESS_IP6 Ip6 = (PTDI_ADDRESS_IP6)Address->Address;

    if (Length < Header + sizeof(*Ip))
        return;

    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
            ProbeForWrite(Info, Length, sizeof(UCHAR));
        if (Info->Address.TAAddressCount == 0)
            _SEH2_LEAVE;

        if (Address->AddressType == TDI_ADDRESS_TYPE_IP && Address->AddressLength >= sizeof(*Ip))
        {
            if (Ip->in_addr == 0)
                Ip->in_addr = FCB->ConnectedSourceAddress;
        }
        else if (Address->AddressType == TDI_ADDRESS_TYPE_IP6 && Address->AddressLength >= sizeof(*Ip6) && Length >= Header + sizeof(*Ip6))
        {
            if (RtlEqualMemory(Ip6->sin6_addr, Any, sizeof(Any)))
            {
                RtlCopyMemory(Ip6->sin6_addr, FCB->ConnectedSource6, sizeof(Ip6->sin6_addr));
                Ip6->sin6_scope_id = FCB->ConnectedSourceScope;
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
    }
    _SEH2_END;
}

/* The request to the transport takes the memory list, so each question needs a new one */
static NTSTATUS
AfdAskAddress(PFILE_OBJECT Object, PIRP Irp, ULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PMDL Mdl;

    Mdl = IoAllocateMdl(Irp->UserBuffer, Length, FALSE, FALSE, NULL);
    if (!Mdl)
        return STATUS_INSUFFICIENT_RESOURCES;

    _SEH2_TRY
    {
        MmProbeAndLockPages(Mdl, Irp->RequestorMode, IoModifyAccess);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        IoFreeMdl(Mdl);
        return Status;
    }
    return TdiQueryInformation(Object, TDI_QUERY_ADDRESS_INFO, Mdl);
}

NTSTATUS NTAPI
AfdGetSockName(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    ULONG Length = IrpSp->Parameters.DeviceIoControl.OutputBufferLength;
    PFILE_OBJECT Connection, Address;
    NTSTATUS Status = STATUS_INVALID_PARAMETER;

    UNREFERENCED_PARAMETER(DeviceObject);
    ASSERT(!Irp->MdlAddress);

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);

    Connection = FCB->Connection.Object;
    Address = FCB->AddressFile.Object;
    if (Connection)
        Status = AfdAskAddress(Connection, Irp, Length);
    if (!NT_SUCCESS(Status) && Address)
        Status = AfdAskAddress(Address, Irp, Length);

    if (NT_SUCCESS(Status) && (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS) && FCB->RemoteAddress &&
        (FCB->ConnectedSourceAddress || FCB->ConnectedSource6[0] || FCB->ConnectedSource6[7]))
        AfdTellConnectedSource(FCB, Irp, Length);
    return UnlockAndMaybeComplete(FCB, Status, Irp, 0);
}

NTSTATUS NTAPI
AfdGetPeerName(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    NTSTATUS Status;
    ULONG Length;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);
    if (!FCB->RemoteAddress)
        return UnlockAndMaybeComplete(FCB, STATUS_INVALID_PARAMETER, Irp, 0);

    Length = TaLengthOfTransportAddress(FCB->RemoteAddress);
    if (IrpSp->Parameters.DeviceIoControl.OutputBufferLength < Length)
        Status = STATUS_BUFFER_TOO_SMALL;
    else
        Status = AfdWriteOutput(Irp, FCB->RemoteAddress, Length);
    return UnlockAndMaybeComplete(FCB, Status, Irp, 0);
}

NTSTATUS
AfdApplyQosMarking(PAFD_FCB FCB)
{
    ULONG Dscp = FCB->QosDscp;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(FCB->Mutex.OwnerThread == KeGetCurrentThread());
    ASSERT(Dscp == QOS_MARK_UNMARKED || Dscp <= QOS_MARK_DSCP_LAST);

    if (FCB->AddressFile.Object)
        Status = TdiSetInformationEx(FCB->AddressFile.Object, CL_TL_ENTITY, 0, INFO_CLASS_PROTOCOL, INFO_TYPE_ADDRESS_OBJECT,
                                     AO_OPTION_QOS_DSCP, &Dscp, sizeof(Dscp));
    if (NT_SUCCESS(Status) && FCB->Connection.Object)
        Status = TdiSetInformationEx(FCB->Connection.Object, CO_TL_ENTITY, 0, INFO_CLASS_PROTOCOL, INFO_TYPE_CONNECTION,
                                     TCP_SOCKET_QOS_DSCP, &Dscp, sizeof(Dscp));
    return Status;
}

/* Only other drivers can send this request */
NTSTATUS NTAPI
AfdSetQosDscp(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    NTSTATUS Status;
    ULONG Dscp;

    UNREFERENCED_PARAMETER(DeviceObject);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Irp->RequestorMode == KernelMode);
    ASSERT(IrpSp->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL);

    if (!FCB || IrpSp->Parameters.DeviceIoControl.InputBufferLength != sizeof(Dscp))
        return AfdFinish(Irp, STATUS_INVALID_PARAMETER);
    Dscp = *(PULONG)Irp->AssociatedIrp.SystemBuffer;
    if (Dscp != QOS_MARK_UNMARKED && Dscp > QOS_MARK_DSCP_LAST)
        return AfdFinish(Irp, STATUS_INVALID_PARAMETER);

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);
    FCB->QosDscp = Dscp;
    Status = AfdApplyQosMarking(FCB);
    return UnlockAndMaybeComplete(FCB, Status, Irp, 0);
}
