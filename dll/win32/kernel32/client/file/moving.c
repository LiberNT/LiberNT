/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Renaming, moving and replacing of files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include "../../include/fileops.h"

#define NDEBUG
#include <debug.h>

#define PRIV_DELETE_ON_SUCCESS 0x1
#define PRIV_ALLOW_NON_TRACKABLE 0x2

#define MOVE_OPTIONS (FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_FOR_BACKUP_INTENT)

/* Opens the entry itself for a mount point or a symbolic link, and what its owner makes of it for any other tag */
static NTSTATUS
OpenEntry(
    _In_ PUNICODE_STRING Name,
    _In_ ACCESS_MASK Access,
    _In_ ULONG Share,
    _In_ ULONG Options,
    _Out_ PHANDLE File)
{
    FILE_ATTRIBUTE_TAG_INFORMATION Tag;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    HANDLE Target;

    Access |= FILE_READ_ATTRIBUTES | SYNCHRONIZE;
    InitializeObjectAttributes(&Attributes, Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(File, Access, &Attributes, &Io, Share, Options | FILE_OPEN_REPARSE_POINT);
    if (Status == STATUS_INVALID_PARAMETER)
        return NtOpenFile(File, Access, &Attributes, &Io, Share, Options);
    if (!NT_SUCCESS(Status))
        return Status;

    if (!NT_SUCCESS(NtQueryInformationFile(*File, &Io, &Tag, sizeof(Tag), FileAttributeTagInformation)) ||
        !(Tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
        Tag.ReparseTag == IO_REPARSE_TAG_MOUNT_POINT || Tag.ReparseTag == IO_REPARSE_TAG_SYMLINK)
        return STATUS_SUCCESS;

    Status = NtOpenFile(&Target, Access, &Attributes, &Io, Share, Options);
    if (Status == STATUS_IO_REPARSE_TAG_NOT_HANDLED)
        return STATUS_SUCCESS;
    NtClose(*File);
    if (NT_SUCCESS(Status))
        *File = Target;
    return Status;
}

/* Adds a pair of names to the list that the session manager works through at the next boot */
static NTSTATUS
AddPendingRename(
    _In_ PCUNICODE_STRING Existing,
    _In_opt_ PCUNICODE_STRING New,
    _In_ BOOLEAN Replace)
{
    static UNICODE_STRING KeyName =
        RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Session Manager");
    static UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"PendingFileRenameOperations");
    PKEY_VALUE_PARTIAL_INFORMATION Value = NULL;
    ULONG Added, Size = 0, Needed = 0x400;
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;
    HANDLE Key;
    PWSTR Next;

    InitializeObjectAttributes(&Attributes, &KeyName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    /* TODO: write the pending rename inside the thread's current transaction (NtCreateKeyTransacted) */
    Status = NtOpenKey(&Key, KEY_QUERY_VALUE | KEY_SET_VALUE, &Attributes);
    if (!NT_SUCCESS(Status))
        return Status;

    /* both names, their terminators, the mark for a replacement and the end of the list */
    Added = Existing->Length + (New ? New->Length : 0) + 4 * sizeof(WCHAR);
    do
    {
        if (Value)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Value);
        Size = Needed;
        Value = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size + Added);
        if (!Value)
        {
            Status = STATUS_NO_MEMORY;
            break;
        }
        Status = NtQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Value, Size, &Needed);
    } while ((Status == STATUS_BUFFER_OVERFLOW || Status == STATUS_BUFFER_TOO_SMALL) && Needed > Size);

    if (Status == STATUS_OBJECT_NAME_NOT_FOUND)
    {
        Value->DataLength = 0;
        Status = STATUS_SUCCESS;
    }
    if (NT_SUCCESS(Status))
    {
        /* the new pair takes the place of the terminator of the list */
        if (Value->DataLength < sizeof(WCHAR))
            Next = (PWSTR)Value->Data;
        else
            Next = (PWSTR)(Value->Data + (Value->DataLength & ~1) - sizeof(WCHAR));

        RtlCopyMemory(Next, Existing->Buffer, Existing->Length);
        Next += Existing->Length / sizeof(WCHAR);
        *Next++ = UNICODE_NULL;
        if (New)
        {
            if (Replace)
                *Next++ = L'!';
            RtlCopyMemory(Next, New->Buffer, New->Length);
            Next += New->Length / sizeof(WCHAR);
        }
        *Next++ = UNICODE_NULL;
        *Next++ = UNICODE_NULL;
        Status = NtSetValueKey(Key, &ValueName, 0, REG_MULTI_SZ, Value->Data, (ULONG)((PUCHAR)Next - Value->Data));
    }

    if (Value)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Value);
    NtClose(Key);
    return Status;
}

static NTSTATUS
RenameOrLink(
    _In_ HANDLE File,
    _In_ PCUNICODE_STRING New,
    _In_ BOOLEAN Replace,
    _In_ BOOLEAN Link)
{
    ULONG Size = FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) + New->Length;
    PFILE_RENAME_INFORMATION Rename;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    C_ASSERT(FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) == FIELD_OFFSET(FILE_LINK_INFORMATION, FileName));

    Size = max(Size, sizeof(*Rename));
    Rename = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    if (!Rename)
        return STATUS_NO_MEMORY;
    Rename->ReplaceIfExists = Replace;
    Rename->RootDirectory = NULL;
    Rename->FileNameLength = New->Length;
    RtlCopyMemory(Rename->FileName, New->Buffer, New->Length);
    Status = NtSetInformationFile(File, &Io, Rename, Size, Link ? FileLinkInformation : FileRenameInformation);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Rename);
    return Status;
}

static BOOL
MoveByCopy(
    _In_ PCWSTR ExistingName,
    _In_ PCWSTR NewName,
    _In_opt_ LPPROGRESS_ROUTINE Routine,
    _In_opt_ PVOID Data,
    _In_ DWORD Flags)
{
    DWORD Attributes;

    if (!BasepCopyFile(ExistingName, NewName, Routine, Data, NULL,
                       (Flags & MOVEFILE_REPLACE_EXISTING) ? 0 : COPY_FILE_FAIL_IF_EXISTS,
                       (Flags & MOVEFILE_WRITE_THROUGH) != 0))
    {
        if (GetLastError() == ERROR_FILE_EXISTS)
            SetLastError(ERROR_ALREADY_EXISTS);
        return FALSE;
    }

    /* the move succeeds even when the original has to stay */
    if (!DeleteFileW(ExistingName))
    {
        Attributes = GetFileAttributesW(ExistingName);
        if (Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_READONLY) &&
            SetFileAttributesW(ExistingName, FILE_ATTRIBUTE_NORMAL) && !DeleteFileW(ExistingName))
            SetFileAttributesW(ExistingName, Attributes);
    }
    return TRUE;
}

/*
 * @implemented
 */
BOOL
WINAPI
MoveFileWithProgressW(
    _In_ LPCWSTR lpExistingFileName,
    _In_opt_ LPCWSTR lpNewFileName,
    _In_opt_ LPPROGRESS_ROUTINE lpProgressRoutine,
    _In_opt_ LPVOID lpData,
    _In_ DWORD dwFlags)
{
    BOOLEAN Replace = (dwFlags & MOVEFILE_REPLACE_EXISTING) != 0;
    BOOLEAN Link = (dwFlags & MOVEFILE_CREATE_HARDLINK) != 0;
    UNICODE_STRING Existing, New;
    NTSTATUS Status;
    HANDLE File;

    if ((dwFlags & MOVEFILE_DELAY_UNTIL_REBOOT) && (dwFlags & (MOVEFILE_COPY_ALLOWED | MOVEFILE_CREATE_HARDLINK)))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!BasepGetNtPath(lpExistingFileName, &Existing, NULL))
        return FALSE;

    if (dwFlags & MOVEFILE_DELAY_UNTIL_REBOOT)
    {
        if (lpNewFileName && !BasepGetNtPath(lpNewFileName, &New, NULL))
        {
            RtlFreeUnicodeString(&Existing);
            return FALSE;
        }
        Status = AddPendingRename(&Existing, lpNewFileName ? &New : NULL, Replace);
        RtlFreeUnicodeString(&Existing);
        if (lpNewFileName)
            RtlFreeUnicodeString(&New);
        if (NT_SUCCESS(Status))
            return TRUE;
        BaseSetLastNTError(Status);
        return FALSE;
    }

    /* TODO: tell the link tracking service, and honor MOVEFILE_FAIL_IF_NOT_TRACKABLE */
    Status = OpenEntry(&Existing, Link ? 0 : DELETE, FILE_SHARE_ALL,
                       MOVE_OPTIONS | ((dwFlags & MOVEFILE_WRITE_THROUGH) ? FILE_WRITE_THROUGH : 0), &File);
    RtlFreeUnicodeString(&Existing);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    if (lpNewFileName && RtlIsDosDeviceName_U(lpNewFileName))
    {
        NtClose(File);
        SetLastError(ERROR_ALREADY_EXISTS);
        return FALSE;
    }
    if (!BasepGetNtPath(lpNewFileName, &New, NULL))
    {
        NtClose(File);
        SetLastError(ERROR_PATH_NOT_FOUND);
        return FALSE;
    }

    Status = RenameOrLink(File, &New, Replace, Link);
    NtClose(File);
    RtlFreeUnicodeString(&New);
    if (NT_SUCCESS(Status))
        return TRUE;
    if (Status == STATUS_NOT_SAME_DEVICE && (dwFlags & MOVEFILE_COPY_ALLOWED) && !Link)
        return MoveByCopy(lpExistingFileName, lpNewFileName, lpProgressRoutine, lpData, dwFlags);
    BaseSetLastNTError(Status);
    return FALSE;
}

/*
 * @implemented
 */
BOOL
WINAPI
MoveFileExW(
    _In_ LPCWSTR lpExistingFileName,
    _In_opt_ LPCWSTR lpNewFileName,
    _In_ DWORD dwFlags)
{
    return MoveFileWithProgressW(lpExistingFileName, lpNewFileName, NULL, NULL, dwFlags);
}

/*
 * @implemented
 */
BOOL
WINAPI
MoveFileW(
    _In_ LPCWSTR lpExistingFileName,
    _In_ LPCWSTR lpNewFileName)
{
    return MoveFileWithProgressW(lpExistingFileName, lpNewFileName, NULL, NULL, MOVEFILE_COPY_ALLOWED);
}

/*
 * @implemented
 */
BOOL
WINAPI
PrivMoveFileIdentityW(
    _In_ LPCWSTR lpSource,
    _In_ LPCWSTR lpDestination,
    _In_ DWORD dwFlags)
{
    UNICODE_STRING SourceName, DestinationName;
    HANDLE Source = NULL, Destination = NULL;
    FILE_BASIC_INFORMATION Basic, New;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    if (!BasepGetNtPath(lpSource, &SourceName, NULL))
        return FALSE;
    if (!BasepGetNtPath(lpDestination, &DestinationName, NULL))
    {
        RtlFreeUnicodeString(&SourceName);
        return FALSE;
    }

    /* moving the object identifier takes the right to write the source, a caller that can do without it says so */
    Status = OpenEntry(&SourceName, FILE_WRITE_DATA | ((dwFlags & PRIV_DELETE_ON_SUCCESS) ? DELETE : 0),
                       FILE_SHARE_ALL, MOVE_OPTIONS, &Source);
    if (!NT_SUCCESS(Status) && (dwFlags & PRIV_ALLOW_NON_TRACKABLE))
        Status = OpenEntry(&SourceName, (dwFlags & PRIV_DELETE_ON_SUCCESS) ? DELETE : 0, FILE_SHARE_ALL, MOVE_OPTIONS,
                           &Source);
    if (NT_SUCCESS(Status))
        Status = NtQueryInformationFile(Source, &Io, &Basic, sizeof(Basic), FileBasicInformation);
    if (NT_SUCCESS(Status))
        Status = OpenEntry(&DestinationName, FILE_WRITE_ATTRIBUTES, FILE_SHARE_ALL, MOVE_OPTIONS, &Destination);
    if (NT_SUCCESS(Status))
    {
        /* TODO: move the object identifier too */
        RtlZeroMemory(&New, sizeof(New));
        New.CreationTime = Basic.CreationTime;
        Status = NtSetInformationFile(Destination, &Io, &New, sizeof(New), FileBasicInformation);
    }
    if (NT_SUCCESS(Status) && (dwFlags & PRIV_DELETE_ON_SUCCESS))
        Status = BasepDeleteByHandle(Source);

    if (Destination)
        NtClose(Destination);
    if (Source)
        NtClose(Source);
    RtlFreeUnicodeString(&SourceName);
    RtlFreeUnicodeString(&DestinationName);
    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

/*
 * @implemented
 */
BOOL
WINAPI
ReplaceFileW(
    _In_ LPCWSTR lpReplacedFileName,
    _In_ LPCWSTR lpReplacementFileName,
    _In_opt_ LPCWSTR lpBackupFileName,
    _In_ DWORD dwReplaceFlags,
    _Reserved_ LPVOID lpExclude,
    _Reserved_ LPVOID lpReserved)
{
    WCHAR Folder[MAX_PATH], Temporary[MAX_PATH];
    OBJECT_ATTRIBUTES Attributes;
    FILE_BASIC_INFORMATION Basic;
    UNICODE_STRING Name;
    IO_STATUS_BLOCK Io;
    PCWSTR Aside = lpBackupFileName;
    HANDLE Replacement;
    NTSTATUS Status;
    PWSTR FilePart;
    DWORD Length;

    if (!lpReplacedFileName || !lpReplacementFileName || lpExclude || lpReserved ||
        (dwReplaceFlags & ~(REPLACEFILE_WRITE_THROUGH | REPLACEFILE_IGNORE_MERGE_ERRORS | REPLACEFILE_IGNORE_ACL_ERRORS)))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!BasepGetNtPath(lpReplacedFileName, &Name, NULL))
        return FALSE;
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtQueryAttributesFile(&Attributes, &Basic);
    RtlFreeUnicodeString(&Name);
    if (NT_SUCCESS(Status) && (Basic.FileAttributes & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_DIRECTORY)))
        Status = STATUS_ACCESS_DENIED;
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    /* finds out whether the replacement can be moved before the replaced file goes */
    if (!BasepGetNtPath(lpReplacementFileName, &Name, NULL))
        return FALSE;
    Status = NtOpenFile(&Replacement, GENERIC_READ | GENERIC_WRITE | DELETE | WRITE_DAC | SYNCHRONIZE, &Attributes, &Io,
                        FILE_SHARE_ALL, FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT);
    RtlFreeUnicodeString(&Name);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    NtClose(Replacement);

    if (!Aside)
    {
        Length = GetFullPathNameW(lpReplacedFileName, RTL_NUMBER_OF(Folder), Folder, &FilePart);
        if (Length == 0)
            return FALSE;
        if (Length >= RTL_NUMBER_OF(Folder) || !FilePart)
        {
            SetLastError(ERROR_PATH_NOT_FOUND);
            return FALSE;
        }
        *FilePart = UNICODE_NULL;
        if (!GetTempFileNameW(Folder, L"rf", 0, Temporary))
            return FALSE;
        Aside = Temporary;
    }

    /* TODO: carry the attributes, streams, access list and creation time of the replaced file over */
    if (!MoveFileExW(lpReplacedFileName, Aside, MOVEFILE_REPLACE_EXISTING))
    {
        if (!lpBackupFileName)
        {
            Length = GetLastError();
            DeleteFileW(Temporary);
            SetLastError(Length);
        }
        return FALSE;
    }
    if (!MoveFileExW(lpReplacementFileName, lpReplacedFileName,
                     (dwReplaceFlags & REPLACEFILE_WRITE_THROUGH) ? MOVEFILE_WRITE_THROUGH : 0))
    {
        /* with a backup the replaced file keeps that name, else it gets its own back */
        if (!lpBackupFileName)
            MoveFileExW(Temporary, lpReplacedFileName, 0);
        SetLastError(lpBackupFileName ? ERROR_UNABLE_TO_MOVE_REPLACEMENT_2 : ERROR_UNABLE_TO_MOVE_REPLACEMENT);
        return FALSE;
    }
    if (!lpBackupFileName)
        DeleteFileW(Temporary);
    return TRUE;
}
