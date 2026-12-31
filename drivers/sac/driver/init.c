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

static
PDRIVER_DISPATCH
RoutineOfRequest(
    _In_ ULONG MajorFunction)
{
    switch (MajorFunction)
    {
        case IRP_MJ_SHUTDOWN:
            return DispatchShutdownControl;

        case IRP_MJ_DEVICE_CONTROL:
            return DispatchDeviceControl;

        default:
            return Dispatch;
    }
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\SAC");
    PDEVICE_OBJECT Console;
    ULONG MajorFunction;
    NTSTATUS Status;

    if (!IsConsoleAvailable())
        return STATUS_PLUGPLAY_NO_DEVICE;

    Status = IoCreateDevice(DriverObject, sizeof(SAC_DEVICE_EXTENSION), &Name, FILE_DEVICE_UNKNOWN,
                            FILE_DEVICE_SECURE_OPEN, FALSE, &Console);
    if (!NT_SUCCESS(Status))
        return Status;

    DriverObject->DriverUnload = UnloadHandler;
    for (MajorFunction = 0; MajorFunction <= IRP_MJ_MAXIMUM_FUNCTION; MajorFunction++)
        DriverObject->MajorFunction[MajorFunction] = RoutineOfRequest(MajorFunction);

    if (!InitializeGlobalData(RegistryPath, DriverObject) || !InitializeDeviceData(Console))
    {
        FreeGlobalData();
        IoDeleteDevice(Console);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    IoRegisterShutdownNotification(Console);
    return STATUS_SUCCESS;
}
