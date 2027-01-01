/*
 * PROJECT:     LiberNT NTFS file system driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Empty an existing file that a create request overwrites or supersedes
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/create.h"

typedef enum
{
    NtfsCheckStreamOpen,
    NtfsMarkStreamDeleted,
    NtfsMarkStreamPending
} NTFS_OVERWRITE_ACTION;

static
BOOLEAN
NtfsUpdateOverwriteStream(
    _In_ PVolumeContextBlock VolCB,
    _In_ ULONGLONG FileReference,
    _In_ PNtfsDataStreamInformation Stream,
    _In_ NTFS_OVERWRITE_ACTION Action)
{
    PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, FileReference);
    PLIST_ENTRY Entry;
    BOOLEAN Open = FALSE;
    UNICODE_STRING Name;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    ASSERT(Stream->NameLength != 0);
    ASSERT(Stream->NameLength <= NTFS_MAX_FILE_NAME_LENGTH);
    Name.Buffer = Stream->Name;
    Name.Length = Name.MaximumLength = (USHORT)(Stream->NameLength * sizeof(WCHAR));
    NtfsLockStreamBucket(VolCB, FileReference);
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PStreamContextBlock StreamCB = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

        if (StreamCB->FileReference != FileReference || StreamCB->RequestedType != TypeData ||
            !RtlEqualUnicodeString(&StreamCB->RequestedStream, &Name, TRUE))
        {
            continue;
        }
        ASSERT(StreamCB->ReferenceCount > 0);
        if (Action == NtfsCheckStreamOpen)
        {
            if (ReadAcquire(&StreamCB->UncleanCount))
                Open = TRUE;
        }
        else if (Action == NtfsMarkStreamPending)
        {
            /* The last cleanup can decrement UncleanCount while it waits for MetadataResource */
            StreamCB->DeletePending = TRUE;
        }
        else
        {
            ASSERT(!ReadAcquire(&StreamCB->UncleanCount));
            StreamCB->Deleted = TRUE;
            StreamCB->SizePending = FALSE;
            StreamCB->RequestedType = TypeAttributeEndMarker;
        }
    }
    NtfsUnlockStreamBucket(VolCB, FileReference);
    return Open;
}

/* The streams that are open somewhere keep their NameLength; the caller frees *OpenStreams */
static
NTSTATUS
NtfsDeleteClosedStreams(
    _In_ PVolumeContextBlock VolCB,
    _In_ PFileContextBlock FileCB,
    _Out_ PBOOLEAN Deleted,
    _Outptr_result_maybenull_ PNtfsDataStreamInformation *OpenStreams,
    _Out_ PULONG StreamCount)
{
    const ULONGLONG FileReference = FileCB->StreamCB->FileReference;
    PNtfsDataStreamInformation Streams;
    ULONG Index;
    NTSTATUS Status;

    ASSERT(!FileCB->RequestedStream);
    *Deleted = FALSE;
    *OpenStreams = NULL;
    Status = NtfsQueryStreams(FileCB->FileRec, &Streams, StreamCount);
    if (!NT_SUCCESS(Status))
        return Status;
    for (Index = 0; Index < *StreamCount; Index++)
    {
        ASSERT(Streams[Index].NameLength <= NTFS_MAX_FILE_NAME_LENGTH);
        ASSERT(Streams[Index].Name[Streams[Index].NameLength] == UNICODE_NULL);
        if (!Streams[Index].NameLength ||
            NtfsUpdateOverwriteStream(VolCB, FileReference, &Streams[Index], NtfsCheckStreamOpen))
        {
            continue;
        }
        Status = NtfsFileRecordDeleteNamedDataStream(FileCB->FileRec, Streams[Index].Name);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Streams, TAG_NTFS);
            return Status;
        }
        *Deleted = TRUE;
        (VOID)NtfsUpdateOverwriteStream(VolCB, FileReference, &Streams[Index], NtfsMarkStreamDeleted);
        Streams[Index].NameLength = 0;
    }
    *OpenStreams = Streams;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsOverwriteData(
    _In_ PVolumeContextBlock VolCB,
    _In_ PFileContextBlock FileCB,
    _In_ ULONG FileAttributes,
    _Out_ PBOOLEAN Deleted)
{
    PFSRTL_ADVANCED_FCB_HEADER Header = NtfsGetCommonFcbHeader(FileCB);
    PNtfsDataStreamInformation Streams = NULL;
    NtfsFileBasicInformation Basic;
    ULONG Count = 0;
    ULONG Index;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(FileCB)));
    ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetPagingIoResource(FileCB)));
    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    *Deleted = FALSE;
    if (!FileCB->RequestedStream)
        Status = NtfsDeleteClosedStreams(VolCB, FileCB, Deleted, &Streams, &Count);
    if (NT_SUCCESS(Status))
        Status = NtfsFileRecordSetFileDataSize(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream, 0);
    if (NT_SUCCESS(Status))
    {
        /* A paging write let in once PagingIoResource drops clamps to these sizes */
        Header->FileSize.QuadPart = 0;
        Header->ValidDataLength.QuadPart = 0;
    }
    if (NT_SUCCESS(Status) && !FileCB->RequestedStream)
    {
        RtlZeroMemory(&Basic, sizeof(Basic));
        Basic.Fields = NTFS_BASIC_INFO_FILE_ATTRIBUTES;
        Basic.FileAttributes = FileAttributes;
        Status = NtfsFileRecordSetBasicInformation(FileCB->FileRec, &Basic);
    }
    if (Streams)
    {
        for (Index = 0; NT_SUCCESS(Status) && Index < Count; ++Index)
        {
            if (Streams[Index].NameLength)
            {
                (VOID)NtfsUpdateOverwriteStream(VolCB, FileCB->StreamCB->FileReference, &Streams[Index],
                                                NtfsMarkStreamPending);
            }
        }
        ExFreePoolWithTag(Streams, TAG_NTFS);
    }
    return Status;
}

/* The checks of the open ran before the file was locked */
static
NTSTATUS
NtfsRecheckOverwrittenFile(
    _In_ PVolumeContextBlock VolCB,
    _In_ PFileContextBlock FileCB,
    _In_ ULONG RequestedAttributes)
{
    NtfsFileBasicInformation Basic;
    PNtfsFileRecord FreshRecord;
    LARGE_INTEGER ZeroSize = {{0, 0}};
    NTSTATUS Status;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(FileCB)));
    ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetPagingIoResource(FileCB)));
    Status = NtfsReadRecordAgain(VolCB, FileCB->StreamCB->FileReference, FALSE, &FreshRecord);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsFileRecordGetBasicInformation(FreshRecord, &Basic);
    if (NT_SUCCESS(Status) &&
        ((Basic.FileAttributes & FILE_ATTRIBUTE_READONLY) ||
         (Basic.FileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM) & ~RequestedAttributes)))
    {
        Status = STATUS_ACCESS_DENIED;
    }
    /* TODO: a named stream that is still mapped does not stop the overwrite of the file */
    if (NT_SUCCESS(Status) && !MmCanFileBeTruncated(&FileCB->StreamCB->SectionObjectPointers, &ZeroSize))
        Status = STATUS_USER_MAPPED_FILE;
    if (NT_SUCCESS(Status))
        Status = NtfsFileRecordRefresh(FileCB->FileRec, FreshRecord);
    NtfsFileRecordDestroy(FreshRecord);
    return Status;
}

static
NTSTATUS
NtfsDeleteBacking(
    _In_ PNtfsFileRecord File,
    _Out_ PBOOLEAN Deleted)
{
    NTSTATUS Status = NtfsFileRecordDeleteExternalBacking(File);

    *Deleted = NT_SUCCESS(Status);
    return Status == STATUS_OBJECT_NOT_EXTERNALLY_BACKED ? STATUS_SUCCESS : Status;
}

/*
 * A file with external backing turns into an ordinary one when its data is opened for writing, before the cache sees
 * its sizes. An overwrite does it later, in front of the enumeration of the streams.
 */
NTSTATUS
NtfsRemoveExternalBacking(
    _Inout_ PNTFS_CREATE Create)
{
    PFileContextBlock FileCB = Create->FileCB;

    if (Create->TxfOpen->Absent ||
        NtfsIsDirectoryRecord(Create->File) || FileCB->RequestedType != TypeData || FileCB->RequestedStream ||
        !(FileCB->DesiredAccess & (FILE_WRITE_DATA | FILE_APPEND_DATA)))
    {
        return STATUS_SUCCESS;
    }
    if (NtfsVolumeIsReadOnly(Create->VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;
    return NtfsReplacesFile(Create) ? STATUS_SUCCESS : NtfsDeleteBacking(Create->File, &Create->BackingRemoved);
}

NTSTATUS
NtfsOverwriteFile(
    _Inout_ PNTFS_CREATE Create)
{
    PVolumeContextBlock VolCB = Create->VolCB;
    PFileContextBlock FileCB = Create->FileCB;
    PFILE_OBJECT FileObject = Create->FileObject;
    BOOLEAN BackingRemoved;
    NTSTATUS Status;

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
    ExAcquireResourceExclusiveLite(NtfsGetPagingIoResource(FileCB), TRUE);
    NtfsAcquireMetadata(VolCB);
    Status = NtfsRecheckOverwrittenFile(VolCB, FileCB, Create->IrpSp->Parameters.Create.FileAttributes);
    if (NT_SUCCESS(Status) && !FileCB->RequestedStream)
        Status = NtfsDeleteBacking(FileCB->FileRec, &BackingRemoved);
    if (NT_SUCCESS(Status))
        Status = NtfsOverwriteData(VolCB, FileCB, Create->FileAttributes, &Create->StreamsDeleted);
    NtfsReleaseMetadata(VolCB);
    ExReleaseResourceLite(NtfsGetPagingIoResource(FileCB));
    if (NT_SUCCESS(Status))
    {
        FileCB->StreamCB->SizePending = FALSE;
        NtfsRefreshFileSizes(VolCB, FileCB, FileObject);
        NtfsPurgeStreamCache(FileCB, FileObject, NULL, 0);
        InterlockedOr((volatile LONG *)&FileObject->Flags, FO_FILE_MODIFIED | FO_FILE_SIZE_CHANGED);
        Create->Overwritten = TRUE;
    }
    ExReleaseResourceLite(NtfsGetMainResource(FileCB));
    KeLeaveCriticalRegion();
    return Status;
}
