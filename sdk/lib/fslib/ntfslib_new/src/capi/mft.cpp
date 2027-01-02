/*
 * PROJECT:     ReactOS NTFS library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     C interface for MFT class
 * COPYRIGHT:   Copyright 2026 Carl Bialorucki <carl.bialorucki@reactos.org>
 */

#include "ntfslib_new.h"
#include "ntfslib_new_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

BOOLEAN
NtfsGetAllocationRecordOffset(_In_ PNtfsMasterFileTable Mft, _Out_ PULONGLONG Offset, _Out_ PULONG Size)
{
    PMasterFileTable Table = reinterpret_cast<PMasterFileTable>(Mft);
    ULONGLONG Number;
    if (!NT_SUCCESS(Table->FindAllocationCandidate(&Number)) ||
        !NT_SUCCESS(Table->GetFileRecordDiskOffset(Number, Offset)))
        return FALSE;
    Table->FreeRecordHint = Number;
    *Size = Table->FileRecordSize;
    return TRUE;
}

NTSTATUS
NtfsMasterFileTableGetFileRecordFromQuery(
    _In_ PNtfsMasterFileTable Mft,
    _In_ PWCHAR Query,
    _Out_ PNtfsFileRecord* File)
{
    return reinterpret_cast<PMasterFileTable>(Mft)->GetFileRecordFromQuery(Query, reinterpret_cast<PFileRecord*>(File));
}

static
NTSTATUS
NtfsMasterFileTableGetFileRecordInDirectoryInternal(
    _In_ PNtfsMasterFileTable Mft,
    _In_ PNtfsFileRecord ParentDirectory,
    _Inout_ PWCHAR Name,
    _In_ ULONG NameLength,
    _Out_ PNtfsFileRecord* File,
    _In_ BOOLEAN CanonicalizeName)
{
    WCHAR InlineName[NTFS_MAX_FILE_NAME_LENGTH + 1];
    PWCHAR TerminatedName = InlineName;
    NTSTATUS Status;

    if (!Mft || !ParentDirectory || !Name || !File)
        return STATUS_INVALID_PARAMETER;
    *File = NULL;
    if (NameLength == 0 ||
        NameLength > MAXUSHORT / sizeof(WCHAR))
    {
        return STATUS_INVALID_PARAMETER;
    }
    NTFS_FILE_RECORD_OPERATION(ParentDirectory);

    if (NameLength >= RTL_NUMBER_OF(InlineName))
    {
        TerminatedName =
            new(PagedPool, TAG_NTFS)
                WCHAR[(SIZE_T)NameLength + 1];
        if (!TerminatedName)
            return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlCopyMemory(TerminatedName,
                  Name,
                  NameLength * sizeof(WCHAR));
    TerminatedName[NameLength] = 0;

    Status = reinterpret_cast<PMasterFileTable>(Mft)->
        GetFileRecordInDirectory(
            reinterpret_cast<PFileRecord>(ParentDirectory),
            TerminatedName,
            reinterpret_cast<PFileRecord*>(File),
            CanonicalizeName);
    if (CanonicalizeName && Status == STATUS_SUCCESS)
    {
        RtlCopyMemory(Name, TerminatedName, NameLength * sizeof(WCHAR));
    }

    if (TerminatedName != InlineName)
        delete[] TerminatedName;
    return Status;
}

NTSTATUS
NtfsMasterFileTableGetFileRecordInDirectory(
    _In_ PNtfsMasterFileTable Mft,
    _In_ PNtfsFileRecord ParentDirectory,
    _In_reads_(NameLength) PWCHAR Name,
    _In_ ULONG NameLength,
    _Out_ PNtfsFileRecord* File)
{
    return NtfsMasterFileTableGetFileRecordInDirectoryInternal(
        Mft, ParentDirectory, Name, NameLength, File, FALSE);
}

NTSTATUS
NtfsMasterFileTableGetFileRecordInDirectoryCanonical(
    _In_ PNtfsMasterFileTable Mft,
    _In_ PNtfsFileRecord ParentDirectory,
    _Inout_ PWCHAR Name,
    _In_ ULONG NameLength,
    _Out_ PNtfsFileRecord* File)
{
    return NtfsMasterFileTableGetFileRecordInDirectoryInternal(
        Mft, ParentDirectory, Name, NameLength, File, TRUE);
}

static
NTSTATUS
NtfsMasterFileTableGetFileRecordFromQueryInternal(
    _In_ PNtfsMasterFileTable Mft,
    _Inout_ PWCHAR Query,
    _In_ ULONG QueryLength,
    _In_ BOOLEAN OpenFinalReparsePoint,
    _Out_ PULONG RemainingNameLength,
    _Out_ PNtfsFileRecord* File,
    _In_ BOOLEAN CanonicalizeName)
{
    WCHAR InlineQuery[260];
    PWCHAR TerminatedQuery = InlineQuery;
    NTSTATUS Status;

    if (!Mft || !Query ||
        !RemainingNameLength || !File)
        return STATUS_INVALID_PARAMETER;
    *RemainingNameLength = 0;
    *File = NULL;
    if (QueryLength >
        MAXUSHORT / sizeof(WCHAR))
    {
        return STATUS_NAME_TOO_LONG;
    }

    if (QueryLength >= RTL_NUMBER_OF(InlineQuery))
    {
        TerminatedQuery =
            new(PagedPool, TAG_NTFS)
                WCHAR[(SIZE_T)QueryLength + 1];
        if (!TerminatedQuery)
            return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlCopyMemory(TerminatedQuery,
                  Query,
                  QueryLength * sizeof(WCHAR));
    TerminatedQuery[QueryLength] = 0;

    Status = reinterpret_cast<PMasterFileTable>(Mft)->
        GetFileRecordFromQuery(
            TerminatedQuery,
            reinterpret_cast<PFileRecord*>(File),
            TRUE,
            OpenFinalReparsePoint,
            RemainingNameLength,
            CanonicalizeName);
    if (CanonicalizeName && (Status == STATUS_SUCCESS || Status == STATUS_REPARSE))
    {
        RtlCopyMemory(Query, TerminatedQuery, QueryLength * sizeof(WCHAR));
    }
    if (TerminatedQuery != InlineQuery)
        delete[] TerminatedQuery;
    return Status;
}

NTSTATUS
NtfsMasterFileTableGetFileRecordFromQueryEx(
    _In_ PNtfsMasterFileTable Mft,
    _In_reads_(QueryLength) PWCHAR Query,
    _In_ ULONG QueryLength,
    _In_ BOOLEAN OpenFinalReparsePoint,
    _Out_ PULONG RemainingNameLength,
    _Out_ PNtfsFileRecord* File)
{
    return NtfsMasterFileTableGetFileRecordFromQueryInternal(
        Mft,
        Query,
        QueryLength,
        OpenFinalReparsePoint,
        RemainingNameLength,
        File,
        FALSE);
}

NTSTATUS
NtfsMasterFileTableGetFileRecordFromQueryCanonical(
    _In_ PNtfsMasterFileTable Mft,
    _Inout_ PWCHAR Query,
    _In_ ULONG QueryLength,
    _In_ BOOLEAN OpenFinalReparsePoint,
    _Out_ PULONG RemainingNameLength,
    _Out_ PNtfsFileRecord* File)
{
    return NtfsMasterFileTableGetFileRecordFromQueryInternal(
        Mft,
        Query,
        QueryLength,
        OpenFinalReparsePoint,
        RemainingNameLength,
        File,
        TRUE);
}

NTSTATUS
NtfsMasterFileTableReadFileRecord(
    _In_ PNtfsMasterFileTable Mft,
    _In_ ULONGLONG RequestedFileReference,
    _Out_ PULONGLONG ReturnedFileReference,
    _Out_opt_ PUCHAR Buffer,
    _Inout_ PULONG BufferLength)
{
    if (!Mft)
        return STATUS_INVALID_PARAMETER;
    return reinterpret_cast<PMasterFileTable>(Mft)->
        ReadFileRecord(RequestedFileReference,
                       ReturnedFileReference,
                       Buffer,
                       BufferLength);
}

static NTSTATUS
NtfsCopyTerminatedQuery(
    _In_reads_(QueryLength) PWCHAR Query,
    _In_ ULONG QueryLength,
    _Outptr_ PWCHAR* TerminatedQuery)
{
    *TerminatedQuery = NULL;
    if (!Query)
        return STATUS_INVALID_PARAMETER;
    if (QueryLength > MAXUSHORT / sizeof(WCHAR))
        return STATUS_NAME_TOO_LONG;

    *TerminatedQuery =
        new(PagedPool, TAG_NTFS)
            WCHAR[(SIZE_T)QueryLength + 1];
    if (!*TerminatedQuery)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(*TerminatedQuery,
                  Query,
                  QueryLength * sizeof(WCHAR));
    (*TerminatedQuery)[QueryLength] = 0;
    return STATUS_SUCCESS;
}

NTSTATUS
NtfsMasterFileTableCreateFile(
    _In_ PNtfsMasterFileTable Mft,
    _In_reads_(QueryLength) PWCHAR Query,
    _In_ ULONG QueryLength,
    _In_ BOOLEAN IsDirectory,
    _In_ ULONG FileAttributes,
    _Out_ PNtfsFileRecord* File)
{
    return NtfsMasterFileTableCreateFileEx(Mft, Query, QueryLength, IsDirectory, FileAttributes, NULL, 0, NULL, 0, File);
}

NTSTATUS
NtfsMasterFileTableCreateWofFile(
    _In_ PNtfsMasterFileTable Mft,
    _In_reads_(QueryLength) PWCHAR Query,
    _In_ ULONG QueryLength,
    _In_ ULONG FileAttributes,
    _In_ ULONGLONG Size,
    _In_reads_bytes_(ReparseLength) const UCHAR* Reparse,
    _In_ ULONG ReparseLength)
{
    PNtfsFileRecord File = NULL;
    NTSTATUS Status;

    if (!Reparse || ReparseLength < sizeof(UINT32) || Size == 0 ||
        *reinterpret_cast<const UINT32*>(Reparse) != NTFS_IO_REPARSE_TAG_WOF)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = NtfsMasterFileTableCreateFile(Mft, Query, QueryLength, FALSE, FileAttributes, &File);
    if (NT_SUCCESS(Status))
        Status = NtfsFileRecordSetSparse(File, TypeData, NULL, TRUE);
    if (NT_SUCCESS(Status))
        Status = NtfsFileRecordSetFileDataSize(File, TypeData, NULL, Size);
    if (NT_SUCCESS(Status))
        Status = NtfsFileRecordSetReparsePoint(File, Reparse, ReparseLength);

    NtfsFileRecordDestroy(File);
    return Status;
}

NTSTATUS
NtfsMasterFileTableCreateFileEx(
    _In_ PNtfsMasterFileTable Mft,
    _In_reads_(QueryLength) PWCHAR Query,
    _In_ ULONG QueryLength,
    _In_ BOOLEAN IsDirectory,
    _In_ ULONG FileAttributes,
    _In_opt_ PCWSTR ShortName,
    _In_ ULONG ShortNameLength,
    _In_opt_ const UCHAR* SecurityDescriptor,
    _In_ ULONG SecurityDescriptorLength,
    _Out_ PNtfsFileRecord* File)
{
    return NtfsMasterFileTableCreateFileExWithEas(
        Mft, Query, QueryLength, IsDirectory, FileAttributes,
        SecurityDescriptor, SecurityDescriptorLength, NULL, 0, File);
}

NTSTATUS
NtfsMasterFileTableCreateFileExWithEas(
    _In_ PNtfsMasterFileTable Mft,
    _In_reads_(QueryLength) PWCHAR Query,
    _In_ ULONG QueryLength,
    _In_ BOOLEAN IsDirectory,
    _In_ ULONG FileAttributes,
    _In_opt_ const UCHAR* SecurityDescriptor,
    _In_ ULONG SecurityDescriptorLength,
    _In_reads_opt_(EaCount) const NtfsExtendedAttributeUpdate* Eas,
    _In_ ULONG EaCount,
    _Out_ PNtfsFileRecord* File)
{
    PWCHAR TerminatedQuery;
    NTSTATUS Status;

    if (!Mft || !File)
        return STATUS_INVALID_PARAMETER;
    *File = NULL;
    Status = NtfsCopyTerminatedQuery(
        Query,
        QueryLength,
        &TerminatedQuery);
    if (!NT_SUCCESS(Status))
        return Status;

    Status =
        reinterpret_cast<PMasterFileTable>(Mft)->
            CreateFile(
                TerminatedQuery,
                IsDirectory,
                FileAttributes,
                reinterpret_cast<PFileRecord*>(File),
                ShortName,
                ShortNameLength,
                SecurityDescriptor,
                SecurityDescriptorLength,
                Eas,
                EaCount);
    delete[] TerminatedQuery;
    return Status;
}

NTSTATUS
NtfsMasterFileTableCreateFileInDirectory(
    _In_ PNtfsMasterFileTable Mft,
    _In_ PNtfsFileRecord Parent,
    _In_reads_(NameLength) PWCHAR Name,
    _In_ ULONG NameLength,
    _In_ BOOLEAN IsDirectory,
    _In_ ULONG FileAttributes,
    _In_ BOOLEAN NameKnownMissing,
    _In_opt_ PCWSTR ShortName,
    _In_ ULONG ShortNameLength,
    _Out_ PNtfsFileRecord* File)
{
    return NtfsMasterFileTableCreateFileInDirectoryEx(Mft, Parent, Name, NameLength, IsDirectory, FileAttributes,
                                                      NameKnownMissing, ShortName, ShortNameLength, NULL, 0, File);
}

NTSTATUS
NtfsMasterFileTableCreateFileInDirectoryEx(
    _In_ PNtfsMasterFileTable Mft,
    _In_ PNtfsFileRecord Parent,
    _In_reads_(NameLength) PWCHAR Name,
    _In_ ULONG NameLength,
    _In_ BOOLEAN IsDirectory,
    _In_ ULONG FileAttributes,
    _In_ BOOLEAN NameKnownMissing,
    _In_opt_ PCWSTR ShortName,
    _In_ ULONG ShortNameLength,
    _In_opt_ const UCHAR* SecurityDescriptor,
    _In_ ULONG SecurityDescriptorLength,
    _Out_ PNtfsFileRecord* File)
{
    return NtfsMasterFileTableCreateFileInDirectoryExWithEas(
        Mft, Parent, Name, NameLength, IsDirectory, FileAttributes,
                                                       NameKnownMissing, ShortName, ShortNameLength,
        SecurityDescriptor, SecurityDescriptorLength, NULL, 0, File);
}

NTSTATUS
NtfsMasterFileTableCreateFileInDirectoryExWithEas(
    _In_ PNtfsMasterFileTable Mft,
    _In_ PNtfsFileRecord Parent,
    _In_reads_(NameLength) PWCHAR Name,
    _In_ ULONG NameLength,
    _In_ BOOLEAN IsDirectory,
    _In_ ULONG FileAttributes,
    _In_ BOOLEAN NameKnownMissing,
    _In_opt_ PCWSTR ShortName,
    _In_ ULONG ShortNameLength,
    _In_opt_ const UCHAR* SecurityDescriptor,
    _In_ ULONG SecurityDescriptorLength,
    _In_reads_opt_(EaCount) const NtfsExtendedAttributeUpdate* Eas,
    _In_ ULONG EaCount,
    _Out_ PNtfsFileRecord* File)
{
    if (!Mft || !Parent || !File)
        return STATUS_INVALID_PARAMETER;
    *File = NULL;
    NTFS_FILE_RECORD_OPERATION(Parent);
    return reinterpret_cast<PMasterFileTable>(Mft)->
        CreateFileInDirectory(
            reinterpret_cast<PFileRecord>(Parent),
            Name,
            NameLength,
            IsDirectory,
            FileAttributes,
            NameKnownMissing,
            reinterpret_cast<PFileRecord*>(File),
            ShortName,
            ShortNameLength,
            SecurityDescriptor,
            SecurityDescriptorLength,
            Eas,
            EaCount);
}

NTSTATUS
NtfsMasterFileTableCreateFileWithEas(
    _In_ PNtfsMasterFileTable Mft,
    _In_ PNtfsFileRecord Parent,
    _In_reads_(NameLength) PWCHAR Name,
    _In_ ULONG NameLength,
    _In_ BOOLEAN IsDirectory,
    _In_ ULONG FileAttributes,
    _In_ BOOLEAN NameKnownMissing,
    _In_reads_opt_(EaCount) const NtfsExtendedAttributeUpdate* Eas,
    _In_ ULONG EaCount,
    _Out_ PNtfsFileRecord* File)
{
    if (!Mft || !Parent || !File)
        return STATUS_INVALID_PARAMETER;
    *File = NULL;
    NTFS_FILE_RECORD_OPERATION(Parent);
    return reinterpret_cast<PMasterFileTable>(Mft)->
        CreateFileInDirectory(
            reinterpret_cast<PFileRecord>(Parent),
            Name,
            NameLength,
            IsDirectory,
            FileAttributes,
            NameKnownMissing,
            reinterpret_cast<PFileRecord*>(File),
            NULL,
            0,
            NULL,
            0,
            Eas,
            EaCount);
}

NTSTATUS
NtfsMasterFileTableDeleteFile(
    _In_ PNtfsMasterFileTable Mft,
    _In_reads_(QueryLength) PWCHAR Query,
    _In_ ULONG QueryLength,
    _In_ BOOLEAN RemoveDirectory)
{
    return NtfsMasterFileTableDeleteFileEx(
        Mft,
        Query,
        QueryLength,
        RemoveDirectory,
        NULL,
        TRUE,
        NULL);
}

NTSTATUS
NtfsMasterFileTableDeleteFileEx(
    _In_ PNtfsMasterFileTable Mft,
    _In_reads_(QueryLength) PWCHAR Query,
    _In_ ULONG QueryLength,
    _In_ BOOLEAN RemoveDirectory,
    _In_opt_ PNtfsFileRecord CanonicalRecord,
    _In_ BOOLEAN CanDeleteRecord,
    _Out_opt_ PBOOLEAN RecordDeleted)
{
    PWCHAR TerminatedQuery;
    NTSTATUS Status;

    if (RecordDeleted)
        *RecordDeleted = FALSE;
    if (!Mft)
        return STATUS_INVALID_PARAMETER;
    if (CanonicalRecord)
        NTFS_FILE_RECORD_OPERATION(CanonicalRecord);
    Status = NtfsCopyTerminatedQuery(
        Query,
        QueryLength,
        &TerminatedQuery);
    if (!NT_SUCCESS(Status))
        return Status;

    Status =
        reinterpret_cast<PMasterFileTable>(Mft)->
            DeleteFile(
                TerminatedQuery,
                RemoveDirectory,
                reinterpret_cast<PFileRecord>(CanonicalRecord),
                CanDeleteRecord,
                RecordDeleted);
    delete[] TerminatedQuery;
    return Status;
}

NTSTATUS
NtfsMasterFileTableUnlinkFile(
    _In_ PNtfsMasterFileTable Mft,
    _In_reads_(QueryLength) PWCHAR Query,
    _In_ ULONG QueryLength,
    _In_ BOOLEAN RemoveDirectory,
    _In_opt_ PNtfsFileRecord CanonicalRecord)
{
    PWCHAR TerminatedQuery;
    NTSTATUS Status;

    if (!Mft)
        return STATUS_INVALID_PARAMETER;
    if (CanonicalRecord)
        NTFS_FILE_RECORD_OPERATION(CanonicalRecord);
    Status = NtfsCopyTerminatedQuery(
        Query,
        QueryLength,
        &TerminatedQuery);
    if (!NT_SUCCESS(Status))
        return Status;

    Status =
        reinterpret_cast<PMasterFileTable>(Mft)->
            DeleteFile(
                TerminatedQuery,
                RemoveDirectory,
                reinterpret_cast<PFileRecord>(CanonicalRecord),
                FALSE,
                NULL,
                TRUE);
    delete[] TerminatedQuery;
    return Status;
}

NTSTATUS
NtfsMasterFileTableDeleteFileInDirectory(
    _In_ PNtfsMasterFileTable Mft,
    _Inout_ PNtfsFileRecord Parent,
    _In_reads_(NameLength) PWCHAR Name,
    _In_ ULONG NameLength,
    _In_ BOOLEAN RemoveDirectory,
    _In_opt_ PNtfsFileRecord CanonicalRecord,
    _In_ BOOLEAN CanDeleteRecord,
    _In_ BOOLEAN KeepUnlinkedRecord,
    _Out_opt_ PBOOLEAN RecordDeleted)
{
    WCHAR TerminatedName[NTFS_MAX_FILE_NAME_LENGTH + 1];

    if (RecordDeleted)
        *RecordDeleted = FALSE;
    if (!Mft || !Parent || !Name || NameLength == 0)
        return STATUS_INVALID_PARAMETER;
    if (NameLength > NTFS_MAX_FILE_NAME_LENGTH)
        return STATUS_OBJECT_NAME_INVALID;
    NTFS_FILE_RECORD_OPERATION(Parent);
    if (CanonicalRecord)
        NTFS_FILE_RECORD_OPERATION(CanonicalRecord);
    RtlCopyMemory(TerminatedName, Name, NameLength * sizeof(WCHAR));
    TerminatedName[NameLength] = 0;
    return reinterpret_cast<PMasterFileTable>(Mft)->
        DeleteFileInDirectory(
            reinterpret_cast<PFileRecord>(Parent),
            TerminatedName,
            NameLength,
            RemoveDirectory,
            reinterpret_cast<PFileRecord>(CanonicalRecord),
            CanDeleteRecord,
            RecordDeleted,
            KeepUnlinkedRecord);
}

NTSTATUS
NtfsMasterFileTableDeleteChild(
    _In_ PNtfsMasterFileTable Mft,
    _Inout_ PNtfsFileRecord Parent,
    _Inout_ PNtfsFileRecord Child,
    _In_reads_(NameLength) PWCHAR Name,
    _In_ ULONG NameLength,
    _In_ BOOLEAN RemoveDirectory,
    _In_opt_ PNtfsFileRecord CanonicalRecord,
    _In_ BOOLEAN CanDeleteRecord,
    _In_ BOOLEAN KeepUnlinkedRecord,
    _Out_opt_ PBOOLEAN RecordDeleted)
{
    WCHAR TerminatedName[NTFS_MAX_FILE_NAME_LENGTH + 1];

    if (RecordDeleted)
        *RecordDeleted = FALSE;
    if (!Mft || !Parent || !Child || !Name || NameLength == 0)
        return STATUS_INVALID_PARAMETER;
    if (NameLength > NTFS_MAX_FILE_NAME_LENGTH)
        return STATUS_OBJECT_NAME_INVALID;
    NTFS_FILE_RECORD_OPERATION(Parent);
    NTFS_FILE_RECORD_OPERATION(Child);
    if (CanonicalRecord)
        NTFS_FILE_RECORD_OPERATION(CanonicalRecord);
    RtlCopyMemory(TerminatedName, Name, NameLength * sizeof(WCHAR));
    TerminatedName[NameLength] = 0;
    return reinterpret_cast<PMasterFileTable>(Mft)->
        DeleteLookedUpChild(
            reinterpret_cast<PFileRecord>(Parent),
            reinterpret_cast<PFileRecord>(Child),
            TerminatedName,
            NameLength,
            RemoveDirectory,
            reinterpret_cast<PFileRecord>(CanonicalRecord),
            CanDeleteRecord,
            RecordDeleted,
            KeepUnlinkedRecord);
}

NTSTATUS
NtfsMasterFileTableDeleteUnlinkedFile(
    _In_ PNtfsMasterFileTable Mft,
    _In_ ULONGLONG FileReference,
    _Out_opt_ PBOOLEAN RecordDeleted)
{
    if (RecordDeleted)
        *RecordDeleted = FALSE;
    if (!Mft)
        return STATUS_INVALID_PARAMETER;
    return reinterpret_cast<PMasterFileTable>(Mft)->
        DeleteUnlinkedFile(FileReference, RecordDeleted);
}

NTSTATUS
NtfsMasterFileTableRenameFile(
    _In_ PNtfsMasterFileTable Mft,
    _In_reads_(OldQueryLength) PWCHAR OldQuery,
    _In_ ULONG OldQueryLength,
    _In_reads_(NewQueryLength) PWCHAR NewQuery,
    _In_ ULONG NewQueryLength)
{
    return NtfsMasterFileTableRenameFileEx(Mft, OldQuery, OldQueryLength,
                                           NewQuery, NewQueryLength, NULL, 0);
}

NTSTATUS
NtfsMasterFileTableRenameFileEx(
    _In_ PNtfsMasterFileTable Mft,
    _In_reads_(OldQueryLength) PWCHAR OldQuery,
    _In_ ULONG OldQueryLength,
    _In_reads_(NewQueryLength) PWCHAR NewQuery,
    _In_ ULONG NewQueryLength,
    _In_opt_ PCWSTR ShortName,
    _In_ ULONG ShortNameLength)
{
    PWCHAR TerminatedOld = NULL;
    PWCHAR TerminatedNew = NULL;
    NTSTATUS Status;

    if (!Mft)
        return STATUS_INVALID_PARAMETER;
    Status = NtfsCopyTerminatedQuery(
        OldQuery,
        OldQueryLength,
        &TerminatedOld);
    if (NT_SUCCESS(Status))
    {
        Status = NtfsCopyTerminatedQuery(
            NewQuery,
            NewQueryLength,
            &TerminatedNew);
    }
    if (NT_SUCCESS(Status))
    {
        Status =
            reinterpret_cast<PMasterFileTable>(
                Mft)->
                RenameFile(
                    TerminatedOld,
                    TerminatedNew,
                    ShortName,
                    ShortNameLength);
    }
    delete[] TerminatedNew;
    delete[] TerminatedOld;
    return Status;
}

NTSTATUS
NtfsMasterFileTableCreateHardLink(
    _In_ PNtfsMasterFileTable Mft,
    _In_reads_(ExistingQueryLength)
        PWCHAR ExistingQuery,
    _In_ ULONG ExistingQueryLength,
    _In_reads_(NewQueryLength) PWCHAR NewQuery,
    _In_ ULONG NewQueryLength)
{
    PWCHAR TerminatedExisting = NULL;
    PWCHAR TerminatedNew = NULL;
    NTSTATUS Status;

    if (!Mft)
        return STATUS_INVALID_PARAMETER;
    Status = NtfsCopyTerminatedQuery(
        ExistingQuery,
        ExistingQueryLength,
        &TerminatedExisting);
    if (NT_SUCCESS(Status))
    {
        Status = NtfsCopyTerminatedQuery(
            NewQuery,
            NewQueryLength,
            &TerminatedNew);
    }
    if (NT_SUCCESS(Status))
    {
        Status =
            reinterpret_cast<PMasterFileTable>(
                Mft)->
                CreateHardLink(
                    TerminatedExisting,
                    TerminatedNew);
    }
    delete[] TerminatedNew;
    delete[] TerminatedExisting;
    return Status;
}

#ifdef __cplusplus
}
#endif

NTSTATUS
NtfsMasterFileTableGetPathFromFileReference(
    _In_ PNtfsMasterFileTable Mft,
    _In_ ULONGLONG FileReference,
    _Out_ PWCHAR Buffer,
    _In_ ULONG BufferLength,
    _Out_ PULONG PathLength)
{
    if (!Mft || !Buffer || !PathLength)
        return STATUS_INVALID_PARAMETER;
    return reinterpret_cast<PMasterFileTable>(Mft)->
        GetPathFromFileReference(FileReference,
                                 Buffer,
                                 BufferLength,
                                 PathLength);
}

NTSTATUS
NtfsMasterFileTableGetFileRecordByReference(
    _In_ PNtfsMasterFileTable Mft,
    _In_ ULONGLONG FileReference,
    _Out_ PNtfsFileRecord* File)
{
    ULONGLONG Number = FileReference & 0x0000FFFFFFFFFFFFULL;
    PFileRecord Record = NULL;
    NTSTATUS Status;

    if (!Mft || !File || Number > MAXULONG)
        return STATUS_INVALID_PARAMETER;
    *File = NULL;
    Status = reinterpret_cast<PMasterFileTable>(Mft)->GetFileRecord((ULONG)Number, &Record);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!(Record->Header->Flags & FR_IN_USE) || Record->Header->BaseFileRecord != 0 ||
        Record->Header->SequenceNumber != (USHORT)(FileReference >> 48))
    {
        delete Record;
        return STATUS_FILE_DELETED;
    }
    *File = reinterpret_cast<PNtfsFileRecord>(Record);
    return STATUS_SUCCESS;
}

NTSTATUS
NtfsMasterFileTableGetLinkName(
    _In_ PNtfsMasterFileTable Mft,
    _In_ PNtfsFileRecord File,
    _In_ ULONGLONG ParentReference,
    _In_ PUNICODE_STRING Name,
    _Out_ PUNICODE_STRING LinkName)
{
    if (!Mft || !File || !Name || !LinkName)
        return STATUS_INVALID_PARAMETER;
    NTFS_FILE_RECORD_OPERATION(File);
    return reinterpret_cast<PMasterFileTable>(Mft)->
        GetLinkName(reinterpret_cast<PFileRecord>(File), ParentReference, Name, LinkName);
}

NTSTATUS
NtfsMasterFileTableGetLinkShortName(
    _In_ PNtfsMasterFileTable Mft,
    _In_ PNtfsFileRecord File,
    _In_ ULONGLONG ParentReference,
    _In_ PUNICODE_STRING Name,
    _Out_ PUNICODE_STRING ShortName)
{
    if (!Mft || !File || !Name || !ShortName)
        return STATUS_INVALID_PARAMETER;
    NTFS_FILE_RECORD_OPERATION(File);
    return reinterpret_cast<PMasterFileTable>(Mft)->
        GetLinkShortName(reinterpret_cast<PFileRecord>(File), ParentReference, Name, ShortName);
}

NTSTATUS
NtfsMasterFileTableEnumerateLinks(
    _In_ PNtfsMasterFileTable Mft,
    _In_ PNtfsFileRecord File,
    _Inout_ PULONG Context,
    _Out_ PULONGLONG ParentReference,
    _Out_ PUNICODE_STRING LinkName)
{
    if (!Mft || !File || !Context || !ParentReference || !LinkName)
        return STATUS_INVALID_PARAMETER;
    NTFS_FILE_RECORD_OPERATION(File);
    return reinterpret_cast<PMasterFileTable>(Mft)->
        EnumerateLinks(reinterpret_cast<PFileRecord>(File), Context, ParentReference, LinkName);
}

NTSTATUS
NtfsMasterFileTableIsDescendantDirectory(
    _In_ PNtfsMasterFileTable Mft,
    _In_ ULONGLONG FileReference,
    _In_ ULONGLONG AncestorReference,
    _Out_ PBOOLEAN Descendant)
{
    if (!Mft || !Descendant)
        return STATUS_INVALID_PARAMETER;
    return reinterpret_cast<PMasterFileTable>(Mft)->
        IsDescendantDirectory(FileReference, AncestorReference, Descendant);
}
