/*
 * PROJECT:     LiberNT NTFS file system driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Open, create and overwrite a named data stream of a file
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/create.h"

/* The caller frees *Streams */
NTSTATUS
NtfsQueryStreams(
    _In_ PNtfsFileRecord File,
    _Outptr_ PNtfsDataStreamInformation *Streams,
    _Out_ PULONG Count)
{
    ULONG Capacity;
    NTSTATUS Status;

    *Streams = NULL;
    *Count = 0;
    for (Capacity = 4; Capacity <= MAXULONG / 2 / sizeof(**Streams); Capacity *= 2)
    {
        *Streams = ExAllocatePoolWithTag(PagedPool, Capacity * sizeof(**Streams), TAG_NTFS);
        if (!*Streams)
            return STATUS_INSUFFICIENT_RESOURCES;
        *Count = Capacity;
        Status = NtfsFileRecordQueryDataStreams(File, *Streams, Count);
        if (NT_SUCCESS(Status))
        {
            ASSERT(*Count <= Capacity);
            return Status;
        }
        ExFreePoolWithTag(*Streams, TAG_NTFS);
        *Streams = NULL;
        if (Status != STATUS_BUFFER_TOO_SMALL && Status != STATUS_BUFFER_OVERFLOW)
            return Status;
    }
    return STATUS_FILE_TOO_LARGE;
}

/* StreamName takes the spelling of the stream on the volume */
static
NTSTATUS
NtfsFindNamedStream(
    _In_ PNtfsFileRecord File,
    _Inout_ PWSTR StreamName,
    _Out_ PBOOLEAN Found)
{
    PNtfsDataStreamInformation Streams;
    UNICODE_STRING Requested;
    UNICODE_STRING Existing;
    ULONG Count;
    ULONG Index;
    NTSTATUS Status;

    *Found = NtfsFileRecordGetAttribute(File, TypeData, StreamName) != NULL;
    if (*Found)
        return STATUS_SUCCESS;
    Status = NtfsQueryStreams(File, &Streams, &Count);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitUnicodeString(&Requested, StreamName);
    for (Index = 0; Index < Count && !*Found; Index++)
    {
        RtlInitUnicodeString(&Existing, Streams[Index].Name);
        *Found = RtlEqualUnicodeString(&Requested, &Existing, TRUE);
        if (*Found)
            RtlCopyMemory(StreamName, Existing.Buffer, Existing.Length);
    }
    ExFreePoolWithTag(Streams, TAG_NTFS);
    return STATUS_SUCCESS;
}

NTSTATUS
NtfsCheckNamedStreamDisposition(
    _In_ PNtfsFileRecord File,
    _Inout_ PWSTR StreamName,
    _In_ ULONG Disposition,
    _Out_ PBOOLEAN StreamFound)
{
    NTSTATUS Status;

    Status = NtfsFindNamedStream(File, StreamName, StreamFound);
    if (!NT_SUCCESS(Status))
        return Status;
    if (*StreamFound)
        return Disposition == FILE_CREATE ? STATUS_OBJECT_NAME_COLLISION : STATUS_SUCCESS;
    return Disposition == FILE_OPEN || Disposition == FILE_OVERWRITE ? STATUS_OBJECT_NAME_NOT_FOUND : STATUS_SUCCESS;
}

/* The volume was unlocked since the file was looked up, so everything is decided again */
static
NTSTATUS
NtfsCheckNamedStream(
    _Inout_ PNTFS_CREATE Create)
{
    PVolumeContextBlock VolCB = Create->VolCB;
    PFileContextBlock FileCB = Create->FileCB;
    PNtfsFileRecord Fresh;
    NTSTATUS Status;

    if (FileCB->DeletePending)
        return STATUS_DELETE_PENDING;
    Status = NtfsQueryVolumeOpenState(VolCB);
    if (NT_SUCCESS(Status))
        Status = NtfsRefreshDirectoryRecord(VolCB, FileCB);
    if (NT_SUCCESS(Status) && !NtfsIsDirectoryRecord(FileCB->FileRec))
    {
        Status = NtfsReadRecordAgain(VolCB, FileCB->StreamCB->FileReference, FALSE, &Fresh);
        if (NT_SUCCESS(Status))
            NtfsFileRecordDestroy(Fresh);
    }
    if (NT_SUCCESS(Status))
    {
        Status = NtfsCheckNamedStreamDisposition(FileCB->FileRec, FileCB->RequestedStream, Create->Disposition,
                                                 &Create->StreamFound);
    }
    if (!NT_SUCCESS(Status))
        return Status;
    return NtfsCheckOpenAccess(Create->Mft, FileCB->FileRec, &FileCB->FileName, Create->Security,
                               Create->StreamFound ? Create->Disposition : FILE_CREATE, !Create->StreamFound,
                               Create->AccessMode, FALSE);
}

static
NTSTATUS
NtfsChangeNamedStream(
    _Inout_ PNTFS_CREATE Create)
{
    PVolumeContextBlock VolCB = Create->VolCB;
    PFileContextBlock FileCB = Create->FileCB;
    PACCESS_STATE AccessState = Create->Security->AccessState;
    PFSRTL_ADVANCED_FCB_HEADER Header = NtfsGetCommonFcbHeader(FileCB);
    NtfsFileBasicInformation Basic;
    ACCESS_MASK GrantedAccess;
    NTSTATUS Status = STATUS_SUCCESS;

    if (NtfsVolumeIsReadOnly(VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;
    if (!NtfsIsDirectoryRecord(FileCB->FileRec))
    {
        Status = NtfsFileRecordGetBasicInformation(FileCB->FileRec, &Basic);
        if (NT_SUCCESS(Status) && (Basic.FileAttributes & FILE_ATTRIBUTE_READONLY))
            Status = STATUS_ACCESS_DENIED;
    }
    if (NT_SUCCESS(Status) && !Create->StreamFound && AccessState &&
        !(AccessState->Flags & TOKEN_HAS_RESTORE_PRIVILEGE))
    {
        Status = NtfsCheckFileAccess(FileCB->FileRec, AccessState, FILE_WRITE_DATA, 0, Create->AccessMode, FALSE,
                                     &GrantedAccess);
    }
    if (!NT_SUCCESS(Status))
        return Status;

    if (Create->StreamFound)
        Status = NtfsFileRecordSetFileDataSize(FileCB->FileRec, TypeData, FileCB->RequestedStream, 0);
    else
        Status = NtfsFileRecordCreateNamedDataStream(FileCB->FileRec, FileCB->RequestedStream);
    if (!NT_SUCCESS(Status))
        return Status;
    Create->Overwritten = Create->StreamFound;
    Create->StreamCreated = !Create->StreamFound;
    if (Create->Overwritten)
    {
        /* A paging write let in once PagingIoResource drops clamps to these sizes */
        ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetPagingIoResource(FileCB)));
        Header->FileSize.QuadPart = 0;
        Header->ValidDataLength.QuadPart = 0;
    }
    FileCB->StreamCB->SizePending = FALSE;
    InterlockedIncrement(&VolCB->DirGeneration);
    if (Create->StreamCreated)
        NtfsForgetMissingName(VolCB, FileCB->FileName.Buffer, FileCB->FileName.Length / sizeof(WCHAR));
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsPrepareStreamOverwrite(
    _In_ PNTFS_CREATE Create)
{
    PSECTION_OBJECT_POINTERS Sections = &Create->FileCB->StreamCB->SectionObjectPointers;
    LARGE_INTEGER ZeroSize = {{0, 0}};
    IO_STATUS_BLOCK FlushStatus;

    if (!MmCanFileBeTruncated(Sections, &ZeroSize))
        return STATUS_USER_MAPPED_FILE;
    if (!Sections->SharedCacheMap)
        return STATUS_SUCCESS;
    CcFlushCache(Sections, NULL, 0, &FlushStatus);
    return FlushStatus.Status;
}

NTSTATUS
NtfsOpenNamedDataStream(
    _Inout_ PNTFS_CREATE Create)
{
    PVolumeContextBlock VolCB = Create->VolCB;
    PFileContextBlock FileCB = Create->FileCB;
    PFILE_OBJECT FileObject = Create->FileObject;
    NTSTATUS Status = STATUS_SUCCESS;

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
    if (FileCB->StreamCB->DeletePending)
        Status = STATUS_DELETE_PENDING;
    else if (Create->Replaces)
        Status = NtfsPrepareStreamOverwrite(Create);
    if (NT_SUCCESS(Status))
    {
        ExAcquireResourceExclusiveLite(NtfsGetPagingIoResource(FileCB), TRUE);
        NtfsAcquireMetadata(VolCB);
        Status = NtfsCheckNamedStream(Create);
        if (NT_SUCCESS(Status) && (!Create->StreamFound || Create->Replaces))
            Status = NtfsChangeNamedStream(Create);
        NtfsReleaseMetadata(VolCB);
        ExReleaseResourceLite(NtfsGetPagingIoResource(FileCB));
    }
    if (Create->StreamCreated || Create->Overwritten)
    {
        NtfsRefreshFileSizes(VolCB, FileCB, FileObject);
        if (Create->Overwritten)
            NtfsPurgeStreamCache(FileCB, FileObject, NULL, 0);
        InterlockedOr((volatile LONG *)&FileObject->Flags, FO_FILE_MODIFIED | FO_FILE_SIZE_CHANGED);
    }
    ExReleaseResourceLite(NtfsGetMainResource(FileCB));
    KeLeaveCriticalRegion();
    return Status;
}
