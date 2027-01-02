/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stop a volume snapshot when pending NTFS blocks could not be written
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/ntfsinit.c"
#include <hostrt.h>

static DEVICE_OBJECT Disk, Control, Device;
static VolumeContextBlock Volume;
static ULONG Gate, Flushes, Forwards, Sent;
static BOOLEAN CanForward;
static NTSTATUS FlushStatus, LowerStatus;

VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock) { HOST_CHECK(Lock == &Volume.MetadataGate); Gate++; }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock) { HOST_CHECK(Lock == &Volume.MetadataGate); Gate--; }

NTSTATUS NtfsDiskFlushVolumeKm(PDEVICE_OBJECT Target)
{
    HOST_CHECK(Target == &Disk && KeAreApcsDisabled());
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    Flushes++;
    return FlushStatus;
}

BOOLEAN NTAPI IoForwardIrpSynchronously(PDEVICE_OBJECT Target, PIRP Irp)
{
    HOST_CHECK(Target == &Disk && Flushes == 1);
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    Forwards++;
    Irp->IoStatus.Status = LowerStatus;
    return CanForward;
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT Target, PIRP Irp)
{
    HOST_CHECK(Target == &Disk && Irp != NULL);
    Sent++;
    return STATUS_PENDING;
}

static NTSTATUS Send(PDEVICE_OBJECT Target, PFILE_OBJECT Object, ULONG Code)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Completed = HostCompletedIrps;
    NTSTATUS Status;

    Flushes = Forwards = Sent = 0;
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->FileObject = Object;
    Stack->Parameters.DeviceIoControl.IoControlCode = Code;
    Irp->IoStatus.Information = FlushStatus == STATUS_SUCCESS && !Volume.DeviceRemoved && Target == &Device && !Object ? 0 : 123;
    Status = NtfsFsdDeviceControl(Target, Irp);
    if (Status != STATUS_PENDING)
    {
        HOST_CHECK(HostCompletedIrps == Completed + 1);
        HOST_CHECK(Irp->IoStatus.Status == Status && Irp->IoStatus.Information == 0);
    }
    else
    {
        HOST_CHECK(HostCompletedIrps == Completed && Sent == 1);
    }
    HOST_CHECK(Gate == 0 && !ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource) && !KeAreApcsDisabled());
    IoFreeIrp(Irp);
    return Status;
}

static VOID Check(BOOLEAN Removed, NTSTATUS Flush, BOOLEAN Forward, NTSTATUS Lower, NTSTATUS Expected)
{
    Volume.DeviceRemoved = Removed;
    FlushStatus = Flush;
    CanForward = Forward;
    LowerStatus = Lower;
    HOST_CHECK(Send(&Device, NULL, IOCTL_VOLSNAP_FLUSH_AND_HOLD_WRITES) == Expected);
    HOST_CHECK(Flushes == !Removed && Forwards == (!Removed && NT_SUCCESS(Flush)) && Sent == 0);
}

int main(void)
{
    static FileContextBlock File;
    static FILE_OBJECT Object = { .FsContext = &File };

    ExInitializeResourceLite(&Volume.MetadataResource);
    NtfsDiskFileSystemDeviceObject = &Control;
    Device.DeviceExtension = &Volume;
    Volume.StorageDevice = &Disk;
    Check(FALSE, STATUS_IO_DEVICE_ERROR, TRUE, STATUS_SUCCESS, STATUS_IO_DEVICE_ERROR);
    Check(FALSE, STATUS_SUCCESS, TRUE, STATUS_SUCCESS, STATUS_SUCCESS);
    Check(FALSE, STATUS_SUCCESS, TRUE, STATUS_ACCESS_DENIED, STATUS_ACCESS_DENIED);
    Check(FALSE, STATUS_SUCCESS, FALSE, STATUS_SUCCESS, STATUS_UNSUCCESSFUL);
    Check(TRUE, STATUS_SUCCESS, TRUE, STATUS_SUCCESS, STATUS_VOLUME_DISMOUNTED);

    /* Every other request goes down unchanged, from a volume handle only */
    Volume.DeviceRemoved = FALSE;
    HOST_CHECK(Send(&Device, NULL, IOCTL_DISK_GET_LENGTH_INFO) == STATUS_PENDING && Flushes == 0 && Forwards == 0);
    HOST_CHECK(Send(&Device, &Object, IOCTL_DISK_GET_LENGTH_INFO) == STATUS_INVALID_PARAMETER);
    File.IsVolumeOpen = TRUE;
    HOST_CHECK(Send(&Device, &Object, IOCTL_DISK_GET_LENGTH_INFO) == STATUS_PENDING);
    HOST_CHECK(Send(&Control, NULL, IOCTL_VOLSNAP_FLUSH_AND_HOLD_WRITES) == STATUS_INVALID_DEVICE_REQUEST);
    return HOST_CHECK_DONE();
}
