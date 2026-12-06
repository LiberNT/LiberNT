/*
 * PROJECT:     LiberNT UDF file system driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Driver entry, dispatch table and the file system devices
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "udfsp.h"

UDFS_GLOBAL UdfsGlobal;

NTSTATUS
UdfsCompleteRequest(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status,
    _In_ ULONG_PTR Information)
{
    ASSERT(Status != STATUS_PENDING);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, NT_SUCCESS(Status) ? IO_CD_ROM_INCREMENT : IO_NO_INCREMENT);
    return Status;
}

BOOLEAN
UdfsIsFsDevice(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    return DeviceObject == UdfsGlobal.CdRomDeviceObject || DeviceObject == UdfsGlobal.DiskDeviceObject;
}

PUDFS_VCB
UdfsDeviceVcb(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PUDFS_VCB Vcb;

    if (DeviceObject == NULL || UdfsIsFsDevice(DeviceObject)) return NULL;
    if (DeviceObject->DriverObject != UdfsGlobal.DriverObject) return NULL;

    Vcb = DeviceObject->DeviceExtension;
    return (Vcb != NULL && Vcb->Signature == UDFS_VCB_SIGNATURE) ? Vcb : NULL;
}

NTSTATUS
NTAPI
UdfsDispatchUnsupported(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    return UdfsCompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
}

NTSTATUS
NTAPI
UdfsDispatchWrite(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PUDFS_VCB Vcb = UdfsDeviceVcb(DeviceObject);

    if (Vcb == NULL) return UdfsCompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    return UdfsCompleteRequest(Irp, Vcb->Dismounted ? STATUS_VOLUME_DISMOUNTED : STATUS_MEDIA_WRITE_PROTECTED, 0);
}

NTSTATUS
NTAPI
UdfsDispatchSetVolumeInformation(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PUDFS_VCB Vcb = UdfsDeviceVcb(DeviceObject);

    if (Vcb == NULL) return UdfsCompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    return UdfsCompleteRequest(Irp, Vcb->Dismounted ? STATUS_VOLUME_DISMOUNTED : STATUS_MEDIA_WRITE_PROTECTED, 0);
}

NTSTATUS
NTAPI
UdfsDispatchFlushBuffers(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PUDFS_VCB Vcb = UdfsDeviceVcb(DeviceObject);

    if (Vcb == NULL) return UdfsCompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    return UdfsCompleteRequest(Irp, Vcb->Dismounted ? STATUS_VOLUME_DISMOUNTED : STATUS_SUCCESS, 0);
}

NTSTATUS
NTAPI
UdfsDispatchShutdown(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    return UdfsCompleteRequest(Irp, STATUS_SUCCESS, 0);
}

NTSTATUS
NTAPI
UdfsDispatchDeviceControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PUDFS_VCB Vcb = UdfsDeviceVcb(DeviceObject);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PUDFS_FCB Fcb = Stack->FileObject ? Stack->FileObject->FsContext : NULL;

    if (Vcb == NULL || Fcb == NULL || !Fcb->Volume) return UdfsCompleteRequest(Irp, STATUS_INVALID_PARAMETER, 0);
    if (Vcb->Dismounted) return UdfsCompleteRequest(Irp, STATUS_VOLUME_DISMOUNTED, 0);

    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Vcb->TargetDeviceObject, Irp);
}

NTSTATUS
NTAPI
UdfsDispatchLockControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PUDFS_FCB Fcb = Stack->FileObject ? Stack->FileObject->FsContext : NULL;

    if (UdfsIsFsDevice(DeviceObject) || Fcb == NULL || Fcb->Directory || Fcb->Volume)
        return UdfsCompleteRequest(Irp, STATUS_INVALID_PARAMETER, 0);
    return FsRtlProcessFileLock(&Fcb->FileLock, Irp, NULL);
}

static
NTSTATUS
NTAPI
UdfsPnpDone(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    KeSetEvent(Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
NTSTATUS
UdfsForwardAndWait(
    _In_ PUDFS_VCB Vcb,
    _In_ PIRP Irp)
{
    KEVENT Event;
    NTSTATUS Status;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, UdfsPnpDone, &Event, TRUE, TRUE, TRUE);

    Status = IoCallDriver(Vcb->TargetDeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = Irp->IoStatus.Status;
    }
    return Status;
}

static
VOID
UdfsSetPnpLock(
    _In_ PUDFS_VCB Vcb,
    _In_ BOOLEAN Lock)
{
    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&Vcb->Resource, TRUE);
    if (Lock)
    {
        Vcb->Locked = TRUE;
        Vcb->Vpb->Flags |= VPB_LOCKED;
    }
    else if (Vcb->Locked && Vcb->LockFileObject == NULL)
    {
        Vcb->Locked = FALSE;
        Vcb->Vpb->Flags &= ~VPB_LOCKED;
    }
    ExReleaseResourceLite(&Vcb->Resource);
    KeLeaveCriticalRegion();
}

static
NTSTATUS
NTAPI
UdfsDispatchPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PUDFS_VCB Vcb = UdfsDeviceVcb(DeviceObject);
    NTSTATUS Status;
    BOOLEAN Busy;

    PAGED_CODE();

    if (Vcb == NULL) return UdfsCompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);

    switch (Stack->MinorFunction)
    {
        case IRP_MN_QUERY_REMOVE_DEVICE:
            KeEnterCriticalRegion();
            ExAcquireResourceSharedLite(&Vcb->Resource, TRUE);
            Busy = (Vcb->OpenHandles != 0 || Vcb->Locked);
            ExReleaseResourceLite(&Vcb->Resource);
            KeLeaveCriticalRegion();
            if (Busy) return UdfsCompleteRequest(Irp, STATUS_ACCESS_DENIED, 0);

            UdfsSetPnpLock(Vcb, TRUE);
            Status = UdfsForwardAndWait(Vcb, Irp);
            if (!NT_SUCCESS(Status)) UdfsSetPnpLock(Vcb, FALSE);
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;

        case IRP_MN_CANCEL_REMOVE_DEVICE:
            UdfsSetPnpLock(Vcb, FALSE);
            break;

        case IRP_MN_REMOVE_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            Status = UdfsForwardAndWait(Vcb, Irp);
            UdfsDismountVolume(Vcb);
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;

        default:
            break;
    }

    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Vcb->TargetDeviceObject, Irp);
}

static
NTSTATUS
UdfsCreateFsDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PCWSTR Name,
    _In_ DEVICE_TYPE Type,
    _Out_ PDEVICE_OBJECT *Device)
{
    UNICODE_STRING DeviceName;
    NTSTATUS Status;

    RtlInitUnicodeString(&DeviceName, Name);
    Status = IoCreateDevice(DriverObject, 0, &DeviceName, Type, 0, FALSE, Device);
    if (NT_SUCCESS(Status)) (*Device)->Flags &= ~DO_DEVICE_INITIALIZING;
    return Status;
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    NTSTATUS Status;
    ULONG Index;

    UNREFERENCED_PARAMETER(RegistryPath);

    RtlZeroMemory(&UdfsGlobal, sizeof(UdfsGlobal));
    UdfsGlobal.DriverObject = DriverObject;
    ExInitializeResourceLite(&UdfsGlobal.Resource);
    InitializeListHead(&UdfsGlobal.VcbList);
    UdfsInitializeFastIo(&UdfsGlobal.FastIoDispatch, &UdfsGlobal.CacheCallbacks);

    for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; Index++)
        DriverObject->MajorFunction[Index] = UdfsDispatchUnsupported;

    DriverObject->MajorFunction[IRP_MJ_CREATE] = UdfsDispatchCreate;
    DriverObject->MajorFunction[IRP_MJ_CLEANUP] = UdfsDispatchCleanup;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = UdfsDispatchClose;
    DriverObject->MajorFunction[IRP_MJ_READ] = UdfsDispatchRead;
    DriverObject->MajorFunction[IRP_MJ_WRITE] = UdfsDispatchWrite;
    DriverObject->MajorFunction[IRP_MJ_QUERY_INFORMATION] = UdfsDispatchQueryInformation;
    DriverObject->MajorFunction[IRP_MJ_SET_INFORMATION] = UdfsDispatchSetInformation;
    DriverObject->MajorFunction[IRP_MJ_QUERY_VOLUME_INFORMATION] = UdfsDispatchQueryVolumeInformation;
    DriverObject->MajorFunction[IRP_MJ_SET_VOLUME_INFORMATION] = UdfsDispatchSetVolumeInformation;
    DriverObject->MajorFunction[IRP_MJ_DIRECTORY_CONTROL] = UdfsDispatchDirectoryControl;
    DriverObject->MajorFunction[IRP_MJ_FILE_SYSTEM_CONTROL] = UdfsDispatchFileSystemControl;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = UdfsDispatchDeviceControl;
    DriverObject->MajorFunction[IRP_MJ_LOCK_CONTROL] = UdfsDispatchLockControl;
    DriverObject->MajorFunction[IRP_MJ_FLUSH_BUFFERS] = UdfsDispatchFlushBuffers;
    DriverObject->MajorFunction[IRP_MJ_SHUTDOWN] = UdfsDispatchShutdown;
    DriverObject->MajorFunction[IRP_MJ_PNP] = UdfsDispatchPnp;
    DriverObject->FastIoDispatch = &UdfsGlobal.FastIoDispatch;

    Status = UdfsCreateFsDevice(DriverObject, L"\\UdfsCdRom", FILE_DEVICE_CD_ROM_FILE_SYSTEM, &UdfsGlobal.CdRomDeviceObject);
    if (NT_SUCCESS(Status))
        Status = UdfsCreateFsDevice(DriverObject, L"\\UdfsDisk", FILE_DEVICE_DISK_FILE_SYSTEM, &UdfsGlobal.DiskDeviceObject);
    if (!NT_SUCCESS(Status))
    {
        if (UdfsGlobal.CdRomDeviceObject != NULL) IoDeleteDevice(UdfsGlobal.CdRomDeviceObject);
        ExDeleteResourceLite(&UdfsGlobal.Resource);
        return Status;
    }

    IoRegisterFileSystem(UdfsGlobal.CdRomDeviceObject);
    IoRegisterFileSystem(UdfsGlobal.DiskDeviceObject);
    return STATUS_SUCCESS;
}
