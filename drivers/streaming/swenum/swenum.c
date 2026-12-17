/*
 * PROJECT:     LiberNT Software Device Enumerator
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Driver of the bus whose devices are created when they are opened
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <windef.h>
#include <ks.h>
#include <swenum.h>

/* The bus belongs to ks.sys, which keeps its data behind the only pointer of the extension */
typedef struct _SWENUM_EXTENSION
{
    PVOID Bus;
} SWENUM_EXTENSION, *PSWENUM_EXTENSION;

static const GUID BusId = { STATIC_BUSID_SoftwareDeviceEnumerator };

DRIVER_INITIALIZE DriverEntry;
static DRIVER_ADD_DEVICE SwenumAddDevice;
static DRIVER_UNLOAD SwenumUnload;
static DRIVER_DISPATCH SwenumClose;
static DRIVER_DISPATCH SwenumDeviceControl;
static DRIVER_DISPATCH SwenumPnp;
static DRIVER_DISPATCH SwenumPower;
static DRIVER_DISPATCH SwenumSystemControl;

static
NTSTATUS
SwenumComplete(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    ASSERT(Status != STATUS_PENDING);
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

/* NULL for the devices on the bus, which have nothing below them */
static
PDEVICE_OBJECT
SwenumLowerDevice(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PDEVICE_OBJECT Lower;

    return NT_SUCCESS(KsGetBusEnumPnpDeviceObject(DeviceObject, &Lower)) ? Lower : NULL;
}

static
NTSTATUS
NTAPI
SwenumClose(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    PAGED_CODE();
    Irp->IoStatus.Information = 0;
    return SwenumComplete(Irp, STATUS_SUCCESS);
}

static
NTSTATUS
NTAPI
SwenumDeviceControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    NTSTATUS Status = STATUS_INVALID_DEVICE_REQUEST;

    UNREFERENCED_PARAMETER(DeviceObject);

    PAGED_CODE();
    Irp->IoStatus.Information = 0;
    switch (IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_SWENUM_INSTALL_INTERFACE:
            Status = KsInstallBusEnumInterface(Irp);
            break;
        case IOCTL_SWENUM_REMOVE_INTERFACE:
            Status = KsRemoveBusEnumInterface(Irp);
            break;
        case IOCTL_SWENUM_GET_BUS_ID:
            Status = KsGetBusEnumIdentifier(Irp);
            break;
    }
    return SwenumComplete(Irp, Status);
}

/* The request is finished or passed on by the time it returns; only the device object of the bus is left to delete */
static
NTSTATUS
NTAPI
SwenumPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    BOOLEAN Remove = IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_REMOVE_DEVICE;
    BOOLEAN Bus = SwenumLowerDevice(DeviceObject) != NULL;
    NTSTATUS Status;

    PAGED_CODE();
    Status = KsServiceBusEnumPnpRequest(DeviceObject, Irp);
    if (Bus && Remove)
        IoDeleteDevice(DeviceObject);
    return Status;
}

static
NTSTATUS
NTAPI
SwenumPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    PDEVICE_OBJECT Lower = SwenumLowerDevice(DeviceObject);
    NTSTATUS Status = Irp->IoStatus.Status;

    PoStartNextPowerIrp(Irp);
    if (Lower != NULL)
    {
        IoSkipCurrentIrpStackLocation(Irp);
        return PoCallDriver(Lower, Irp);
    }
    if (IoStack->MinorFunction == IRP_MN_SET_POWER && IoStack->Parameters.Power.Type == DevicePowerState)
        PoSetPowerState(DeviceObject, DevicePowerState, IoStack->Parameters.Power.State);
    if (IoStack->MinorFunction == IRP_MN_SET_POWER || IoStack->MinorFunction == IRP_MN_QUERY_POWER)
        Status = STATUS_SUCCESS;
    return SwenumComplete(Irp, Status);
}

static
NTSTATUS
NTAPI
SwenumSystemControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PDEVICE_OBJECT Lower = SwenumLowerDevice(DeviceObject);

    PAGED_CODE();
    if (Lower == NULL)
        return SwenumComplete(Irp, Irp->IoStatus.Status);
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Lower, Irp);
}

static
NTSTATUS
NTAPI
SwenumAddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    static WCHAR Identifier[] = L"SW", Devices[] = L"Devices";
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;

    PAGED_CODE();
    Status = IoCreateDevice(DriverObject, sizeof(SWENUM_EXTENSION), NULL, FILE_DEVICE_BUS_EXTENDER, FILE_DEVICE_SECURE_OPEN, FALSE, &DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = KsCreateBusEnumObject(Identifier, DeviceObject, PhysicalDeviceObject, NULL, &BusId, Devices);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(DeviceObject);
        return Status;
    }
    DeviceObject->Flags |= DO_POWER_PAGABLE;
    DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
SwenumUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    PAGED_CODE();
    ASSERT(DriverObject->DeviceObject == NULL);
    DBG_UNREFERENCED_PARAMETER(DriverObject);
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);

    DriverObject->MajorFunction[IRP_MJ_CREATE] = KsServiceBusEnumCreateRequest;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = SwenumClose;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = SwenumDeviceControl;
    DriverObject->MajorFunction[IRP_MJ_PNP] = SwenumPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = SwenumPower;
    DriverObject->MajorFunction[IRP_MJ_SYSTEM_CONTROL] = SwenumSystemControl;
    DriverObject->DriverExtension->AddDevice = SwenumAddDevice;
    DriverObject->DriverUnload = SwenumUnload;
    return STATUS_SUCCESS;
}
