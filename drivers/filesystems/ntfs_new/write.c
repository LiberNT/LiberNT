/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the ntfs_new write APIs
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"

#define NTFS_CACHED_GROWTH_LIMIT     (64 * 1024 * 1024)
#define NTFS_WRITE_MAP_PIECE         (16 * 1024 * 1024)
#define NTFS_WRITE_AT_END            (-1LL)

typedef struct _NTFS_CACHED_GROWTH
{
    LONGLONG FileSize;
    LONGLONG AllocationSize;
    ULONGLONG ResidentSize;
    BOOLEAN ResidentSizeSet;
} NTFS_CACHED_GROWTH, *PNTFS_CACHED_GROWTH;

typedef struct _NTFS_WRITE_REQUEST
{
    PVolumeContextBlock Volume;
    PFileContextBlock File;
    PFILE_OBJECT FileObject;
    PIRP Irp;
    PUCHAR Buffer;              /* NULL for a locked buffer that is mapped in pieces */
    LARGE_INTEGER Offset;
    ULONG Length;
    BOOLEAN Paging;
    BOOLEAN Uncached;
    BOOLEAN WriteThrough;
    BOOLEAN ViewFlush;
    BOOLEAN SizesUnchanged;     /* the transfer stayed inside the valid data */
    BOOLEAN Promoted;           /* the transfer moved resident data to clusters */
    BOOLEAN PartlyWritten;
    NTSTATUS PromotionFlush;
    LONGLONG OldSize;
    LONGLONG OldAllocation;
    ULONG UsnReason;
} NTFS_WRITE_REQUEST, *PNTFS_WRITE_REQUEST;

typedef struct _NTFS_DIRECT_WRITE
{
    ULONGLONG OldDataSize;
    ULONGLONG OldAllocation;
    BOOLEAN Grown;
    BOOLEAN Extending;
    BOOLEAN Mapped;
    NTFS_DIRECT_IO_MAP Map;
} NTFS_DIRECT_WRITE, *PNTFS_DIRECT_WRITE;

/* A non-cached write that extends the stream, or a paging write past a size still pending on disk, records its size first so the transfer can run outside the volume lock */
static
NTSTATUS
NtfsGrowForDirectWrite(_In_ PVolumeContextBlock VolCB,
                       _In_ PFileContextBlock FileCB,
                       _In_ BOOLEAN PagingIo,
                       _In_ ULONGLONG FileOffset,
                       _In_ ULONGLONG EndOffset,
                       _Out_ PULONGLONG OldDataSize,
                       _Out_ PULONGLONG OldAllocation,
                       _Out_ PBOOLEAN Grown)
{
    PAttribute Attribute;
    NTSTATUS Status;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    ASSERT(PagingIo || ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(FileCB)));
    ASSERT(FileCB->StreamCB != NULL);
    ASSERT(ExIsResourceAcquiredSharedLite(&FileCB->StreamCB->PagingIoResource));
    ASSERT(FileOffset < EndOffset);

    *OldDataSize = 0;
    *OldAllocation = 0;
    *Grown = FALSE;
    if (FileCB->StreamCB->DirectExtending || FileCB->StreamCB->Deleted)
        return STATUS_SUCCESS;
    if (PagingIo && EndOffset > (ULONGLONG)NtfsGetCommonFcbHeader(FileCB)->FileSize.QuadPart)
        return STATUS_SUCCESS;
    Attribute = NtfsFileRecordGetAttribute(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream);
    if (!Attribute ||
        !Attribute->IsNonResident ||
        Attribute->Flags != 0 ||
        EndOffset <= Attribute->NonResident.DataSize ||
        (FileOffset > Attribute->NonResident.InitalizedDataSize &&
         (!PagingIo || EndOffset > Attribute->NonResident.AllocatedSize)))
    {
        return STATUS_SUCCESS;
    }

    *OldDataSize = Attribute->NonResident.DataSize;
    *OldAllocation = Attribute->NonResident.AllocatedSize;
    Status = NtfsFileRecordSetWriteSize(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream, EndOffset, *OldAllocation);
    if (!NT_SUCCESS(Status))
        return Status;
    InterlockedIncrement(&VolCB->DirGeneration);
    *Grown = TRUE;
    return STATUS_SUCCESS;
}

static
VOID
NtfsUndoDirectGrowthLocked(_In_ PVolumeContextBlock VolCB,
                           _In_ PFileContextBlock FileCB,
                           _In_ ULONGLONG OldDataSize,
                           _In_ ULONGLONG OldAllocation)
{
    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(FileCB)));

    if ((FileCB->StreamCB && FileCB->StreamCB->Deleted) || !NT_SUCCESS(NtfsRefreshDirectoryRecord(VolCB, FileCB)))
        return;
    if (NT_SUCCESS(NtfsFileRecordSetWriteSize(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream, OldDataSize, OldAllocation)))
        InterlockedIncrement(&VolCB->DirGeneration);
}

static
NTSTATUS
NtfsEndDirectExtendLocked(_In_ PVolumeContextBlock VolCB,
                          _In_ PFileContextBlock FileCB,
                          _In_ PStreamContextBlock StreamCB,
                          _In_ ULONGLONG EndOffset,
                          _In_ NTSTATUS WriteStatus)
{
    PAttribute Attribute;
    ULONGLONG ValidEnd;
    NTSTATUS Status = WriteStatus;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    ASSERT(StreamCB->DirectExtending);
    ASSERT(ExIsResourceAcquiredSharedLite(&StreamCB->PagingIoResource));
    if (NT_SUCCESS(Status) && EndOffset && !StreamCB->Deleted)
    {
        ULONGLONG Offset;
        ULONG Size;
        Attribute = NtfsFileRecordGetAttribute(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream);
        if (Attribute && NT_SUCCESS(NtfsGetAttributeRecordRange(FileCB->FileRec, Attribute, &Offset, &Size)))
            NtfsReadAheadMetadata(VolCB, Offset, Size);
        Status = StreamCB->Deleted ? STATUS_SUCCESS : NtfsRefreshDirectoryRecord(VolCB, FileCB);
        if (NT_SUCCESS(Status) && !StreamCB->Deleted)
        {
            Attribute = NtfsFileRecordGetAttribute(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream);
            if (!Attribute || !Attribute->IsNonResident)
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
            }
            else
            {
                ValidEnd = min(EndOffset, Attribute->NonResident.DataSize);
                if (ValidEnd > Attribute->NonResident.InitalizedDataSize)
                {
                    Status = NtfsFileRecordSetFileValidDataLength(FileCB->FileRec, FileCB->RequestedType,
                                                                  FileCB->RequestedStream, ValidEnd);
                }
            }
        }
    }
    StreamCB->DirectExtending = FALSE;
    KeSetEvent(&StreamCB->DirectExtendDone, IO_NO_INCREMENT, FALSE);
    return Status;
}

static
NTSTATUS
NtfsWritePagingRuns(_In_ PVolumeContextBlock VolCB, _In_ PFileContextBlock FileCB, _In_ ULONGLONG Offset,
                    _In_reads_bytes_(Length) PUCHAR Buffer, _In_ ULONG Length, _Out_ PBOOLEAN Handled)
{
    PStreamContextBlock Stream = FileCB->StreamCB;
    PAttribute Attribute;
    struct DataRun *Runs;
    ULONGLONG Valid;
    NTSTATUS Status;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    ASSERT(ExIsResourceAcquiredSharedLite(&Stream->PagingIoResource));
    ASSERT(!Stream->DirectExtending);
    ASSERT(!Stream->Deleted);

    *Handled = FALSE;
    Attribute = NtfsFileRecordGetAttribute(FileCB->FileRec, TypeData, FileCB->RequestedStream);
    if (!Attribute || !Attribute->IsNonResident || Attribute->Flags || Offset > Attribute->NonResident.DataSize ||
        Length > Attribute->NonResident.DataSize - Offset)
        return STATUS_SUCCESS;
    Valid = Attribute->NonResident.InitalizedDataSize;

    if (FileCB->RequestedStream || NtfsFileRecordGetAttribute(FileCB->FileRec, TypeReparsePoint, NULL))
        return STATUS_SUCCESS;

    Runs = NtfsFileRecordSnapshotRuns(FileCB->FileRec, Attribute);
    if (!Runs)
        return STATUS_SUCCESS;
    *Handled = TRUE;
    Stream->DirectExtending = TRUE;
    KeClearEvent(&Stream->DirectExtendDone);
    NtfsReleaseMetadata(VolCB);
    ASSERT(!ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource));
    Status = NtfsWriteAndFreeRunSnapshot(VolCB->DiskVolume, Runs, min(Valid, Offset), Offset, Buffer, Length, NULL);
    NtfsAcquireMetadata(VolCB);
    return NtfsEndDirectExtendLocked(VolCB, FileCB, Stream, Offset + Length > Valid ? Offset + Length : 0, Status);
}

static
VOID
NtfsUndoCachedGrowth(_In_ PVolumeContextBlock VolCB,
                     _In_ PFileContextBlock FileCB,
                     _In_ PFILE_OBJECT FileObj,
                     _In_ PNTFS_CACHED_GROWTH Growth)
{
    PFSRTL_ADVANCED_FCB_HEADER Header = NtfsGetCommonFcbHeader(FileCB);
    LONGLONG Allocation = Header->AllocationSize.QuadPart;
    NTSTATUS Status;

    if (Growth->ResidentSizeSet)
    {
        NtfsAcquireMetadata(VolCB);
        Status = NtfsRefreshDirectoryRecord(VolCB, FileCB);
        if (NT_SUCCESS(Status))
        {
            Status = NtfsFileRecordSetFileDataSize(FileCB->FileRec, FileCB->RequestedType,
                                                   FileCB->RequestedStream, Growth->ResidentSize);
            InterlockedIncrement(&VolCB->DirGeneration);
        }
        NtfsReleaseMetadata(VolCB);
        if (NT_SUCCESS(Status))
            Allocation = Growth->AllocationSize;
    }

    ExAcquireResourceExclusiveLite(NtfsGetPagingIoResource(FileCB), TRUE);
    Header->FileSize.QuadPart = Growth->FileSize;
    Header->AllocationSize.QuadPart = Allocation;
    ExReleaseResourceLite(NtfsGetPagingIoResource(FileCB));

    if (FileObj->PrivateCacheMap != NULL)
        (VOID)NtfsSetCacheSizes(FileObj, Header);
}

/* FALSE: the cache cannot take the write and the uncached path does it. TRUE with a failure: the file has its old size and the write ends */
static
BOOLEAN
NtfsGrowForCachedWrite(_In_ PVolumeContextBlock VolCB,
                       _In_ PFileContextBlock FileCB,
                       _In_ PFILE_OBJECT FileObj,
                       _In_ LONGLONG EndOffset,
                       _Out_ PNTFS_CACHED_GROWTH Growth,
                       _Out_ PNTSTATUS Status)
{
    PFSRTL_ADVANCED_FCB_HEADER Header = NtfsGetCommonFcbHeader(FileCB);
    LONGLONG Allocation = Header->AllocationSize.QuadPart;
    PAttribute DataAttribute;
    LONGLONG Target;
    BOOLEAN SizePersisted = FALSE;

    *Status = STATUS_SUCCESS;
    RtlZeroMemory(Growth, sizeof(*Growth));
    Growth->FileSize = Header->FileSize.QuadPart;
    Growth->AllocationSize = Allocation;

    if (EndOffset > Allocation)
    {
        Target = Allocation + ((Allocation < NTFS_CACHED_GROWTH_LIMIT) ? Allocation : NTFS_CACHED_GROWTH_LIMIT);
        if (Target < EndOffset)
            Target = EndOffset;

        NtfsAcquireMetadata(VolCB);
        *Status = NtfsRefreshDirectoryRecord(VolCB, FileCB);
        if (!NT_SUCCESS(*Status))
        {
            NtfsReleaseMetadata(VolCB);
            return FALSE;
        }
        DataAttribute = NtfsFileRecordGetAttribute(FileCB->FileRec, FileCB->RequestedType,
                                                   FileCB->RequestedStream);
        if (DataAttribute && DataAttribute->IsNonResident && (DataAttribute->Flags & ATTR_COMPRESSION_MASK))
        {
            NtfsReleaseMetadata(VolCB);
            return FALSE;
        }
        if (EndOffset <= PAGE_SIZE &&
            (Allocation == 0 || (DataAttribute && !DataAttribute->IsNonResident)))
        {
            if (DataAttribute && !DataAttribute->IsNonResident)
                Growth->ResidentSize = DataAttribute->Resident.DataLength;
            *Status = NtfsFileRecordSetFileDataSize(FileCB->FileRec, FileCB->RequestedType,
                                                    FileCB->RequestedStream, EndOffset);
            SizePersisted = NT_SUCCESS(*Status);
            FileCB->StampedBasicChanges = FileCB->StreamCB->BasicChanges;
            Growth->ResidentSizeSet = SizePersisted;
        }
        else
        {
            *Status = NtfsFileRecordSetFileAllocationSize(FileCB->FileRec, FileCB->RequestedType,
                                                          FileCB->RequestedStream, Target);
        }
        if (NT_SUCCESS(*Status))
        {
            DataAttribute = NtfsFileRecordGetAttribute(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream);
            if (DataAttribute)
            {
                Allocation = DataAttribute->IsNonResident
                    ? (LONGLONG)NtfsAttributeGetPhysicalAllocationSize(DataAttribute)
                    : DataAttribute->Resident.DataLength;
            }
            if (!SizePersisted && Allocation > EndOffset)
                InterlockedExchange(&FileCB->StreamCB->TrimOnClose, TRUE);
            InterlockedIncrement(&VolCB->DirGeneration);
        }
        NtfsReleaseMetadata(VolCB);
        if (Allocation < EndOffset)
            return FALSE;
        if (SizePersisted)
            FileCB->WriteTimesStamped = TRUE;
    }

    ExAcquireResourceExclusiveLite(NtfsGetPagingIoResource(FileCB), TRUE);
    Header->AllocationSize.QuadPart = Allocation;
    if (Header->FileSize.QuadPart < EndOffset)
        Header->FileSize.QuadPart = EndOffset;
    WriteBooleanRelease(&FileCB->StreamCB->SizePending, !SizePersisted);
    ExReleaseResourceLite(NtfsGetPagingIoResource(FileCB));

    *Status = FileObj->PrivateCacheMap != NULL ? NtfsSetCacheSizes(FileObj, Header) : STATUS_SUCCESS;
    if (!NT_SUCCESS(*Status))
    {
        NtfsUndoCachedGrowth(VolCB, FileCB, FileObj, Growth);
        return TRUE;
    }
    InterlockedOr((volatile LONG *)&FileObj->Flags, FO_FILE_SIZE_CHANGED);
    FileCB->NotifyFilter |= FILE_NOTIFY_CHANGE_SIZE;
    return TRUE;
}

NTSTATUS
NtfsPersistPendingSize(_In_ PVolumeContextBlock VolCB,
                       _In_ PFileContextBlock FileCB, _In_ BOOLEAN LastHandle)
{
    PFSRTL_ADVANCED_FCB_HEADER Header;
    PAttribute DataAttribute;
    NTSTATUS Status = STATUS_SUCCESS;
    LONGLONG Allocation = -1;
    LONGLONG FileSize;
    BOOLEAN Trim;

    if (!FileCB->StreamCB || !FileCB->FileRec ||
        (!ReadBooleanAcquire(&FileCB->StreamCB->SizePending) && !(LastHandle && ReadAcquire(&FileCB->StreamCB->TrimOnClose))))
        return STATUS_SUCCESS;
    ASSERT(ExIsResourceAcquiredSharedLite(NtfsGetMainResource(FileCB)));

    Header = NtfsGetCommonFcbHeader(FileCB);
    ExAcquireResourceExclusiveLite(NtfsGetPagingIoResource(FileCB), TRUE);
    NtfsAcquireMetadata(VolCB);
    if (ReadBooleanAcquire(&VolCB->Dismounted))
    {
        NtfsReleaseMetadata(VolCB);
        ExReleaseResourceLite(NtfsGetPagingIoResource(FileCB));
        return STATUS_VOLUME_DISMOUNTED;
    }

    if (FileCB->StreamCB->Deleted || (!FileCB->StreamCB->SizePending && !LastHandle))
    {
        /* another uncached read has written the size meanwhile, or the file is gone */
        NtfsReleaseMetadata(VolCB);
        ExReleaseResourceLite(NtfsGetPagingIoResource(FileCB));
        return STATUS_SUCCESS;
    }
    FileSize = Header->FileSize.QuadPart;
    Status = NtfsRefreshDirectoryRecord(VolCB, FileCB);
    if (!NT_SUCCESS(Status))
    {
        NtfsReleaseMetadata(VolCB);
        ExReleaseResourceLite(NtfsGetPagingIoResource(FileCB));
        return Status;
    }
    /* The write that grew the file marked it; an attribute cleared since then stays cleared */
    (void)NtfsFileRecordSetAutomaticTimestampMask(FileCB->FileRec,
                                                  FileCB->AutomaticTimestampMask & ~NTFS_BASIC_INFO_FILE_ATTRIBUTES);
    Trim = LastHandle && !ReadAcquire(&FileCB->StreamCB->UncleanCount) && ReadAcquire(&FileCB->StreamCB->TrimOnClose);
    DataAttribute = NtfsFileRecordGetAttribute(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream);
    if (DataAttribute && DataAttribute->IsNonResident)
    {
        if (DataAttribute->NonResident.DataSize != (ULONGLONG)FileSize)
        {
            Status = NtfsFileRecordSetWriteSize(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream,
                                                (ULONGLONG)FileSize, Trim ? 0 : DataAttribute->NonResident.AllocatedSize);
        }
        else if (Trim && !(DataAttribute->Flags & ~ATTR_COMPRESSED) && DataAttribute->NonResident.AllocatedSize > (ULONGLONG)FileSize &&
                 DataAttribute->NonResident.AllocatedSize - FileSize >=
                     (ULONGLONG)VolCB->BytesPerSector * NtfsVolumeGetSectorsPerCluster(VolCB->DiskVolume))
        {
            Status = NtfsFileRecordSetFileAllocationSize(FileCB->FileRec, FileCB->RequestedType,
                                                         FileCB->RequestedStream, (ULONGLONG)FileSize);
        }
        DataAttribute = NtfsFileRecordGetAttribute(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream);
        if (NT_SUCCESS(Status) && DataAttribute)
            Allocation = DataAttribute->IsNonResident ? NtfsGetCachedAllocation(DataAttribute)
                                                      : DataAttribute->Resident.DataLength;
        if (NT_SUCCESS(Status))
            InterlockedIncrement(&VolCB->DirGeneration);
    }
    else if (FileCB->StreamCB->SizePending)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
    }
    if (NT_SUCCESS(Status) && Trim)
        InterlockedExchange(&FileCB->StreamCB->TrimOnClose, FALSE);
    (void)NtfsFileRecordSetAutomaticTimestampMask(FileCB->FileRec, FileCB->AutomaticTimestampMask);
    if (NT_SUCCESS(Status))
    {
        if (Allocation >= FileSize)
            Header->AllocationSize.QuadPart = Allocation;
        WriteBooleanRelease(&FileCB->StreamCB->SizePending, FALSE);
    }
    NtfsReleaseMetadata(VolCB);
    ExReleaseResourceLite(NtfsGetPagingIoResource(FileCB));
    return Status;
}

NTSTATUS
NtfsApplyPendingArchive(_In_ PVolumeContextBlock VolCB,
                        _Inout_ PFileContextBlock FileCB)
{
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    ASSERT(FileCB->StreamCB != NULL);
    ASSERT(FileCB->FileRec != NULL);
    ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(FileCB)));
    if (!InterlockedExchange(&FileCB->ArchivePending, FALSE))
        return STATUS_SUCCESS;

    NtfsAcquireMetadata(VolCB);
    if (!VolCB->Dismounted && !FileCB->StreamCB->Deleted)
    {
        Status = NtfsRefreshDirectoryRecord(VolCB, FileCB);
        if (NT_SUCCESS(Status))
            Status = NtfsFileRecordUpdateAutomaticTimestamps(FileCB->FileRec, NTFS_BASIC_INFO_FILE_ATTRIBUTES);
        if (NT_SUCCESS(Status))
            InterlockedIncrement(&VolCB->DirGeneration);
    }
    NtfsReleaseMetadata(VolCB);
    if (!NT_SUCCESS(Status))
        InterlockedExchange(&FileCB->ArchivePending, TRUE);
    return Status;
}

static
BOOLEAN
NtfsIsStreamCached(_In_ PFILE_OBJECT FileObject)
{
    PSECTION_OBJECT_POINTERS Sections = FileObject->SectionObjectPointer;

    return Sections != NULL && (Sections->SharedCacheMap != NULL || Sections->DataSectionObject != NULL);
}

static
VOID
NtfsStampCachedWrite(_In_ PVolumeContextBlock VolCB,
                     _In_ PFileContextBlock FileCB)
{
    LONG BasicChanges;
    NTSTATUS Status;

    ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
    NtfsAcquireMetadata(VolCB);
    BasicChanges = ReadAcquire(&FileCB->StreamCB->BasicChanges);
    if (!FileCB->WriteTimesStamped || FileCB->StampedBasicChanges != BasicChanges)
    {
        Status = NtfsRefreshDirectoryRecord(VolCB, FileCB);
        if (NT_SUCCESS(Status))
            Status = NtfsFileRecordUpdateAutomaticTimestamps(
                FileCB->FileRec,
                NTFS_BASIC_INFO_LAST_WRITE_TIME | NTFS_BASIC_INFO_CHANGE_TIME | NTFS_BASIC_INFO_FILE_ATTRIBUTES);
        if (NT_SUCCESS(Status))
        {
            InterlockedIncrement(&VolCB->DirGeneration);
            FileCB->WriteTimesStamped = TRUE;
            FileCB->StampedBasicChanges = BasicChanges;
        }
    }
    NtfsReleaseMetadata(VolCB);
    ExReleaseResourceLite(NtfsGetMainResource(FileCB));
}

static
BOOLEAN
NtfsCachedWrite(_In_ PVolumeContextBlock VolCB,
                _In_ PFileContextBlock FileCB,
                _In_ PFILE_OBJECT FileObj,
                _In_ PIRP Irp,
                _In_ PVOID Buffer,
                _In_ ULONG Length,
                _Inout_ PLARGE_INTEGER ByteOffset,
                _Out_ PNTSTATUS Status)
{
    PFSRTL_ADVANCED_FCB_HEADER Header = NtfsGetCommonFcbHeader(FileCB);
    BOOLEAN WriteToEof = ByteOffset->QuadPart == NTFS_WRITE_AT_END;
    LARGE_INTEGER Offset = *ByteOffset;
    LONGLONG EndOffset;
    LONGLONG OldSize;
    NTFS_CACHED_GROWTH Growth;
    BOOLEAN Extending;
    BOOLEAN Stamp;

    if ((!WriteToEof && ByteOffset->QuadPart < 0) || !CcCanIWrite(FileObj, Length, TRUE, FALSE))
        return FALSE;

    KeEnterCriticalRegion();
    if (WriteToEof)
    {
        ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
        Offset.QuadPart = Header->FileSize.QuadPart;
        ASSERT(Offset.QuadPart >= 0);
    }
    else
    {
        ExAcquireResourceSharedLite(NtfsGetMainResource(FileCB), TRUE);
    }
    EndOffset = Offset.QuadPart + Length;
    OldSize = Header->FileSize.QuadPart;
    Extending = EndOffset > Header->ValidDataLength.QuadPart;
    if (Extending)
    {
        if (!WriteToEof)
        {
            ExReleaseResourceLite(NtfsGetMainResource(FileCB));
            ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
            OldSize = Header->FileSize.QuadPart;
        }
        ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(FileCB)));
        if (!FileCB->StreamCB ||
            FileCB->StreamCB->Deleted ||
            !NtfsGrowForCachedWrite(VolCB, FileCB, FileObj, EndOffset, &Growth, Status))
        {
            ExReleaseResourceLite(NtfsGetMainResource(FileCB));
            KeLeaveCriticalRegion();
            return FALSE;
        }
        if (!NT_SUCCESS(*Status))
        {
            ExReleaseResourceLite(NtfsGetMainResource(FileCB));
            KeLeaveCriticalRegion();
            return TRUE;
        }
    }

    _SEH2_TRY
    {
        if (FileObj->PrivateCacheMap == NULL)
            NtfsInitializeStreamCache(FileCB, FileObj);
        *Status = CcCopyWrite(FileObj, &Offset, Length, TRUE, Buffer) ? STATUS_SUCCESS
                                                                       : STATUS_CANT_WAIT;
    }
    _SEH2_EXCEPT(FsRtlIsNtstatusExpected(_SEH2_GetExceptionCode()) ?
                 EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    {
        *Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(*Status) && Extending)
        NtfsUndoCachedGrowth(VolCB, FileCB, FileObj, &Growth);
    if (NT_SUCCESS(*Status))
    {
        if (EndOffset > Header->ValidDataLength.QuadPart)
            Header->ValidDataLength.QuadPart = EndOffset;
        InterlockedOr((volatile LONG *)&FileObj->Flags, FO_FILE_MODIFIED);
        FileCB->NotifyFilter |= FILE_NOTIFY_CHANGE_LAST_WRITE;
        InterlockedExchange(&FileCB->ArchivePending, TRUE);
        Irp->IoStatus.Information = Length;
    }

    Stamp = NT_SUCCESS(*Status) &&
            (!FileCB->WriteTimesStamped || FileCB->StampedBasicChanges != ReadAcquire(&FileCB->StreamCB->BasicChanges));
    ExReleaseResourceLite(NtfsGetMainResource(FileCB));
    if (Stamp)
        NtfsStampCachedWrite(VolCB, FileCB);

    KeLeaveCriticalRegion();
    *ByteOffset = Offset;
    if (NT_SUCCESS(*Status))
        NtfsUsnPostChange(VolCB, FileCB, NtfsUsnWriteReason(FileCB, Offset.QuadPart, Length, OldSize), NULL);
    return TRUE;
}

static
VOID
NtfsUpdateStreamCache(_In_ PFileContextBlock FileCB, _In_ PFILE_OBJECT FileObj,
                      _In_ PLARGE_INTEGER ByteOffset, _In_ PVOID Buffer, _In_ ULONG Length)
{
    LARGE_INTEGER Offset = *ByteOffset;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(FileCB)));
    ASSERT(Offset.QuadPart >= 0);

    _SEH2_TRY
    {
        if (FileObj->PrivateCacheMap == NULL)
            NtfsInitializeStreamCache(FileCB, FileObj);
        (void)CcCopyWrite(FileObj, &Offset, Length, TRUE, Buffer);
    }
    _SEH2_EXCEPT(FsRtlIsNtstatusExpected(_SEH2_GetExceptionCode()) ?
                 EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    {
    }
    _SEH2_END;
}

static
NTSTATUS
NtfsFlushWriteThroughRecord(_In_ PVolumeContextBlock VolCB, _In_ PFileContextBlock FileCB, _In_ BOOLEAN VolumeMetadata)
{
    ULONGLONG Generation, Offset = 0;
    ULONG Size = 0;
    ULONGLONG ClusterBytes = (ULONGLONG)VolCB->BytesPerSector * NtfsVolumeGetSectorsPerCluster(VolCB->DiskVolume);
    NTSTATUS Status;
    BOOLEAN WholeVolume;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetPagingIoResource(FileCB)));
    do
    {
        Generation = VolCB->MetadataMoveGeneration;
        WholeVolume = VolumeMetadata;
        if (!WholeVolume)
        {
            Status = NtfsFileRecordGetDiskRange(FileCB->FileRec, &Offset, &Size);
            if (!NT_SUCCESS(Status) && Status != STATUS_NOT_IMPLEMENTED)
                return Status;
            ASSERT(!NT_SUCCESS(Status) || Size != 0);
            WholeVolume = Status == STATUS_NOT_IMPLEMENTED ||
                          NtfsFileRecordGetNumber(FileCB->FileRec) < max((ULONGLONG)4, ClusterBytes / Size);
        }
        NtfsReleaseMetadata(VolCB);
        ASSERT(!ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource));
        Status = WholeVolume ? NtfsDiskFlushVolumeKm(VolCB->StorageDevice)
                             : NtfsDiskFlushRangeKm(VolCB->StorageDevice, Offset, Size);
        if (NT_SUCCESS(Status))
            Status = NtfsDiskFlushMediaKm(VolCB->StorageDevice);
        NtfsAcquireMetadata(VolCB);
    } while (NT_SUCCESS(Status) && Generation != VolCB->MetadataMoveGeneration);
    return Status;
}

static
BOOLEAN
NtfsWriteUnalignedThroughLocked(_In_ PVolumeContextBlock VolCB, _In_ PFileContextBlock FileCB,
                                _In_ ULONGLONG Offset, _In_ ULONG Length, _In_reads_bytes_(Length) PUCHAR Buffer,
                                _Out_ PNTSTATUS Status)
{
    PStreamContextBlock Stream = FileCB->StreamCB;
    PAttribute Attribute;
    struct DataRun *Runs;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    ASSERT(ExIsResourceAcquiredExclusiveLite(&Stream->PagingIoResource));
    *Status = NtfsRefreshDirectoryRecord(VolCB, FileCB);
    if (Stream->Deleted)
        *Status = STATUS_FILE_DELETED;
    if (!NT_SUCCESS(*Status))
        return TRUE;

    Attribute = NtfsFileRecordGetAttribute(FileCB->FileRec, TypeData, FileCB->RequestedStream);
    if (!Attribute || !Attribute->IsNonResident || Attribute->Flags ||
        Offset > Attribute->NonResident.InitalizedDataSize || Length > Attribute->NonResident.InitalizedDataSize - Offset ||
        NtfsFileRecordGetAttribute(FileCB->FileRec, TypeReparsePoint, NULL))
    {
        return FALSE;
    }

    Runs = NtfsFileRecordSnapshotRuns(FileCB->FileRec, Attribute);
    if (!Runs)
    {
        *Status = STATUS_FILE_CORRUPT_ERROR;
        return TRUE;
    }

    ASSERT(!Stream->DirectExtending);
    NtfsReleaseMetadata(VolCB);
    ASSERT(!ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource));
    *Status = NtfsWriteAndFreeRunSnapshot(VolCB->DiskVolume, Runs, Offset, Offset, Buffer, Length, NtfsWriteDiskRangeKm);
    NtfsAcquireMetadata(VolCB);
    if (NT_SUCCESS(*Status))
    {
        *Status = NtfsRefreshDirectoryRecord(VolCB, FileCB);
        if (NT_SUCCESS(*Status))
            *Status = NtfsFileRecordUpdateAutomaticTimestamps(
                FileCB->FileRec,
                NTFS_BASIC_INFO_LAST_WRITE_TIME | NTFS_BASIC_INFO_CHANGE_TIME | NTFS_BASIC_INFO_FILE_ATTRIBUTES);
        if (NT_SUCCESS(*Status) && !FileCB->RequestedStream)
            InterlockedIncrement(&VolCB->DirGeneration);
    }
    if (NT_SUCCESS(*Status))
        *Status = NtfsFlushWriteThroughRecord(VolCB, FileCB, FALSE);
    return TRUE;
}

static
BOOLEAN
NtfsWriteUnalignedThrough(_In_ PVolumeContextBlock VolCB, _In_ PFileContextBlock FileCB,
                          _In_ ULONGLONG Offset, _In_ ULONG Length, _In_reads_bytes_(Length) PUCHAR Buffer,
                          _Out_ PNTSTATUS Status)
{
    PStreamContextBlock Stream = FileCB->StreamCB;
    BOOLEAN Handled;

    ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(FileCB)));
    ASSERT(Length && VolCB->BytesPerSector);
    ASSERT(Offset % VolCB->BytesPerSector || Length % VolCB->BytesPerSector);
    if (!Stream || FileCB->RequestedType != TypeData ||
        Offset > (ULONGLONG)NtfsGetCommonFcbHeader(FileCB)->ValidDataLength.QuadPart ||
        Length > (ULONGLONG)NtfsGetCommonFcbHeader(FileCB)->ValidDataLength.QuadPart - Offset)
        return FALSE;

    ExAcquireResourceExclusiveLite(&Stream->PagingIoResource, TRUE);
    NtfsAcquireMetadata(VolCB);
    Handled = NtfsWriteUnalignedThroughLocked(VolCB, FileCB, Offset, Length, Buffer, Status);
    NtfsReleaseMetadata(VolCB);
    ExReleaseResourceLite(&Stream->PagingIoResource);
    return Handled;
}

/* The place on the device of a write to valid data that one extent of an ordinary stream holds */
static
BOOLEAN
NtfsDirectWriteFindExtent(_In_ PVolumeContextBlock VolCB,
                          _In_ PFileContextBlock FileCB,
                          _In_ ULONGLONG FileOffset,
                          _In_ ULONG Length,
                          _In_ ULONGLONG ClusterSize,
                          _Out_ PULONGLONG DiskOffset)
{
    ULONGLONG StartingVcn = FileOffset / ClusterSize;
    ULONGLONG InCluster = FileOffset % ClusterSize;
    ULONGLONG ReturnedStartingVcn;
    ULONGLONG Available;
    ULONGLONG Cluster;
    NtfsRetrievalExtent Extent;
    PAttribute Attribute;
    ULONG ExtentCount = 1;
    NTSTATUS Status;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    *DiskOffset = 0;
    if (!NT_SUCCESS(NtfsRefreshDirectoryRecord(VolCB, FileCB)))
        return FALSE;

    Attribute = NtfsFileRecordGetAttribute(FileCB->FileRec, TypeData, FileCB->RequestedStream);
    if (!Attribute ||
        !Attribute->IsNonResident ||
        (Attribute->Flags & (ATTR_COMPRESSION_MASK | ATTR_ENCRYPTED | ATTR_SPARSE)) ||
        FileOffset + Length > Attribute->NonResident.InitalizedDataSize ||
        NtfsFileRecordGetAttribute(FileCB->FileRec, TypeReparsePoint, NULL))
    {
        return FALSE;
    }

    Status = NtfsFileRecordQueryRetrievalPointers(FileCB->FileRec,
                                                  TypeData,
                                                  FileCB->RequestedStream,
                                                  StartingVcn,
                                                  &ReturnedStartingVcn,
                                                  &Extent,
                                                  &ExtentCount);
    if ((!NT_SUCCESS(Status) && Status != STATUS_BUFFER_OVERFLOW) ||
        ExtentCount != 1 ||
        ReturnedStartingVcn > StartingVcn ||
        Extent.NextVcn <= StartingVcn ||
        Extent.Lcn < 0 ||
        Extent.NextVcn - StartingVcn > ~(ULONGLONG)0 / ClusterSize)
    {
        return FALSE;
    }

    Available = (Extent.NextVcn - StartingVcn) * ClusterSize;
    if (Available < InCluster || Available - InCluster < Length)
        return FALSE;
    if ((ULONGLONG)Extent.Lcn > ~(ULONGLONG)0 - (StartingVcn - ReturnedStartingVcn))
        return FALSE;
    Cluster = (ULONGLONG)Extent.Lcn + (StartingVcn - ReturnedStartingVcn);
    if (Cluster > (~(ULONGLONG)0 - ClusterSize) / ClusterSize)
        return FALSE;
    *DiskOffset = Cluster * ClusterSize + InCluster;
    return TRUE;
}

static
BOOLEAN
NtfsDirectWriteAligned(_In_ PVolumeContextBlock VolCB,
                       _In_ PFileContextBlock FileCB,
                       _Inout_ PIRP Irp,
                       _In_ LONGLONG FileOffset,
                       _In_ ULONG Length,
                       _Out_ PNTSTATUS Status)
{
    ULONGLONG ClusterSize;
    ULONGLONG DiskOffset;
    PVOID Buffer = Irp->UserBuffer;
    BOOLEAN Found;

    ASSERT(!BooleanFlagOn(Irp->Flags, IRP_PAGING_IO));
    ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(FileCB)));

    *Status = STATUS_SUCCESS;
    if (Length == 0 ||
        FileOffset < 0 ||
        FileOffset > MAXLONGLONG - Length ||
        FileOffset + Length > NtfsGetCommonFcbHeader(FileCB)->ValidDataLength.QuadPart ||
        FileCB->RequestedType != TypeData ||
        !FileCB->FileRec ||
        !VolCB->StorageDevice ||
        !VolCB->BytesPerSector)
    {
        return FALSE;
    }
    if (Irp->MdlAddress)
    {
        if (Irp->MdlAddress->Next || MmGetMdlByteCount(Irp->MdlAddress) < Length)
            return FALSE;
        Buffer = MmGetMdlVirtualAddress(Irp->MdlAddress);
    }
    else if (Irp->AssociatedIrp.SystemBuffer || !Buffer)
    {
        return FALSE;
    }
    if (((ULONG_PTR)Buffer & VolCB->StorageDevice->AlignmentRequirement) != 0 ||
        Length % VolCB->BytesPerSector != 0 ||
        FileOffset % VolCB->BytesPerSector != 0)
    {
        return FALSE;
    }
    ClusterSize = (ULONGLONG)VolCB->BytesPerSector * NtfsVolumeGetSectorsPerCluster(VolCB->DiskVolume);
    if (!ClusterSize)
        return FALSE;

    NtfsAcquireMetadata(VolCB);
    Found = NtfsDirectWriteFindExtent(VolCB, FileCB, (ULONGLONG)FileOffset, Length, ClusterSize, &DiskOffset) &&
            NT_SUCCESS(NtfsDiskBeginDirectWriteKm(VolCB->StorageDevice, DiskOffset, Length));
    NtfsReleaseMetadata(VolCB);
    if (!Found || (!Irp->MdlAddress && !NT_SUCCESS(NtfsLockTransferBuffer(Irp, Length, IoReadAccess))))
        return FALSE;

    *Status = NtfsSubmitDirectIo(VolCB, Irp, IRP_MJ_WRITE, DiskOffset, Length);

    NtfsAcquireMetadata(VolCB);
    NtfsDiskEndDirectWriteKm(VolCB->StorageDevice, DiskOffset, Length);
    if (NT_SUCCESS(*Status))
        *Status = NtfsRefreshDirectoryRecord(VolCB, FileCB);
    if (NT_SUCCESS(*Status))
    {
        *Status = NtfsFileRecordUpdateAutomaticTimestamps(
            FileCB->FileRec,
            NTFS_BASIC_INFO_LAST_WRITE_TIME | NTFS_BASIC_INFO_CHANGE_TIME | NTFS_BASIC_INFO_FILE_ATTRIBUTES);
    }
    if (NT_SUCCESS(*Status) &&
        (!FileCB->RequestedStream || (NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY)))
    {
        InterlockedIncrement(&VolCB->DirGeneration);
    }
    NtfsReleaseMetadata(VolCB);
    return TRUE;
}

static
NTSTATUS
NtfsTransferResidentWrite(_In_ void *Context, _In_ struct DataRun *Runs,
                          _In_opt_ PUCHAR Prefix, _In_ ULONG PrefixLength)
{
    PNTFS_WRITE_REQUEST Write = Context;
    PVolumeContextBlock Volume = Write->Volume;
    NTSTATUS Status;

    ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(Write->File)));
    ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetPagingIoResource(Write->File)));
    ASSERT(ExIsResourceAcquiredExclusiveLite(&Volume->MetadataResource));
    NtfsReleaseMetadata(Volume);
    ASSERT(!ExIsResourceAcquiredSharedLite(&Volume->MetadataResource));
    Status = NtfsWriteReservedRuns(Volume->DiskVolume, Runs, Prefix, PrefixLength, (ULONGLONG)Write->Offset.QuadPart,
                                   Write->Buffer, Write->Length, NtfsWriteDiskRangeKm);
    NtfsAcquireMetadata(Volume);
    if (NT_SUCCESS(Status) && Write->WriteThrough)
        Status = NtfsFlushWriteThroughRecord(Volume, Write->File, TRUE);
    if (NT_SUCCESS(Status))
        Status = Write->File->StreamCB->Deleted ? STATUS_FILE_DELETED : NtfsRefreshDirectoryRecord(Volume, Write->File);
    return Status;
}

static
PVOID
NtfsMapWritePiece(_In_ PMDL Mdl, _In_ ULONG Offset, _In_ ULONG Length, _Outptr_result_maybenull_ PMDL *Piece)
{
    PUCHAR Address = (PUCHAR)MmGetMdlVirtualAddress(Mdl) + Offset;
    PVOID Data;

    ASSERT(Mdl->Next == NULL);
    ASSERT(Length <= NTFS_WRITE_MAP_PIECE);
    ASSERT(Offset <= MmGetMdlByteCount(Mdl) && Length <= MmGetMdlByteCount(Mdl) - Offset);
    *Piece = IoAllocateMdl(Address, Length, FALSE, FALSE, NULL);
    if (!*Piece)
        return NULL;
    IoBuildPartialMdl(Mdl, *Piece, Address, Length);
    Data = MmGetSystemAddressForMdlSafe(*Piece, NormalPagePriority | MdlMappingNoExecute);
    if (!Data)
    {
        IoFreeMdl(*Piece);
        *Piece = NULL;
    }
    return Data;
}

static
VOID
NtfsUnmapWritePiece(_In_ PMDL Piece)
{
    MmPrepareMdlForReuse(Piece);
    IoFreeMdl(Piece);
}

static
NTSTATUS
NtfsWriteFileDataInPieces(_In_ PFileContextBlock FileCB, _In_ PMDL Mdl, _In_ LONGLONG ByteOffset,
                          _Inout_ PULONG Length, _Out_ PBOOLEAN Attempted)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Done, Size, Written;
    LARGE_INTEGER Offset;
    PMDL Piece;
    PVOID Data;

    ASSERT(ByteOffset >= 0);
    *Attempted = FALSE;
    for (Done = 0; Done < *Length; Done += Written)
    {
        Size = Written = min(*Length - Done, NTFS_WRITE_MAP_PIECE);
        Data = NtfsMapWritePiece(Mdl, Done, Size, &Piece);
        if (!Data)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }
        Offset.QuadPart = ByteOffset + Done;
        *Attempted = TRUE;
        Status = NtfsFileRecordWriteFileData(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream, Data,
                                             &Written, &Offset);
        NtfsUnmapWritePiece(Piece);
        if (!NT_SUCCESS(Status))
            break;
        ASSERT(Written <= Size);
        if (Written != Size)
        {
            Done += Written;
            break;
        }
    }
    *Length = Done;
    return Status;
}

static
NTSTATUS
NtfsUpdateStreamCacheInPieces(_In_ PFileContextBlock FileCB, _In_ PFILE_OBJECT FileObj, _In_ LONGLONG ByteOffset,
                              _In_ PMDL Mdl, _In_ ULONG Length)
{
    LARGE_INTEGER Offset;
    ULONG Done, Size;
    PMDL Piece;
    PVOID Data;

    for (Done = 0; Done < Length; Done += Size)
    {
        Size = min(Length - Done, NTFS_WRITE_MAP_PIECE);
        Data = NtfsMapWritePiece(Mdl, Done, Size, &Piece);
        if (!Data)
            return STATUS_INSUFFICIENT_RESOURCES;
        Offset.QuadPart = ByteOffset + Done;
        NtfsUpdateStreamCache(FileCB, FileObj, &Offset, Data, Size);
        NtfsUnmapWritePiece(Piece);
    }
    return STATUS_SUCCESS;
}

static
BOOLEAN
NtfsWriteMapBuffer(_Inout_ PNTFS_WRITE_REQUEST Write)
{
    PIRP Irp = Write->Irp;
    BOOLEAN InPieces = Irp->MdlAddress && !Irp->AssociatedIrp.SystemBuffer && !Write->Paging &&
                       Write->Length > NTFS_WRITE_MAP_PIECE;

    Write->Buffer = NULL;
    if (!InPieces)
        Write->Buffer = GetBuffer(Irp);
    return Write->Buffer || InPieces || !Write->Length;
}

static
NTSTATUS
NtfsWriteLockBuffer(_Inout_ PNTFS_WRITE_REQUEST Write)
{
    PIRP Irp = Write->Irp;
    NTSTATUS Status;

    if (Write->Paging || !Write->Length || Irp->AssociatedIrp.SystemBuffer)
        return STATUS_SUCCESS;
    if (!Irp->MdlAddress && Irp->RequestorMode == UserMode)
    {
        Status = NtfsLockTransferBuffer(Irp, Write->Length, IoReadAccess);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    if (Irp->MdlAddress &&
        (!NtfsWriteMapBuffer(Write) || Irp->MdlAddress->Next || MmGetMdlByteCount(Irp->MdlAddress) < Write->Length))
    {
        return STATUS_INVALID_USER_BUFFER;
    }
    return STATUS_SUCCESS;
}

/* STATUS_SUCCESS lets the write go on; any other status completes it */
static
NTSTATUS
NtfsWriteCheck(_Inout_ PNTFS_WRITE_REQUEST Write)
{
    PFileContextBlock File = Write->File;
    NTSTATUS Status;

    if (!File->FileRec)
        return STATUS_INVALID_PARAMETER;
    if (!Write->Paging && !File->RequestedStream &&
        (NtfsFileRecordGetHeader(File->FileRec)->Flags & FR_IS_DIRECTORY))
    {
        return STATUS_INVALID_DEVICE_REQUEST;
    }
    if (!Write->Volume->DiskVolume)
        return STATUS_INVALID_DEVICE_STATE;
    if (NtfsVolumeIsReadOnly(Write->Volume->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;
    if (!Write->Paging && !(File->DesiredAccess & (FILE_WRITE_DATA | FILE_APPEND_DATA)))
        return STATUS_ACCESS_DENIED;
    if (!NtfsWriteMapBuffer(Write))
        return STATUS_INVALID_USER_BUFFER;

    /* A handle that may append but not write has every write at the end, whatever offset it names */
    if (!Write->Paging && !(File->DesiredAccess & FILE_WRITE_DATA))
        Write->Offset.QuadPart = NTFS_WRITE_AT_END;
    if (Write->Offset.QuadPart >= 0 && Write->Length > MAXLONGLONG - Write->Offset.QuadPart)
        return STATUS_INVALID_PARAMETER;
    if (Write->Paging || !File->StreamCB)
        return STATUS_SUCCESS;

    Status = FsRtlCheckOplock(&File->StreamCB->Oplock, Write->Irp, NULL, NULL, NULL);
    ASSERT(Status != STATUS_PENDING);
    if (Status != STATUS_SUCCESS)
        return Status;
    return FsRtlCheckLockForWriteAccess(&File->StreamCB->FileLock, Write->Irp) ? STATUS_SUCCESS
                                                                               : STATUS_FILE_LOCK_CONFLICT;
}

static
BOOLEAN
NtfsWriteToCache(_Inout_ PNTFS_WRITE_REQUEST Write,
                 _Out_ PNTSTATUS Status)
{
    PFILE_OBJECT FileObject = Write->FileObject;

    if (Write->Paging || Write->Uncached || !Write->Length ||
        (Write->WriteThrough && !NtfsIsStreamCached(FileObject)) ||
        Write->File->RequestedType != TypeData ||
        !FileObject->SectionObjectPointer)
    {
        return FALSE;
    }
    if (!Write->Buffer)
        Write->Buffer = GetBuffer(Write->Irp);
    if (!Write->Buffer ||
        !NtfsCachedWrite(Write->Volume, Write->File, FileObject, Write->Irp, Write->Buffer, Write->Length,
                         &Write->Offset, Status))
    {
        return FALSE;
    }

    if (Write->WriteThrough && NT_SUCCESS(*Status))
        *Status = NtfsFlushFileRange(Write->Volume, Write->File, FileObject, &Write->Offset, Write->Length);
    if (NT_SUCCESS(*Status) && BooleanFlagOn(FileObject->Flags, FO_SYNCHRONOUS_IO))
        FileObject->CurrentByteOffset.QuadPart = Write->Offset.QuadPart + Write->Length;
    return TRUE;
}

/* The cache gives up what the write covers, and the gap in front of it that is filled on the disk */
static
NTSTATUS
NtfsWriteFlushRange(_In_ PNTFS_WRITE_REQUEST Write)
{
    LARGE_INTEGER Start = NtfsGetCommonFcbHeader(Write->File)->ValidDataLength;
    ULONGLONG Length;
    IO_STATUS_BLOCK IoStatus;
    BOOLEAN Range;

    if (Write->Offset.QuadPart < Start.QuadPart)
        Start = Write->Offset;
    Length = (ULONGLONG)(Write->Offset.QuadPart - Start.QuadPart) + Write->Length;
    Range = Start.QuadPart >= 0 && Length <= MAXULONG;
    CcFlushCache(Write->FileObject->SectionObjectPointer, Range ? &Start : NULL, Range ? (ULONG)Length : 0, &IoStatus);
    return IoStatus.Status;
}

/* An aligned transfer to clusters that the stream has already goes to the device without the volume lock, which would
 * otherwise stop every other caller for the whole round trip. This part needs the lock: it finds the clusters and
 * records the new size of the stream. */
static
NTSTATUS
NtfsDirectWritePrepare(_In_ PNTFS_WRITE_REQUEST Write,
                       _Out_ PNTFS_DIRECT_WRITE Direct)
{
    PVolumeContextBlock Volume = Write->Volume;
    PFileContextBlock File = Write->File;
    PStreamContextBlock Stream = File->StreamCB;
    ULONGLONG Start = (ULONGLONG)Write->Offset.QuadPart;
    ULONGLONG End = Start + Write->Length;
    PAttribute Attribute;
    NTSTATUS Status;

    Direct->OldDataSize = Direct->OldAllocation = 0;
    Direct->Grown = Direct->Extending = Direct->Mapped = FALSE;

    NtfsAcquireMetadata(Volume);
    Status = NtfsRefreshDirectoryRecord(Volume, File);
    if (NT_SUCCESS(Status) && Stream)
    {
        Status = NtfsGrowForDirectWrite(Volume, File, Write->Paging, Start, End,
                                        &Direct->OldDataSize, &Direct->OldAllocation, &Direct->Grown);
    }
    if (NT_SUCCESS(Status))
    {
        Status = NtfsMapDirectIo(Volume, File, Write->Irp, Start, Write->Length, IoReadAccess,
                                 Stream && !Stream->DirectExtending, &Direct->Map, &Direct->Mapped);
    }
    if (NT_SUCCESS(Status) && Direct->Mapped && Stream)
    {
        Attribute = NtfsFileRecordGetAttribute(File->FileRec, File->RequestedType, File->RequestedStream);
        ASSERT(Attribute != NULL);
        ASSERT(Attribute->IsNonResident);
        Direct->Extending = End > Attribute->NonResident.InitalizedDataSize;
        if (Direct->Extending)
        {
            ASSERT(!Stream->DirectExtending);
            ASSERT(Start <= Attribute->NonResident.InitalizedDataSize);
            ASSERT(End <= Attribute->NonResident.DataSize);
            Stream->DirectExtending = TRUE;
            KeClearEvent(&Stream->DirectExtendDone);
        }
    }
    if (Direct->Grown && !Write->Paging && (!NT_SUCCESS(Status) || !Direct->Mapped))
        NtfsUndoDirectGrowthLocked(Volume, File, Direct->OldDataSize, Direct->OldAllocation);
    NtfsReleaseMetadata(Volume);
    return Status;
}

static
BOOLEAN
NtfsDirectWrite(_In_ PNTFS_WRITE_REQUEST Write,
                _Out_ PNTSTATUS Status)
{
    PVolumeContextBlock Volume = Write->Volume;
    PFileContextBlock File = Write->File;
    PStreamContextBlock Stream = File->StreamCB;
    BOOLEAN PagesHeld = !Write->Paging && Stream;
    NTFS_DIRECT_WRITE Direct;

    if (File->RequestedType != TypeData || (!Write->Paging && !Write->Uncached))
        return FALSE;

    if (PagesHeld)
        ExAcquireResourceSharedLite(&Stream->PagingIoResource, TRUE);
    *Status = NtfsDirectWritePrepare(Write, &Direct);
    if (PagesHeld && !Direct.Extending)
    {
        ExReleaseResourceLite(&Stream->PagingIoResource);
        PagesHeld = FALSE;
    }

    if (Direct.Mapped && NT_SUCCESS(*Status))
    {
        /* The block cache of the library may hold a small write to these blocks, which would land on top of this one */
        *Status = NtfsFlushDirectIoMap(Volume, &Direct.Map);
        if (NT_SUCCESS(*Status))
            *Status = NtfsSubmitDirectIoMap(Volume, Write->Irp, IRP_MJ_WRITE, &Direct.Map);
        NtfsDropDirectIoMap(Volume, &Direct.Map);
        if (Direct.Extending)
        {
            NtfsAcquireMetadata(Volume);
            *Status = NtfsEndDirectExtendLocked(Volume, File, Stream,
                                                (ULONGLONG)Write->Offset.QuadPart + Write->Length, *Status);
            if (Direct.Grown && !Write->Paging && !NT_SUCCESS(*Status))
                NtfsUndoDirectGrowthLocked(Volume, File, Direct.OldDataSize, Direct.OldAllocation);
            NtfsReleaseMetadata(Volume);
        }
    }
    if (PagesHeld)
        ExReleaseResourceLite(&Stream->PagingIoResource);
    return Direct.Mapped;
}

/* The library zeroes the stream from its valid data length up to the write, over a direct extension still in flight */
static
VOID
NtfsWriteAcquireSettledMetadata(_In_ PNTFS_WRITE_REQUEST Write)
{
    PStreamContextBlock Stream = Write->File->StreamCB;

    ASSERT(!ExIsResourceAcquiredExclusiveLite(&Write->Volume->MetadataResource));
    NtfsAcquireMetadata(Write->Volume);
    while (Stream && Stream->DirectExtending)
    {
        NtfsReleaseMetadata(Write->Volume);
        KeWaitForSingleObject(&Stream->DirectExtendDone, Executive, KernelMode, FALSE, NULL);
        NtfsAcquireMetadata(Write->Volume);
    }
}

/* A parsed directory keeps the sizes of its files, and is not used again after they changed */
static
VOID
NtfsWriteDropDirectories(_In_ PNTFS_WRITE_REQUEST Write)
{
    PFileContextBlock File = Write->File;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&Write->Volume->MetadataResource));
    if ((File->RequestedType == TypeData && !File->RequestedStream) ||
        (NtfsFileRecordGetHeader(File->FileRec)->Flags & FR_IS_DIRECTORY))
    {
        InterlockedIncrement(&Write->Volume->DirGeneration);
    }
}

static
NTSTATUS
NtfsWritePagesByLibrary(_Inout_ PNTFS_WRITE_REQUEST Write)
{
    PVolumeContextBlock Volume = Write->Volume;
    PFileContextBlock File = Write->File;
    BOOLEAN Done = FALSE;
    BOOLEAN Deleted;
    PUCHAR Copy;
    NTSTATUS Status = STATUS_SUCCESS;

    /* The pages are locked for this transfer already, and the storage stack would lock them once more */
    Copy = ExAllocatePoolUninitialized(NonPagedPoolNx, Write->Length, TAG_NTFS);
    if (!Copy)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Copy, Write->Buffer, Write->Length);

    NtfsWriteAcquireSettledMetadata(Write);
    Deleted = File->StreamCB && File->StreamCB->Deleted;
    if (!Deleted)
        Status = NtfsRefreshDirectoryRecord(Volume, File);
    if (!Deleted && NT_SUCCESS(Status) && File->RequestedType == TypeData && File->StreamCB)
    {
        Status = NtfsWritePagingRuns(Volume, File, (ULONGLONG)Write->Offset.QuadPart, Copy, Write->Length, &Done);
    }
    if (!Deleted && NT_SUCCESS(Status) && !Done)
    {
        /* The write that filled the cache set the times; a time set since then stays */
        (VOID)NtfsFileRecordSetAutomaticTimestampMask(File->FileRec, 0);
        Status = NtfsFileRecordWriteFileData(File->FileRec, File->RequestedType, File->RequestedStream, Copy,
                                             &Write->Length, &Write->Offset);
        (VOID)NtfsFileRecordSetAutomaticTimestampMask(File->FileRec, File->AutomaticTimestampMask);
        if (NT_SUCCESS(Status) && Write->Length)
            NtfsWriteDropDirectories(Write);
    }
    NtfsReleaseMetadata(Volume);
    ExFreePoolWithTag(Copy, TAG_NTFS);

    if (NT_SUCCESS(Status))
        Write->Irp->IoStatus.Information = Write->Length;
    if (NT_SUCCESS(Status) && !Deleted)
    {
        InterlockedOr((volatile LONG *)&Write->FileObject->Flags, FO_FILE_MODIFIED | FO_FILE_SIZE_CHANGED);
        if (Write->ViewFlush)
            Write->UsnReason = NtfsUsnWriteReason(File, Write->Offset.QuadPart, Write->Length, Write->OldSize);
    }
    return Status;
}

static
NTSTATUS
NtfsWritePages(_Inout_ PNTFS_WRITE_REQUEST Write)
{
    PFileContextBlock File = Write->File;
    LONGLONG FileSize = NtfsGetCommonFcbHeader(File)->FileSize.QuadPart;
    NTSTATUS Status;

    ASSERT(Write->Offset.QuadPart >= 0);
    if (File->StreamCB && File->StreamCB->Deleted)
    {
        Write->Irp->IoStatus.Information = Write->Length;
        return STATUS_SUCCESS;
    }

    /* A paging write never makes the file longer */
    if (Write->Offset.QuadPart >= FileSize)
        Write->Length = 0;
    else if (Write->Length > FileSize - Write->Offset.QuadPart)
        Write->Length = (ULONG)(FileSize - Write->Offset.QuadPart);
    if (!Write->Length)
    {
        Write->Irp->IoStatus.Information = 0;
        return STATUS_SUCCESS;
    }

    if (!NtfsDirectWrite(Write, &Status))
        return NtfsWritePagesByLibrary(Write);
    if (NT_SUCCESS(Status))
    {
        InterlockedOr((volatile LONG *)&Write->FileObject->Flags, FO_FILE_MODIFIED);
        if (Write->ViewFlush)
            Write->UsnReason = NtfsUsnWriteReason(File, Write->Offset.QuadPart, Write->Length, Write->OldSize);
    }
    return Status;
}

static
NTSTATUS
NtfsWriteFileByLibrary(_Inout_ PNTFS_WRITE_REQUEST Write)
{
    PVolumeContextBlock Volume = Write->Volume;
    PFileContextBlock File = Write->File;
    BOOLEAN PagesHeld;
    NTSTATUS Status;

    /* Resident data that may move to clusters goes there outside the volume lock */
    PagesHeld = Write->Buffer && File->RequestedType == TypeData && !File->RequestedStream && File->StreamCB &&
                Write->Offset.QuadPart >= 0 && (ULONGLONG)Write->Offset.QuadPart + Write->Length > PAGE_SIZE &&
                NtfsClustersCoverCacheBlocksKm((ULONGLONG)Volume->BytesPerSector *
                                               NtfsVolumeGetSectorsPerCluster(Volume->DiskVolume));
    if (PagesHeld)
        ExAcquireResourceExclusiveLite(NtfsGetPagingIoResource(File), TRUE);
    NtfsWriteAcquireSettledMetadata(Write);

    Status = NtfsRefreshDirectoryRecord(Volume, File);
    if (NT_SUCCESS(Status) && PagesHeld)
    {
        ASSERT(!File->StreamCB->DirectExtending);
        Status = File->StreamCB->Deleted
            ? STATUS_FILE_DELETED
            : NtfsFileRecordWriteResident(File->FileRec, Write->Buffer, Write->Length, (ULONGLONG)Write->Offset.QuadPart,
                                          NtfsTransferResidentWrite, Write, &Write->Promoted);
    }
    if (NT_SUCCESS(Status) && !Write->Promoted)
    {
        ASSERT(ExIsResourceAcquiredExclusiveLite(&Volume->MetadataResource));
        if (Write->Buffer)
        {
            Status = NtfsFileRecordWriteFileData(File->FileRec, File->RequestedType, File->RequestedStream,
                                                 Write->Buffer, &Write->Length, &Write->Offset);
        }
        else
        {
            Status = NtfsWriteFileDataInPieces(File, Write->Irp->MdlAddress, Write->Offset.QuadPart, &Write->Length,
                                               &Write->PartlyWritten);
            Write->PartlyWritten = Write->PartlyWritten && !NT_SUCCESS(Status);
        }
    }
    if (Write->PartlyWritten || (NT_SUCCESS(Status) && Write->Length))
        NtfsWriteDropDirectories(Write);
    if (NT_SUCCESS(Status) && Write->Promoted && Write->WriteThrough)
        Write->PromotionFlush = NtfsFlushWriteThroughRecord(Volume, File, TRUE);
    NtfsReleaseMetadata(Volume);
    if (PagesHeld)
        ExReleaseResourceLite(NtfsGetPagingIoResource(File));
    return Status;
}

/* An uncached write that fails after it made the file longer gives the file its old size back */
static
NTSTATUS
NtfsWriteReadSizes(_In_ PNTFS_WRITE_REQUEST Write)
{
    PFSRTL_ADVANCED_FCB_HEADER Header = NtfsGetCommonFcbHeader(Write->File);
    NTSTATUS Status = NtfsRefreshFileSizes(Write->Volume, Write->File, Write->FileObject);

    if ((NT_SUCCESS(Status) && !Write->PartlyWritten) || Header->FileSize.QuadPart <= Write->OldSize)
        return Status;

    NtfsAcquireMetadata(Write->Volume);
    NtfsUndoDirectGrowthLocked(Write->Volume, Write->File, (ULONGLONG)Write->OldSize, (ULONGLONG)Write->OldAllocation);
    NtfsReleaseMetadata(Write->Volume);

    ExAcquireResourceExclusiveLite(NtfsGetPagingIoResource(Write->File), TRUE);
    Header->FileSize.QuadPart = Write->OldSize;
    Header->ValidDataLength.QuadPart = min(Header->ValidDataLength.QuadPart, Write->OldSize);
    ExReleaseResourceLite(NtfsGetPagingIoResource(Write->File));
    (VOID)NtfsRefreshFileSizes(Write->Volume, Write->File, Write->FileObject);
    return Status;
}

static
NTSTATUS
NtfsWriteFinish(_Inout_ PNTFS_WRITE_REQUEST Write,
                _In_ NTSTATUS Status)
{
    PFileContextBlock File = Write->File;
    PFILE_OBJECT FileObject = Write->FileObject;
    BOOLEAN Data = File->RequestedType == TypeData;
    ULONG Length = Write->PartlyWritten ? IoGetCurrentIrpStackLocation(Write->Irp)->Parameters.Write.Length : Write->Length;
    BOOLEAN Purged = TRUE;
    NTSTATUS CacheStatus = STATUS_SUCCESS;

    if (!NT_SUCCESS(Status) && !Write->PartlyWritten)
        return Status;

    if (!Write->SizesUnchanged)
        CacheStatus = NtfsWriteReadSizes(Write);
    if (Data && Length)
        Purged = NtfsPurgeStreamCache(File, FileObject, &Write->Offset, Length);
    if (!Purged && NT_SUCCESS(Status) && NT_SUCCESS(CacheStatus) && Write->WriteThrough && !Write->Uncached)
    {
        /* FIXME: a failure here leaves a file that the write made longer with its new size */
        if (Write->Buffer)
            NtfsUpdateStreamCache(File, FileObject, &Write->Offset, Write->Buffer, Length);
        else
            CacheStatus = NtfsUpdateStreamCacheInPieces(File, FileObject, Write->Offset.QuadPart, Write->Irp->MdlAddress, Length);
    }
    InterlockedOr((volatile LONG *)&FileObject->Flags, FO_FILE_MODIFIED | FO_FILE_SIZE_CHANGED);
    File->NotifyFilter |= FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE;
    if (!NT_SUCCESS(Status))
        return Status;
    if (Length && File->StreamCB)
        InterlockedExchange(&File->ArchivePending, TRUE);
    if (!NT_SUCCESS(CacheStatus))
        return CacheStatus;

    /* FIXME: other uncached writes smaller than a block stay in the library block cache until a flush or its lazy writer */
    if (Write->WriteThrough && !Write->SizesUnchanged && Length)
    {
        Status = Write->Promoted
            ? Write->PromotionFlush
            : NtfsCommitFileRange(Write->Volume, File, (ULONGLONG)Write->Offset.QuadPart, Length);
    }
    if (NT_SUCCESS(Status))
    {
        if (BooleanFlagOn(FileObject->Flags, FO_SYNCHRONOUS_IO))
            FileObject->CurrentByteOffset.QuadPart = Write->Offset.QuadPart + Length;
        Write->Irp->IoStatus.Information = Length;
        Write->UsnReason = NtfsUsnWriteReason(File, Write->Offset.QuadPart, Length, Write->OldSize);
    }
    return Status;
}

static
NTSTATUS
NtfsWriteFile(_Inout_ PNTFS_WRITE_REQUEST Write)
{
    PVolumeContextBlock Volume = Write->Volume;
    PFileContextBlock File = Write->File;
    ULONG Sector = Volume->BytesPerSector;
    NTSTATUS Status;

    ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(File)));
    if (!Write->Length)
    {
        Write->Irp->IoStatus.Information = 0;
        return STATUS_SUCCESS;
    }
    if (NtfsIsStreamCached(Write->FileObject))
    {
        Status = NtfsWriteFlushRange(Write);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    if (Write->Buffer && Write->WriteThrough && Write->Offset.QuadPart >= 0 && Sector &&
        (Write->Offset.QuadPart % Sector || Write->Length % Sector) &&
        NtfsClustersCoverCacheBlocksKm((ULONGLONG)Sector * NtfsVolumeGetSectorsPerCluster(Volume->DiskVolume)) &&
        NtfsWriteUnalignedThrough(Volume, File, (ULONGLONG)Write->Offset.QuadPart, Write->Length, Write->Buffer, &Status))
    {
        Write->SizesUnchanged = TRUE;
        if (!NT_SUCCESS(Status))
            NtfsPurgeStreamCache(File, Write->FileObject, &Write->Offset, Write->Length);
    }
    else if (!NtfsDirectWriteAligned(Volume, File, Write->Irp, Write->Offset.QuadPart, Write->Length, &Status) &&
             !NtfsDirectWrite(Write, &Status))
    {
        Status = NtfsWriteFileByLibrary(Write);
    }
    return NtfsWriteFinish(Write, Status);
}

static
NTSTATUS
NtfsWriteStream(_Inout_ PNTFS_WRITE_REQUEST Write)
{
    PFSRTL_ADVANCED_FCB_HEADER Header = NtfsGetCommonFcbHeader(Write->File);
    PERESOURCE Resource;
    NTSTATUS Status;

    if (NtfsWriteToCache(Write, &Status))
        return Status;
    Status = NtfsWriteLockBuffer(Write);
    if (!NT_SUCCESS(Status))
        return Status;

    /* The caller of a paging write may hold the main resource. Outside the lazy and modified page writers, and with
     * the file not held, it flushes a mapped view. */
    /* FIXME: pages of a mapped view written by the modified page writer post no change journal reason */
    Write->ViewFlush = Write->Paging && IoGetTopLevelIrp() == NULL && !Write->File->PagingFileOpen &&
                       !ExIsResourceAcquiredSharedLite(NtfsGetMainResource(Write->File));
    Resource = Write->Paging ? NtfsGetPagingIoResource(Write->File) : NtfsGetMainResource(Write->File);
    KeEnterCriticalRegion();
    if (Write->Paging)
        ExAcquireResourceSharedLite(Resource, TRUE);
    else
        ExAcquireResourceExclusiveLite(Resource, TRUE);

    Write->OldSize = Header->FileSize.QuadPart;
    Write->OldAllocation = Header->AllocationSize.QuadPart;
    if (!Write->Paging && Write->Offset.QuadPart == NTFS_WRITE_AT_END)
        Write->Offset.QuadPart = Write->OldSize;
    Status = Write->Paging ? NtfsWritePages(Write) : NtfsWriteFile(Write);

    ExReleaseResourceLite(Resource);
    KeLeaveCriticalRegion();
    return Status;
}

static
NTSTATUS
NtfsWriteComplete(_Inout_ PIRP Irp,
                  _In_ NTSTATUS Status)
{
    if (!NT_SUCCESS(Status))
        Irp->IoStatus.Information = 0;
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}

_Function_class_(IRP_MJ_WRITE)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdWrite(_In_ PDEVICE_OBJECT VolumeDeviceObject,
             _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PVolumeContextBlock Volume = VolumeDeviceObject->DeviceExtension;
    NTFS_WRITE_REQUEST Write = {0};
    PEX_RUNDOWN_REF Writes;
    NTSTATUS Status;

    if (!Volume || !Stack->FileObject || !Stack->FileObject->FsContext)
        return NtfsWriteComplete(Irp, STATUS_INVALID_PARAMETER);

    Write.Volume = Volume;
    Write.File = NtfsGetFileContext(Stack->FileObject);
    Write.FileObject = Stack->FileObject;
    Write.Irp = Irp;
    Write.Offset = Stack->Parameters.Write.ByteOffset;
    Write.Length = Stack->Parameters.Write.Length;
    Write.Paging = BooleanFlagOn(Irp->Flags, IRP_PAGING_IO);
    Write.Uncached = BooleanFlagOn(Irp->Flags, IRP_NOCACHE) ||
                     BooleanFlagOn(Stack->FileObject->Flags, FO_NO_INTERMEDIATE_BUFFERING);
    Write.WriteThrough = !Write.Paging && (BooleanFlagOn(Stack->FileObject->Flags, FO_WRITE_THROUGH) ||
                                           BooleanFlagOn(Stack->Flags, SL_WRITE_THROUGH));

    if (Write.File->IsVolumeOpen)
        return NtfsForwardVolumeIo(Volume, Write.File, Irp, TRUE);
    if (ReadBooleanAcquire(&Volume->Dismounted))
        return NtfsWriteComplete(Irp, STATUS_VOLUME_DISMOUNTED);
    if (Write.Paging && NtfsPagingFileIo(Volume, Write.File, Irp, TRUE, &Status))
        return Status;

    Writes = Write.Paging ? &Volume->PagingWrites : &Volume->FileWrites;
    if (!ExAcquireRundownProtection(Writes))
        return NtfsWriteComplete(Irp, STATUS_VOLUME_DISMOUNTED);
    Status = NtfsWriteCheck(&Write);
    if (Status == STATUS_SUCCESS)
        Status = NtfsWriteStream(&Write);
    if (NT_SUCCESS(Status) && Write.UsnReason)
        NtfsUsnPostChange(Volume, Write.File, Write.UsnReason, NULL);
    ExReleaseRundownProtection(Writes);
    return NtfsWriteComplete(Irp, Status);
}
