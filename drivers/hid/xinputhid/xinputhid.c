/*
 * PROJECT:     LiberNT XInput HID filter
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Names a Bluetooth gamepad as one that XInput reads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <wchar.h>

#define XIH_TAG 'HniX'

static const WCHAR XihMark[] = L"&IG_00";

typedef struct _XIH_EXTENSION
{
    PDEVICE_OBJECT Lower;
    IO_REMOVE_LOCK RemoveLock;
} XIH_EXTENSION, *PXIH_EXTENSION;

DRIVER_INITIALIZE DriverEntry;
static DRIVER_ADD_DEVICE XihAddDevice;
static DRIVER_UNLOAD XihUnload;
_Dispatch_type_(IRP_MJ_PNP) static DRIVER_DISPATCH XihPnp;
_Dispatch_type_(IRP_MJ_POWER) static DRIVER_DISPATCH XihPower;
static DRIVER_DISPATCH XihPass;

/* HIDCLASS builds the names of its children from this identifier, and the mark tells programs to use XInput */
static
NTSTATUS
XihMarkDeviceId(
    _In_ PXIH_EXTENSION Extension,
    _Inout_ PIRP Irp)
{
    PWCHAR OldId, NewId;
    SIZE_T Length;
    NTSTATUS Status;

    PAGED_CODE();

    if (!IoForwardIrpSynchronously(Extension->Lower, Irp))
        return STATUS_UNSUCCESSFUL;
    Status = Irp->IoStatus.Status;
    OldId = (PWCHAR)Irp->IoStatus.Information;
    if (!NT_SUCCESS(Status) || !OldId || wcsstr(OldId, L"&IG_"))
        return Status;

    Length = wcslen(OldId) * sizeof(WCHAR);
    NewId = ExAllocatePoolWithTag(PagedPool, Length + sizeof(XihMark), XIH_TAG);
    if (!NewId)
    {
        ExFreePool(OldId);
        Irp->IoStatus.Information = 0;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlCopyMemory(NewId, OldId, Length);
    RtlCopyMemory((PUCHAR)NewId + Length, XihMark, sizeof(XihMark));
    ExFreePool(OldId);
    Irp->IoStatus.Information = (ULONG_PTR)NewId;
    return Status;
}

static
NTSTATUS
NTAPI
XihPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PXIH_EXTENSION Extension = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    UCHAR Minor = Stack->MinorFunction;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Extension->Lower);

    Status = IoAcquireRemoveLock(&Extension->RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    if (Minor == IRP_MN_QUERY_ID && Stack->Parameters.QueryId.IdType == BusQueryDeviceID)
    {
        Status = XihMarkDeviceId(Extension, Irp);
        Irp->IoStatus.Status = Status;
        IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    IoSkipCurrentIrpStackLocation(Irp);
    if (Minor != IRP_MN_REMOVE_DEVICE)
    {
        Status = IoCallDriver(Extension->Lower, Irp);
        IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
        return Status;
    }

    IoReleaseRemoveLockAndWait(&Extension->RemoveLock, Irp);
    Status = IoCallDriver(Extension->Lower, Irp);
    IoDetachDevice(Extension->Lower);
    IoDeleteDevice(DeviceObject);
    return Status;
}

static
NTSTATUS
NTAPI
XihPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PXIH_EXTENSION Extension = DeviceObject->DeviceExtension;
    NTSTATUS Status = IoAcquireRemoveLock(&Extension->RemoveLock, Irp);

    PoStartNextPowerIrp(Irp);
    if (!NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }
    IoSkipCurrentIrpStackLocation(Irp);
    Status = PoCallDriver(Extension->Lower, Irp);
    IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
    return Status;
}

static
NTSTATUS
NTAPI
XihPass(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PXIH_EXTENSION Extension = DeviceObject->DeviceExtension;
    NTSTATUS Status = IoAcquireRemoveLock(&Extension->RemoveLock, Irp);

    if (!NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }
    IoSkipCurrentIrpStackLocation(Irp);
    Status = IoCallDriver(Extension->Lower, Irp);
    IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
    return Status;
}

static
NTSTATUS
NTAPI
XihAddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    PXIH_EXTENSION Extension;
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;

    PAGED_CODE();

    Status = IoCreateDevice(DriverObject, sizeof(*Extension), NULL, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;

    Extension = DeviceObject->DeviceExtension;
    IoInitializeRemoveLock(&Extension->RemoveLock, XIH_TAG, 0, 0);
    Status = IoAttachDeviceToDeviceStackSafe(DeviceObject, PhysicalDeviceObject, &Extension->Lower);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(DeviceObject);
        return Status;
    }
    ASSERT(Extension->Lower);
    DeviceObject->DeviceType = Extension->Lower->DeviceType;
    DeviceObject->Flags |= Extension->Lower->Flags & (DO_BUFFERED_IO | DO_DIRECT_IO | DO_POWER_PAGABLE | DO_POWER_INRUSH);
    DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
XihUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
    ASSERT(!DriverObject->DeviceObject);
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    ULONG Major;

    UNREFERENCED_PARAMETER(RegistryPath);

    for (Major = 0; Major <= IRP_MJ_MAXIMUM_FUNCTION; ++Major)
        DriverObject->MajorFunction[Major] = XihPass;
    DriverObject->MajorFunction[IRP_MJ_PNP] = XihPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = XihPower;
    DriverObject->DriverExtension->AddDevice = XihAddDevice;
    DriverObject->DriverUnload = XihUnload;
    return STATUS_SUCCESS;
}
