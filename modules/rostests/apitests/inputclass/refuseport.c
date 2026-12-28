/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A keyboard or mouse port driver that refuses the connection of its class driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <ntddkbd.h>
#include <ntddmou.h>
#include <kbdmou.h>

typedef struct _PORT_EXTENSION
{
    PDEVICE_OBJECT Lower;
} PORT_EXTENSION, *PPORT_EXTENSION;

static UNICODE_STRING ServiceKey;
static WCHAR ServiceKeyBuffer[256];
static volatile LONG Connects;
static volatile LONG Disconnects;

static NTSTATUS Complete(PIRP Irp, NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static VOID Note(PCWSTR Value, volatile LONG *Counter)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;
    HANDLE Key;
    ULONG Count = (ULONG)InterlockedIncrement(Counter);

    RtlInitUnicodeString(&Name, Value);
    InitializeObjectAttributes(&Attributes, &ServiceKey, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwOpenKey(&Key, KEY_SET_VALUE, &Attributes)))
    {
        ZwSetValueKey(Key, &Name, 0, REG_DWORD, &Count, sizeof(Count));
        ZwClose(Key);
    }
}

static NTSTATUS NTAPI InternalControl(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    switch (IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_INTERNAL_KEYBOARD_CONNECT:
        case IOCTL_INTERNAL_MOUSE_CONNECT:
            Note(L"ConnectRequestsRefused", &Connects);
            return Complete(Irp, STATUS_ACCESS_DENIED);
        case IOCTL_INTERNAL_KEYBOARD_DISCONNECT:
        case IOCTL_INTERNAL_MOUSE_DISCONNECT:
            Note(L"DisconnectRequests", &Disconnects);
            return Complete(Irp, STATUS_INVALID_DEVICE_REQUEST);
        case IOCTL_KEYBOARD_QUERY_ATTRIBUTES:
        case IOCTL_MOUSE_QUERY_ATTRIBUTES:
            return Complete(Irp, STATUS_DEVICE_NOT_READY);
    }
    return Complete(Irp, STATUS_INVALID_DEVICE_REQUEST);
}

static NTSTATUS NTAPI CreateClose(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    return Complete(Irp, STATUS_SUCCESS);
}

static NTSTATUS NTAPI Power(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PPORT_EXTENSION Extension = DeviceObject->DeviceExtension;

    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(Extension->Lower, Irp);
}

static NTSTATUS NTAPI Pnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PPORT_EXTENSION Extension = DeviceObject->DeviceExtension;
    NTSTATUS Status;

    if (IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_REMOVE_DEVICE)
    {
        Irp->IoStatus.Status = STATUS_SUCCESS;
        IoSkipCurrentIrpStackLocation(Irp);
        Status = IoCallDriver(Extension->Lower, Irp);
        IoDetachDevice(Extension->Lower);
        IoDeleteDevice(DeviceObject);
        return Status;
    }
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Extension->Lower, Irp);
}

static NTSTATUS NTAPI AddDevice(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT Pdo)
{
    PDEVICE_OBJECT Fdo;
    PPORT_EXTENSION Extension;
    NTSTATUS Status;

    Status = IoCreateDevice(DriverObject, sizeof(PORT_EXTENSION), NULL, FILE_DEVICE_8042_PORT, 0, FALSE, &Fdo);
    if (!NT_SUCCESS(Status))
        return Status;
    Extension = Fdo->DeviceExtension;
    Extension->Lower = IoAttachDeviceToDeviceStack(Fdo, Pdo);
    if (!Extension->Lower)
    {
        IoDeleteDevice(Fdo);
        return STATUS_NO_SUCH_DEVICE;
    }
    Fdo->Flags |= DO_BUFFERED_IO | DO_POWER_PAGABLE;
    Fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static VOID NTAPI Unload(PDRIVER_OBJECT DriverObject)
{
}

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    ServiceKey.Buffer = ServiceKeyBuffer;
    ServiceKey.MaximumLength = sizeof(ServiceKeyBuffer);
    RtlCopyUnicodeString(&ServiceKey, RegistryPath);
    DriverObject->DriverExtension->AddDevice = AddDevice;
    DriverObject->DriverUnload = Unload;
    DriverObject->MajorFunction[IRP_MJ_CREATE] = CreateClose;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = CreateClose;
    DriverObject->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = InternalControl;
    DriverObject->MajorFunction[IRP_MJ_POWER] = Power;
    DriverObject->MajorFunction[IRP_MJ_PNP] = Pnp;
    return STATUS_SUCCESS;
}
