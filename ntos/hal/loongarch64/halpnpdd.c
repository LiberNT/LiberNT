/*
 * PROJECT:     LiberNT LoongArch64 HAL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Report the ACPI system device so the ACPI driver enumerates the platform
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <ndk/iofuncs.h>
#include "halp.h"

#define LA_HAL_FDO 0x46414C4CUL
#define LA_HAL_PDO 0x50414C4CUL
#define LA_HAL_TAG 'pHaL'

typedef struct _LA_HAL_EXTENSION
{
    ULONG Type;
    PDEVICE_OBJECT LowerDevice;
    PDEVICE_OBJECT Child;
} LA_HAL_EXTENSION, *PLA_HAL_EXTENSION;

static const WCHAR HalpLaAcpiDeviceId[] = L"ACPI_HAL\\PNP0C08";
static const WCHAR HalpLaAcpiHardwareIds[] = L"ACPI_HAL\\PNP0C08\0*PNP0C08\0";
static const WCHAR HalpLaAcpiInstanceId[] = L"0";

static
PWCHAR
HalpLaCopyIds(_In_reads_bytes_(Size) const WCHAR *Source, _In_ SIZE_T Size)
{
    PWCHAR Copy = ExAllocatePoolWithTag(PagedPool, Size, LA_HAL_TAG);

    if (Copy)
        RtlCopyMemory(Copy, Source, Size);
    return Copy;
}

static
PDEVICE_RELATIONS
HalpLaSingleRelation(_In_ PDEVICE_OBJECT Device)
{
    PDEVICE_RELATIONS Relations = ExAllocatePoolWithTag(PagedPool, sizeof(*Relations), LA_HAL_TAG);

    if (!Relations)
        return NULL;
    Relations->Count = 1;
    Relations->Objects[0] = Device;
    ObReferenceObject(Device);
    return Relations;
}

static
NTSTATUS
HalpLaPdoPnp(_In_ PDEVICE_OBJECT DeviceObject, _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = Irp->IoStatus.Status;
    PDEVICE_CAPABILITIES Capabilities;
    PDEVICE_RELATIONS Relations;
    PWCHAR Ids;
    ULONG Index;

    switch (Stack->MinorFunction)
    {
        case IRP_MN_QUERY_ID:
            switch (Stack->Parameters.QueryId.IdType)
            {
                case BusQueryDeviceID:
                    Ids = HalpLaCopyIds(HalpLaAcpiDeviceId, sizeof(HalpLaAcpiDeviceId));
                    break;
                case BusQueryHardwareIDs:
                    Ids = HalpLaCopyIds(HalpLaAcpiHardwareIds, sizeof(HalpLaAcpiHardwareIds));
                    break;
                case BusQueryInstanceID:
                    Ids = HalpLaCopyIds(HalpLaAcpiInstanceId, sizeof(HalpLaAcpiInstanceId));
                    break;
                default:
                    Ids = NULL;
                    goto Done;
            }
            Status = Ids ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
            Irp->IoStatus.Information = (ULONG_PTR)Ids;
            break;

        case IRP_MN_QUERY_CAPABILITIES:
            Capabilities = Stack->Parameters.DeviceCapabilities.Capabilities;
            if (Capabilities->Version != 1 || Capabilities->Size < sizeof(*Capabilities))
            {
                Status = STATUS_UNSUCCESSFUL;
                break;
            }
            Capabilities->UniqueID = TRUE;
            Capabilities->SilentInstall = TRUE;
            Capabilities->Address = MAXULONG;
            Capabilities->UINumber = MAXULONG;
            Capabilities->DeviceState[PowerSystemWorking] = PowerDeviceD0;
            for (Index = PowerSystemSleeping1; Index < PowerSystemMaximum; ++Index)
                Capabilities->DeviceState[Index] = PowerDeviceD3;
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_DEVICE_RELATIONS:
            if (Stack->Parameters.QueryDeviceRelations.Type != TargetDeviceRelation)
                break;
            Relations = HalpLaSingleRelation(DeviceObject);
            Status = Relations ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
            Irp->IoStatus.Information = (ULONG_PTR)Relations;
            break;

        case IRP_MN_QUERY_RESOURCES:
        case IRP_MN_QUERY_RESOURCE_REQUIREMENTS:
            if (Status == STATUS_NOT_SUPPORTED)
            {
                Irp->IoStatus.Information = 0;
                Status = STATUS_SUCCESS;
            }
            break;

        case IRP_MN_START_DEVICE:
        case IRP_MN_STOP_DEVICE:
        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            Status = STATUS_SUCCESS;
            break;

        default:
            break;
    }

Done:
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
HalpLaFdoPnp(_In_ PLA_HAL_EXTENSION Extension, _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PDEVICE_RELATIONS Relations;

    if (Stack->MinorFunction == IRP_MN_QUERY_DEVICE_RELATIONS &&
        Stack->Parameters.QueryDeviceRelations.Type == BusRelations)
    {
        if (Irp->IoStatus.Information)
        {
            Irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return STATUS_INVALID_DEVICE_REQUEST;
        }
        Relations = HalpLaSingleRelation(Extension->Child);
        if (!Relations)
        {
            Irp->IoStatus.Status = STATUS_INSUFFICIENT_RESOURCES;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        Irp->IoStatus.Information = (ULONG_PTR)Relations;
        Irp->IoStatus.Status = STATUS_SUCCESS;
    }
    else if (Stack->MinorFunction == IRP_MN_START_DEVICE ||
             Stack->MinorFunction == IRP_MN_QUERY_STOP_DEVICE ||
             Stack->MinorFunction == IRP_MN_CANCEL_STOP_DEVICE ||
             Stack->MinorFunction == IRP_MN_QUERY_REMOVE_DEVICE ||
             Stack->MinorFunction == IRP_MN_CANCEL_REMOVE_DEVICE)
    {
        Irp->IoStatus.Status = STATUS_SUCCESS;
    }
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Extension->LowerDevice, Irp);
}

static
NTSTATUS
NTAPI
HalpLaDispatchPnp(_In_ PDEVICE_OBJECT DeviceObject, _Inout_ PIRP Irp)
{
    PLA_HAL_EXTENSION Extension = DeviceObject->DeviceExtension;

    if (Extension->Type == LA_HAL_FDO)
        return HalpLaFdoPnp(Extension, Irp);
    return HalpLaPdoPnp(DeviceObject, Irp);
}

static
NTSTATUS
NTAPI
HalpLaDispatchPower(_In_ PDEVICE_OBJECT DeviceObject, _Inout_ PIRP Irp)
{
    PLA_HAL_EXTENSION Extension = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = Irp->IoStatus.Status;

    PoStartNextPowerIrp(Irp);
    if (Extension->Type == LA_HAL_FDO)
    {
        IoSkipCurrentIrpStackLocation(Irp);
        return PoCallDriver(Extension->LowerDevice, Irp);
    }
    if (Stack->MinorFunction == IRP_MN_SET_POWER || Stack->MinorFunction == IRP_MN_QUERY_POWER)
        Status = STATUS_SUCCESS;
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
NTAPI
HalpLaDispatchOther(_In_ PDEVICE_OBJECT DeviceObject, _Inout_ PIRP Irp)
{
    PLA_HAL_EXTENSION Extension = DeviceObject->DeviceExtension;
    NTSTATUS Status = Irp->IoStatus.Status;

    if (Extension->Type == LA_HAL_FDO)
    {
        IoSkipCurrentIrpStackLocation(Irp);
        return IoCallDriver(Extension->LowerDevice, Irp);
    }
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
NTAPI
HalpLaAddDevice(_In_ PDRIVER_OBJECT DriverObject, _In_ PDEVICE_OBJECT TargetDevice)
{
    PDEVICE_OBJECT Fdo, Pdo, Lower;
    PLA_HAL_EXTENSION FdoExtension, PdoExtension;
    NTSTATUS Status;

    Status = IoCreateDevice(DriverObject, sizeof(LA_HAL_EXTENSION), NULL,
                            FILE_DEVICE_BUS_EXTENDER, 0, FALSE, &Fdo);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = IoCreateDevice(DriverObject, sizeof(LA_HAL_EXTENSION), NULL,
                            FILE_DEVICE_BUS_EXTENDER, FILE_AUTOGENERATED_DEVICE_NAME, FALSE, &Pdo);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(Fdo);
        return Status;
    }
    Lower = IoAttachDeviceToDeviceStack(Fdo, TargetDevice);
    if (!Lower)
    {
        IoDeleteDevice(Pdo);
        IoDeleteDevice(Fdo);
        return STATUS_NO_SUCH_DEVICE;
    }

    FdoExtension = Fdo->DeviceExtension;
    FdoExtension->Type = LA_HAL_FDO;
    FdoExtension->LowerDevice = Lower;
    FdoExtension->Child = Pdo;
    PdoExtension = Pdo->DeviceExtension;
    PdoExtension->Type = LA_HAL_PDO;
    PdoExtension->LowerDevice = NULL;
    PdoExtension->Child = NULL;
    Pdo->Flags |= DO_BUS_ENUMERATED_DEVICE;
    Pdo->Flags &= ~DO_DEVICE_INITIALIZING;
    Fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
HalpLaDriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    PDEVICE_OBJECT TargetDevice = NULL;
    NTSTATUS Status;
    ULONG Index;

    UNREFERENCED_PARAMETER(RegistryPath);
    for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; ++Index)
        DriverObject->MajorFunction[Index] = HalpLaDispatchOther;
    DriverObject->MajorFunction[IRP_MJ_PNP] = HalpLaDispatchPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = HalpLaDispatchPower;
    DriverObject->DriverExtension->AddDevice = HalpLaAddDevice;

    Status = IoReportDetectedDevice(DriverObject, InterfaceTypeUndefined, MAXULONG, MAXULONG,
                                    NULL, NULL, FALSE, &TargetDevice);
    if (!NT_SUCCESS(Status))
        return Status;
    TargetDevice->Flags &= ~DO_DEVICE_INITIALIZING;
    return HalpLaAddDevice(DriverObject, TargetDevice);
}

NTSTATUS
NTAPI
HaliInitPnpDriver(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\ACPI_HAL");

    return IoCreateDriver(&Name, HalpLaDriverEntry);
}
