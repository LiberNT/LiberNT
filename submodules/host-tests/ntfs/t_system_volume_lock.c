/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The volume the system runs from can be locked while its programs are mapped, any other volume cannot
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/volumelock.c"
#include "drivers/filesystems/ntfs_new/ntblockio.c"
#include <hostrt.h>

static ULONG Locks, LockFailures, Unlocks, Flushes;
static BOOLEAN Mapped;
static NTSTATUS FlushStatus, SettleStatus;
static BOOLEAN Tracked;
static DEVICE_OBJECT Device;
static IO_STACK_LOCATION Stack;
static enum { Normal, TryUnlock, Dismount, Remove, AlreadyDismounting, Closed } Action;

NTSTATUS NTAPI FsRtlNotifyVolumeEvent(PFILE_OBJECT FileObject, ULONG EventCode)
{
    Locks += EventCode == FSRTL_VOLUME_LOCK;
    LockFailures += EventCode == FSRTL_VOLUME_LOCK_FAILED;
    Unlocks += EventCode == FSRTL_VOLUME_UNLOCK;
    return STATUS_SUCCESS;
}

VOID NtfsCancelShrink(PVolumeContextBlock VolCB, PFILE_OBJECT FileObject)
{
    HOST_CHECK(!VolCB->VolumeStateMutex.Owner && VolCB->VolumeLockOwner == FileObject);
}

VOID NtfsUsnCompleteVolumeReads(PVolumeContextBlock VolCB, PFILE_OBJECT FileObject, NTSTATUS Status)
{
    HOST_CHECK(!VolCB->VolumeStateMutex.Owner && VolCB->VolumeLockOwner == FileObject);
    HOST_CHECK(Status == STATUS_VOLUME_DISMOUNTED);
}

VOID NTAPI IoAcquireVpbSpinLock(PKIRQL Irql) { KeRaiseIrql(DISPATCH_LEVEL, Irql); }
VOID NTAPI IoReleaseVpbSpinLock(KIRQL Irql) { KeLowerIrql(Irql); }

/* A purge cannot drop the cache of a file whose image is mapped */
NTSTATUS NtfsFlushVolume(PVolumeContextBlock VolCB, BOOLEAN Purge)
{
    PFILE_OBJECT Owner = Stack.FileObject;
    Flushes++;
    HOST_CHECK(!VolCB->VolumeStateMutex.Owner);
    HOST_CHECK(VolCB->VolumeLockOwner != NULL);
    HOST_CHECK(NtfsQueryVolumeOpenState(VolCB) == STATUS_ACCESS_DENIED);
    HOST_CHECK(!(Device.Vpb->Flags & (VPB_LOCKED | VPB_DIRECT_WRITES_ALLOWED)));
    HOST_CHECK(NtfsCheckVolumeIoAccess(VolCB, NtfsGetFileContext(Owner), Owner, TRUE) == STATUS_ACCESS_DENIED);
    if (Action == TryUnlock)
    {
        HOST_CHECK(NtfsLockOrUnlockVolume(&Device, &Stack, FALSE) == STATUS_NOT_LOCKED);
        HOST_CHECK(VolCB->VolumeLockOwner == Owner);
    }
    if (Action == Dismount || Action == Remove)
    {
        ExAcquireFastMutex(&VolCB->VolumeStateMutex);
        if (Action == Remove)
            WriteBooleanRelease(&VolCB->Dismounted, TRUE);
        else
            WriteBooleanRelease(&VolCB->Dismounting, TRUE);
        ExReleaseFastMutex(&VolCB->VolumeStateMutex);
    }
    if (!NT_SUCCESS(FlushStatus))
        return FlushStatus;
    return Purge && Mapped ? STATUS_USER_MAPPED_FILE : STATUS_SUCCESS;
}

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock)
{
    HOST_CHECK(Lock->Value == 0);
    Lock->Value = 1;
}
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock)
{
    HOST_CHECK(Lock->Value == 1);
    Lock->Value = 0;
}
VOID FASTCALL ExfReleasePushLockShared(PEX_PUSH_LOCK Lock) { HOST_CHECK(FALSE); }

NTSTATUS NtfsVolumeSettle(PNtfsVolume Volume) { return SettleStatus; }

/* The volume gets its own flags back before its owner can write to the disk, and is marked again only after the lock */
NTSTATUS NtfsVolumeTrackUse(PNtfsVolume Volume, BOOLEAN Enable)
{
    VolumeContextBlock *VolCB = (VolumeContextBlock *)Volume;

    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    HOST_CHECK(Enable == (!VolCB->VolumeLockOwner && !VolCB->Dismounted));
    if (!Enable && !NT_SUCCESS(SettleStatus))
        return SettleStatus;
    Tracked = Enable;
    return STATUS_SUCCESS;
}

static NTSTATUS Lock(BOOLEAN System, BOOLEAN Images, LONG Handles, NTSTATUS Flush)
{
    static DEVICE_OBJECT Real;
    static VPB Vpb;
    static VolumeContextBlock Volume;
    static FileContextBlock File;
    static FILE_OBJECT FileObject;
    NTSTATUS Status;

    RtlZeroMemory(&Volume, sizeof(Volume));
    RtlZeroMemory(&File, sizeof(File));
    ExInitializeFastMutex(&Volume.VolumeStateMutex);
    ExInitializePushLock(&Volume.MetadataGate.Value);
    ExInitializeResourceLite(&Volume.MetadataResource);
    Volume.DiskVolume = (PNtfsVolume)&Volume;
    Volume.OpenHandleCount = Handles;
    Volume.Dismounting = Action == AlreadyDismounting;
    Tracked = TRUE;
    Real.Flags = System ? DO_SYSTEM_BOOT_PARTITION : 0;
    Vpb.RealDevice = &Real;
    Vpb.Flags = VPB_MOUNTED;
    Device.Vpb = &Vpb;
    Device.DeviceExtension = &Volume;
    File.IsVolumeOpen = TRUE;
    File.CleanupComplete = Action == Closed;
    File.DesiredAccess = FILE_WRITE_DATA;
    FileObject.FsContext2 = &File;
    Stack.FileObject = &FileObject;
    Mapped = Images;
    FlushStatus = Flush;
    Locks = LockFailures = Unlocks = Flushes = 0;

    Status = NtfsLockOrUnlockVolume(&Device, &Stack, TRUE);
    HOST_CHECK(Locks == 1 && LockFailures == !NT_SUCCESS(Status));
    HOST_CHECK(Vpb.Flags == (NT_SUCCESS(Status) ? VPB_MOUNTED | VPB_LOCKED | VPB_DIRECT_WRITES_ALLOWED : VPB_MOUNTED));
    HOST_CHECK(Flushes == (Handles == 1 && Action != AlreadyDismounting && Action != Closed));
    HOST_CHECK(Volume.VolumeLockOwner == (NT_SUCCESS(Status) ? &FileObject : NULL));
    HOST_CHECK(Tracked == (!NT_SUCCESS(Status) && !Volume.Dismounted));
    if (NT_SUCCESS(Status))
    {
        HOST_CHECK(NtfsCheckVolumeIoAccess(&Volume, &File, &FileObject, TRUE) == STATUS_SUCCESS);
        HOST_CHECK(NtfsLockOrUnlockVolume(&Device, &Stack, TRUE) == STATUS_ACCESS_DENIED);
        HOST_CHECK(Volume.VolumeLockOwner == &FileObject);
        HOST_CHECK(NtfsQueryVolumeOpenState(&Volume) == STATUS_ACCESS_DENIED);
        HOST_CHECK(Flushes == 1);
        HOST_CHECK(NtfsLockOrUnlockVolume(&Device, &Stack, FALSE) == STATUS_SUCCESS);
        HOST_CHECK(Unlocks == 1 && Vpb.Flags == VPB_MOUNTED && Volume.VolumeLockOwner == NULL);
        HOST_CHECK(Tracked);
        HOST_CHECK(NtfsCheckVolumeIoAccess(&Volume, &File, &FileObject, TRUE) == STATUS_VOLUME_DISMOUNTED);
        if (!System)
        {
            HOST_CHECK(NtfsLockOrUnlockVolume(&Device, &Stack, TRUE) == STATUS_VOLUME_DISMOUNTED);
            HOST_CHECK(NtfsLockOrUnlockVolume(&Device, &Stack, FALSE) == STATUS_VOLUME_DISMOUNTED);
            HOST_CHECK(Flushes == 1 && Unlocks == 1 && !Volume.VolumeLockOwner && Vpb.Flags == VPB_MOUNTED);
        }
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
    SettleStatus = STATUS_IO_DEVICE_ERROR;
    HOST_CHECK(Lock(FALSE, FALSE, 1, STATUS_SUCCESS) == STATUS_IO_DEVICE_ERROR);
    SettleStatus = STATUS_SUCCESS;
    Action = TryUnlock;
    HOST_CHECK(Lock(FALSE, FALSE, 1, STATUS_SUCCESS) == STATUS_SUCCESS);
    Action = Dismount;
    HOST_CHECK(Lock(FALSE, FALSE, 1, STATUS_SUCCESS) == STATUS_DEVICE_BUSY);
    Action = Remove;
    HOST_CHECK(Lock(FALSE, FALSE, 1, STATUS_SUCCESS) == STATUS_VOLUME_DISMOUNTED);
    Action = AlreadyDismounting;
    HOST_CHECK(Lock(FALSE, FALSE, 1, STATUS_SUCCESS) == STATUS_DEVICE_BUSY);
    Action = Closed;
    HOST_CHECK(Lock(FALSE, FALSE, 1, STATUS_SUCCESS) == STATUS_FILE_CLOSED);
    return HOST_CHECK_DONE();
}
