/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start of the driver, and the way of each request to the code that handles it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "endpoint.h"
#include <mstcpip.h>

#if DBG
DWORD DebugTraceLevel = MIN_TRACE;
#endif

VOID
OskitDumpBuffer(PCHAR Buffer, UINT Len)
{
    UINT Index;

    for (Index = 0; Index < Len; Index++)
        DbgPrint("%s%02x", Index % 16 ? " " : "\n", (UCHAR)Buffer[Index]);
    DbgPrint("\n");
}

static NTSTATUS
AfdRefuse(PIRP Irp, NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static NTSTATUS
AfdQueryVolume(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PFILE_FS_DEVICE_INFORMATION Device = Irp->AssociatedIrp.SystemBuffer;

    if (IrpSp->Parameters.QueryVolume.FsInformationClass != FileFsDeviceInformation)
        return AfdRefuse(Irp, STATUS_INVALID_INFO_CLASS);
    if (IrpSp->Parameters.QueryVolume.Length < sizeof(*Device))
        return AfdRefuse(Irp, STATUS_INFO_LENGTH_MISMATCH);

    Device->DeviceType = FILE_DEVICE_NAMED_PIPE;
    Device->Characteristics = 0;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = sizeof(*Device);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static NTSTATUS
AfdControl(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    switch (IrpSp->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_AFD_BIND:
            return AfdBindSocket(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_CONNECT:
            return AfdStreamSocketConnect(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_SUPER_CONNECT:
            return AfdStreamSocketSuperConnect(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_START_LISTEN:
            return AfdListenSocket(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_WAIT_FOR_LISTEN:
            return AfdWaitForListen(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_ACCEPT:
            return AfdAccept(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_SUPER_ACCEPT:
            return AfdSuperAccept(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_DEFER_ACCEPT:
            return AfdDeferAccept(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_DISCONNECT:
            return AfdDisconnect(Irp, IrpSp);

        case IOCTL_AFD_RECV:
            return AfdConnectedSocketReadData(DeviceObject, Irp, IrpSp, FALSE);
        case IOCTL_AFD_RECV_DATAGRAM:
            return AfdPacketSocketReadData(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_SEND:
            return AfdConnectedSocketWriteData(DeviceObject, Irp, IrpSp, FALSE);
        case IOCTL_AFD_SEND_DATAGRAM:
            return AfdPacketSocketWriteData(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_TRANSMIT_FILE:
            return AfdTransmitFile(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_TRANSMIT_PACKETS:
            return AfdTransmitPackets(DeviceObject, Irp, IrpSp);

        case IOCTL_AFD_SELECT:
            return AfdSelect(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_EVENT_SELECT:
            return AfdEventSelect(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_ENUM_NETWORK_EVENTS:
            return AfdEnumEvents(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_ADDRESS_LIST_CHANGE:
            return AfdWaitForAddressListChange(Irp, IrpSp);

        case IOCTL_AFD_GET_INFO:
            return AfdGetInfo(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_SET_INFO:
            return AfdSetInfo(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_GET_CONTEXT_SIZE:
            return AfdGetContextSize(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_GET_CONTEXT:
            return AfdGetContext(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_SET_CONTEXT:
            return AfdSetContext(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_GET_SOCK_NAME:
            return AfdGetSockName(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_GET_PEER_NAME:
            return AfdGetPeerName(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_GET_TDI_HANDLES:
            return AfdGetTdiHandles(Irp, IrpSp);
        case SIO_LOOPBACK_FAST_PATH:
            return AfdSetLoopbackFastPath(Irp, IrpSp);

        case IOCTL_AFD_GET_CONNECT_DATA:
            return AfdGetConnectData(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_SET_CONNECT_DATA:
            return AfdSetConnectData(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_SET_CONNECT_DATA_SIZE:
            return AfdSetConnectDataSize(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_GET_CONNECT_OPTIONS:
            return AfdGetConnectOptions(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_SET_CONNECT_OPTIONS:
            return AfdSetConnectOptions(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_SET_CONNECT_OPTIONS_SIZE:
            return AfdSetConnectOptionsSize(DeviceObject, Irp, IrpSp);
        case IOCTL_AFD_GET_DISCONNECT_DATA:
            return AfdGetDisconnectBytes(Irp, IrpSp, FALSE);
        case IOCTL_AFD_SET_DISCONNECT_DATA:
            return AfdSetDisconnectBytes(Irp, IrpSp, FALSE);
        case IOCTL_AFD_SET_DISCONNECT_DATA_SIZE:
            return AfdSetDisconnectBytesSize(Irp, IrpSp, FALSE);
        case IOCTL_AFD_GET_DISCONNECT_OPTIONS:
            return AfdGetDisconnectBytes(Irp, IrpSp, TRUE);
        case IOCTL_AFD_SET_DISCONNECT_OPTIONS:
            return AfdSetDisconnectBytes(Irp, IrpSp, TRUE);
        case IOCTL_AFD_SET_DISCONNECT_OPTIONS_SIZE:
            return AfdSetDisconnectBytesSize(Irp, IrpSp, TRUE);

        /* TODO: the data of a connection that waits to be accepted, and socket groups */
        case IOCTL_AFD_GET_PENDING_CONNECT_DATA:
        case IOCTL_AFD_VALIDATE_GROUP:
            return AfdRefuse(Irp, STATUS_NOT_IMPLEMENTED);
    }
    return AfdRefuse(Irp, STATUS_INVALID_DEVICE_REQUEST);
}

static DRIVER_DISPATCH AfdDispatch;
static NTSTATUS NTAPI
AfdDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);

    Irp->IoStatus.Information = 0;
    switch (IrpSp->MajorFunction)
    {
        case IRP_MJ_CREATE:
            return AfdCreateSocket(DeviceObject, Irp, IrpSp);
        case IRP_MJ_CLEANUP:
            return AfdCleanupSocket(Irp, IrpSp);
        case IRP_MJ_CLOSE:
            return AfdCloseSocket(Irp, IrpSp);
        case IRP_MJ_READ:
            return AfdConnectedSocketReadData(DeviceObject, Irp, IrpSp, TRUE);
        case IRP_MJ_WRITE:
            return AfdConnectedSocketWriteData(DeviceObject, Irp, IrpSp, TRUE);
        case IRP_MJ_QUERY_VOLUME_INFORMATION:
            return AfdQueryVolume(Irp, IrpSp);
        case IRP_MJ_DEVICE_CONTROL:
            return AfdControl(DeviceObject, Irp, IrpSp);
        case IRP_MJ_INTERNAL_DEVICE_CONTROL:
            if (IrpSp->Parameters.DeviceIoControl.IoControlCode == IOCTL_AFD_SET_QOS_DSCP)
                return AfdSetQosDscp(DeviceObject, Irp, IrpSp);
            break;
    }
    return AfdRefuse(Irp, STATUS_INVALID_DEVICE_REQUEST);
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
        return AfdFastConnectedSocketReadData(FileObject, InputBuffer, InputBufferLength, IoStatus);
    if (Wait && IoControlCode == IOCTL_AFD_SEND)
        return AfdFastConnectedSocketWriteData(FileObject, InputBuffer, InputBufferLength, IoStatus);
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
    static const UCHAR Functions[] = { IRP_MJ_CREATE, IRP_MJ_CLEANUP, IRP_MJ_CLOSE, IRP_MJ_READ, IRP_MJ_WRITE,
                                       IRP_MJ_QUERY_VOLUME_INFORMATION, IRP_MJ_DEVICE_CONTROL, IRP_MJ_INTERNAL_DEVICE_CONTROL };
    static FAST_IO_DISPATCH FastIoDispatch = { .SizeOfFastIoDispatch = sizeof(FastIoDispatch),
                                               .FastIoDeviceControl = AfdFastIoDeviceControl };
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Afd");
    PAFD_DEVICE_EXTENSION Extension;
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;
    ULONG Index;

    UNREFERENCED_PARAMETER(RegistryPath);

    for (Index = 0; Index < RTL_NUMBER_OF(Functions); Index++)
        DriverObject->MajorFunction[Functions[Index]] = AfdDispatch;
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
