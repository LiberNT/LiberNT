/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Measure and empty the folders for temporary files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include "tempclean.h"
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>

typedef struct _LISTING
{
    struct _LISTING *Next;
    ULONGLONG Data[0x800];
} LISTING, *PLISTING;

static
BOOL
IsLink(
    _In_ HANDLE Handle)
{
    FILE_BASIC_INFORMATION Basic;
    IO_STATUS_BLOCK IoStatus;

    return !NT_SUCCESS(NtQueryInformationFile(Handle, &IoStatus, &Basic, sizeof(Basic), FileBasicInformation)) ||
           (Basic.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT);
}

static
HANDLE
OpenEntry(
    _In_ HANDLE Folder,
    _In_ PFILE_ID_BOTH_DIR_INFO Entry,
    _In_ ACCESS_MASK Access,
    _In_ ULONG Share)
{
    BOOL Directory = !!(Entry->FileAttributes & FILE_ATTRIBUTE_DIRECTORY);
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Name;
    HANDLE Handle;

    Name.Buffer = Entry->FileName;
    Name.Length = Name.MaximumLength = (USHORT)Entry->FileNameLength;
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, Folder, NULL);
    if (!NT_SUCCESS(NtOpenFile(&Handle, Access | FILE_READ_ATTRIBUTES | SYNCHRONIZE, &Attributes, &IoStatus, Share,
                               (Directory ? FILE_DIRECTORY_FILE : FILE_NON_DIRECTORY_FILE) | FILE_OPEN_REPARSE_POINT |
                               FILE_OPEN_FOR_BACKUP_INTENT | FILE_SYNCHRONOUS_IO_NONALERT)))
        return NULL;
    if (!IsLink(Handle))
        return Handle;
    NtClose(Handle);
    return NULL;
}

static
BOOL
RemoveEntry(
    _In_ HANDLE Handle)
{
    FILE_DISPOSITION_INFORMATION Disposition = { TRUE };
    IO_STATUS_BLOCK IoStatus;

    return NT_SUCCESS(NtSetInformationFile(Handle, &IoStatus, &Disposition, sizeof(Disposition), FileDispositionInformation));
}

static
PLISTING
ListFolderEntries(
    _In_ HANDLE Folder)
{
    PLISTING First = NULL, *Last = &First, Block;
    IO_STATUS_BLOCK IoStatus;
    BOOLEAN Restart = TRUE;

    while ((Block = HeapAlloc(GetProcessHeap(), 0, sizeof(*Block))))
    {
        if (NtQueryDirectoryFile(Folder, NULL, NULL, NULL, &IoStatus, Block->Data, sizeof(Block->Data), FileIdBothDirectoryInformation,
                                 FALSE, NULL, Restart) != STATUS_SUCCESS)
        {
            HeapFree(GetProcessHeap(), 0, Block);
            break;
        }
        Restart = FALSE;
        Block->Next = NULL;
        *Last = Block;
        Last = &Block->Next;
    }
    return First;
}

static
ULONGLONG
CleanFolder(
    _In_ HANDLE Folder,
    _In_ BOOL Remove)
{
    const ULONG Share = Remove ? FILE_SHARE_READ : FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    PFILE_ID_BOTH_DIR_INFO Entry;
    PLISTING Block, Next;
    FILE_BASIC_INFORMATION Basic, Writable = { { { 0 } } };
    IO_STATUS_BLOCK IoStatus;
    ULONGLONG Total = 0;
    ACCESS_MASK Access;
    BOOL Removed;
    HANDLE Handle;

    for (Block = ListFolderEntries(Folder); Block; Block = Next)
    {
        for (Entry = (PVOID)Block->Data;; Entry = (PVOID)((PBYTE)Entry + Entry->NextEntryOffset))
        {
            if (Entry->FileName[0] == L'.' && (Entry->FileNameLength == sizeof(WCHAR) ||
                                               (Entry->FileName[1] == L'.' && Entry->FileNameLength == 2 * sizeof(WCHAR))))
            {
                /* The folder and its parent */
            }
            else if (Entry->FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            {
                /* TODO: remove links without following them */
            }
            else if (Entry->FileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            {
                Handle = OpenEntry(Folder, Entry, FILE_LIST_DIRECTORY | (Remove ? DELETE : 0), Share);
                if (!Handle && Remove)
                    Handle = OpenEntry(Folder, Entry, FILE_LIST_DIRECTORY, Share);
                if (Handle)
                {
                    Total += CleanFolder(Handle, Remove);
                    if (Remove)
                        RemoveEntry(Handle);
                    NtClose(Handle);
                }
                else if (Remove)
                {
                    Handle = OpenEntry(Folder, Entry, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
                    if (Handle)
                    {
                        Total += CleanFolder(Handle, FALSE);
                        NtClose(Handle);
                    }
                }
            }
            else
            {
                Removed = FALSE;
                if (Remove)
                {
                    Access = DELETE | (Entry->FileAttributes & FILE_ATTRIBUTE_READONLY ? FILE_WRITE_ATTRIBUTES : 0);
                    Handle = OpenEntry(Folder, Entry, Access, Share);
                    if (Handle)
                    {
                        if (NT_SUCCESS(NtQueryInformationFile(Handle, &IoStatus, &Basic, sizeof(Basic), FileBasicInformation)) &&
                            (Basic.FileAttributes & FILE_ATTRIBUTE_READONLY))
                        {
                            Writable.FileAttributes = (Basic.FileAttributes & ~FILE_ATTRIBUTE_READONLY) | FILE_ATTRIBUTE_NORMAL;
                            NtSetInformationFile(Handle, &IoStatus, &Writable, sizeof(Writable), FileBasicInformation);
                        }
                        Removed = RemoveEntry(Handle);
                        NtClose(Handle);
                    }
                }
                if (!Removed)
                    Total += Entry->EndOfFile.QuadPart;
            }
            if (!Entry->NextEntryOffset)
                break;
        }
        Next = Block->Next;
        HeapFree(GetProcessHeap(), 0, Block);
    }
    return Total;
}

ULONGLONG
CleanTempFolder(
    _In_ PCWSTR Folder,
    _In_ BOOL Remove)
{
    HANDLE Handle = CreateFileW(Folder, FILE_LIST_DIRECTORY | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                                FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    ULONGLONG Total = 0;

    if (Handle == INVALID_HANDLE_VALUE)
        return 0;
    if (!IsLink(Handle))
        Total = CleanFolder(Handle, Remove);
    CloseHandle(Handle);
    return Total;
}
