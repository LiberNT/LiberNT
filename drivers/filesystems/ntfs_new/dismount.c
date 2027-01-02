/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Dismount a volume, and end its mount when the dismounting handle goes away
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"

#ifdef ALLOC_PRAGMA
#pragma alloc_text(PAGE, NtfsCompleteDismount)
#endif

VOID
NtfsCompleteDismount(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                      _Inout_ PVPB NewVpb)
{
    PVolumeContextBlock VolCB = (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    PVPB OldVpb = VolumeDeviceObject->Vpb;
    KIRQL OldIrql;

    PAGED_CODE();
    ASSERT(VolCB != NULL);
    ASSERT(ReadBooleanAcquire(&VolCB->Dismounted));
    ASSERT(OldVpb != NULL);
    ASSERT(OldVpb->Type == IO_TYPE_VPB);
    ASSERT(OldVpb->DeviceObject == VolumeDeviceObject);
    ASSERT(OldVpb->RealDevice != NULL);

    ASSERT(NewVpb != NULL);
    ASSERT(NewVpb != OldVpb);
    IoAcquireVpbSpinLock(&OldIrql);
    OldVpb->Flags &= ~(VPB_MOUNTED | VPB_DIRECT_WRITES_ALLOWED);
    if (OldVpb->RealDevice->Vpb == OldVpb && !ReadBooleanAcquire(&VolCB->DeviceRemoved))
    {
        NewVpb->Type = IO_TYPE_VPB;
        NewVpb->Size = sizeof(VPB);
        NewVpb->RealDevice = OldVpb->RealDevice;
        NewVpb->Flags = OldVpb->Flags & VPB_REMOVE_PENDING;
        OldVpb->RealDevice->Vpb = NewVpb;
        NewVpb = NULL;
    }
    ASSERT(OldVpb->RealDevice->Vpb != OldVpb || ReadBooleanAcquire(&VolCB->DeviceRemoved));
    IoReleaseVpbSpinLock(OldIrql);

    if (NewVpb)
        ExFreePoolWithTag(NewVpb, TAG_NTFS);
    /* TODO: free the VPB swapped out here once the volume device is deleted at its last close */
}

NTSTATUS
NtfsDismountVolume(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                   _In_ PFILE_OBJECT FileObject)
{
    PFileContextBlock FileCB = NtfsGetFileContext(FileObject);
    PVolumeContextBlock VolCB =
        (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    PVPB NewVpb = NULL;
    KIRQL OldIrql;
    NTSTATUS Status;

    ASSERT(FileCB && FileCB->IsVolumeOpen);
    ExAcquireFastMutex(&VolCB->VolumeStateMutex);
    if (VolCB->Dismounted || FileCB->VolumeUnlocked)
        Status = STATUS_VOLUME_DISMOUNTED;
    else if (VolCB->Dismounting)
        Status = STATUS_DEVICE_BUSY;
    else
    {
        ASSERT(!VolCB->DismountVpb);
        NewVpb = ExAllocatePoolZero(NonPagedPoolNx, sizeof(VPB), TAG_NTFS);
        if (!NewVpb)
            Status = STATUS_INSUFFICIENT_RESOURCES;
        else
        {
            WriteBooleanRelease(&VolCB->Dismounting, TRUE);
            Status = STATUS_SUCCESS;
        }
    }
    ExReleaseFastMutex(&VolCB->VolumeStateMutex);
    if (!NT_SUCCESS(Status))
        return Status;

    ExWaitForRundownProtectionRelease(&VolCB->FileWrites);
    FsRtlNotifyVolumeEvent(FileObject,
                           FSRTL_VOLUME_DISMOUNT);

    /*
     * Drain metadata operations that crossed the state check before the
     * dismount flag was published. Cached paging writes remain able to run
     * while CcFlushCache below commits them.
     */
    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();

    Status = NtfsFlushVolume(VolCB, TRUE);

    if (NT_SUCCESS(Status))
    {
        ExWaitForRundownProtectionRelease(&VolCB->PagingWrites);
        Status = ReadBooleanAcquire(&VolCB->DeviceRemoved)
                     ? STATUS_VOLUME_DISMOUNTED
                     : NtfsDiskFlushVolumeKm(VolCB->StorageDevice);
        if (NT_SUCCESS(Status))
        {
            ASSERT(VolCB->StorageDevice != NULL);
            Status = ReadBooleanAcquire(&VolCB->DeviceRemoved)
                         ? STATUS_VOLUME_DISMOUNTED
                         : NtfsDiskFlushMediaKm(VolCB->StorageDevice);
            if (Status == STATUS_INVALID_DEVICE_REQUEST)
                Status = STATUS_SUCCESS;
        }
        if (NT_SUCCESS(Status))
            Status = NtfsSettleVolume(VolCB);
        if (!NT_SUCCESS(Status))
            ExReInitializeRundownProtection(&VolCB->PagingWrites);
    }
    if (!NT_SUCCESS(Status))
        ExReInitializeRundownProtection(&VolCB->FileWrites);

    ExAcquireFastMutex(&VolCB->VolumeStateMutex);
    if (NT_SUCCESS(Status) && VolCB->DeviceRemoved)
        Status = STATUS_VOLUME_DISMOUNTED;
    if (NT_SUCCESS(Status))
    {
        ASSERT(NewVpb != NULL);
        if (!FileCB->CleanupComplete && !FileCB->VolumeUnlocked)
        {
            VolCB->DismountVpb = NewVpb;
            NewVpb = NULL;
            FileCB->DismountedVolume = TRUE;
            IoAcquireVpbSpinLock(&OldIrql);
            VolumeDeviceObject->Vpb->Flags |= VPB_DIRECT_WRITES_ALLOWED;
            IoReleaseVpbSpinLock(OldIrql);
        }
        WriteBooleanRelease(&VolCB->Dismounted, TRUE);
    }
    WriteBooleanRelease(&VolCB->Dismounting, FALSE);
    ExReleaseFastMutex(&VolCB->VolumeStateMutex);

    if (NT_SUCCESS(Status))
    {
        NtfsUpdateUseTracking(VolCB);
        NtfsUsnDismountVolume(VolCB);
        if (NewVpb)
        {
            NtfsCompleteDismount(VolumeDeviceObject, NewVpb);
            NtfsReleaseDismountedVolume(VolumeDeviceObject);
        }
    }
    else
    {
        ExFreePoolWithTag(NewVpb, TAG_NTFS);
        FsRtlNotifyVolumeEvent(
            FileObject,
            FSRTL_VOLUME_DISMOUNT_FAILED);
    }
    return Status;
}
