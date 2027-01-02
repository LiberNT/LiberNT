/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Controls that make a mounted volume larger or smaller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "expandcore.h"
#include "include/fsctrl.h"

typedef struct _NTFS_RESIZE
{
    EXPAND_DEVICE Device;
    PDEVICE_OBJECT StorageDevice;
    PVOID Workspace;
    NTSTATUS IoStatus;
} NTFS_RESIZE, *PNTFS_RESIZE;

static
int
NtfsResizeRead(void *Context, uint64_t Offset, uint32_t Length, void *Buffer)
{
    PNTFS_RESIZE Resize = Context;

    Resize->IoStatus = NtfsDiskReadKm(Resize->StorageDevice, Resize->Device.SectorSize, Offset, Length, Buffer);
    return NT_SUCCESS(Resize->IoStatus);
}

static
int
NtfsResizeWrite(void *Context, uint64_t Offset, uint32_t Length, const void *Buffer)
{
    PNTFS_RESIZE Resize = Context;

    Resize->IoStatus = NtfsDiskWriteKm(Resize->StorageDevice, Resize->Device.SectorSize, Offset, Length, Buffer);
    return NT_SUCCESS(Resize->IoStatus);
}

static
NTSTATUS
NtfsBeginResize(_In_ PVolumeContextBlock VolCB,
                _Out_ PNTFS_RESIZE Resize)
{
    GET_LENGTH_INFORMATION Partition;
    ULONG Length = sizeof(Partition);
    NTSTATUS Status;

    Status = DeviceIoControl(VolCB->StorageDevice, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0, &Partition, &Length, TRUE);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlZeroMemory(Resize, sizeof(*Resize));
    Resize->Device.Context = Resize;
    Resize->Device.Read = NtfsResizeRead;
    Resize->Device.Write = NtfsResizeWrite;
    Resize->Device.DiskSize = Partition.Length.QuadPart;
    Resize->Device.SectorSize = NtfsVolumeGetBytesPerSector(VolCB->DiskVolume);
    Resize->StorageDevice = VolCB->StorageDevice;
    Resize->Workspace = ExAllocatePoolWithTag(NonPagedPoolNx, EXPAND_WORKSPACE_BYTES, TAG_NTFS);
    return Resize->Workspace ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

static
NTSTATUS
NtfsEndResize(_In_ PVolumeContextBlock VolCB,
              _In_ PNTFS_RESIZE Resize,
              _In_ int Result,
              _In_ NTSTATUS NoRoom)
{
    ExFreePoolWithTag(Resize->Workspace, TAG_NTFS);
    switch (Result)
    {
        case EXPAND_OK:
            return NtfsVolumeReloadSize(VolCB->DiskVolume);
        case EXPAND_NOTHING_TO_DO:
            return STATUS_SUCCESS;
        case EXPAND_IO_ERROR:
            return Resize->IoStatus;
        case EXPAND_BAD_PARAMETER:
            return STATUS_INVALID_PARAMETER;
        case EXPAND_NO_ROOM:
            return NoRoom;
        default:
            return STATUS_FILE_CORRUPT_ERROR;
    }
}

/* The last sector of the partition keeps the copy of the boot sector and is not part of the volume */
NTSTATUS
NtfsExtendVolume(_Inout_ PNTFS_CONTROL Control)
{
    PVolumeContextBlock VolCB = Control->VolCB;
    NTFS_RESIZE Resize;
    LONGLONG Sectors;
    NTSTATUS Status;

    if (!Control->FileCB->IsVolumeOpen)
        return NtfsRequireVolume(Control, STATUS_INVALID_PARAMETER);
    if (Control->InputLength < sizeof(Sectors))
        return STATUS_INVALID_PARAMETER;
    if (NtfsVolumeIsReadOnly(VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;
    Sectors = *(PLONGLONG)Control->Input;
    if (Sectors <= 0)
        return STATUS_INVALID_PARAMETER;
    Status = NtfsBeginResize(VolCB, &Resize);
    if (!NT_SUCCESS(Status))
        return Status;

    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Status = STATUS_INVALID_PARAMETER;
    if ((ULONGLONG)Sectors <= Resize.Device.DiskSize / Resize.Device.SectorSize)
        Status = NtfsRequireVolume(Control, STATUS_INVALID_PARAMETER);
    if (NT_SUCCESS(Status))
    {
        Status = NtfsEndResize(VolCB, &Resize, ExpandGrowVolume(&Resize.Device, 0, Sectors - 1, Resize.Workspace),
                               STATUS_DISK_FULL);
    }
    else
    {
        ExFreePoolWithTag(Resize.Workspace, TAG_NTFS);
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    return NT_SUCCESS(Status) ? NtfsDiskFlushVolumeKm(VolCB->StorageDevice) : Status;
}

static
VOID
NtfsForgetShrink(_In_ PVolumeContextBlock VolCB)
{
    VolCB->ShrinkOwner = NULL;
    VolCB->ShrinkVolumeSectors = 0;
    if (VolCB->DiskVolume)
        NtfsVolumeSetAllocationLimit(VolCB->DiskVolume, 0);
}

static
NTSTATUS
NtfsPrepareShrink(_In_ PNTFS_CONTROL Control,
                  _In_ LONGLONG Sectors)
{
    PVolumeContextBlock VolCB = Control->VolCB;
    ULONG SectorsPerCluster = NtfsVolumeGetSectorsPerCluster(VolCB->DiskVolume);
    ULONGLONG Clusters;

    if (VolCB->ShrinkOwner && VolCB->ShrinkOwner != Control->FileObject)
        return STATUS_DEVICE_BUSY;
    if (Sectors <= 1)
        return STATUS_INVALID_PARAMETER;
    Clusters = (ULONGLONG)(Sectors - 1) / SectorsPerCluster;
    if (Clusters >= NtfsVolumeGetClustersInVolume(VolCB->DiskVolume))
        return STATUS_INVALID_PARAMETER;
    VolCB->ShrinkOwner = Control->FileObject;
    VolCB->ShrinkVolumeSectors = Sectors - 1;
    NtfsVolumeSetAllocationLimit(VolCB->DiskVolume, max(Clusters, 1));
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsCommitShrink(_In_ PVolumeContextBlock VolCB)
{
    ULONG SectorsPerCluster = NtfsVolumeGetSectorsPerCluster(VolCB->DiskVolume);
    NTFS_RESIZE Resize;
    BOOLEAN Free;
    NTSTATUS Status;

    Status = NtfsVolumeAreClustersFree(VolCB->DiskVolume, VolCB->ShrinkVolumeSectors / SectorsPerCluster,
                                       NtfsVolumeGetClustersInVolume(VolCB->DiskVolume), &Free);
    if (NT_SUCCESS(Status) && !Free)
        Status = STATUS_ALREADY_COMMITTED;
    if (NT_SUCCESS(Status))
        Status = NtfsBeginResize(VolCB, &Resize);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsEndResize(VolCB, &Resize,
                           ExpandShrinkVolume(&Resize.Device, 0, VolCB->ShrinkVolumeSectors, Resize.Workspace),
                           STATUS_ALREADY_COMMITTED);
    if (NT_SUCCESS(Status))
        NtfsForgetShrink(VolCB);
    return Status;
}

NTSTATUS
NtfsShrinkVolume(_Inout_ PNTFS_CONTROL Control)
{
    const SHRINK_VOLUME_INFORMATION *Request = Control->Input;
    PVolumeContextBlock VolCB = Control->VolCB;
    BOOLEAN Commit;
    NTSTATUS Status;

    Status = NtfsRequireVolume(Control, STATUS_INVALID_PARAMETER);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Control->InputLength < sizeof(*Request) || Request->Flags)
        return STATUS_INVALID_PARAMETER;
    if (NtfsVolumeIsReadOnly(VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;

    Commit = Request->ShrinkRequestType == ShrinkCommit;
    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Status = NtfsVolumeChangeStatus(VolCB, Control->FileObject);
    if (NT_SUCCESS(Status))
    {
        if (Request->ShrinkRequestType == ShrinkPrepare)
            Status = NtfsPrepareShrink(Control, Request->NewNumberOfSectors);
        else if ((!Commit && Request->ShrinkRequestType != ShrinkAbort) || Request->NewNumberOfSectors ||
                 VolCB->ShrinkOwner != Control->FileObject)
            Status = STATUS_INVALID_PARAMETER;
        else if (Commit)
            Status = NtfsCommitShrink(VolCB);
        else
            NtfsForgetShrink(VolCB);
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    return NT_SUCCESS(Status) && Commit ? NtfsDiskFlushVolumeKm(VolCB->StorageDevice) : Status;
}

VOID
NtfsCancelShrink(_In_ PVolumeContextBlock VolCB,
                 _In_ PFILE_OBJECT FileObject)
{
    if (!VolCB || !FileObject)
        return;
    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    if (VolCB->ShrinkOwner == FileObject)
        NtfsForgetShrink(VolCB);
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
}
