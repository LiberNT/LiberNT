/*
 * PROJECT:     ReactOS Drivers
 * LICENSE:     BSD - See COPYING.ARM in the top level directory
 * FILE:        drivers/sac/driver/dispatch.c
 * PURPOSE:     Driver for the Server Administration Console (SAC) for EMS
 * PROGRAMMERS: ReactOS Portable Systems Group
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sacdrv.h"
#include "terminal.h"

static
NTSTATUS
CompleteRequest(
    _Inout_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_SERIAL_INCREMENT);
    return Status;
}

NTSTATUS
NTAPI
DispatchDeviceControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    /* TODO: open, close, read, write and poll channels, register and launch the command console */
    return CompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST);
}

NTSTATUS
NTAPI
DispatchShutdownControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    /* TODO: announce the shutdown on the console and make the SAC channel the current one */
    return CompleteRequest(Irp, STATUS_SUCCESS);
}

NTSTATUS
NTAPI
Dispatch(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PSAC_DEVICE_EXTENSION Extension = DeviceObject->DeviceExtension;
    NTSTATUS Status;

    switch (IoGetCurrentIrpStackLocation(Irp)->MajorFunction)
    {
        case IRP_MJ_CREATE:
        case IRP_MJ_CLOSE:
            Status = Extension->Initialized ? STATUS_SUCCESS : STATUS_INVALID_DEVICE_STATE;
            break;

        case IRP_MJ_CLEANUP:
            /* TODO: close the channels of the file object and unregister its command console */
            Status = STATUS_SUCCESS;
            break;

        default:
            Status = STATUS_NOT_IMPLEMENTED;
            break;
    }

    return CompleteRequest(Irp, Status);
}

static
BOOLEAN
ReadTerminalByte(
    _Out_ PUCHAR Byte)
{
    HEADLESS_RSP_GET_BYTE Answer = { 0 };
    SIZE_T AnswerSize = sizeof(Answer);
    NTSTATUS Status;

    Status = HeadlessDispatch(HeadlessCmdGetByte, NULL, 0, &Answer, &AnswerSize);
    *Byte = Answer.Value;
    return NT_SUCCESS(Status) && Answer.Value != 0;
}

VOID
NTAPI
TimerDpcRoutine(
    _In_ PKDPC Dpc,
    _In_ PVOID DeferredContext,
    _In_ PVOID SystemArgument1,
    _In_ PVOID SystemArgument2)
{
    PSAC_DEVICE_EXTENSION Extension = DeferredContext;
    ULONG Position = SerialPortProducerIndex, Received;
    UCHAR Byte;

    /* The worker may read a byte as soon as the index has moved past it */
    for (Received = 0; ReadTerminalByte(&Byte); Received++)
    {
        SerialPortBuffer[Position] = Byte;
        Position = (Position + 1) % SAC_SERIAL_PORT_BUFFER_SIZE;
        InterlockedExchange(&SerialPortProducerIndex, Position);
    }

    if (Received != 0)
        KeSetEvent(&Extension->Event, Extension->PriorityBoost, FALSE);
}

/* DriverEntry makes one device, and only a driver that has it can be unloaded */
VOID
NTAPI
UnloadHandler(
    _In_ PDRIVER_OBJECT DriverObject)
{
    PDEVICE_OBJECT Console = DriverObject->DeviceObject;

    FreeDeviceData(Console);
    DeleteGlobalData();
    IoDeleteDevice(Console);
}
