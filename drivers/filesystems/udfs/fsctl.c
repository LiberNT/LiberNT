/*
 * PROJECT:     LiberNT UDF file system driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     File system control: mount, verify and volume locking
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "udfsp.h"

static
NTSTATUS
UdfsLockVolume(
    _In_ PUDFS_VCB Vcb,
    _In_ PFILE_OBJECT FileObject)
{
    PUDFS_FCB Fcb = FileObject->FsContext;
    NTSTATUS Status = STATUS_SUCCESS;

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&Vcb->Resource, TRUE);

    if (Fcb == NULL || !Fcb->Volume)
        Status = STATUS_INVALID_PARAMETER;
    else if (Vcb->Locked || Vcb->OpenHandles > 1)
        Status = STATUS_ACCESS_DENIED;
    else
    {
        Vcb->Locked = TRUE;
        Vcb->LockFileObject = FileObject;
        Vcb->Vpb->Flags |= VPB_LOCKED;
    }

    ExReleaseResourceLite(&Vcb->Resource);
    KeLeaveCriticalRegion();
    return Status;
}

static
NTSTATUS
UdfsUnlockVolume(
    _In_ PUDFS_VCB Vcb,
    _In_ PFILE_OBJECT FileObject)
{
    NTSTATUS Status = STATUS_NOT_LOCKED;

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&Vcb->Resource, TRUE);
    if (Vcb->Locked && Vcb->LockFileObject == FileObject)
    {
        Vcb->Locked = FALSE;
        Vcb->LockFileObject = NULL;
        Vcb->Vpb->Flags &= ~VPB_LOCKED;
        Status = STATUS_SUCCESS;
    }
    ExReleaseResourceLite(&Vcb->Resource);
    KeLeaveCriticalRegion();
    return Status;
}

static
NTSTATUS
UdfsUserFsRequest(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = Stack->FileObject;
    PUDFS_FCB Fcb = FileObject ? FileObject->FsContext : NULL;
    PUDFS_VCB Vcb = UdfsDeviceVcb(DeviceObject);

    if (Vcb == NULL || Fcb == NULL) return STATUS_INVALID_DEVICE_REQUEST;
    Vcb = Fcb->Vcb;

    switch (Stack->Parameters.FileSystemControl.FsControlCode)
    {
        case FSCTL_LOCK_VOLUME:
            return UdfsLockVolume(Vcb, FileObject);
        case FSCTL_UNLOCK_VOLUME:
            return UdfsUnlockVolume(Vcb, FileObject);
        case FSCTL_DISMOUNT_VOLUME:
            return UdfsDismountVolume(Vcb);
        case FSCTL_IS_VOLUME_MOUNTED:
            return Vcb->Dismounted ? STATUS_VOLUME_DISMOUNTED : STATUS_SUCCESS;
        case FSCTL_IS_PATHNAME_VALID:
            return STATUS_SUCCESS;
        case FSCTL_MARK_VOLUME_DIRTY:
            return STATUS_MEDIA_WRITE_PROTECTED;
        default:
            return STATUS_INVALID_DEVICE_REQUEST;
    }
}

NTSTATUS
NTAPI
UdfsDispatchFileSystemControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    PAGED_CODE();

    switch (Stack->MinorFunction)
    {
        case IRP_MN_MOUNT_VOLUME:
            if (!UdfsIsFsDevice(DeviceObject))
                Status = STATUS_INVALID_DEVICE_REQUEST;
            else
                Status = UdfsMountVolume(DeviceObject, Stack->Parameters.MountVolume.DeviceObject, Stack->Parameters.MountVolume.Vpb);
            if (NT_SUCCESS(Status))
                ObDereferenceObject(Stack->Parameters.MountVolume.DeviceObject);
            break;

        case IRP_MN_VERIFY_VOLUME:
            Status = UdfsIsFsDevice(DeviceObject) ? STATUS_INVALID_DEVICE_REQUEST : UdfsVerifyVolume(Irp);
            break;

        case IRP_MN_USER_FS_REQUEST:
        case IRP_MN_KERNEL_CALL:
            Status = UdfsIsFsDevice(DeviceObject) ? STATUS_INVALID_DEVICE_REQUEST : UdfsUserFsRequest(DeviceObject, Irp);
            break;

        default:
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }

    return UdfsCompleteRequest(Irp, Status, 0);
}
