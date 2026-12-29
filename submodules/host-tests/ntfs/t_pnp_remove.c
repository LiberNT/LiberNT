/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise NTFS volume lock ownership through removal requests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/pnp.c"
#include <hostrt.h>

PDEVICE_OBJECT NtfsDiskFileSystemDeviceObject;
static DEVICE_OBJECT Device, Storage;
static VolumeContextBlock Volume;
static FILE_OBJECT Stream, Owner;
static VPB Vpb;
static NTSTATUS FlushStatus, MediaStatus, LowerStatus;
static ULONG Flushes, MediaFlushes, Forwards, Dismounts;
static BOOLEAN SpinHeld;

VOID NTAPI IoAcquireVpbSpinLock(PKIRQL Irql)
{
    HOST_CHECK(!SpinHeld);
    SpinHeld = TRUE;
    *Irql = KeGetCurrentIrql();
}

VOID NTAPI IoReleaseVpbSpinLock(KIRQL Irql)
{
    HOST_CHECK(SpinHeld);
    SpinHeld = FALSE;
}

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock) { }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock) { }

VOID NtfsUsnDismountVolume(PVolumeContextBlock VolCB)
{
    HOST_CHECK(VolCB->Dismounted);
    Dismounts++;
}

NTSTATUS NtfsFlushVolume(PVolumeContextBlock VolCB, BOOLEAN Purge)
{
    HOST_CHECK(Purge);
    HOST_CHECK(!SpinHeld && !VolCB->VolumeStateMutex.Owner);
    HOST_CHECK(VolCB->VolumeLockOwner == &Stream && (Vpb.Flags & VPB_LOCKED));
    Flushes++;
    return FlushStatus;
}

NTSTATUS NtfsDiskFlushMediaKm(PDEVICE_OBJECT DeviceObject)
{
    HOST_CHECK(DeviceObject == &Storage);
    HOST_CHECK(!SpinHeld && !Volume.VolumeStateMutex.Owner);
    HOST_CHECK(Volume.VolumeLockOwner == &Stream && (Vpb.Flags & VPB_LOCKED));
    MediaFlushes++;
    HOST_CHECK(MediaFlushes < Flushes);
    return MediaStatus;
}

BOOLEAN NTAPI IoForwardIrpSynchronously(PDEVICE_OBJECT Target, PIRP Irp)
{
    HOST_CHECK(Target == &Storage);
    HOST_CHECK(!SpinHeld && !Volume.VolumeStateMutex.Owner);
    Forwards++;
    if (Irp->CurrentLocation == 1)
        return FALSE;
    HOST_CHECK(Irp->IoStatus.Status == STATUS_SUCCESS);
    Irp->IoStatus.Status = LowerStatus;
    return TRUE;
}

static VOID Send(UCHAR Minor, CCHAR Locations, NTSTATUS Initial, NTSTATUS Expected, PFILE_OBJECT ExpectedOwner)
{
    PIRP Irp = HostAllocateIrp(Locations);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Completed = HostCompletedIrps;
    NTSTATUS Status;

    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = Minor;
    Irp->IoStatus.Status = Initial;
    Status = NtfsFsdPnp(&Device, Irp);
    HOST_CHECK(Status == Expected);
    HOST_CHECK(Irp->IoStatus.Status == Status);
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    HOST_CHECK(Volume.VolumeLockOwner == ExpectedOwner);
    HOST_CHECK(!!(Vpb.Flags & VPB_LOCKED) == !!ExpectedOwner);
    HOST_CHECK(!SpinHeld && !Volume.VolumeStateMutex.Owner);
    IoFreeIrp(Irp);
}

static int CheckRemoval(void)
{
    FlushStatus = STATUS_DISK_FULL;
    HOST_CHECK(NtfsLockVolumeForPnp(&Device, &Volume) == STATUS_DISK_FULL);
    HOST_CHECK(!Volume.VolumeLockOwner && Vpb.Flags == VPB_MOUNTED && !MediaFlushes);
    FlushStatus = STATUS_SUCCESS;
    MediaStatus = STATUS_IO_DEVICE_ERROR;
    HOST_CHECK(NtfsLockVolumeForPnp(&Device, &Volume) == STATUS_IO_DEVICE_ERROR);
    HOST_CHECK(!Volume.VolumeLockOwner && Vpb.Flags == VPB_MOUNTED && MediaFlushes == 1);
    NtfsUnlockVolumeForPnp(&Device, &Volume);
    MediaStatus = STATUS_SUCCESS;
    HOST_CHECK(NtfsLockVolumeForPnp(&Device, &Volume) == STATUS_SUCCESS);
    HOST_CHECK(Volume.VolumeLockOwner == &Stream && Vpb.Flags == (VPB_MOUNTED | VPB_LOCKED));
    HOST_CHECK(Flushes == 3 && MediaFlushes == 2);
    NtfsUnlockVolumeForPnp(&Device, &Volume);
    Volume.Dismounted = TRUE;
    HOST_CHECK(NtfsLockVolumeForPnp(&Device, &Volume) == STATUS_SUCCESS);
    HOST_CHECK(Flushes == 3 && MediaFlushes == 2 && !Volume.VolumeStateMutex.Owner && !SpinHeld);

    Volume.Dismounted = FALSE;
    MediaStatus = STATUS_INVALID_DEVICE_REQUEST;
    HOST_CHECK(NtfsLockVolumeForPnp(&Device, &Volume) == STATUS_SUCCESS);
    HOST_CHECK(Volume.VolumeLockOwner == &Stream && Vpb.Flags == (VPB_MOUNTED | VPB_LOCKED));
    NtfsUnlockVolumeForPnp(&Device, &Volume);
    FlushStatus = STATUS_INVALID_DEVICE_REQUEST;
    HOST_CHECK(NtfsLockVolumeForPnp(&Device, &Volume) == STATUS_INVALID_DEVICE_REQUEST);
    HOST_CHECK(!Volume.VolumeLockOwner && Vpb.Flags == VPB_MOUNTED);
    HOST_CHECK(Flushes == 5 && MediaFlushes == 3 && !Volume.VolumeStateMutex.Owner && !SpinHeld);
    return HOST_CHECK_DONE();
}

int main(int argc, char **argv)
{
    Device.DeviceExtension = &Volume;
    Device.Vpb = &Vpb;
    Vpb.Flags = VPB_MOUNTED;
    Volume.StreamFileObject = &Stream;
    Volume.StorageDevice = &Storage;
    ExInitializeFastMutex(&Volume.VolumeStateMutex);
    ExInitializeResourceLite(&Volume.MetadataResource);

    if (argc == 2 && !strcmp(argv[1], "removal"))
        return CheckRemoval();

    FlushStatus = STATUS_IO_DEVICE_ERROR;
    Send(IRP_MN_QUERY_REMOVE_DEVICE, 2, STATUS_SUCCESS, FlushStatus, NULL);
    HOST_CHECK(Flushes == 1 && MediaFlushes == 0 && Forwards == 0);
    FlushStatus = STATUS_SUCCESS;
    MediaStatus = STATUS_IO_DEVICE_ERROR;
    Send(IRP_MN_QUERY_REMOVE_DEVICE, 2, STATUS_SUCCESS, MediaStatus, NULL);
    HOST_CHECK(Flushes == 2 && MediaFlushes == 1 && Forwards == 0);
    MediaStatus = STATUS_SUCCESS;
    LowerStatus = STATUS_ACCESS_DENIED;
    Send(IRP_MN_QUERY_REMOVE_DEVICE, 2, STATUS_NOT_SUPPORTED, LowerStatus, NULL);
    HOST_CHECK(Flushes == 3 && Forwards == 1);
    LowerStatus = STATUS_SUCCESS;
    Send(IRP_MN_QUERY_REMOVE_DEVICE, 1, STATUS_SUCCESS, STATUS_UNSUCCESSFUL, NULL);
    HOST_CHECK(Flushes == 4 && Forwards == 2);
    Send(IRP_MN_CANCEL_REMOVE_DEVICE, 2, STATUS_NOT_SUPPORTED, STATUS_SUCCESS, NULL);
    Send(IRP_MN_QUERY_REMOVE_DEVICE, 2, STATUS_NOT_SUPPORTED, STATUS_SUCCESS, &Stream);
    Send(IRP_MN_CANCEL_REMOVE_DEVICE, 2, STATUS_NOT_SUPPORTED, STATUS_SUCCESS, NULL);
    HOST_CHECK(Flushes == 5 && MediaFlushes == 4 && Forwards == 5);
    HOST_CHECK(Vpb.Flags == VPB_MOUNTED);

    MediaStatus = STATUS_INVALID_DEVICE_REQUEST;
    Send(IRP_MN_QUERY_REMOVE_DEVICE, 2, STATUS_NOT_SUPPORTED, STATUS_SUCCESS, &Stream);
    HOST_CHECK(Flushes == 6 && MediaFlushes == 5 && Forwards == 6);
    Send(IRP_MN_CANCEL_REMOVE_DEVICE, 2, STATUS_NOT_SUPPORTED, STATUS_SUCCESS, NULL);
    HOST_CHECK(Vpb.Flags == VPB_MOUNTED);
    MediaStatus = STATUS_SUCCESS;

    Volume.VolumeLockOwner = &Owner;
    Vpb.Flags |= VPB_LOCKED;
    Send(IRP_MN_QUERY_REMOVE_DEVICE, 2, STATUS_SUCCESS, STATUS_ACCESS_DENIED, &Owner);
    Send(IRP_MN_CANCEL_REMOVE_DEVICE, 2, STATUS_NOT_SUPPORTED, STATUS_SUCCESS, &Owner);
    HOST_CHECK(Flushes == 6 && Forwards == 8);
    Volume.VolumeLockOwner = NULL;
    Vpb.Flags &= ~VPB_LOCKED;
    Volume.OpenHandleCount = 1;
    Send(IRP_MN_SURPRISE_REMOVAL, 2, STATUS_NOT_SUPPORTED, STATUS_SUCCESS, NULL);
    HOST_CHECK(Volume.Dismounted && !(Vpb.Flags & VPB_MOUNTED));
    Send(IRP_MN_REMOVE_DEVICE, 2, STATUS_NOT_SUPPORTED, STATUS_SUCCESS, NULL);
    HOST_CHECK(Volume.StreamFileObject == &Stream);
    HOST_CHECK(Dismounts != 0 && Flushes == 6 && MediaFlushes == 5 && Forwards == 10);
    return HOST_CHECK_DONE();
}
