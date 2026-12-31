/*
 * PROJECT:     ReactOS Drivers
 * LICENSE:     BSD - See COPYING.ARM in the top level directory
 * FILE:        drivers/sac/driver/init.c
 * PURPOSE:     Driver for the Server Administration Console (SAC) for EMS
 * PROGRAMMERS: ReactOS Portable Systems Group
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sacdrv.h"

static
BOOLEAN
IsConsoleAvailable(VOID)
{
    HEADLESS_RSP_QUERY_INFO Information;
    SIZE_T InfoSize = sizeof(Information);
    NTSTATUS Status;

    Status = HeadlessDispatch(HeadlessCmdQueryInformation, NULL, 0, &Information, &InfoSize);
    if (!NT_SUCCESS(Status) || (Information.PortType == HeadlessUndefinedPortType))
        return FALSE;

    return (Information.PortType != HeadlessSerialPort) || Information.Serial.TerminalAttached;
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING DeviceName = RTL_CONSTANT_STRING(L"\\Device\\SAC");
    PSAC_DEVICE_EXTENSION DeviceExtension;
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;
    ULONG i;

    PAGED_CODE();
    SAC_DBG(SAC_DBG_ENTRY_EXIT, "Entering.\n");

    if (!IsConsoleAvailable())
        return STATUS_PLUGPLAY_NO_DEVICE;

    Status = IoCreateDevice(DriverObject,
                            sizeof(SAC_DEVICE_EXTENSION),
                            &DeviceName,
                            FILE_DEVICE_UNKNOWN,
                            FILE_DEVICE_SECURE_OPEN,
                            FALSE,
                            &DeviceObject);
    if (NT_SUCCESS(Status))
    {
        DeviceExtension = DeviceObject->DeviceExtension;
        DeviceExtension->Initialized = FALSE;

        for (i = 0; i < RTL_NUMBER_OF(DriverObject->MajorFunction); i++)
            DriverObject->MajorFunction[i] = Dispatch;

        DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = DispatchDeviceControl;
        DriverObject->MajorFunction[IRP_MJ_SHUTDOWN] = DispatchShutdownControl;
        DriverObject->FastIoDispatch = NULL;
        DriverObject->DriverUnload = UnloadHandler;

        if (InitializeGlobalData(RegistryPath, DriverObject) && InitializeDeviceData(DeviceObject))
        {
            IoRegisterShutdownNotification(DeviceObject);
            return Status;
        }

        FreeGlobalData();
        IoDeleteDevice(DeviceObject);
        Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    else
    {
        SAC_DBG(SAC_DBG_INIT, "unable to create device object: %X\n", Status);
    }

    SAC_DBG(SAC_DBG_ENTRY_EXIT, "Exiting with status 0x%x\n", Status);
    return Status;
}
