/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lock a volume for one handle, and unlock it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"

static
NTSTATUS
NtfsCheckVolumeLockState(_In_ PVolumeContextBlock VolCB,
                         _In_ PFileContextBlock FileCB)
{
    ASSERT(VolCB->VolumeStateMutex.Owner == KeGetCurrentThread());
    if (FileCB->CleanupComplete)
        return STATUS_FILE_CLOSED;
    if (VolCB->Dismounted || FileCB->VolumeUnlocked)
        return STATUS_VOLUME_DISMOUNTED;
    if (VolCB->Dismounting)
        return STATUS_DEVICE_BUSY;
    return STATUS_SUCCESS;
}

/* The owner of a locked volume writes to the disk itself, so the flags there are its own until the lock ends. */
NTSTATUS
NtfsUpdateUseTracking(
    _In_ PVolumeContextBlock VolCB)
{
    NTSTATUS Status;

    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Status = ReadBooleanAcquire(&VolCB->DeviceRemoved)
                 ? STATUS_VOLUME_DISMOUNTED
                 : NtfsVolumeTrackUse(VolCB->DiskVolume,
                                      !ReadPointerAcquire((PVOID volatile *)&VolCB->VolumeLockOwner) &&
                                          !ReadBooleanAcquire(&VolCB->Dismounted));
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    return Status;
}

NTSTATUS
NtfsSettleVolume(
    _In_ PVolumeContextBlock VolCB)
{
    NTSTATUS Status;

    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Status = ReadBooleanAcquire(&VolCB->DeviceRemoved)
                 ? STATUS_VOLUME_DISMOUNTED
                 : NtfsVolumeSettle(VolCB->DiskVolume);
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    return Status;
}

NTSTATUS
NtfsLockOrUnlockVolume(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _In_ PIO_STACK_LOCATION IrpSp,
    _In_ BOOLEAN Lock)
{
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PFileContextBlock FileCB = NtfsGetFileContext(FileObject);
    PVolumeContextBlock VolCB =
        (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    PVPB NewVpb = NULL;
    KIRQL OldIrql;
    NTSTATUS Status;

    if (!FileCB || !FileCB->IsVolumeOpen)
        return STATUS_INVALID_PARAMETER;

    if (Lock)
    {
        FsRtlNotifyVolumeEvent(FileObject,
                               FSRTL_VOLUME_LOCK);

        ExAcquireFastMutex(&VolCB->VolumeStateMutex);
        Status = NtfsCheckVolumeLockState(VolCB, FileCB);
        if (NT_SUCCESS(Status))
        {
            ASSERT(VolCB->UnlockedVolumeHandleCount >= 0);
            ASSERT(VolCB->UnlockedVolumeHandleCount < ReadAcquire(&VolCB->OpenHandleCount));
            if (NtfsClaimVolumeLock(VolCB, FileObject, VolCB->UnlockedVolumeHandleCount + 1))
                VolCB->VolumeLockPending = TRUE;
            else
                Status = STATUS_ACCESS_DENIED;
        }
        ExReleaseFastMutex(&VolCB->VolumeStateMutex);

        /* FIXME: the startup check runs from the volume it locks; only that volume's mapped images are let through. */
        if (NT_SUCCESS(Status))
        {
            ASSERT(VolumeDeviceObject->Vpb != NULL);
            ASSERT(VolumeDeviceObject->Vpb->RealDevice != NULL);
            Status = NtfsFlushVolume(VolCB,
                                     !BooleanFlagOn(VolumeDeviceObject->Vpb->RealDevice->Flags,
                                                    DO_SYSTEM_BOOT_PARTITION));
            if (NT_SUCCESS(Status))
                Status = NtfsUpdateUseTracking(VolCB);

            ExAcquireFastMutex(&VolCB->VolumeStateMutex);
            if (NT_SUCCESS(Status))
                Status = NtfsCheckVolumeLockState(VolCB, FileCB);
            if (NT_SUCCESS(Status))
            {
                ASSERT(VolCB->VolumeLockOwner == FileObject);
                ASSERT(VolCB->VolumeLockPending);
                IoAcquireVpbSpinLock(&OldIrql);
                VolumeDeviceObject->Vpb->Flags |=
                    VPB_LOCKED | VPB_DIRECT_WRITES_ALLOWED;
                IoReleaseVpbSpinLock(OldIrql);
                VolCB->VolumeLockPending = FALSE;
            }
            else if (VolCB->VolumeLockOwner == FileObject)
            {
                NtfsDropVolumeLock(VolCB);
            }
            ExReleaseFastMutex(&VolCB->VolumeStateMutex);
        }

        if (NT_SUCCESS(Status))
        {
            NtfsCancelShrink(VolCB, FileObject);
            NtfsUsnCompleteVolumeReads(VolCB, FileObject, STATUS_VOLUME_DISMOUNTED);
        }
        else
        {
            NtfsUpdateUseTracking(VolCB);
            FsRtlNotifyVolumeEvent(
                FileObject,
                FSRTL_VOLUME_LOCK_FAILED);
        }
        return Status;
    }

    ExAcquireFastMutex(&VolCB->VolumeStateMutex);
    if (FileCB->VolumeUnlocked)
    {
        Status = STATUS_VOLUME_DISMOUNTED;
    }
    else if (VolCB->VolumeLockOwner != FileObject || VolCB->VolumeLockPending)
    {
        Status = STATUS_NOT_LOCKED;
    }
    else
    {
        ASSERT(!FileCB->CleanupComplete);
        ASSERT(VolCB->UnlockedVolumeHandleCount < ReadAcquire(&VolCB->OpenHandleCount));
        VolCB->UnlockedVolumeHandleCount++;
        WriteBooleanRelease(&FileCB->VolumeUnlocked, TRUE);
        NewVpb = NtfsTakeDismountVpb(VolCB, FileCB);
        NtfsDropVolumeLock(VolCB);
        IoAcquireVpbSpinLock(&OldIrql);
        VolumeDeviceObject->Vpb->Flags &= ~VPB_LOCKED;
        if (!VolCB->Dismounted || NewVpb)
        {
            VolumeDeviceObject->Vpb->Flags &=
                ~VPB_DIRECT_WRITES_ALLOWED;
        }
        IoReleaseVpbSpinLock(OldIrql);
        Status = STATUS_SUCCESS;
    }
    ExReleaseFastMutex(&VolCB->VolumeStateMutex);

    if (NT_SUCCESS(Status))
    {
        NtfsUpdateUseTracking(VolCB);
        if (NewVpb)
            NtfsCompleteDismount(VolumeDeviceObject, NewVpb);
        FsRtlNotifyVolumeEvent(FileObject,
                               FSRTL_VOLUME_UNLOCK);
    }
    return Status;
}
