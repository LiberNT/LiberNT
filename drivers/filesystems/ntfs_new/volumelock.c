/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lock a volume for one handle, and unlock it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"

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
    KIRQL OldIrql;
    NTSTATUS Status;

    if (!FileCB || !FileCB->IsVolumeOpen)
        return STATUS_INVALID_PARAMETER;

    if (Lock)
    {
        FsRtlNotifyVolumeEvent(FileObject,
                               FSRTL_VOLUME_LOCK);

        ExAcquireFastMutex(&VolCB->VolumeStateMutex);
        if (VolCB->Dismounted)
            Status = STATUS_VOLUME_DISMOUNTED;
        else if (!NtfsClaimVolumeLock(VolCB, FileObject, 1))
            Status = STATUS_ACCESS_DENIED;
        else
            Status = STATUS_SUCCESS;
        ExReleaseFastMutex(&VolCB->VolumeStateMutex);

        /* FIXME: the startup check runs from the volume it locks; only that volume's mapped images are let through. */
        if (NT_SUCCESS(Status))
        {
            ASSERT(VolumeDeviceObject->Vpb != NULL);
            ASSERT(VolumeDeviceObject->Vpb->RealDevice != NULL);
            Status = NtfsFlushVolume(VolCB,
                                     !BooleanFlagOn(VolumeDeviceObject->Vpb->RealDevice->Flags,
                                                    DO_SYSTEM_BOOT_PARTITION));
        }

        ExAcquireFastMutex(&VolCB->VolumeStateMutex);
        if (NT_SUCCESS(Status))
        {
            IoAcquireVpbSpinLock(&OldIrql);
            VolumeDeviceObject->Vpb->Flags |=
                VPB_LOCKED | VPB_DIRECT_WRITES_ALLOWED;
            IoReleaseVpbSpinLock(OldIrql);
        }
        else if (VolCB->VolumeLockOwner == FileObject)
        {
            NtfsDropVolumeLock(VolCB);
        }
        ExReleaseFastMutex(&VolCB->VolumeStateMutex);

        if (!NT_SUCCESS(Status))
        {
            FsRtlNotifyVolumeEvent(
                FileObject,
                FSRTL_VOLUME_LOCK_FAILED);
        }
        return Status;
    }

    ExAcquireFastMutex(&VolCB->VolumeStateMutex);
    if (VolCB->VolumeLockOwner != FileObject)
    {
        Status = STATUS_NOT_LOCKED;
    }
    else
    {
        NtfsDropVolumeLock(VolCB);
        IoAcquireVpbSpinLock(&OldIrql);
        VolumeDeviceObject->Vpb->Flags &= ~VPB_LOCKED;
        if (!VolCB->Dismounted)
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
        FsRtlNotifyVolumeEvent(FileObject,
                               FSRTL_VOLUME_UNLOCK);
    }
    return Status;
}
