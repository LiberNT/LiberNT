/*
 * PROJECT:     LiberNT kernel32
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Replaces a file by another one that takes over its properties
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

#define REPLACE_VALID_FLAGS (REPLACEFILE_WRITE_THROUGH | REPLACEFILE_IGNORE_MERGE_ERRORS | REPLACEFILE_IGNORE_ACL_ERRORS)
#define REPLACE_KEPT_ATTRIBUTES (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE | \
                                 FILE_ATTRIBUTE_TEMPORARY | FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED)
#define REPLACE_COPY_SIZE 0x10000

static PVOID
ReplaceAllocate(_In_ SIZE_T Size)
{
    return RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
}

static VOID
ReplaceFree(_In_opt_ PVOID Memory)
{
    if (Memory)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Memory);
}

static BOOLEAN
ReplaceIsUnsupported(_In_ NTSTATUS Status)
{
    return Status == STATUS_INVALID_DEVICE_REQUEST || Status == STATUS_NOT_SUPPORTED ||
           Status == STATUS_NOT_IMPLEMENTED || Status == STATUS_INVALID_INFO_CLASS ||
           Status == STATUS_INVALID_PARAMETER;
}

static NTSTATUS
ReplaceOpen(
    _In_ PUNICODE_STRING Name,
    _In_ ACCESS_MASK Access,
    _In_ ULONG ShareAccess,
    _Out_ PHANDLE File)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;

    InitializeObjectAttributes(&ObjectAttributes, Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    return NtOpenFile(File,
                      Access | SYNCHRONIZE,
                      &ObjectAttributes,
                      &IoStatus,
                      ShareAccess,
                      FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT);
}

static NTSTATUS
ReplaceRename(
    _In_ HANDLE File,
    _In_ PUNICODE_STRING NewName,
    _In_ FILE_INFORMATION_CLASS Class,
    _In_ ULONG Flags)
{
    PFILE_RENAME_INFORMATION Information;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    ULONG Size = FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) + NewName->Length;

    Size = max(Size, sizeof(*Information));
    Information = ReplaceAllocate(Size);
    if (!Information)
        return STATUS_NO_MEMORY;

    RtlZeroMemory(Information, Size);
    if (Class == FileRenameInformationEx)
        Information->Flags = Flags;
    else
        Information->ReplaceIfExists = (Flags & FILE_RENAME_REPLACE_IF_EXISTS) != 0;
    Information->FileNameLength = NewName->Length;
    RtlCopyMemory(Information->FileName, NewName->Buffer, NewName->Length);
    Status = NtSetInformationFile(File, &IoStatus, Information, Size, Class);
    ReplaceFree(Information);
    return Status;
}

static NTSTATUS
ReplaceCopyDacl(
    _In_ HANDLE Replaced,
    _In_ HANDLE Replacement)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    SECURITY_DESCRIPTOR_CONTROL Control;
    SECURITY_INFORMATION Information;
    ULONG Size = 0, Needed = 0, Revision;
    NTSTATUS Status;

    for (;;)
    {
        Status = NtQuerySecurityObject(Replaced, DACL_SECURITY_INFORMATION, Descriptor, Size, &Needed);
        if (Status != STATUS_BUFFER_TOO_SMALL || Needed <= Size)
            break;
        ReplaceFree(Descriptor);
        Size = Needed;
        Descriptor = ReplaceAllocate(Size);
        if (!Descriptor)
            return STATUS_NO_MEMORY;
    }

    if (NT_SUCCESS(Status))
        Status = RtlGetControlSecurityDescriptor(Descriptor, &Control, &Revision);
    if (NT_SUCCESS(Status))
    {
        Information = DACL_SECURITY_INFORMATION |
                      ((Control & SE_DACL_PROTECTED) ? PROTECTED_DACL_SECURITY_INFORMATION : UNPROTECTED_DACL_SECURITY_INFORMATION);
        Status = NtSetSecurityObject(Replacement, Information, Descriptor);
    }
    ReplaceFree(Descriptor);
    return ReplaceIsUnsupported(Status) ? STATUS_SUCCESS : Status;
}

static NTSTATUS
ReplaceCopyStream(
    _In_ PUNICODE_STRING ReplacedName,
    _In_ PUNICODE_STRING ReplacementName,
    _In_ PUNICODE_STRING Stream)
{
    FILE_DISPOSITION_INFORMATION Disposition = { TRUE };
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Source, Target;
    HANDLE SourceFile = NULL, TargetFile = NULL;
    IO_STATUS_BLOCK IoStatus;
    PVOID Buffer = NULL;
    NTSTATUS Status = STATUS_NO_MEMORY;

    if (ReplacedName->Length + Stream->Length > UNICODE_STRING_MAX_BYTES ||
        ReplacementName->Length + Stream->Length > UNICODE_STRING_MAX_BYTES)
    {
        return STATUS_NAME_TOO_LONG;
    }

    RtlInitEmptyUnicodeString(&Source, ReplaceAllocate(ReplacedName->Length + Stream->Length), ReplacedName->Length + Stream->Length);
    RtlInitEmptyUnicodeString(&Target, ReplaceAllocate(ReplacementName->Length + Stream->Length), ReplacementName->Length + Stream->Length);
    Buffer = ReplaceAllocate(REPLACE_COPY_SIZE);
    if (!Source.Buffer || !Target.Buffer || !Buffer)
        goto Cleanup;
    RtlCopyUnicodeString(&Source, ReplacedName);
    RtlAppendUnicodeStringToString(&Source, Stream);
    RtlCopyUnicodeString(&Target, ReplacementName);
    RtlAppendUnicodeStringToString(&Target, Stream);

    Status = ReplaceOpen(&Source, FILE_READ_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &SourceFile);
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    InitializeObjectAttributes(&ObjectAttributes, &Target, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtCreateFile(&TargetFile,
                          FILE_WRITE_DATA | DELETE | SYNCHRONIZE,
                          &ObjectAttributes,
                          &IoStatus,
                          NULL,
                          0,
                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                          FILE_CREATE,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT,
                          NULL,
                          0);
    if (Status == STATUS_OBJECT_NAME_COLLISION)
    {
        /* The replacement keeps its own stream */
        Status = STATUS_SUCCESS;
        goto Cleanup;
    }
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    for (;;)
    {
        Status = NtReadFile(SourceFile, NULL, NULL, NULL, &IoStatus, Buffer, REPLACE_COPY_SIZE, NULL, NULL);
        if (Status == STATUS_END_OF_FILE || (NT_SUCCESS(Status) && !IoStatus.Information))
        {
            Status = STATUS_SUCCESS;
            break;
        }
        if (NT_SUCCESS(Status))
            Status = NtWriteFile(TargetFile, NULL, NULL, NULL, &IoStatus, Buffer, (ULONG)IoStatus.Information, NULL, NULL);
        if (!NT_SUCCESS(Status))
        {
            NtSetInformationFile(TargetFile, &IoStatus, &Disposition, sizeof(Disposition), FileDispositionInformation);
            break;
        }
    }

Cleanup:
    if (TargetFile)
        NtClose(TargetFile);
    if (SourceFile)
        NtClose(SourceFile);
    ReplaceFree(Buffer);
    ReplaceFree(Target.Buffer);
    ReplaceFree(Source.Buffer);
    return Status;
}

static NTSTATUS
ReplaceCopyStreams(
    _In_ HANDLE Replaced,
    _In_ PUNICODE_STRING ReplacedName,
    _In_ PUNICODE_STRING ReplacementName)
{
    static const UNICODE_STRING DataStream = RTL_CONSTANT_STRING(L"::$DATA");
    PFILE_STREAM_INFORMATION Streams = NULL, Entry;
    ULONG Size = 0x400;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Name;
    NTSTATUS Status, FirstError = STATUS_SUCCESS;

    do
    {
        ReplaceFree(Streams);
        Size *= 2;
        Streams = ReplaceAllocate(Size);
        if (!Streams)
            return STATUS_NO_MEMORY;
        Status = NtQueryInformationFile(Replaced, &IoStatus, Streams, Size, FileStreamInformation);
    } while ((Status == STATUS_BUFFER_OVERFLOW || Status == STATUS_BUFFER_TOO_SMALL) && Size < 0x1000000);

    if (!NT_SUCCESS(Status) || !IoStatus.Information)
    {
        ReplaceFree(Streams);
        return ReplaceIsUnsupported(Status) ? STATUS_SUCCESS : Status;
    }

    for (Entry = Streams;; Entry = (PFILE_STREAM_INFORMATION)((PUCHAR)Entry + Entry->NextEntryOffset))
    {
        Name.Buffer = Entry->StreamName;
        Name.Length = Name.MaximumLength = (USHORT)Entry->StreamNameLength;
        if (!RtlEqualUnicodeString(&Name, &DataStream, TRUE))
        {
            Status = ReplaceCopyStream(ReplacedName, ReplacementName, &Name);
            if (!NT_SUCCESS(Status) && NT_SUCCESS(FirstError))
                FirstError = Status;
        }
        if (!Entry->NextEntryOffset)
            break;
    }
    ReplaceFree(Streams);
    return FirstError;
}

/* TODO: the object identifier, compression and encryption of the replaced file are not taken over */
static NTSTATUS
ReplaceMerge(
    _In_ HANDLE Replaced,
    _In_ PUNICODE_STRING ReplacedName,
    _In_ PFILE_BASIC_INFORMATION ReplacedInformation,
    _In_ HANDLE Replacement,
    _In_ PUNICODE_STRING ReplacementName,
    _In_ BOOLEAN DaclAccess,
    _In_ ULONG Flags)
{
    FILE_BASIC_INFORMATION Information = { 0 };
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    Status = DaclAccess ? ReplaceCopyDacl(Replaced, Replacement) : STATUS_ACCESS_DENIED;
    if (!NT_SUCCESS(Status) && !(Flags & (REPLACEFILE_IGNORE_ACL_ERRORS | REPLACEFILE_IGNORE_MERGE_ERRORS)))
        return Status;

    Status = ReplaceCopyStreams(Replaced, ReplacedName, ReplacementName);
    if (!NT_SUCCESS(Status) && !(Flags & REPLACEFILE_IGNORE_MERGE_ERRORS))
        return Status;

    Information.CreationTime = ReplacedInformation->CreationTime;
    Information.FileAttributes = ReplacedInformation->FileAttributes & REPLACE_KEPT_ATTRIBUTES;
    if (!Information.FileAttributes)
        Information.FileAttributes = FILE_ATTRIBUTE_NORMAL;
    Status = NtSetInformationFile(Replacement, &IoStatus, &Information, sizeof(Information), FileBasicInformation);
    return (Flags & REPLACEFILE_IGNORE_MERGE_ERRORS) ? STATUS_SUCCESS : Status;
}

/*
 * @implemented
 */
BOOL
WINAPI
ReplaceFileW(
    LPCWSTR lpReplacedFileName,
    LPCWSTR lpReplacementFileName,
    LPCWSTR lpBackupFileName,
    DWORD dwReplaceFlags,
    LPVOID lpExclude,
    LPVOID lpReserved)
{
    const ACCESS_MASK ReplacementAccess = FILE_GENERIC_READ | DELETE | FILE_WRITE_ATTRIBUTES;
    UNICODE_STRING ReplacedName = { 0 }, ReplacementName = { 0 }, BackupName = { 0 };
    HANDLE Replaced = NULL, Replacement = NULL;
    FILE_BASIC_INFORMATION Information;
    IO_STATUS_BLOCK IoStatus;
    BOOLEAN DaclAccess = TRUE;
    NTSTATUS Status;
    DWORD Error = ERROR_SUCCESS;

    if (!lpReplacedFileName || !lpReplacementFileName || lpExclude || lpReserved || (dwReplaceFlags & ~REPLACE_VALID_FLAGS))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!RtlDosPathNameToNtPathName_U(lpReplacedFileName, &ReplacedName, NULL, NULL) ||
        !RtlDosPathNameToNtPathName_U(lpReplacementFileName, &ReplacementName, NULL, NULL))
    {
        Error = ERROR_PATH_NOT_FOUND;
        goto Cleanup;
    }

    Status = ReplaceOpen(&ReplacedName,
                         DELETE | READ_CONTROL | FILE_READ_ATTRIBUTES,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         &Replaced);
    if (NT_SUCCESS(Status))
        Status = NtQueryInformationFile(Replaced, &IoStatus, &Information, sizeof(Information), FileBasicInformation);
    if (NT_SUCCESS(Status) && (Information.FileAttributes & FILE_ATTRIBUTE_READONLY))
        Status = STATUS_ACCESS_DENIED;
    if (!NT_SUCCESS(Status))
        goto Failed;

    /* No sharing: nobody may use the replacement, and a file cannot replace itself */
    Status = ReplaceOpen(&ReplacementName, ReplacementAccess | FILE_WRITE_DATA | WRITE_DAC, 0, &Replacement);
    if (Status == STATUS_ACCESS_DENIED && (dwReplaceFlags & (REPLACEFILE_IGNORE_ACL_ERRORS | REPLACEFILE_IGNORE_MERGE_ERRORS)))
    {
        DaclAccess = FALSE;
        Status = ReplaceOpen(&ReplacementName, ReplacementAccess | FILE_WRITE_DATA, 0, &Replacement);
    }
    if (!NT_SUCCESS(Status))
        goto Failed;

    Status = ReplaceMerge(Replaced, &ReplacedName, &Information, Replacement, &ReplacementName, DaclAccess, dwReplaceFlags);
    if (!NT_SUCCESS(Status))
        goto Failed;

    if (!lpBackupFileName)
    {
        /* The name never stops to exist, and a reader of the old file keeps it until it closes its handle */
        Status = ReplaceRename(Replacement,
                               &ReplacedName,
                               FileRenameInformationEx,
                               FILE_RENAME_REPLACE_IF_EXISTS | FILE_RENAME_POSIX_SEMANTICS);
        if (ReplaceIsUnsupported(Status))
        {
            NtClose(Replaced);
            Replaced = NULL;
            Status = ReplaceRename(Replacement, &ReplacedName, FileRenameInformation, FILE_RENAME_REPLACE_IF_EXISTS);
        }
        if (!NT_SUCCESS(Status))
            Error = ERROR_UNABLE_TO_MOVE_REPLACEMENT;
        goto Cleanup;
    }

    if (!RtlDosPathNameToNtPathName_U(lpBackupFileName, &BackupName, NULL, NULL))
    {
        Error = ERROR_PATH_NOT_FOUND;
        goto Cleanup;
    }
    Status = ReplaceRename(Replaced, &BackupName, FileRenameInformation, FILE_RENAME_REPLACE_IF_EXISTS);
    if (!NT_SUCCESS(Status))
    {
        Error = ERROR_UNABLE_TO_REMOVE_REPLACED;
        goto Cleanup;
    }
    Status = ReplaceRename(Replacement, &ReplacedName, FileRenameInformation, 0);
    if (!NT_SUCCESS(Status))
    {
        Status = ReplaceRename(Replaced, &ReplacedName, FileRenameInformation, 0);
        Error = NT_SUCCESS(Status) ? ERROR_UNABLE_TO_MOVE_REPLACEMENT : ERROR_UNABLE_TO_MOVE_REPLACEMENT_2;
    }
    goto Cleanup;

Failed:
    Error = RtlNtStatusToDosError(Status);

Cleanup:
    if (Replacement)
        NtClose(Replacement);
    if (Replaced)
        NtClose(Replaced);
    RtlFreeUnicodeString(&BackupName);
    RtlFreeUnicodeString(&ReplacementName);
    RtlFreeUnicodeString(&ReplacedName);
    if (Error != ERROR_SUCCESS)
    {
        SetLastError(Error);
        return FALSE;
    }
    return TRUE;
}

/* EOF */
