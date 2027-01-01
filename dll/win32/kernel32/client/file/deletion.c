/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deletion of files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include "../../include/fileops.h"

#define NDEBUG
#include <debug.h>

NTSTATUS
BasepDeleteByHandle(
    _In_ HANDLE Handle)
{
    FILE_DISPOSITION_INFORMATION Classic;
    FILE_DISPOSITION_INFO_EX Extended;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    Extended.Flags = FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS;
    Status = NtSetInformationFile(Handle, &Io, &Extended, sizeof(Extended), FileDispositionInformationEx);
    if (NT_SUCCESS(Status))
        return Status;

    /* FAT and others know only the classic class */
    Classic.DeleteFile = TRUE;
    return NtSetInformationFile(Handle, &Io, &Classic, sizeof(Classic), FileDispositionInformation);
}

/*
 * @implemented
 */
BOOL
WINAPI
DeleteFileW(
    _In_ LPCWSTR lpFileName)
{
    static const ULONG Options = FILE_NON_DIRECTORY_FILE | FILE_OPEN_FOR_BACKUP_INTENT;
    FILE_ATTRIBUTE_TAG_INFORMATION Tag;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE File, Target;
    UNICODE_STRING Name;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    if (!BasepGetNtPath(lpFileName, &Name, NULL))
        return FALSE;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&File, DELETE | FILE_READ_ATTRIBUTES, &Attributes, &Io, FILE_SHARE_ALL,
                        Options | FILE_OPEN_REPARSE_POINT);
    if (NT_SUCCESS(Status))
    {
        /* a mount point or a symbolic link goes itself, the filter that owns any other tag handles the file */
        if (NT_SUCCESS(NtQueryInformationFile(File, &Io, &Tag, sizeof(Tag), FileAttributeTagInformation)) &&
            (Tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
            Tag.ReparseTag != IO_REPARSE_TAG_MOUNT_POINT &&
            Tag.ReparseTag != IO_REPARSE_TAG_SYMLINK)
        {
            Status = NtOpenFile(&Target, DELETE, &Attributes, &Io, FILE_SHARE_ALL, Options);
            if (NT_SUCCESS(Status))
            {
                NtClose(File);
                File = Target;
            }
            else if (Status == STATUS_IO_REPARSE_TAG_NOT_HANDLED)
            {
                Status = STATUS_SUCCESS;
            }
            else
            {
                NtClose(File);
            }
        }
    }
    else if (Status == STATUS_ACCESS_DENIED)
    {
        /* DELETE on the file is enough */
        Status = NtOpenFile(&File, DELETE, &Attributes, &Io, FILE_SHARE_ALL, Options | FILE_OPEN_REPARSE_POINT);
    }
    else if (Status == STATUS_INVALID_PARAMETER)
    {
        Status = NtOpenFile(&File, DELETE, &Attributes, &Io, FILE_SHARE_ALL, Options);
    }
    RtlFreeUnicodeString(&Name);

    if (NT_SUCCESS(Status))
    {
        Status = BasepDeleteByHandle(File);
        NtClose(File);
    }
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
DeleteFileA(
    _In_ LPCSTR lpFileName)
{
    UNICODE_STRING Name;
    BOOL Deleted;

    if (!Basep8BitStringToDynamicUnicodeString(&Name, lpFileName))
        return FALSE;
    Deleted = DeleteFileW(Name.Buffer);
    RtlFreeUnicodeString(&Name);
    return Deleted;
}
