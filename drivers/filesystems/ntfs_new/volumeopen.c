/*
 * PROJECT:     LiberNT NTFS file system driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Open the volume itself
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/create.h"

static
NTSTATUS
NtfsCheckVolumeOpen(
    _In_ PNTFS_CREATE Create)
{
    if (Create->Disposition != FILE_OPEN && Create->Disposition != FILE_OPEN_IF)
        return STATUS_ACCESS_DENIED;
    if (Create->Options & FILE_DIRECTORY_FILE)
        return STATUS_NOT_A_DIRECTORY;
    if (Create->Options & FILE_DELETE_ON_CLOSE)
        return STATUS_CANNOT_DELETE;
    return Create->TargetDirectory ? STATUS_INVALID_PARAMETER : STATUS_SUCCESS;
}

/* The caller holds VolumeStateMutex, which also orders volume locks and dismounts */
static
NTSTATUS
NtfsShareVolume(
    _In_ PNTFS_CREATE Create,
    _In_ ACCESS_MASK DesiredAccess)
{
    PVolumeContextBlock VolCB = Create->VolCB;
    USHORT ShareAccess = Create->IrpSp->Parameters.Create.ShareAccess;

    if (VolCB->Dismounting || VolCB->Dismounted)
        return STATUS_VOLUME_DISMOUNTED;
    if (VolCB->VolumeLockOwner)
        return STATUS_ACCESS_DENIED;
    if (VolCB->VolumeHandleCount != 0)
        return IoCheckShareAccess(DesiredAccess, ShareAccess, Create->FileObject, &VolCB->VolumeShareAccess, TRUE);
    IoSetShareAccess(DesiredAccess, ShareAccess, Create->FileObject, &VolCB->VolumeShareAccess);
    return STATUS_SUCCESS;
}

NTSTATUS
NtfsOpenVolume(
    _Inout_ PNTFS_CREATE Create)
{
    PVolumeContextBlock VolCB = Create->VolCB;
    PFILE_OBJECT FileObject = Create->FileObject;
    PACCESS_STATE AccessState = Create->Security->AccessState;
    PFileContextBlock FileCB;
    NTSTATUS Status;

    Status = NtfsCheckVolumeOpen(Create);
    if (!NT_SUCCESS(Status))
        return Status;
    FileCB = NtfsAllocateFileContext();
    if (!FileCB)
        return STATUS_INSUFFICIENT_RESOURCES;
    FileCB->IsVolumeOpen = TRUE;
    FileCB->CreateOptions = Create->Options;
    FileCB->DesiredAccess = Create->Security->DesiredAccess;
    if (AccessState)
        FileCB->DesiredAccess |= AccessState->PreviouslyGrantedAccess;
    FileCB->MaximumAccess = FileCB->DesiredAccess;

    ExAcquireFastMutex(&VolCB->VolumeStateMutex);
    Status = NtfsShareVolume(Create, FileCB->DesiredAccess);
    if (NT_SUCCESS(Status))
    {
        VolCB->VolumeHandleCount++;
        InterlockedIncrement(&VolCB->OpenHandleCount);
        FileObject->FsContext = FileCB;
        FileObject->Vpb = Create->VolumeDevice->Vpb;
        InterlockedOr((volatile LONG *)&FileObject->Flags, FO_NO_INTERMEDIATE_BUFFERING);
    }
    ExReleaseFastMutex(&VolCB->VolumeStateMutex);
    if (!NT_SUCCESS(Status))
    {
        NtfsFreeFileContext(FileCB);
        return Status;
    }
    Create->Information = FILE_OPENED;
    return STATUS_SUCCESS;
}
