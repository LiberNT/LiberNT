/*
 * PROJECT:     LiberNT RDP console server
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Open and rename the files of a transfer relative to a directory handle
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#define WIN32_NO_STATUS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#define NTOS_MODE_USER
#include <ndk/iofuncs.h>
#include <ndk/rtlfuncs.h>
#include "transferfs.h"

DWORD OpenBelow(HANDLE parent, const WCHAR *name, size_t length, ACCESS_MASK access, ULONG share,
                ULONG disposition, ULONG options, HANDLE *handle)
{
    UNICODE_STRING string;
    OBJECT_ATTRIBUTES attributes;
    IO_STATUS_BLOCK io;
    FILE_ATTRIBUTE_TAG_INFO tag = { 0 };
    NTSTATUS status;
    DWORD error;
    *handle = INVALID_HANDLE_VALUE;
    if (!length || length > USHRT_MAX / sizeof(WCHAR)) return ERROR_INVALID_NAME;
    string.Buffer = (WCHAR *)name;
    string.Length = string.MaximumLength = (USHORT)(length * sizeof(WCHAR));
    InitializeObjectAttributes(&attributes, &string, OBJ_CASE_INSENSITIVE, parent, NULL);
    status = NtCreateFile(handle, access | FILE_READ_ATTRIBUTES | SYNCHRONIZE, &attributes, &io, NULL,
                          FILE_ATTRIBUTE_NORMAL, share, disposition,
                          options | FILE_OPEN_REPARSE_POINT | FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    if (!NT_SUCCESS(status)) { *handle = INVALID_HANDLE_VALUE; return RtlNtStatusToDosError(status); }
    if (GetFileInformationByHandleEx(*handle, FileAttributeTagInfo, &tag, sizeof(tag)) &&
        !(tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) return 0;
    error = (tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ? ERROR_ACCESS_DENIED : GetLastError();
    CloseHandle(*handle); *handle = INVALID_HANDLE_VALUE;
    return error;
}

DWORD RenameBelow(HANDLE file, HANDLE parent, const WCHAR *leaf)
{
    size_t length = wcslen(leaf) * sizeof(WCHAR);
    FILE_RENAME_INFORMATION *info = malloc(sizeof(*info) + length);
    IO_STATUS_BLOCK io;
    NTSTATUS status;
    if (!info) return ERROR_NOT_ENOUGH_MEMORY;
    info->ReplaceIfExists = TRUE;
    info->RootDirectory = parent;
    info->FileNameLength = (ULONG)length;
    memcpy(info->FileName, leaf, length + sizeof(WCHAR));
    status = NtSetInformationFile(file, &io, info, (ULONG)(sizeof(*info) + length), FileRenameInformation);
    free(info);
    return NT_SUCCESS(status) ? 0 : RtlNtStatusToDosError(status);
}
