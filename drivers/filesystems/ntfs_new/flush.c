/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Commit NTFS file ranges and dispatch flush requests
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 *              Copyright 2026 xor2003 <xor2003@users.noreply.github.com>
 */

#include "ntfspch.h"

#define NTFS_METADATA_MOVE_RETRIES 2

#ifdef ALLOC_PRAGMA
#pragma alloc_text(PAGE, NtfsFsdFlushBuffers)
#endif

static
NTSTATUS
NtfsFlushDataRange(_In_ PVolumeContextBlock VolCB,
                   _In_ PFileContextBlock FileCB,
                   _In_ ULONGLONG FileOffset,
                   _In_ ULONGLONG Length)
{
    NtfsRetrievalExtent Extent;
    ULONGLONG ReturnedStartingVcn;
    ULONGLONG ClusterSize;
    ULONGLONG Vcn;
    ULONGLONG EndVcn;
    ULONGLONG RunEndVcn;
    ULONGLONG DiskOffset;
    ULONGLONG RunLength;
    ULONG ExtentCount;
    ULONG Chunk;
    NTSTATUS Status;

    if (!Length)
        return STATUS_SUCCESS;
    if (!VolCB->StorageDevice || !VolCB->DiskVolume || !FileCB->FileRec ||
        FileOffset > ~(ULONGLONG)0 - Length)
        return STATUS_INVALID_PARAMETER;
    ClusterSize = (ULONGLONG)VolCB->BytesPerSector *
                  NtfsVolumeGetSectorsPerCluster(VolCB->DiskVolume);
    if (!ClusterSize)
        return STATUS_FILE_CORRUPT_ERROR;

    Vcn = FileOffset / ClusterSize;
    EndVcn = (FileOffset + Length - 1) / ClusterSize + 1;
    while (Vcn < EndVcn)
    {
        ExtentCount = 1;
        NtfsAcquireMetadata(VolCB);
        Status = NtfsFileRecordQueryRetrievalPointers(FileCB->FileRec,
                                                      FileCB->RequestedType,
                                                      FileCB->RequestedStream,
                                                      Vcn,
                                                      &ReturnedStartingVcn,
                                                      &Extent,
                                                      &ExtentCount);
        if (Status == STATUS_END_OF_FILE)
        {
            PAttribute Attribute = NtfsFileRecordGetAttribute(FileCB->FileRec,
                                                              FileCB->RequestedType,
                                                              FileCB->RequestedStream);
            if (Attribute && !Attribute->IsNonResident)
            {
                NtfsReleaseMetadata(VolCB);
                return NtfsDiskFlushVolumeKm(VolCB->StorageDevice);
            }
        }
        NtfsReleaseMetadata(VolCB);
        if (!NT_SUCCESS(Status) && Status != STATUS_BUFFER_OVERFLOW)
            return Status;
        if (ExtentCount != 1 || ReturnedStartingVcn > Vcn ||
            Extent.NextVcn <= Vcn || Extent.Lcn < -1)
            return STATUS_FILE_CORRUPT_ERROR;

        RunEndVcn = min(Extent.NextVcn, EndVcn);
        if (Extent.Lcn >= 0)
        {
            if ((ULONGLONG)Extent.Lcn > ~(ULONGLONG)0 / ClusterSize ||
                RunEndVcn - ReturnedStartingVcn > ~(ULONGLONG)0 / ClusterSize - (ULONGLONG)Extent.Lcn)
                return STATUS_FILE_CORRUPT_ERROR;
            DiskOffset = ((ULONGLONG)Extent.Lcn + (Vcn - ReturnedStartingVcn)) * ClusterSize;
            RunLength = (RunEndVcn - Vcn) * ClusterSize;
            while (RunLength != 0)
            {
                Chunk = (ULONG)min(RunLength, 0x40000000ULL);
                Status = NtfsDiskFlushRangeKm(VolCB->StorageDevice, DiskOffset, Chunk);
                if (!NT_SUCCESS(Status))
                    return Status;
                DiskOffset += Chunk;
                RunLength -= Chunk;
            }
        }
        Vcn = RunEndVcn;
    }

    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsFlushFileMetadata(_In_ PVolumeContextBlock VolCB,
                      _Inout_ PFileContextBlock FileCB)
{
    ULONGLONG Allocation = 0;
    ULONGLONG Offset = 0;
    ULONGLONG StreamBytes = 0;
    ULONG Length = 0;
    NTSTATUS Status;

    if (FileCB->FileRec)
    {
        ULONGLONG ClusterBytes;

        NtfsAcquireMetadata(VolCB);
        ClusterBytes = (ULONGLONG)VolCB->BytesPerSector *
                       NtfsVolumeGetSectorsPerCluster(VolCB->DiskVolume);
        Allocation = NtfsFileRecordGetAllocationSignature(FileCB->FileRec);
        if (Allocation && FileCB->RecordFlushArmed && Allocation == FileCB->FlushedAllocation &&
            NT_SUCCESS(NtfsFileRecordGetDiskRange(FileCB->FileRec, &Offset, &Length)) && Length &&
            NtfsFileRecordGetNumber(FileCB->FileRec) >= max((ULONGLONG)4, ClusterBytes / Length))
        {
            PAttribute Attribute = NtfsFileRecordGetAttribute(FileCB->FileRec,
                                                              FileCB->RequestedType,
                                                              FileCB->RequestedStream);
            if (!Attribute)
                Length = 0;
            else if (Attribute->IsNonResident)
                StreamBytes = Attribute->NonResident.AllocatedSize;
        }
        else
        {
            Length = 0;
        }
        NtfsReleaseMetadata(VolCB);
    }

    if (Length)
    {
        Status = NtfsFlushDataRange(VolCB, FileCB, 0, StreamBytes);
        if (!NT_SUCCESS(Status))
            return Status;
        return NtfsDiskFlushRangeKm(VolCB->StorageDevice, Offset, Length);
    }

    Status = NtfsDiskFlushVolumeKm(VolCB->StorageDevice);
    if (NT_SUCCESS(Status) && Allocation)
    {
        FileCB->RecordFlushArmed = TRUE;
        FileCB->FlushedAllocation = Allocation;
    }
    return Status;
}

NTSTATUS
NtfsCommitFileRange(_In_ PVolumeContextBlock VolCB,
                    _Inout_ PFileContextBlock FileCB,
                    _In_ ULONGLONG FileOffset,
                    _In_ ULONGLONG Length)
{
    ULONGLONG Allocation, ClusterBytes, Generation, Offset;
    ULONG RecordBytes = 0;
    ULONG RetriesLeft = NTFS_METADATA_MOVE_RETRIES;
    NTSTATUS Status;

    if (!Length)
        return STATUS_SUCCESS;
    if (!VolCB->StorageDevice || !VolCB->DiskVolume || !FileCB->FileRec ||
        FileOffset > ~(ULONGLONG)0 - Length)
        return STATUS_INVALID_PARAMETER;

    ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(FileCB)));
    NtfsAcquireMetadata(VolCB);
    Generation = VolCB->MetadataMoveGeneration;
    Allocation = NtfsFileRecordGetAllocationSignature(FileCB->FileRec);
    ClusterBytes = (ULONGLONG)VolCB->BytesPerSector * NtfsVolumeGetSectorsPerCluster(VolCB->DiskVolume);
    if (Allocation && FileCB->RecordFlushArmed && Allocation == FileCB->FlushedAllocation &&
        NT_SUCCESS(NtfsFileRecordGetDiskRange(FileCB->FileRec, &Offset, &RecordBytes)) && RecordBytes &&
        NtfsFileRecordGetNumber(FileCB->FileRec) >= max((ULONGLONG)4, ClusterBytes / RecordBytes))
    {
        PAttribute Attribute = NtfsFileRecordGetAttribute(FileCB->FileRec,
                                                          FileCB->RequestedType,
                                                          FileCB->RequestedStream);
        /* Extending initialized data can also dirty the gap and parent indexes. */
        if (!Attribute || !Attribute->IsNonResident || Attribute->Flags ||
            FileOffset + Length >= Attribute->NonResident.InitalizedDataSize)
            RecordBytes = 0;
    }
    else
    {
        RecordBytes = 0;
    }
    NtfsReleaseMetadata(VolCB);

    for (;;)
    {
        ULONGLONG CurrentGeneration;

        if (RecordBytes)
        {
            Status = NtfsFlushDataRange(VolCB, FileCB, FileOffset, Length);
            if (NT_SUCCESS(Status))
                Status = NtfsDiskFlushRangeKm(VolCB->StorageDevice, Offset, RecordBytes);
        }
        else
        {
            Status = NtfsDiskFlushVolumeKm(VolCB->StorageDevice);
        }
        if (NT_SUCCESS(Status))
            Status = NtfsDiskFlushMediaKm(VolCB->StorageDevice);

        NtfsAcquireMetadata(VolCB);
        CurrentGeneration = VolCB->MetadataMoveGeneration;
        NtfsReleaseMetadata(VolCB);
        if (!RecordBytes || Generation != CurrentGeneration)
            FileCB->RecordFlushArmed = FALSE;
        if (!NT_SUCCESS(Status))
            return Status;
        if (Generation == CurrentGeneration)
            break;
        if (!RetriesLeft)
            return STATUS_RETRY;
        --RetriesLeft;
        Generation = CurrentGeneration;
        RecordBytes = 0;
    }

    if (!RecordBytes && Allocation)
    {
        FileCB->RecordFlushArmed = TRUE;
        FileCB->FlushedAllocation = Allocation;
    }
    return Status;
}

_Function_class_(IRP_MJ_FLUSH_BUFFERS)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdFlushBuffers(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                    _Inout_ PIRP Irp)
{
    /* Overview:
     * Write all changes from buffer to disk.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-flush-buffers
     */
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PFileContextBlock FileCB = NtfsGetFileContext(FileObject);
    PVolumeContextBlock VolCB = (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!FileCB)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Complete;
    }

    if (FileCB->IsVolumeOpen)
    {
        KeEnterCriticalRegion();
        Status = NtfsFlushVolume(VolCB, FALSE);
        KeLeaveCriticalRegion();
        goto Complete;
    }

    /* Hold the file still so no new data lands while its pages are written. */
    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);

    if (FileObject->SectionObjectPointer)
    {
        CcFlushCache(FileObject->SectionObjectPointer, NULL, 0, &IoStatus);
        Status = IoStatus.Status;
    }
    if (NT_SUCCESS(Status))
        Status = NtfsPersistPendingSize(VolCB, FileCB, FALSE);
    if (NT_SUCCESS(Status) && ReadAcquire(&FileCB->ArchivePending))
        Status = NtfsApplyPendingArchive(VolCB, FileCB);

    /* Metadata the library is holding back has to reach the disk too. */
    if (NT_SUCCESS(Status))
        Status = NtfsFlushFileMetadata(VolCB, FileCB);

    ExReleaseResourceLite(NtfsGetMainResource(FileCB));
    KeLeaveCriticalRegion();

Complete:
    if (NT_SUCCESS(Status))
        Status = NtfsDiskFlushMediaKm(VolCB->StorageDevice);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}
