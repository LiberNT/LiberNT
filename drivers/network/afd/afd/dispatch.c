/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start of the driver, and the way of each request to the code that handles it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "endpoint.h"
#include "usermemory.h"
#include <mstcpip.h>

/* TODO: the data of a peer that waits to be accepted, and socket groups */
static NTSTATUS
AfdNotImplemented(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    UNREFERENCED_PARAMETER(IrpSp);
    return AfdComplete(Irp, STATUS_NOT_IMPLEMENTED, 0);
}

static NTSTATUS
AfdEndWithBytes(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    ULONG Bytes = 0;
    NTSTATUS Status = AfdReadRequest(Irp, IrpSp, &Bytes, sizeof(Bytes));

    return AfdComplete(Irp, Status, NT_SUCCESS(Status) ? Bytes : 0);
}

static NTSTATUS
AfdControl(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    static const struct
    {
        ULONG Code;
        AFD_HANDLER *Handler;
    } Controls[] = {
        { IOCTL_AFD_SEND, AfdSend },
        { IOCTL_AFD_RECV, AfdReceive },
        { IOCTL_AFD_SEND_DATAGRAM, AfdSendToAddress },
        { IOCTL_AFD_RECV_DATAGRAM, AfdReceiveFrom },
        { IOCTL_AFD_SELECT, AfdSelect },
        { IOCTL_AFD_EVENT_SELECT, AfdEventSelect },
        { IOCTL_AFD_ENUM_NETWORK_EVENTS, AfdEnumEvents },
        { IOCTL_AFD_ADDRESS_LIST_CHANGE, AfdWaitForAddressListChange },
        { IOCTL_AFD_BIND, AfdBindSocket },
        { IOCTL_AFD_CONNECT, AfdConnect },
        { IOCTL_AFD_SUPER_CONNECT, AfdConnect },
        { IOCTL_AFD_DISCONNECT, AfdDisconnect },
        { IOCTL_AFD_START_LISTEN, AfdListen },
        { IOCTL_AFD_WAIT_FOR_LISTEN, AfdWaitForPeer },
        { IOCTL_AFD_ACCEPT, AfdAccept },
        { IOCTL_AFD_DEFER_ACCEPT, AfdDeferAccept },
        { IOCTL_AFD_SUPER_ACCEPT, AfdSuperAccept },
        { IOCTL_AFD_TRANSMIT_FILE, AfdTransmitFile },
        { IOCTL_AFD_TRANSMIT_PACKETS, AfdTransmitPackets },
        { IOCTL_AFD_SET_CONTEXT, AfdSetContext },
        { IOCTL_AFD_GET_CONTEXT, AfdGetContext },
        { IOCTL_AFD_GET_CONTEXT_SIZE, AfdGetContextSize },
        { IOCTL_AFD_SET_INFO, AfdSetInfo },
        { IOCTL_AFD_GET_INFO, AfdGetInfo },
        { IOCTL_AFD_END_REQUEST, AfdEndWithBytes },
        { IOCTL_AFD_GET_SOCK_NAME, AfdGetSocketAddress },
        { IOCTL_AFD_GET_PEER_NAME, AfdGetPeerAddress },
        { IOCTL_AFD_GET_TDI_HANDLES, AfdGetTdiHandles },
        { SIO_LOOPBACK_FAST_PATH, AfdSetLoopbackFastPath },
        { IOCTL_AFD_SET_CONNECT_DATA, AfdConnectBytes },
        { IOCTL_AFD_SET_CONNECT_OPTIONS, AfdConnectBytes },
        { IOCTL_AFD_SET_DISCONNECT_DATA, AfdConnectBytes },
        { IOCTL_AFD_SET_DISCONNECT_OPTIONS, AfdConnectBytes },
        { IOCTL_AFD_GET_CONNECT_DATA, AfdConnectBytes },
        { IOCTL_AFD_GET_CONNECT_OPTIONS, AfdConnectBytes },
        { IOCTL_AFD_GET_DISCONNECT_DATA, AfdConnectBytes },
        { IOCTL_AFD_GET_DISCONNECT_OPTIONS, AfdConnectBytes },
        { IOCTL_AFD_SET_CONNECT_DATA_SIZE, AfdConnectBytes },
        { IOCTL_AFD_SET_CONNECT_OPTIONS_SIZE, AfdConnectBytes },
        { IOCTL_AFD_SET_DISCONNECT_DATA_SIZE, AfdConnectBytes },
        { IOCTL_AFD_SET_DISCONNECT_OPTIONS_SIZE, AfdConnectBytes },
        { IOCTL_AFD_GET_PENDING_CONNECT_DATA, AfdNotImplemented },
        { IOCTL_AFD_VALIDATE_GROUP, AfdNotImplemented },
    };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Controls); Index++)
    {
        if (Controls[Index].Code == IrpSp->Parameters.DeviceIoControl.IoControlCode)
            return Controls[Index].Handler(Irp, IrpSp);
    }
    return AfdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
}

/* Only drivers can send these */
static NTSTATUS
AfdInternalControl(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    if (IrpSp->Parameters.DeviceIoControl.IoControlCode != IOCTL_AFD_SET_QOS_DSCP)
        return AfdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    return AfdSetQosDscp(Irp, IrpSp);
}

static NTSTATUS
AfdQueryVolume(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PFILE_FS_DEVICE_INFORMATION Device = Irp->AssociatedIrp.SystemBuffer;

    if (IrpSp->Parameters.QueryVolume.FsInformationClass != FileFsDeviceInformation)
        return AfdComplete(Irp, STATUS_INVALID_INFO_CLASS, 0);
    if (IrpSp->Parameters.QueryVolume.Length < sizeof(*Device))
        return AfdComplete(Irp, STATUS_INFO_LENGTH_MISMATCH, 0);

    Device->DeviceType = FILE_DEVICE_NAMED_PIPE;
    Device->Characteristics = 0;
    return AfdComplete(Irp, STATUS_SUCCESS, sizeof(*Device));
}

/* The kinds of requests that the driver takes. The system refuses the others */
static AFD_HANDLER *const AfdHandlers[IRP_MJ_MAXIMUM_FUNCTION + 1] = {
    [IRP_MJ_CREATE] = AfdCreateSocket,
    [IRP_MJ_READ] = AfdReceive,
    [IRP_MJ_WRITE] = AfdSend,
    [IRP_MJ_DEVICE_CONTROL] = AfdControl,
    [IRP_MJ_INTERNAL_DEVICE_CONTROL] = AfdInternalControl,
    [IRP_MJ_QUERY_VOLUME_INFORMATION] = AfdQueryVolume,
    [IRP_MJ_CLEANUP] = AfdCleanupSocket,
    [IRP_MJ_CLOSE] = AfdCloseSocket,
};

/* A request can end while its socket is still locked, and it may have the last reference to it if the handle was closed meanwhile */
static DRIVER_DISPATCH AfdDispatch;
static NTSTATUS NTAPI
AfdDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    const BOOLEAN Alive = Stack->MajorFunction != IRP_MJ_CREATE && Stack->MajorFunction != IRP_MJ_CLOSE;
    PFILE_OBJECT FileObject = Stack->FileObject;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);

    Irp->IoStatus.Information = 0;
    if (Alive)
        ObReferenceObject(FileObject);
    Status = AfdHandlers[Stack->MajorFunction](Irp, Stack);
    if (Alive)
        ObDereferenceObject(FileObject);
    return Status;
}

/* A send without a request packet cannot be given back when it would have to wait, only a caller that waits may use it */
static FAST_IO_DEVICE_CONTROL AfdFastIoDeviceControl;
static BOOLEAN NTAPI
AfdFastIoDeviceControl(PFILE_OBJECT FileObject, BOOLEAN Wait, PVOID InputBuffer, ULONG InputBufferLength, PVOID OutputBuffer,
                       ULONG OutputBufferLength, ULONG IoControlCode, PIO_STATUS_BLOCK IoStatus, PDEVICE_OBJECT DeviceObject)
{
    UNREFERENCED_PARAMETER(OutputBuffer);
    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(DeviceObject);

    if (IoControlCode == IOCTL_AFD_RECV)
        return AfdReceiveAtOnce(FileObject, InputBuffer, InputBufferLength, IoStatus);
    if (Wait && IoControlCode == IOCTL_AFD_SEND)
        return AfdSendAtOnce(FileObject, InputBuffer, InputBufferLength, IoStatus);
    return FALSE;
}

static DRIVER_UNLOAD AfdUnload;
static VOID NTAPI
AfdUnload(PDRIVER_OBJECT DriverObject)
{
    AfdStopAddressList();
    IoDeleteDevice(DriverObject->DeviceObject);
}

DRIVER_INITIALIZE DriverEntry;
NTSTATUS NTAPI
DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    static FAST_IO_DISPATCH FastIoDispatch = { .SizeOfFastIoDispatch = sizeof(FastIoDispatch),
                                               .FastIoDeviceControl = AfdFastIoDeviceControl };
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Afd");
    PAFD_DEVICE_EXTENSION Extension;
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;
    ULONG Major;

    UNREFERENCED_PARAMETER(RegistryPath);

    for (Major = 0; Major < RTL_NUMBER_OF(AfdHandlers); Major++)
    {
        if (AfdHandlers[Major])
            DriverObject->MajorFunction[Major] = AfdDispatch;
    }
    DriverObject->DriverUnload = AfdUnload;
    DriverObject->FastIoDispatch = &FastIoDispatch;

    Status = IoCreateDevice(DriverObject, sizeof(*Extension), &Name, FILE_DEVICE_NAMED_PIPE, FILE_DEVICE_ALLOW_APPCONTAINER_TRAVERSAL,
                            FALSE, &DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;

    Extension = DeviceObject->DeviceExtension;
    KeInitializeSpinLock(&Extension->Lock);
    InitializeListHead(&Extension->Polls);
    AfdStartAddressList();
    return STATUS_SUCCESS;
}
