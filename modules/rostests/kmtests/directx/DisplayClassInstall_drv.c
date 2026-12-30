/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Function driver of the display class install fixture
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntddk.h>

typedef struct _FIXTURE_EXTENSION
{
    PDEVICE_OBJECT LowerDevice;
} FIXTURE_EXTENSION, *PFIXTURE_EXTENSION;

static DRIVER_ADD_DEVICE FixtureAddDevice;
static DRIVER_UNLOAD FixtureUnload;
static DRIVER_DISPATCH FixturePnp;
static DRIVER_DISPATCH FixturePower;
static DRIVER_DISPATCH FixturePassDown;

static NTSTATUS NTAPI FixtureAddDevice(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT PhysicalDeviceObject)
{
    PFIXTURE_EXTENSION Extension;
    PDEVICE_OBJECT Device;
    NTSTATUS Status;

    Status = IoCreateDevice(DriverObject, sizeof(*Extension), NULL, FILE_DEVICE_VIDEO, FILE_DEVICE_SECURE_OPEN, FALSE,
                            &Device);
    if (!NT_SUCCESS(Status))
        return Status;

    Extension = Device->DeviceExtension;
    Extension->LowerDevice = IoAttachDeviceToDeviceStack(Device, PhysicalDeviceObject);
    if (!Extension->LowerDevice)
    {
        IoDeleteDevice(Device);
        return STATUS_NO_SUCH_DEVICE;
    }
    Device->Flags |= DO_POWER_PAGABLE;
    Device->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI FixturePnp(PDEVICE_OBJECT Device, PIRP Irp)
{
    PFIXTURE_EXTENSION Extension = Device->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PDEVICE_OBJECT Lower = Extension->LowerDevice;
    NTSTATUS Status;

    ASSERT(Lower != NULL);
    switch (Stack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            if (!IoForwardIrpSynchronously(Lower, Irp))
                Status = STATUS_UNSUCCESSFUL;
            else
                Status = Irp->IoStatus.Status;
            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;

        case IRP_MN_REMOVE_DEVICE:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoSkipCurrentIrpStackLocation(Irp);
            Status = IoCallDriver(Lower, Irp);
            IoDetachDevice(Lower);
            IoDeleteDevice(Device);
            return Status;

        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        default:
            break;
    }

    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Lower, Irp);
}

static NTSTATUS NTAPI FixturePower(PDEVICE_OBJECT Device, PIRP Irp)
{
    PFIXTURE_EXTENSION Extension = Device->DeviceExtension;

    ASSERT(Extension->LowerDevice != NULL);
    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(Extension->LowerDevice, Irp);
}

static NTSTATUS NTAPI FixturePassDown(PDEVICE_OBJECT Device, PIRP Irp)
{
    PFIXTURE_EXTENSION Extension = Device->DeviceExtension;

    ASSERT(Extension->LowerDevice != NULL);
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Extension->LowerDevice, Irp);
}

static VOID NTAPI FixtureUnload(PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);

    DriverObject->DriverExtension->AddDevice = FixtureAddDevice;
    DriverObject->DriverUnload = FixtureUnload;
    DriverObject->MajorFunction[IRP_MJ_PNP] = FixturePnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = FixturePower;
    DriverObject->MajorFunction[IRP_MJ_SYSTEM_CONTROL] = FixturePassDown;
    return STATUS_SUCCESS;
}
