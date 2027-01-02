/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Port fixture under the mouse or keyboard class driver that records the requests reaching it after its
 *              device was removed
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <ntifs.h>
#include <kbdmou.h>
#include <ntstrsafe.h>
#include "IoClassRemove.h"

typedef enum _FIXTURE_ROLE
{
    ControlRole,
    PortRole,
    MonitorRole
} FIXTURE_ROLE;

typedef struct _FIXTURE_EXTENSION
{
    PDEVICE_OBJECT Lower;
    PDEVICE_OBJECT Pdo;
    FIXTURE_ROLE Role;
    BOOLEAN Removed;
} FIXTURE_EXTENSION, *PFIXTURE_EXTENSION;

static WCHAR ServiceName[32];
static WCHAR DeviceName[64];
static WCHAR LinkName[64];
static PDEVICE_OBJECT ControlDevice;
static PDEVICE_OBJECT HeldDevice;
static LONG StartCount;
static LONG RemoveCount;
static LONG ConnectCount;
static LONG DisconnectCount;
static LONG RequestsAfterRemove;

static VOID SignalTest(PCWSTR Suffix)
{
    WCHAR Buffer[96];
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Event;

    if (!NT_SUCCESS(RtlStringCbPrintfW(Buffer, sizeof(Buffer), L"\\BaseNamedObjects\\%s%s", ServiceName, Suffix)))
        return;
    RtlInitUnicodeString(&Name, Buffer);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (NT_SUCCESS(ZwOpenEvent(&Event, EVENT_MODIFY_STATE, &Attributes)))
    {
        ZwSetEvent(Event, NULL);
        ZwClose(Event);
    }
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
    ((PFIXTURE_EXTENSION)ControlDevice->DeviceExtension)->Role = ControlRole;
    ControlDevice->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

/* Sits above the class driver, so it knows when that has finished with the removal */
static NTSTATUS AttachMonitor(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT Pdo)
{
    PFIXTURE_EXTENSION Extension;
    PDEVICE_OBJECT Monitor;
    NTSTATUS Status;

    Status = IoCreateDevice(DriverObject, sizeof(FIXTURE_EXTENSION), NULL, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN,
                            FALSE, &Monitor);
    if (!NT_SUCCESS(Status))
        return Status;
    Extension = Monitor->DeviceExtension;
    Extension->Role = MonitorRole;
    Extension->Lower = IoAttachDeviceToDeviceStack(Monitor, Pdo);
    if (Extension->Lower == NULL)
    {
        IoDeleteDevice(Monitor);
        return STATUS_NO_SUCH_DEVICE;
    }
    Monitor->DeviceType = Extension->Lower->DeviceType;
    Monitor->Flags |= Extension->Lower->Flags & (DO_BUFFERED_IO | DO_DIRECT_IO | DO_POWER_PAGABLE);
    Monitor->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static NTSTATUS PassDown(PFIXTURE_EXTENSION Extension, PIRP Irp)
{
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Extension->Lower, Irp);
}

static NTSTATUS MonitorPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFIXTURE_EXTENSION Extension = DeviceObject->DeviceExtension;
    PDEVICE_OBJECT Lower = Extension->Lower;
    UCHAR Minor = IoGetCurrentIrpStackLocation(Irp)->MinorFunction;
    NTSTATUS Status = PassDown(Extension, Irp);

    if (Minor == IRP_MN_REMOVE_DEVICE)
    {
        IoDetachDevice(Lower);
        IoDeleteDevice(DeviceObject);
        SignalTest(CLASS_REMOVE_REMOVED);
    }
    return Status;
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
    StartCount = 0;
    RemoveCount = 0;
    ConnectCount = 0;
    DisconnectCount = 0;
    RequestsAfterRemove = 0;

    Status = IoCreateDevice(DriverObject, sizeof(FIXTURE_EXTENSION), NULL, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN,
                            FALSE, &Fdo);
    if (!NT_SUCCESS(Status))
        return Status;

    Extension = Fdo->DeviceExtension;
    Extension->Role = PortRole;
    Extension->Removed = FALSE;
    Extension->Pdo = Pdo;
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
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI FixturePnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFIXTURE_EXTENSION Extension = DeviceObject->DeviceExtension;
    UCHAR Minor = IoGetCurrentIrpStackLocation(Irp)->MinorFunction;
    PDEVICE_OBJECT Lower;
    NTSTATUS Status;

    if (Extension->Role == ControlRole)
        return CompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    if (Extension->Role == MonitorRole)
        return MonitorPnp(DeviceObject, Irp);
    if (Extension->Removed)
    {
        InterlockedIncrement(&RequestsAfterRemove);
        return CompleteRequest(Irp, STATUS_NO_SUCH_DEVICE, 0);
    }

    if (Minor == IRP_MN_START_DEVICE || Minor == IRP_MN_QUERY_REMOVE_DEVICE || Minor == IRP_MN_CANCEL_REMOVE_DEVICE ||
        Minor == IRP_MN_SURPRISE_REMOVAL || Minor == IRP_MN_REMOVE_DEVICE || Minor == IRP_MN_QUERY_STOP_DEVICE ||
        Minor == IRP_MN_CANCEL_STOP_DEVICE || Minor == IRP_MN_STOP_DEVICE)
    {
        Irp->IoStatus.Status = STATUS_SUCCESS;
    }
    if (Minor == IRP_MN_START_DEVICE && StartCount == 0)
    {
        Status = AttachMonitor(DeviceObject->DriverObject, Extension->Pdo);
        if (!NT_SUCCESS(Status))
            return CompleteRequest(Irp, Status, 0);
    }

    Lower = Extension->Lower;
    if (Minor == IRP_MN_REMOVE_DEVICE)
    {
        Extension->Removed = TRUE;
        InterlockedIncrement(&RemoveCount);
    }

    IoSkipCurrentIrpStackLocation(Irp);
    Status = IoCallDriver(Lower, Irp);

    if (Minor == IRP_MN_REMOVE_DEVICE)
    {
        IoDetachDevice(Lower);
        IoDeleteDevice(DeviceObject);
    }
    if (Minor == IRP_MN_START_DEVICE)
    {
        InterlockedIncrement(&StartCount);
        SignalTest(CLASS_REMOVE_STARTED);
    }
    return Status;
}

static NTSTATUS NTAPI FixtureInternalControl(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFIXTURE_EXTENSION Extension = DeviceObject->DeviceExtension;
    ULONG Length = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    ULONG Code = Stack->Parameters.DeviceIoControl.IoControlCode;

    if (Extension->Role == ControlRole)
        return CompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    if (Extension->Role == MonitorRole)
        return PassDown(Extension, Irp);
    if (Extension->Removed)
    {
        InterlockedIncrement(&RequestsAfterRemove);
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

    if (Extension->Role == MonitorRole)
        return PassDown(Extension, Irp);
    if (Extension->Role == PortRole)
    {
        if (Extension->Removed)
        {
            InterlockedIncrement(&RequestsAfterRemove);
            return CompleteRequest(Irp, STATUS_NO_SUCH_DEVICE, 0);
        }
        return PassDown(Extension, Irp);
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
        Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_CLASS_REMOVE_QUERY)
    {
        PCLASS_REMOVE_COUNTS Counts = Irp->AssociatedIrp.SystemBuffer;

        if (Stack->Parameters.DeviceIoControl.OutputBufferLength != sizeof(*Counts))
            return CompleteRequest(Irp, STATUS_INFO_LENGTH_MISMATCH, 0);
        if (!HeldDevice)
            return CompleteRequest(Irp, STATUS_NO_SUCH_DEVICE, 0);
        Counts->Starts = StartCount;
        Counts->Removals = RemoveCount;
        Counts->Connects = ConnectCount;
        Counts->Disconnects = DisconnectCount;
        Counts->RequestsAfterRemove = RequestsAfterRemove;
        Counts->Attached = HeldDevice->AttachedDevice != NULL;
        return CompleteRequest(Irp, STATUS_SUCCESS, sizeof(*Counts));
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

    if (Extension->Role == ControlRole || Extension->Removed)
    {
        if (Extension->Role == PortRole)
            InterlockedIncrement(&RequestsAfterRemove);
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
    USHORT Start = RegistryPath->Length / sizeof(WCHAR);
    ULONG Index;
    NTSTATUS Status;

    while (Start != 0 && RegistryPath->Buffer[Start - 1] != L'\\')
        Start--;
    Status = RtlStringCbCopyNW(ServiceName, sizeof(ServiceName), RegistryPath->Buffer + Start,
                               RegistryPath->Length - Start * sizeof(WCHAR));
    if (NT_SUCCESS(Status))
        Status = RtlStringCbPrintfW(DeviceName, sizeof(DeviceName), L"\\Device\\%s", ServiceName);
    if (NT_SUCCESS(Status))
        Status = RtlStringCbPrintfW(LinkName, sizeof(LinkName), L"\\DosDevices\\%s", ServiceName);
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
