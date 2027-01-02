/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Controls that report the structures of a volume, and its dirty mark
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/fsctrl.h"

#define NTFS_FIRST_LFS_VERSION 1

typedef struct _NTFS_VOLUME_DATA_REPLY
{
    NTFS_VOLUME_DATA_BUFFER Volume;
    NTFS_EXTENDED_VOLUME_DATA Extended;
} NTFS_VOLUME_DATA_REPLY, *PNTFS_VOLUME_DATA_REPLY;

C_ASSERT(FIELD_OFFSET(NTFS_VOLUME_DATA_REPLY, Extended) == sizeof(NTFS_VOLUME_DATA_BUFFER));
C_ASSERT(sizeof(NTFS_VOLUME_DATA_REPLY) == 128);

static
VOID
NtfsLockVolumeMetadata(_In_ PVolumeContextBlock VolCB)
{
    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
}

static
VOID
NtfsUnlockVolumeMetadata(_In_ PVolumeContextBlock VolCB)
{
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
}

static
NTSTATUS
NtfsQueryLockedVolume(_In_ PNTFS_CONTROL Control,
                      _Out_ PNtfsVolumeInformation Information)
{
    NTSTATUS Status = NtfsIsVolumeMounted(Control->VolumeDevice, IoGetCurrentIrpStackLocation(Control->Irp));

    return NT_SUCCESS(Status) ? NtfsVolumeQueryInformation(Control->VolCB->DiskVolume, Information) : Status;
}

NTSTATUS
NtfsGetVolumeBitmap(_Inout_ PNTFS_CONTROL Control)
{
    const ULONG HeaderLength = FIELD_OFFSET(VOLUME_BITMAP_BUFFER, Buffer);
    PNtfsVolume Volume = Control->VolCB->DiskVolume;
    ULONGLONG FirstLcn, Clusters, Total;
    STARTING_LCN_INPUT_BUFFER Query;
    VOLUME_BITMAP_BUFFER Header;
    PUCHAR Bits = NULL;
    ULONG Length;
    NTSTATUS Status, Copy;

    if (!Control->FileCB->IsVolumeOpen)
        return STATUS_ACCESS_DENIED;
    if (Control->OutputLength < sizeof(Header))
        return STATUS_BUFFER_TOO_SMALL;
    if (Control->InputLength < sizeof(Query))
        return STATUS_INVALID_PARAMETER;
    if (NtfsVolumeDismountStarted(Control->VolCB))
        return STATUS_VOLUME_DISMOUNTED;
    Status = NtfsCaptureControlInput(Control, &Query, sizeof(Query), sizeof(UCHAR));
    if (!NT_SUCCESS(Status))
        return Status;

    NtfsLockVolumeMetadata(Control->VolCB);
    Total = NtfsVolumeGetClustersInVolume(Volume);
    Length = (ULONG)min(Control->OutputLength - HeaderLength, Total / 8 + 1);
    Status = NtfsIsVolumeMounted(Control->VolumeDevice, IoGetCurrentIrpStackLocation(Control->Irp));
    if (NT_SUCCESS(Status) && (Query.StartingLcn.QuadPart < 0 || (ULONGLONG)Query.StartingLcn.QuadPart >= Total))
        Status = STATUS_INVALID_PARAMETER;
    if (NT_SUCCESS(Status))
    {
        Bits = ExAllocatePoolWithTag(PagedPool, Length, TAG_NTFS);
        Status = Bits ? NtfsVolumeReadBitmap(Volume, Query.StartingLcn.QuadPart, &FirstLcn, &Clusters, Bits, &Length)
                      : STATUS_INSUFFICIENT_RESOURCES;
    }
    NtfsUnlockVolumeMetadata(Control->VolCB);

    if (!NT_ERROR(Status))
    {
        Header.StartingLcn.QuadPart = FirstLcn;
        Header.BitmapSize.QuadPart = Clusters;
        Copy = NtfsReturnControlOutput(Control, &Header, HeaderLength, Bits, Length);
        Status = NT_SUCCESS(Copy) ? Status : Copy;
    }
    if (Bits)
        ExFreePoolWithTag(Bits, TAG_NTFS);
    return Status;
}

/* A reply ends with the last field of the extended data that fits, if more than its length fits */
static
ULONG
NtfsVolumeDataReplyLength(_In_ ULONG Length)
{
    static const UCHAR Ends[] =
    {
        RTL_SIZEOF_THROUGH_FIELD(NTFS_VOLUME_DATA_REPLY, Extended.MaxVolumeTrimByteCount),
        RTL_SIZEOF_THROUGH_FIELD(NTFS_VOLUME_DATA_REPLY, Extended.MaxVolumeTrimExtentCount),
        RTL_SIZEOF_THROUGH_FIELD(NTFS_VOLUME_DATA_REPLY, Extended.MaxDeviceTrimByteCount),
        RTL_SIZEOF_THROUGH_FIELD(NTFS_VOLUME_DATA_REPLY, Extended.MaxDeviceTrimExtentCount),
        RTL_SIZEOF_THROUGH_FIELD(NTFS_VOLUME_DATA_REPLY, Extended.LfsMinorVersion),
        RTL_SIZEOF_THROUGH_FIELD(NTFS_VOLUME_DATA_REPLY, Extended.LfsMajorVersion),
        RTL_SIZEOF_THROUGH_FIELD(NTFS_VOLUME_DATA_REPLY, Extended.BytesPerPhysicalSector),
        RTL_SIZEOF_THROUGH_FIELD(NTFS_VOLUME_DATA_REPLY, Extended.MinorVersion),
        RTL_SIZEOF_THROUGH_FIELD(NTFS_VOLUME_DATA_REPLY, Extended.MajorVersion),
    };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Ends); Index++)
    {
        if (Length >= Ends[Index])
            return Ends[Index];
    }
    return sizeof(NTFS_VOLUME_DATA_BUFFER);
}

NTSTATUS
NtfsGetVolumeData(_Inout_ PNTFS_CONTROL Control)
{
    PNtfsLogFileService Log;
    FILE_FS_SECTOR_SIZE_INFORMATION Sector;
    NtfsVolumeInformation Information;
    NTFS_VOLUME_DATA_REPLY Reply;
    NTSTATUS Status;

    if (Control->OutputLength < sizeof(Reply.Volume))
        return STATUS_BUFFER_TOO_SMALL;
    NtfsLockVolumeMetadata(Control->VolCB);
    Status = NtfsQueryLockedVolume(Control, &Information);
    NtfsUnlockVolumeMetadata(Control->VolCB);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Reply, sizeof(Reply));
    Reply.Volume.VolumeSerialNumber.QuadPart = Information.VolumeSerialNumber;
    Reply.Volume.NumberSectors.QuadPart = Information.NumberSectors;
    Reply.Volume.TotalClusters.QuadPart = Information.TotalClusters;
    Reply.Volume.FreeClusters.QuadPart = Information.FreeClusters;
    Reply.Volume.TotalReserved.QuadPart = Information.TotalReserved;
    Reply.Volume.BytesPerSector = Information.BytesPerSector;
    Reply.Volume.BytesPerCluster = Information.BytesPerCluster;
    Reply.Volume.BytesPerFileRecordSegment = Information.BytesPerFileRecordSegment;
    Reply.Volume.ClustersPerFileRecordSegment = Information.ClustersPerFileRecordSegment;
    Reply.Volume.MftValidDataLength.QuadPart = Information.MftValidDataLength;
    Reply.Volume.MftStartLcn.QuadPart = Information.MftStartLcn;
    Reply.Volume.Mft2StartLcn.QuadPart = Information.Mft2StartLcn;
    Reply.Volume.MftZoneStart.QuadPart = Information.MftZoneStart;
    Reply.Volume.MftZoneEnd.QuadPart = Information.MftZoneEnd;

    /* TODO: report the trim limits once FSCTL_FILE_LEVEL_TRIM is carried out; they stay zero */
    Control->Information = NtfsVolumeDataReplyLength(Control->OutputLength);
    Reply.Extended.ByteCount = (ULONG)Control->Information - sizeof(Reply.Volume);
    Reply.Extended.MajorVersion = Information.MajorVersion;
    Reply.Extended.MinorVersion = Information.MinorVersion;
    Reply.Extended.BytesPerPhysicalSector = Information.BytesPerSector;
    if (NT_SUCCESS(FsRtlGetSectorSizeInformation(Control->VolCB->StorageDevice, &Sector)))
        Reply.Extended.BytesPerPhysicalSector = Sector.PhysicalBytesPerSectorForPerformance;
    Log = NtfsVolumeGetLFS(Control->VolCB->DiskVolume);
    /* A log that was replayed or is new has no version yet and gets the first one */
    Reply.Extended.LfsMajorVersion = Reply.Extended.LfsMinorVersion = NTFS_FIRST_LFS_VERSION;
    if (Log && NtfsLogFileServiceGetClientMajorVersion(Log))
    {
        Reply.Extended.LfsMajorVersion = (USHORT)NtfsLogFileServiceGetClientMajorVersion(Log);
        Reply.Extended.LfsMinorVersion = (USHORT)NtfsLogFileServiceGetClientMinorVersion(Log);
    }
    RtlCopyMemory(Control->Output, &Reply, Control->Information);
    return STATUS_SUCCESS;
}

NTSTATUS
NtfsGetFileRecord(_Inout_ PNTFS_CONTROL Control)
{
    const ULONG HeaderLength = FIELD_OFFSET(NTFS_FILE_RECORD_OUTPUT_BUFFER, FileRecordBuffer);
    PNTFS_FILE_RECORD_OUTPUT_BUFFER Output = Control->Output;
    NtfsVolumeInformation Information;
    ULONGLONG Found;
    PUCHAR Record;
    ULONG Number, Length = 0;
    NTSTATUS Status;

    Status = NtfsRequireVolume(Control, STATUS_ACCESS_DENIED);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Control->InputLength < sizeof(NTFS_FILE_RECORD_INPUT_BUFFER) || Control->OutputLength < sizeof(*Output))
        return STATUS_BUFFER_TOO_SMALL;
    Number = ((PNTFS_FILE_RECORD_INPUT_BUFFER)Control->Input)->FileReferenceNumber.LowPart;

    NtfsLockVolumeMetadata(Control->VolCB);
    Status = NtfsQueryLockedVolume(Control, &Information);
    Length = NT_SUCCESS(Status) ? Information.BytesPerFileRecordSegment : 0;
    if (NT_SUCCESS(Status) && (!Length || Number >= Information.MftValidDataLength / Length))
        Status = STATUS_INVALID_PARAMETER;
    Record = NT_SUCCESS(Status) ? ExAllocatePoolWithTag(PagedPool, Length, TAG_NTFS) : NULL;
    if (Record)
        Status = NtfsMasterFileTableReadFileRecord(NtfsVolumeGetMft(Control->VolCB->DiskVolume), Number, &Found, Record,
                                                   &Length);
    else if (NT_SUCCESS(Status))
        Status = STATUS_INSUFFICIENT_RESOURCES;
    NtfsUnlockVolumeMetadata(Control->VolCB);

    if (NT_SUCCESS(Status))
    {
        Output->FileReferenceNumber.QuadPart = Found;
        Output->FileRecordLength = Length;
        if (Length > Control->OutputLength - HeaderLength)
        {
            Length = Control->OutputLength - HeaderLength;
            Status = STATUS_BUFFER_OVERFLOW;
        }
        RtlCopyMemory(Output->FileRecordBuffer, Record, Length);
        Control->Information = HeaderLength + Length;
    }
    if (Record)
        ExFreePoolWithTag(Record, TAG_NTFS);
    return Status;
}

NTSTATUS
NtfsIsVolumeDirty(_Inout_ PNTFS_CONTROL Control)
{
    USHORT Flags = 0;
    NTSTATUS Status;

    if (!Control->Output)
        return STATUS_INVALID_USER_BUFFER;
    if (Control->OutputLength < sizeof(ULONG) || !Control->FileCB->IsVolumeOpen)
        return STATUS_INVALID_PARAMETER;

    NtfsLockVolumeMetadata(Control->VolCB);
    Status = NtfsIsVolumeMounted(Control->VolumeDevice, IoGetCurrentIrpStackLocation(Control->Irp));
    if (NT_SUCCESS(Status))
        Status = NtfsVolumeQueryFlags(Control->VolCB->DiskVolume, &Flags);
    NtfsUnlockVolumeMetadata(Control->VolCB);
    if (NT_SUCCESS(Status))
    {
        *(PULONG)Control->Output = (Flags & VOL_DIRTY ? VOLUME_IS_DIRTY : 0) |
                                   (Flags & VOL_UPGRADE_ON_MNT ? VOLUME_UPGRADE_SCHEDULED : 0);
        Control->Information = sizeof(ULONG);
    }
    return Status;
}

NTSTATUS
NtfsMarkVolumeDirty(_Inout_ PNTFS_CONTROL Control)
{
    NTSTATUS Status = NtfsRequireVolume(Control, STATUS_ACCESS_DENIED);

    if (!NT_SUCCESS(Status))
        return Status;
    if (NtfsVolumeIsReadOnly(Control->VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;
    NtfsLockVolumeMetadata(Control->VolCB);
    Status = NtfsVolumeChangeStatus(Control->VolCB, Control->FileObject);
    if (NT_SUCCESS(Status))
        Status = NtfsVolumeSetFlags(Control->VolCB->DiskVolume, VOL_DIRTY | VOL_FULL_CHKDSK, 0);
    NtfsUnlockVolumeMetadata(Control->VolCB);
    return Status;
}
