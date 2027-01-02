/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marks files, links, directories and streams for deletion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/information.h"

#define NTFS_DISPOSITION_FLAGS (FILE_DISPOSITION_DELETE | FILE_DISPOSITION_POSIX_SEMANTICS | \
                                FILE_DISPOSITION_FORCE_IMAGE_SECTION_CHECK | FILE_DISPOSITION_ON_CLOSE | \
                                FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE)

/* The record comes from the path, because the one of the handle can be older than the last change of the index */
static
NTSTATUS
NtfsCheckDirectoryEmpty(_In_ PVolumeContextBlock VolCB,
                        _In_ PFileContextBlock FileCB)
{
    PNtfsDirectory Directory;
    PNtfsFileRecord Record = NULL;
    NtfsDirectoryEntry Entry;
    ULONG Rest = 0;
    NTSTATUS Result;

    if (NtfsFileRecordGetNumber(FileCB->FileRec) == _Root)
        return STATUS_DIRECTORY_NOT_EMPTY;
    Directory = NtfsDirectoryCreate(VolCB->DiskVolume);
    if (!Directory)
        return STATUS_INSUFFICIENT_RESOURCES;

    Result = NtfsMasterFileTableGetFileRecordFromQueryEx(NtfsVolumeGetMft(VolCB->DiskVolume), FileCB->FileName.Buffer,
                                                         FileCB->FileName.Length / sizeof(WCHAR), TRUE, &Rest, &Record);
    if (NT_SUCCESS(Result) && (Rest || !Record))
        Result = STATUS_OBJECT_NAME_NOT_FOUND;
    if (NT_SUCCESS(Result))
        Result = NtfsDirectoryLoadDirectory(Directory, Record);
    if (NT_SUCCESS(Result))
        Result = NtfsDirectoryReadNext(Directory, TRUE, &Entry);

    NtfsDirectoryDestroy(Directory);
    if (Record)
        NtfsFileRecordDestroy(Record);
    if (Result == STATUS_NO_MORE_FILES)
        return STATUS_SUCCESS;
    return NT_SUCCESS(Result) ? STATUS_DIRECTORY_NOT_EMPTY : Result;
}

static
NTSTATUS
NtfsCheckDelete(_In_ PNTFS_CHANGE Change,
                _In_ ULONG Flags)
{
    PFileContextBlock FileCB = Change->FileCB;
    PSECTION_OBJECT_POINTERS Sections;
    NtfsFileBasicInformation Basic;
    BOOLEAN Posix = BooleanFlagOn(Flags, FILE_DISPOSITION_POSIX_SEMANTICS);
    MMFLUSH_TYPE Flush = MmFlushForDelete;
    NTSTATUS Result = NtfsRefreshDirectoryRecord(Change->VolCB, FileCB);

    if (NT_SUCCESS(Result))
        Result = NtfsFileRecordGetBasicInformation(FileCB->FileRec, &Basic);
    if (NT_SUCCESS(Result) && (Basic.FileAttributes & FILE_ATTRIBUTE_READONLY) &&
        !(Flags & FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE))
    {
        Result = STATUS_CANNOT_DELETE;
    }
    if (NT_SUCCESS(Result) && NtfsHandleIsDirectory(FileCB))
        Result = NtfsCheckDirectoryEmpty(Change->VolCB, FileCB);
    if (!NT_SUCCESS(Result) || !FileCB->StreamCB)
        return Result;

    Sections = &FileCB->StreamCB->SectionObjectPointers;
    if (Posix && !(Flags & FILE_DISPOSITION_FORCE_IMAGE_SECTION_CHECK))
        Flush = MmFlushForWrite;
    if (!MmFlushImageSection(Sections, Flush) || (!Posix && !MmCanFileBeTruncated(Sections, NULL)))
        return STATUS_CANNOT_DELETE;
    return STATUS_SUCCESS;
}

/* A named stream goes alone, everything else goes with the link the handle was opened through */
static
VOID
NtfsMarkForDelete(_In_ PNTFS_CHANGE Change,
                  _In_ ULONG Flags)
{
    PFileContextBlock FileCB = Change->FileCB;
    PVolumeContextBlock VolCB = Change->VolCB;
    BOOLEAN Delete = BooleanFlagOn(Flags, FILE_DISPOSITION_DELETE);

    if (FileCB->NativeCcb.Lcb && !NtfsHandleIsNamedStream(FileCB))
    {
        NtfsSetLinkDeletePending(FileCB, Delete);
        FileCB->PosixDelete = Delete && (Flags & FILE_DISPOSITION_POSIX_SEMANTICS);
    }
    else
    {
        if (!FileCB->NativeCcb.Lcb)
            FileCB->DeletePending = Delete;
        if (FileCB->StreamCB)
            FileCB->StreamCB->DeletePending = Delete;
        Change->FileObject->DeletePending = FileCB->DeletePending || Delete;
    }

    /* Who watches the directory is told that it goes away */
    if (Delete && FileCB->FileDir && VolCB->NotifySync)
    {
        FsRtlNotifyFullChangeDirectory(VolCB->NotifySync, &VolCB->NotifyList, Change->FileObject->FsContext, NULL,
                                       FALSE, FALSE, 0, NULL, NULL, NULL);
    }
}

NTSTATUS
NtfsSetDisposition(_Inout_ PNTFS_CHANGE Change)
{
    PFileContextBlock FileCB = Change->FileCB;
    PNTFS_NATIVE_LCB Lcb = FileCB->NativeCcb.Lcb;
    ULONG Flags;
    BOOLEAN Handled;
    NTSTATUS Result;

    if (Change->Stack->Parameters.SetFile.FileInformationClass == FileDispositionInformationEx)
        Flags = ((PFILE_DISPOSITION_INFORMATION_EX)Change->Buffer)->Flags;
    else
        Flags = ((PFILE_DISPOSITION_INFORMATION)Change->Buffer)->DeleteFile ? FILE_DISPOSITION_DELETE : 0;
    if (Flags & ~NTFS_DISPOSITION_FLAGS)
        return STATUS_NOT_SUPPORTED;

    Result = NtfsTxfSetDisposition(Change->VolCB, FileCB, Flags, &Handled);
    if (Handled)
        return Result;
    if (Lcb && NtfsIsLinkDetached(Lcb))
        return STATUS_FILE_DELETED;

    if (Flags & FILE_DISPOSITION_ON_CLOSE)
    {
        /* The delete-on-close state of a handle can be given up, but only the open can ask for it */
        if (!(Flags & FILE_DISPOSITION_DELETE))
            FileCB->CreateOptions &= ~FILE_DELETE_ON_CLOSE;
        return !(Flags & FILE_DISPOSITION_DELETE) || (FileCB->CreateOptions & FILE_DELETE_ON_CLOSE)
                   ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED;
    }

    Result = (Flags & FILE_DISPOSITION_DELETE) ? NtfsCheckDelete(Change, Flags) : STATUS_SUCCESS;
    if (NT_SUCCESS(Result))
        NtfsMarkForDelete(Change, Flags);
    return Result;
}
