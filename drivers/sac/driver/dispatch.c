/*
 * PROJECT:     ReactOS Drivers
 * LICENSE:     BSD - See COPYING.ARM in the top level directory
 * FILE:        drivers/sac/driver/dispatch.c
 * PURPOSE:     Driver for the Server Administration Console (SAC) for EMS
 * PROGRAMMERS: ReactOS Portable Systems Group
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sacdrv.h"

LONG TimerDpcCount;

static
NTSTATUS
CompleteRequest(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    PSAC_DEVICE_EXTENSION DeviceExtension = DeviceObject->DeviceExtension;

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, (CCHAR)DeviceExtension->PriorityBoost);
    return Status;
}

NTSTATUS
NTAPI
DispatchDeviceControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    /* TODO: open, close, read, write and poll channels, register and launch the command console */
    return CompleteRequest(DeviceObject, Irp, STATUS_INVALID_DEVICE_REQUEST);
}

NTSTATUS
NTAPI
DispatchShutdownControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    /* TODO: announce the shutdown on the console and make the SAC channel the current one */
    return CompleteRequest(DeviceObject, Irp, STATUS_SUCCESS);
}

NTSTATUS
NTAPI
Dispatch(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PSAC_DEVICE_EXTENSION DeviceExtension = DeviceObject->DeviceExtension;
    NTSTATUS Status;

    switch (IoGetCurrentIrpStackLocation(Irp)->MajorFunction)
    {
        case IRP_MJ_CREATE:
        case IRP_MJ_CLOSE:
            Status = DeviceExtension->Initialized ? STATUS_SUCCESS : STATUS_INVALID_DEVICE_STATE;
            break;

        case IRP_MJ_CLEANUP:
            /* TODO: close the channels of the file object and unregister its command console */
            Status = STATUS_SUCCESS;
            break;

        default:
            Status = STATUS_NOT_IMPLEMENTED;
            break;
    }

    return CompleteRequest(DeviceObject, Irp, Status);
}

VOID
NTAPI
TimerDpcRoutine(
    _In_ PKDPC Dpc,
    _In_ PVOID DeferredContext,
    _In_ PVOID SystemArgument1,
    _In_ PVOID SystemArgument2)
{
    PSAC_DEVICE_EXTENSION DeviceExtension = DeferredContext;
    HEADLESS_RSP_GET_BYTE ByteValue;
    SIZE_T ValueSize = sizeof(ByteValue);
    BOOLEAN GotChar = FALSE;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    _InterlockedIncrement(&TimerDpcCount);

    while (NT_SUCCESS(HeadlessDispatch(HeadlessCmdGetByte, NULL, 0, &ByteValue, &ValueSize)) &&
           ByteValue.Value)
    {
        SerialPortBuffer[SerialPortProducerIndex] = ByteValue.Value;
        GotChar = TRUE;

        _InterlockedExchange(&SerialPortProducerIndex,
                             (SerialPortProducerIndex + 1) & (SAC_SERIAL_PORT_BUFFER_SIZE - 1));
    }

    if (GotChar)
        KeSetEvent(&DeviceExtension->Event, DeviceExtension->PriorityBoost, FALSE);
}

VOID
NTAPI
UnloadHandler(
    _In_ PDRIVER_OBJECT DriverObject)
{
    PDEVICE_OBJECT DeviceObject, NextDevice;

    SAC_DBG(SAC_DBG_ENTRY_EXIT, "SAC UnloadHandler: Entering.\n");

    for (DeviceObject = DriverObject->DeviceObject; DeviceObject; DeviceObject = NextDevice)
    {
        NextDevice = DeviceObject->NextDevice;
        FreeDeviceData(DeviceObject);
        IoDeleteDevice(DeviceObject);
    }

    FreeGlobalData();
    SAC_DBG(SAC_DBG_ENTRY_EXIT, "SAC UnloadHandler: Exiting.\n");
}
