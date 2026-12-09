/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lower filter of the display-only test adapter that reports the first device state query
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntddk.h>

DRIVER_INITIALIZE DriverEntry;

typedef struct _FILTER_EXTENSION
{
    PDEVICE_OBJECT LowerDevice;
    PKEVENT Queried;
    HANDLE QueriedHandle;
    volatile LONG QuerySeen;
} FILTER_EXTENSION, *PFILTER_EXTENSION;

static NTSTATUS NTAPI FilterPassThrough(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFILTER_EXTENSION Extension = DeviceObject->DeviceExtension;

    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Extension->LowerDevice, Irp);
}

static NTSTATUS NTAPI FilterPower(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFILTER_EXTENSION Extension = DeviceObject->DeviceExtension;

    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(Extension->LowerDevice, Irp);
}

static NTSTATUS NTAPI FilterPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFILTER_EXTENSION Extension = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PDEVICE_OBJECT Lower = Extension->LowerDevice;
    NTSTATUS Status;

    /* The device state is queried only once the start request has completed */
    if (Stack->MinorFunction == IRP_MN_QUERY_PNP_DEVICE_STATE &&
        InterlockedExchange(&Extension->QuerySeen, 1) == 0 && Extension->Queried)
    {
        KeSetEvent(Extension->Queried, IO_NO_INCREMENT, FALSE);
    }

    if (Stack->MinorFunction != IRP_MN_REMOVE_DEVICE)
    {
        IoSkipCurrentIrpStackLocation(Irp);
        return IoCallDriver(Lower, Irp);
    }

    IoSkipCurrentIrpStackLocation(Irp);
    Status = IoCallDriver(Lower, Irp);
    IoDetachDevice(Lower);
    if (Extension->QueriedHandle)
        ZwClose(Extension->QueriedHandle);
    IoDeleteDevice(DeviceObject);
    return Status;
}

static NTSTATUS NTAPI FilterAddDevice(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT Pdo)
{
    UNICODE_STRING EventName = RTL_CONSTANT_STRING(L"\\BaseNamedObjects\\KmtestDxgkStartQueried");
    PFILTER_EXTENSION Extension;
    PDEVICE_OBJECT Filter;
    NTSTATUS Status;

    Status = IoCreateDevice(DriverObject, sizeof(FILTER_EXTENSION), NULL, FILE_DEVICE_UNKNOWN,
                            FILE_DEVICE_SECURE_OPEN, FALSE, &Filter);
    if (!NT_SUCCESS(Status))
        return Status;

    Extension = Filter->DeviceExtension;
    RtlZeroMemory(Extension, sizeof(*Extension));
    Extension->Queried = IoCreateNotificationEvent(&EventName, &Extension->QueriedHandle);
    if (!Extension->Queried)
    {
        IoDeleteDevice(Filter);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Extension->LowerDevice = IoAttachDeviceToDeviceStack(Filter, Pdo);
    if (!Extension->LowerDevice)
    {
        ZwClose(Extension->QueriedHandle);
        IoDeleteDevice(Filter);
        return STATUS_NO_SUCH_DEVICE;
    }

    Filter->Flags |= Extension->LowerDevice->Flags & (DO_BUFFERED_IO | DO_DIRECT_IO | DO_POWER_PAGABLE);
    Filter->DeviceType = Extension->LowerDevice->DeviceType;
    Filter->Characteristics = Extension->LowerDevice->Characteristics;
    Filter->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static VOID NTAPI FilterUnload(PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    ULONG Index;

    UNREFERENCED_PARAMETER(RegistryPath);

    for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; Index++)
        DriverObject->MajorFunction[Index] = FilterPassThrough;
    DriverObject->MajorFunction[IRP_MJ_PNP] = FilterPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = FilterPower;
    DriverObject->DriverExtension->AddDevice = FilterAddDevice;
    DriverObject->DriverUnload = FilterUnload;
    return STATUS_SUCCESS;
}
