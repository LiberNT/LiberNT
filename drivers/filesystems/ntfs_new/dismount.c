/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     End the mount of a dismounted volume when its dismounting handle goes away
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"

#ifdef ALLOC_PRAGMA
#pragma alloc_text(PAGE, NtfsCompleteDismount)
#endif

VOID
NtfsCompleteDismount(_In_ PDEVICE_OBJECT VolumeDeviceObject)
{
    PVolumeContextBlock VolCB = (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    PVPB OldVpb = VolumeDeviceObject->Vpb;
    PVPB NewVpb;
    KIRQL OldIrql;

    PAGED_CODE();
    ASSERT(VolCB != NULL);
    ASSERT(ReadBooleanAcquire(&VolCB->Dismounted));
    ASSERT(OldVpb != NULL);
    ASSERT(OldVpb->Type == IO_TYPE_VPB);
    ASSERT(OldVpb->DeviceObject == VolumeDeviceObject);
    ASSERT(OldVpb->RealDevice != NULL);

    NewVpb = ExAllocatePoolZero(NonPagedPoolNx, sizeof(VPB), TAG_NTFS);
    if (!NewVpb)
    {
        /* FIXME: without a fresh VPB the volume stays dismounted and is never mounted again */
        return;
    }

    IoAcquireVpbSpinLock(&OldIrql);
    OldVpb->Flags &= ~VPB_MOUNTED;
    if (OldVpb->RealDevice->Vpb == OldVpb)
    {
        NewVpb->Type = IO_TYPE_VPB;
        NewVpb->Size = sizeof(VPB);
        NewVpb->RealDevice = OldVpb->RealDevice;
        NewVpb->Flags = OldVpb->Flags & VPB_REMOVE_PENDING;
        OldVpb->RealDevice->Vpb = NewVpb;
        NewVpb = NULL;
    }
    ASSERT(OldVpb->RealDevice->Vpb != OldVpb);
    IoReleaseVpbSpinLock(OldIrql);

    if (NewVpb)
        ExFreePoolWithTag(NewVpb, TAG_NTFS);
    /* TODO: free the VPB swapped out here once the volume device is deleted at its last close */
}
