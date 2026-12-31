/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Port fixture under the mouse or keyboard class driver that records the requests reaching it after its
 *              device was removed
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <ntddk.h>
#include <kbdmou.h>
#include <ntstrsafe.h>
#include "IoClassRemove.h"

typedef struct _FIXTURE_EXTENSION
{
    PDEVICE_OBJECT Lower;
    BOOLEAN Control;
    BOOLEAN Removed;
} FIXTURE_EXTENSION, *PFIXTURE_EXTENSION;

static WCHAR ServicePath[256];
static WCHAR DeviceName[64];
static WCHAR LinkName[64];
static PDEVICE_OBJECT ControlDevice;
static PDEVICE_OBJECT HeldDevice;
static LONG ConnectCount;
static LONG DisconnectCount;
static LONG RequestsAfterRemove;

static VOID WriteValue(PCWSTR Name, ULONG Value)
{
    RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, ServicePath, Name, REG_DWORD, &Value, sizeof(Value));
}

static NTSTATUS CompleteRequest(PIRP Irp, NTSTATUS Status, ULONG_PTR Information)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static VOID DeleteControlDevice(VOID)
{
    UNICODE_STRING Link;

    RtlInitUnicodeString(&Link, LinkName);
    IoDeleteSymbolicLink(&Link);
    IoDeleteDevice(ControlDevice);
    ControlDevice = NULL;
}

static NTSTATUS CreateControlDevice(PDRIVER_OBJECT DriverObject)
{
    UNICODE_STRING Name, Link;
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, DeviceName);
    RtlInitUnicodeString(&Link, LinkName);
    Status = IoCreateDevice(DriverObject, sizeof(FIXTURE_EXTENSION), &Name, FILE_DEVICE_UNKNOWN,
                            FILE_DEVICE_SECURE_OPEN, FALSE, &ControlDevice);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = IoCreateSymbolicLink(&Link, &Name);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(ControlDevice);
        ControlDevice = NULL;
        return Status;
    }
    ((PFIXTURE_EXTENSION)ControlDevice->DeviceExtension)->Control = TRUE;
    ControlDevice->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI FixtureAddDevice(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT Pdo)
{
    PFIXTURE_EXTENSION Extension;
    PDEVICE_OBJECT Fdo;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (HeldDevice)
        return STATUS_DEVICE_ALREADY_ATTACHED;
    if (!ControlDevice)
    {
        Status = CreateControlDevice(DriverObject);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    ConnectCount = 0;
    DisconnectCount = 0;
    RequestsAfterRemove = 0;

    Status = IoCreateDevice(DriverObject, sizeof(FIXTURE_EXTENSION), NULL, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN,
                            FALSE, &Fdo);
    if (!NT_SUCCESS(Status))
        return Status;

    Extension = Fdo->DeviceExtension;
    Extension->Control = FALSE;
    Extension->Removed = FALSE;
    Extension->Lower = IoAttachDeviceToDeviceStack(Fdo, Pdo);
    if (Extension->Lower == NULL)
    {
        IoDeleteDevice(Fdo);
        return STATUS_NO_SUCH_DEVICE;
    }

    /* Keeps the removed device readable by a class driver that still sends to it */
    ObReferenceObject(Fdo);
    HeldDevice = Fdo;
    Fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    WriteValue(L"Loaded", 1);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI FixturePnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFIXTURE_EXTENSION Extension = DeviceObject->DeviceExtension;
    UCHAR Minor = IoGetCurrentIrpStackLocation(Irp)->MinorFunction;
    PDEVICE_OBJECT Lower;
    NTSTATUS Status;

    if (Extension->Control)
        return CompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    if (Extension->Removed)
    {
        WriteValue(L"RequestsAfterRemove", (ULONG)InterlockedIncrement(&RequestsAfterRemove));
        return CompleteRequest(Irp, STATUS_NO_SUCH_DEVICE, 0);
    }

    if (Minor == IRP_MN_START_DEVICE || Minor == IRP_MN_QUERY_REMOVE_DEVICE || Minor == IRP_MN_CANCEL_REMOVE_DEVICE ||
        Minor == IRP_MN_SURPRISE_REMOVAL || Minor == IRP_MN_REMOVE_DEVICE || Minor == IRP_MN_QUERY_STOP_DEVICE ||
        Minor == IRP_MN_CANCEL_STOP_DEVICE || Minor == IRP_MN_STOP_DEVICE)
    {
        Irp->IoStatus.Status = STATUS_SUCCESS;
    }
    if (Minor == IRP_MN_START_DEVICE)
        WriteValue(L"Started", 1);

    Lower = Extension->Lower;
    if (Minor == IRP_MN_REMOVE_DEVICE)
    {
        Extension->Removed = TRUE;
        WriteValue(L"ConnectBeforeRemove", (ULONG)ConnectCount);
        WriteValue(L"DisconnectBeforeRemove", (ULONG)DisconnectCount);
        WriteValue(L"Removed", 1);
    }

    IoSkipCurrentIrpStackLocation(Irp);
    Status = IoCallDriver(Lower, Irp);

    if (Minor == IRP_MN_REMOVE_DEVICE)
    {
        IoDetachDevice(Lower);
        IoDeleteDevice(DeviceObject);
    }
    return Status;
}

static NTSTATUS NTAPI FixtureInternalControl(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFIXTURE_EXTENSION Extension = DeviceObject->DeviceExtension;
    ULONG Length = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    ULONG Code = Stack->Parameters.DeviceIoControl.IoControlCode;

    if (Extension->Control)
        return CompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    if (Extension->Removed)
    {
        WriteValue(L"RequestsAfterRemove", (ULONG)InterlockedIncrement(&RequestsAfterRemove));
        return CompleteRequest(Irp, STATUS_NO_SUCH_DEVICE, 0);
    }

    if (Code == IOCTL_INTERNAL_MOUSE_CONNECT || Code == IOCTL_INTERNAL_KEYBOARD_CONNECT)
    {
        InterlockedIncrement(&ConnectCount);
        return CompleteRequest(Irp, STATUS_SUCCESS, 0);
    }
    if (Code == IOCTL_INTERNAL_MOUSE_DISCONNECT || Code == IOCTL_INTERNAL_KEYBOARD_DISCONNECT)
    {
        InterlockedIncrement(&DisconnectCount);
        return CompleteRequest(Irp, STATUS_NOT_IMPLEMENTED, 0);
    }
    if (METHOD_FROM_CTL_CODE(Code) == METHOD_BUFFERED && Irp->AssociatedIrp.SystemBuffer && Length)
    {
        RtlZeroMemory(Irp->AssociatedIrp.SystemBuffer, Length);
        return CompleteRequest(Irp, STATUS_SUCCESS, Length);
    }
    return CompleteRequest(Irp, STATUS_NOT_SUPPORTED, 0);
}

static NTSTATUS NTAPI FixtureControl(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFIXTURE_EXTENSION Extension = DeviceObject->DeviceExtension;

    if (!Extension->Control)
    {
        if (Extension->Removed)
        {
            WriteValue(L"RequestsAfterRemove", (ULONG)InterlockedIncrement(&RequestsAfterRemove));
            return CompleteRequest(Irp, STATUS_NO_SUCH_DEVICE, 0);
        }
        IoSkipCurrentIrpStackLocation(Irp);
        return IoCallDriver(Extension->Lower, Irp);
    }

    if (Stack->MajorFunction == IRP_MJ_DEVICE_CONTROL &&
        Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_CLASS_REMOVE_RELEASE)
    {
        if (HeldDevice)
        {
            ObDereferenceObject(HeldDevice);
            HeldDevice = NULL;
        }
        return CompleteRequest(Irp, STATUS_SUCCESS, 0);
    }
    if (Stack->MajorFunction == IRP_MJ_DEVICE_CONTROL &&
        Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_CLASS_REMOVE_ATTACHED)
    {
        return CompleteRequest(Irp, HeldDevice && HeldDevice->AttachedDevice ? STATUS_DEVICE_BUSY : STATUS_SUCCESS, 0);
    }
    if (Stack->MajorFunction == IRP_MJ_CREATE || Stack->MajorFunction == IRP_MJ_CLOSE ||
        Stack->MajorFunction == IRP_MJ_CLEANUP)
    {
        if (Stack->MajorFunction == IRP_MJ_CLEANUP && HeldDevice == NULL)
        {
            DeleteControlDevice();
        }
        return CompleteRequest(Irp, STATUS_SUCCESS, 0);
    }
    return CompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
}

static NTSTATUS NTAPI FixturePower(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFIXTURE_EXTENSION Extension = DeviceObject->DeviceExtension;

    if (Extension->Control || Extension->Removed)
    {
        if (!Extension->Control)
            WriteValue(L"RequestsAfterRemove", (ULONG)InterlockedIncrement(&RequestsAfterRemove));
        PoStartNextPowerIrp(Irp);
        return CompleteRequest(Irp, STATUS_NO_SUCH_DEVICE, 0);
    }
    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(Extension->Lower, Irp);
}

static VOID NTAPI FixtureUnload(PDRIVER_OBJECT DriverObject)
{

    UNREFERENCED_PARAMETER(DriverObject);
    ASSERT(HeldDevice == NULL);
    if (ControlDevice)
    {
        DeleteControlDevice();
    }
}

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    PCWSTR Service;
    ULONG Index;
    NTSTATUS Status;

    if (RegistryPath->Length >= sizeof(ServicePath))
        return STATUS_NAME_TOO_LONG;
    RtlCopyMemory(ServicePath, RegistryPath->Buffer, RegistryPath->Length);
    ServicePath[RegistryPath->Length / sizeof(WCHAR)] = UNICODE_NULL;
    Service = wcsrchr(ServicePath, L'\\');
    if (!Service)
        return STATUS_OBJECT_PATH_SYNTAX_BAD;
    Status = RtlStringCbPrintfW(DeviceName, sizeof(DeviceName), L"\\Device%s", Service);
    if (NT_SUCCESS(Status))
        Status = RtlStringCbPrintfW(LinkName, sizeof(LinkName), L"\\DosDevices%s", Service);
    if (!NT_SUCCESS(Status))
        return Status;

    for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; Index++)
        DriverObject->MajorFunction[Index] = FixtureControl;
    DriverObject->MajorFunction[IRP_MJ_PNP] = FixturePnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = FixturePower;
    DriverObject->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = FixtureInternalControl;
    DriverObject->DriverExtension->AddDevice = FixtureAddDevice;
    DriverObject->DriverUnload = FixtureUnload;
    return STATUS_SUCCESS;
}
