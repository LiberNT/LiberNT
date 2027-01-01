/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Volume dismount interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

FORCEINLINE
PVPB
NtfsTakeDismountVpb(_Inout_ PVolumeContextBlock VolCB,
                    _Inout_ PFileContextBlock FileCB)
{
    PVPB NewVpb;

    ASSERT(VolCB->VolumeStateMutex.Owner == KeGetCurrentThread());
    ASSERT(FileCB->IsVolumeOpen);
    if (!FileCB->DismountedVolume)
        return NULL;

    ASSERT(VolCB->Dismounted);
    NewVpb = VolCB->DismountVpb;
    ASSERT(NewVpb != NULL);
    VolCB->DismountVpb = NULL;
    FileCB->DismountedVolume = FALSE;
    return NewVpb;
}

VOID
NtfsCompleteDismount(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                      _Inout_ PVPB NewVpb);

NTSTATUS
NtfsDismountVolume(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                   _In_ PFILE_OBJECT FileObject);
