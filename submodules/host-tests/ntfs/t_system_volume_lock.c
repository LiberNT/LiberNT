/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The volume the system runs from can be locked while its programs are mapped, any other volume cannot
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/volumelock.c"
#include <hostrt.h>

static ULONG Locks, LockFailures, Unlocks;
static BOOLEAN Mapped;
static NTSTATUS FlushStatus;

NTSTATUS NTAPI FsRtlNotifyVolumeEvent(PFILE_OBJECT FileObject, ULONG EventCode)
{
    Locks += EventCode == FSRTL_VOLUME_LOCK;
    LockFailures += EventCode == FSRTL_VOLUME_LOCK_FAILED;
    Unlocks += EventCode == FSRTL_VOLUME_UNLOCK;
    return STATUS_SUCCESS;
}

VOID NTAPI IoAcquireVpbSpinLock(PKIRQL Irql) { KeRaiseIrql(DISPATCH_LEVEL, Irql); }
VOID NTAPI IoReleaseVpbSpinLock(KIRQL Irql) { KeLowerIrql(Irql); }

/* A purge cannot drop the cache of a file whose image is mapped */
NTSTATUS NtfsFlushVolume(PVolumeContextBlock VolCB, BOOLEAN Purge)
{
    HOST_CHECK(VolCB->VolumeLockOwner != NULL);
    if (!NT_SUCCESS(FlushStatus))
        return FlushStatus;
    return Purge && Mapped ? STATUS_USER_MAPPED_FILE : STATUS_SUCCESS;
}

static NTSTATUS Lock(BOOLEAN System, BOOLEAN Images, LONG Handles, NTSTATUS Flush)
{
    static DEVICE_OBJECT Device, Real;
    static VPB Vpb;
    static VolumeContextBlock Volume;
    static FileContextBlock File;
    static FILE_OBJECT FileObject;
    IO_STACK_LOCATION Stack = { 0 };
    NTSTATUS Status;

    RtlZeroMemory(&Volume, sizeof(Volume));
    ExInitializeFastMutex(&Volume.VolumeStateMutex);
    Volume.OpenHandleCount = Handles;
    Real.Flags = System ? DO_SYSTEM_BOOT_PARTITION : 0;
    Vpb.RealDevice = &Real;
    Vpb.Flags = VPB_MOUNTED;
    Device.Vpb = &Vpb;
    Device.DeviceExtension = &Volume;
    File.IsVolumeOpen = TRUE;
    FileObject.FsContext2 = &File;
    Stack.FileObject = &FileObject;
    Mapped = Images;
    FlushStatus = Flush;
    Locks = LockFailures = Unlocks = 0;

    Status = NtfsLockOrUnlockVolume(&Device, &Stack, TRUE);
    HOST_CHECK(Locks == 1 && LockFailures == !NT_SUCCESS(Status));
    HOST_CHECK(!!(Vpb.Flags & VPB_LOCKED) == !!NT_SUCCESS(Status));
    HOST_CHECK(Volume.VolumeLockOwner == (NT_SUCCESS(Status) ? &FileObject : NULL));
    if (NT_SUCCESS(Status))
    {
        HOST_CHECK(NtfsLockOrUnlockVolume(&Device, &Stack, FALSE) == STATUS_SUCCESS);
        HOST_CHECK(Unlocks == 1 && Vpb.Flags == VPB_MOUNTED && Volume.VolumeLockOwner == NULL);
    }
    return Status;
}

int main(void)
{
    HOST_CHECK(Lock(TRUE, TRUE, 1, STATUS_SUCCESS) == STATUS_SUCCESS);
    HOST_CHECK(Lock(FALSE, TRUE, 1, STATUS_SUCCESS) == STATUS_USER_MAPPED_FILE);
    HOST_CHECK(Lock(TRUE, FALSE, 1, STATUS_SUCCESS) == STATUS_SUCCESS);
    HOST_CHECK(Lock(FALSE, FALSE, 1, STATUS_SUCCESS) == STATUS_SUCCESS);
    HOST_CHECK(Lock(TRUE, TRUE, 2, STATUS_SUCCESS) == STATUS_ACCESS_DENIED);
    HOST_CHECK(Lock(TRUE, TRUE, 1, STATUS_IO_DEVICE_ERROR) == STATUS_IO_DEVICE_ERROR);
    return HOST_CHECK_DONE();
}
