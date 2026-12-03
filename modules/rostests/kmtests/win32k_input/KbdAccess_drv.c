/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Keyboard port fixture: key events from the test enter the hardware input path through kbdclass
 * COPYRIGHT:   Copyright 2026 Prashanth Kamath <prashanth_kamath_2001@hotmail.com>
 */

#include <ntddk.h>
#include <ntddkbd.h>
#include <kbdmou.h>
#include "KbdAccess.h"

#define FIXTURE_TAG 'AdbK'

typedef enum _FIXTURE_KIND
{
    FixtureFdo,
    FixtureControl
} FIXTURE_KIND;

typedef struct _FIXTURE_EXTENSION
{
    FIXTURE_KIND Kind;

    PDEVICE_OBJECT Lower;
    PDEVICE_OBJECT Control;
    KSPIN_LOCK Lock;
    CONNECT_DATA Connect;
    KEYBOARD_INDICATOR_PARAMETERS Indicators;
    KEYBOARD_TYPEMATIC_PARAMETERS Typematic;

    PDEVICE_OBJECT Fdo;
} FIXTURE_EXTENSION, *PFIXTURE_EXTENSION;

static UNICODE_STRING ServiceKey;
static WCHAR ServiceKeyBuffer[260];

static NTSTATUS
Complete(PIRP Irp, NTSTATUS Status, ULONG_PTR Information)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static ULONG
ReadServiceDword(PCWSTR Name, ULONG Default)
{
    RTL_QUERY_REGISTRY_TABLE Table[2];
    ULONG Value = Default;

    RtlZeroMemory(Table, sizeof(Table));
    Table[0].Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_TYPECHECK;
    Table[0].Name = (PWSTR)Name;
    Table[0].EntryContext = &Value;
    Table[0].DefaultType = (REG_DWORD << RTL_QUERY_REGISTRY_TYPECHECK_SHIFT) | REG_NONE;
    if (!NT_SUCCESS(RtlQueryRegistryValues(RTL_REGISTRY_ABSOLUTE, ServiceKey.Buffer, Table, NULL, NULL)))
        return Default;
    return Value;
}

static NTSTATUS
SendKeys(PFIXTURE_EXTENSION Fdo, const KBDACCESS_KEY *Keys, ULONG Count)
{
    PKEYBOARD_INPUT_DATA Data;
    ULONG i, Consumed = 0;
    KIRQL OldIrql;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Fdo->Kind == FixtureFdo);
    ASSERT(Count > 0 && Count <= KBDACCESS_MAX_KEYS);

    Data = ExAllocatePoolZero(NonPagedPool, Count * sizeof(*Data), FIXTURE_TAG);
    if (!Data)
        return STATUS_INSUFFICIENT_RESOURCES;
    for (i = 0; i < Count; i++)
    {
        Data[i].UnitId = 0;
        Data[i].MakeCode = Keys[i].MakeCode;
        Data[i].Flags = Keys[i].Flags & (KEY_BREAK | KEY_E0 | KEY_E1);
    }

    KeAcquireSpinLock(&Fdo->Lock, &OldIrql);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    if (Fdo->Connect.ClassService)
    {
        /* At DISPATCH_LEVEL, as a port driver's DPC hands input to kbdclass */
        (*(PSERVICE_CALLBACK_ROUTINE)Fdo->Connect.ClassService)(Fdo->Connect.ClassDeviceObject, Data, Data + Count,
                                                                &Consumed);
        if (Consumed != Count)
            Status = STATUS_DEVICE_BUSY;
    }
    else
    {
        Status = STATUS_DEVICE_NOT_CONNECTED;
    }
    KeReleaseSpinLock(&Fdo->Lock, OldIrql);

    ExFreePoolWithTag(Data, FIXTURE_TAG);
    return Status;
}

static NTSTATUS
ControlDeviceControl(PFIXTURE_EXTENSION Control, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFIXTURE_EXTENSION Fdo = Control->Fdo->DeviceExtension;
    ULONG InLength = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG OutLength = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    KIRQL OldIrql;
    ULONG Connected;

    switch (Stack->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_KBDACCESS_SEND:
            if (InLength == 0 || InLength % sizeof(KBDACCESS_KEY) != 0 ||
                InLength / sizeof(KBDACCESS_KEY) > KBDACCESS_MAX_KEYS)
            {
                return Complete(Irp, STATUS_INVALID_PARAMETER, 0);
            }
            return Complete(Irp, SendKeys(Fdo, Irp->AssociatedIrp.SystemBuffer, InLength / sizeof(KBDACCESS_KEY)), 0);

        case IOCTL_KBDACCESS_CONNECTED:
            if (OutLength < sizeof(ULONG))
                return Complete(Irp, STATUS_BUFFER_TOO_SMALL, 0);
            KeAcquireSpinLock(&Fdo->Lock, &OldIrql);
            Connected = Fdo->Connect.ClassService != NULL;
            KeReleaseSpinLock(&Fdo->Lock, OldIrql);
            *(PULONG)Irp->AssociatedIrp.SystemBuffer = Connected;
            return Complete(Irp, STATUS_SUCCESS, sizeof(ULONG));
    }
    return Complete(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
}

static NTSTATUS
FdoInternalDeviceControl(PFIXTURE_EXTENSION Fdo, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG InLength = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG OutLength = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    PVOID Buffer = Irp->AssociatedIrp.SystemBuffer;
    PKEYBOARD_ATTRIBUTES Attributes;
    KIRQL OldIrql;
    NTSTATUS Status;

    switch (Stack->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_INTERNAL_KEYBOARD_CONNECT:
            if (InLength < sizeof(CONNECT_DATA) || !Stack->Parameters.DeviceIoControl.Type3InputBuffer)
                return Complete(Irp, STATUS_INVALID_PARAMETER, 0);
            KeAcquireSpinLock(&Fdo->Lock, &OldIrql);
            if (Fdo->Connect.ClassService)
            {
                Status = STATUS_SHARING_VIOLATION;
            }
            else
            {
                Fdo->Connect = *(PCONNECT_DATA)Stack->Parameters.DeviceIoControl.Type3InputBuffer;
                Status = STATUS_SUCCESS;
            }
            KeReleaseSpinLock(&Fdo->Lock, OldIrql);
            return Complete(Irp, Status, 0);

        case IOCTL_INTERNAL_KEYBOARD_DISCONNECT:
            KeAcquireSpinLock(&Fdo->Lock, &OldIrql);
            RtlZeroMemory(&Fdo->Connect, sizeof(Fdo->Connect));
            KeReleaseSpinLock(&Fdo->Lock, OldIrql);
            return Complete(Irp, STATUS_SUCCESS, 0);

        case IOCTL_KEYBOARD_QUERY_ATTRIBUTES:
            if (OutLength < sizeof(KEYBOARD_ATTRIBUTES))
                return Complete(Irp, STATUS_BUFFER_TOO_SMALL, 0);
            Attributes = Buffer;
            RtlZeroMemory(Attributes, sizeof(*Attributes));
            Attributes->KeyboardIdentifier.Type = 4;
            Attributes->KeyboardIdentifier.Subtype = 0;
            Attributes->KeyboardMode = 1;
            Attributes->NumberOfFunctionKeys = 12;
            Attributes->NumberOfIndicators = 3;
            Attributes->NumberOfKeysTotal = 101;
            Attributes->InputDataQueueLength = KBDACCESS_MAX_KEYS;
            Attributes->KeyRepeatMinimum.Rate = 2;
            Attributes->KeyRepeatMinimum.Delay = 250;
            Attributes->KeyRepeatMaximum.Rate = 30;
            Attributes->KeyRepeatMaximum.Delay = 1000;
            return Complete(Irp, STATUS_SUCCESS, sizeof(KEYBOARD_ATTRIBUTES));

        case IOCTL_KEYBOARD_QUERY_INDICATORS:
            if (OutLength < sizeof(KEYBOARD_INDICATOR_PARAMETERS))
                return Complete(Irp, STATUS_BUFFER_TOO_SMALL, 0);
            *(PKEYBOARD_INDICATOR_PARAMETERS)Buffer = Fdo->Indicators;
            return Complete(Irp, STATUS_SUCCESS, sizeof(KEYBOARD_INDICATOR_PARAMETERS));

        case IOCTL_KEYBOARD_SET_INDICATORS:
            if (InLength < sizeof(KEYBOARD_INDICATOR_PARAMETERS))
                return Complete(Irp, STATUS_INVALID_PARAMETER, 0);
            Fdo->Indicators = *(PKEYBOARD_INDICATOR_PARAMETERS)Buffer;
            return Complete(Irp, STATUS_SUCCESS, 0);

        case IOCTL_KEYBOARD_QUERY_TYPEMATIC:
            if (OutLength < sizeof(KEYBOARD_TYPEMATIC_PARAMETERS))
                return Complete(Irp, STATUS_BUFFER_TOO_SMALL, 0);
            *(PKEYBOARD_TYPEMATIC_PARAMETERS)Buffer = Fdo->Typematic;
            return Complete(Irp, STATUS_SUCCESS, sizeof(KEYBOARD_TYPEMATIC_PARAMETERS));

        case IOCTL_KEYBOARD_SET_TYPEMATIC:
            if (InLength < sizeof(KEYBOARD_TYPEMATIC_PARAMETERS))
                return Complete(Irp, STATUS_INVALID_PARAMETER, 0);
            Fdo->Typematic = *(PKEYBOARD_TYPEMATIC_PARAMETERS)Buffer;
            return Complete(Irp, STATUS_SUCCESS, 0);
    }

    return Complete(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
}

static NTSTATUS
CreateControlDevice(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT Fdo)
{
    UNICODE_STRING DeviceName = RTL_CONSTANT_STRING(KBDACCESS_DEVICE_NAME);
    UNICODE_STRING LinkName = RTL_CONSTANT_STRING(KBDACCESS_LINK_NAME);
    PFIXTURE_EXTENSION FdoExtension = Fdo->DeviceExtension;
    PFIXTURE_EXTENSION Extension;
    PDEVICE_OBJECT Control;
    NTSTATUS Status;

    Status = IoCreateDevice(DriverObject, sizeof(FIXTURE_EXTENSION), &DeviceName, FILE_DEVICE_UNKNOWN,
                            FILE_DEVICE_SECURE_OPEN, FALSE, &Control);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = IoCreateSymbolicLink(&LinkName, &DeviceName);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(Control);
        return Status;
    }
    Extension = Control->DeviceExtension;
    RtlZeroMemory(Extension, sizeof(*Extension));
    Extension->Kind = FixtureControl;
    Extension->Fdo = Fdo;
    Control->Flags |= DO_BUFFERED_IO;
    Control->Flags &= ~DO_DEVICE_INITIALIZING;
    FdoExtension->Control = Control;
    return STATUS_SUCCESS;
}

/* The test closes its handle before removing the devnode, so there is no remove lock */
static VOID
DeleteControlDevice(PFIXTURE_EXTENSION Fdo)
{
    UNICODE_STRING LinkName = RTL_CONSTANT_STRING(KBDACCESS_LINK_NAME);

    if (!Fdo->Control)
        return;
    IoDeleteSymbolicLink(&LinkName);
    IoDeleteDevice(Fdo->Control);
    Fdo->Control = NULL;
}

static NTSTATUS
FdoPnp(PDEVICE_OBJECT DeviceObject, PFIXTURE_EXTENSION Fdo, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PDEVICE_OBJECT Lower = Fdo->Lower;
    KIRQL OldIrql;
    NTSTATUS Status;

    switch (Stack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            Status = IoForwardIrpSynchronously(Lower, Irp) ? Irp->IoStatus.Status : STATUS_UNSUCCESSFUL;
            return Complete(Irp, Status, 0);

        case IRP_MN_REMOVE_DEVICE:
            KeAcquireSpinLock(&Fdo->Lock, &OldIrql);
            RtlZeroMemory(&Fdo->Connect, sizeof(Fdo->Connect));
            KeReleaseSpinLock(&Fdo->Lock, OldIrql);
            DeleteControlDevice(Fdo);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoSkipCurrentIrpStackLocation(Irp);
            Status = IoCallDriver(Lower, Irp);
            IoDetachDevice(Lower);
            IoDeleteDevice(DeviceObject);
            return Status;

        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_STOP_DEVICE:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;
    }
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Lower, Irp);
}

static NTSTATUS NTAPI
FixtureCreateClose(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    return Complete(Irp, STATUS_SUCCESS, 0);
}

static NTSTATUS NTAPI
FixtureDeviceControl(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFIXTURE_EXTENSION Extension = DeviceObject->DeviceExtension;

    if (Extension->Kind == FixtureControl)
        return ControlDeviceControl(Extension, Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Extension->Lower, Irp);
}

static NTSTATUS NTAPI
FixtureInternalDeviceControl(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFIXTURE_EXTENSION Extension = DeviceObject->DeviceExtension;

    if (Extension->Kind != FixtureFdo)
        return Complete(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    return FdoInternalDeviceControl(Extension, Irp);
}

static NTSTATUS NTAPI
FixturePnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFIXTURE_EXTENSION Extension = DeviceObject->DeviceExtension;

    if (Extension->Kind != FixtureFdo)
        return Complete(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    return FdoPnp(DeviceObject, Extension, Irp);
}

static NTSTATUS NTAPI
FixturePower(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFIXTURE_EXTENSION Extension = DeviceObject->DeviceExtension;

    if (Extension->Kind != FixtureFdo)
        return Complete(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(Extension->Lower, Irp);
}

static NTSTATUS NTAPI
FixtureAddDevice(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT Pdo)
{
    PFIXTURE_EXTENSION Extension;
    PDEVICE_OBJECT Fdo;
    NTSTATUS Status;

    Status = IoCreateDevice(DriverObject, sizeof(FIXTURE_EXTENSION), NULL, FILE_DEVICE_KEYBOARD, 0, FALSE, &Fdo);
    if (!NT_SUCCESS(Status))
        return Status;
    Extension = Fdo->DeviceExtension;
    RtlZeroMemory(Extension, sizeof(*Extension));
    Extension->Kind = FixtureFdo;
    KeInitializeSpinLock(&Extension->Lock);
    Extension->Indicators.LedFlags = (USHORT)(ReadServiceDword(KBDACCESS_INITIAL_LEDS, 0) &
                                              (KEYBOARD_CAPS_LOCK_ON | KEYBOARD_NUM_LOCK_ON | KEYBOARD_SCROLL_LOCK_ON));

    Status = CreateControlDevice(DriverObject, Fdo);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(Fdo);
        return Status;
    }

    Extension->Lower = IoAttachDeviceToDeviceStack(Fdo, Pdo);
    if (!Extension->Lower)
    {
        DeleteControlDevice(Extension);
        IoDeleteDevice(Fdo);
        return STATUS_NO_SUCH_DEVICE;
    }
    Fdo->Flags |= DO_BUFFERED_IO | DO_POWER_PAGABLE;
    Fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static VOID NTAPI
FixtureUnload(PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}

NTSTATUS NTAPI
DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    if (RegistryPath->Length >= sizeof(ServiceKeyBuffer))
        return STATUS_NAME_TOO_LONG;
    RtlCopyMemory(ServiceKeyBuffer, RegistryPath->Buffer, RegistryPath->Length);
    ServiceKeyBuffer[RegistryPath->Length / sizeof(WCHAR)] = UNICODE_NULL;
    RtlInitUnicodeString(&ServiceKey, ServiceKeyBuffer);

    DriverObject->DriverUnload = FixtureUnload;
    DriverObject->DriverExtension->AddDevice = FixtureAddDevice;
    DriverObject->MajorFunction[IRP_MJ_CREATE] = FixtureCreateClose;
    DriverObject->MajorFunction[IRP_MJ_CLEANUP] = FixtureCreateClose;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = FixtureCreateClose;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = FixtureDeviceControl;
    DriverObject->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = FixtureInternalDeviceControl;
    DriverObject->MajorFunction[IRP_MJ_PNP] = FixturePnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = FixturePower;
    return STATUS_SUCCESS;
}
