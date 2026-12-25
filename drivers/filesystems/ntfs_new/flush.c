/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Commit NTFS file ranges and dispatch flush requests
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 *              Copyright 2026 xor2003 <xor2003@users.noreply.github.com>
 */

#include "ntfspch.h"

#ifdef ALLOC_PRAGMA
#pragma alloc_text(PAGE, NtfsFsdFlushBuffers)
#endif

static
NTSTATUS
NtfsFlushStatus(_In_ PVolumeContextBlock VolCB, _In_ NTSTATUS Status)
{
    if (NT_SUCCESS(Status) && ReadBooleanAcquire(&VolCB->DeviceRemoved))
        return STATUS_VOLUME_DISMOUNTED;
    return Status;
}

NTSTATUS
NtfsCommitFileRange(_In_ PVolumeContextBlock VolCB,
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
        if (ReadBooleanAcquire(&VolCB->DeviceRemoved))
            return STATUS_VOLUME_DISMOUNTED;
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
                if (ReadBooleanAcquire(&VolCB->DeviceRemoved))
                    return STATUS_VOLUME_DISMOUNTED;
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
                if (ReadBooleanAcquire(&VolCB->DeviceRemoved))
                    return STATUS_VOLUME_DISMOUNTED;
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

    if (ReadBooleanAcquire(&VolCB->DeviceRemoved))
        return STATUS_VOLUME_DISMOUNTED;
    if (Length)
    {
        Status = NtfsFlushStatus(VolCB, NtfsCommitFileRange(VolCB, FileCB, 0, StreamBytes));
        if (!NT_SUCCESS(Status))
            return Status;
        return NtfsDiskFlushRangeKm(VolCB->StorageDevice, Offset, Length);
    }

    Status = NtfsFlushStatus(VolCB, NtfsDiskFlushVolumeKm(VolCB->StorageDevice));
    if (NT_SUCCESS(Status) && Allocation)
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
    BOOLEAN WriteAcquired = FALSE;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN UsnMappedFlush = FALSE;

    if (!FileCB)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Complete;
    }

    if (ReadBooleanAcquire(&VolCB->DeviceRemoved) ||
        (FileCB->IsVolumeOpen && ReadBooleanAcquire(&FileCB->VolumeUnlocked)))
    {
        Status = STATUS_VOLUME_DISMOUNTED;
        goto Complete;
    }

    if (FileCB->IsVolumeOpen)
    {
        KeEnterCriticalRegion();
        Status = NtfsFlushVolume(VolCB, FALSE);
        KeLeaveCriticalRegion();
        goto Complete;
    }

    if (ReadBooleanAcquire(&VolCB->Dismounted) ||
        !ExAcquireRundownProtection(&VolCB->FileWrites))
    {
        Status = STATUS_VOLUME_DISMOUNTED;
        goto Complete;
    }
    WriteAcquired = TRUE;
    if (FileCB->FileRec && FileCB->StreamCB &&
        FileCB->RequestedType == TypeData &&
        !(FileCB->RequestedStream && FileCB->RequestedStream[0]) &&
        FileObject->SectionObjectPointer != NULL &&
        (FileObject->PrivateCacheMap == NULL ||
         FileObject->SectionObjectPointer->DataSectionObject != NULL))
    {
        UsnMappedFlush = TRUE;
    }

    /* Hold the file still so no new data lands while its pages are written. */
    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);

    Status = NtfsFlushStatus(VolCB, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && FileObject->SectionObjectPointer)
    {
        if (UsnMappedFlush)
            FileCB->UsnFlushMapped = TRUE;
        CcFlushCache(FileObject->SectionObjectPointer, NULL, 0, &IoStatus);
        if (UsnMappedFlush)
            FileCB->UsnFlushMapped = FALSE;
        Status = NtfsFlushStatus(VolCB, IoStatus.Status);
    }
    if (NT_SUCCESS(Status))
        Status = NtfsFlushStatus(VolCB, NtfsPersistPendingSize(VolCB, FileCB, FALSE));
    if (NT_SUCCESS(Status) && ReadAcquire(&FileCB->ArchivePending))
        Status = NtfsFlushStatus(VolCB, NtfsApplyPendingArchive(VolCB, FileCB));

    /* Metadata the library is holding back has to reach the disk too. */
    if (NT_SUCCESS(Status))
        Status = NtfsFlushFileMetadata(VolCB, FileCB);

    ExReleaseResourceLite(NtfsGetMainResource(FileCB));
    KeLeaveCriticalRegion();
    if (NT_SUCCESS(Status) && UsnMappedFlush)
        NtfsUsnPostChange(VolCB, FileCB, USN_REASON_DATA_OVERWRITE, NULL);

Complete:
    Status = NtfsFlushStatus(VolCB, Status);
    if (NT_SUCCESS(Status))
        Status = NtfsDiskFlushMediaKm(VolCB->StorageDevice);
    if (WriteAcquired)
        ExReleaseRundownProtection(&VolCB->FileWrites);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}
