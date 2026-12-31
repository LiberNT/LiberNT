/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Helpers shared by the file operation units
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define FILE_SHARE_ALL (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)

#ifndef REPARSE_DATA_BUFFER_HEADER_SIZE
#define REPARSE_DATA_BUFFER_HEADER_SIZE FIELD_OFFSET(REPARSE_DATA_BUFFER, GenericReparseBuffer)
#endif

#define COPY_RESTART_CHUNK_SIZE 0x10000
#define COPY_RESTART_INTERVAL 0x40000
#define COPY_RESTART_MINIMUM_SIZE 0x80000

/* Windows 11 keeps this over the first bytes of an unfinished restartable copy */
typedef struct _COPY_RESTART_STATE
{
    ULONG Signature;
    ULONG AlternateStreams;
    LARGE_INTEGER CreationTime;
    LARGE_INTEGER LastWriteTime;
    LARGE_INTEGER StreamSize;
    LARGE_INTEGER TotalSize;
    LARGE_INTEGER BytesCopied;
    ULONG Stream;
    ULONG Checksum;
} COPY_RESTART_STATE, *PCOPY_RESTART_STATE;

/* Converts a DOS path; a path that cannot be converted fails with ERROR_PATH_NOT_FOUND */
BOOL
BasepGetNtPath(
    _In_opt_ PCWSTR Name,
    _Out_ PUNICODE_STRING NtName,
    _Out_opt_ PWSTR *FilePart);

NTSTATUS
BasepDeleteByHandle(
    _In_ HANDLE Handle);

/* TRUE when the reparse point behind Handle is a mount point of a volume; Volume gets its \\?\Volume{...}\ name */
BOOL
BasepIsVolumeMountPoint(
    _In_ HANDLE Handle,
    _Out_writes_(MAX_PATH) PWSTR Volume);

/* Reads the reparse data behind Handle into a heap block */
NTSTATUS
BasepReadReparsePoint(
    _In_ HANDLE Handle,
    _Outptr_ PREPARSE_DATA_BUFFER *Data);

NTSTATUS
BasepWriteReparsePoint(
    _In_ HANDLE Handle,
    _In_ PREPARSE_DATA_BUFFER Data);

BOOL
BasepCopyFile(
    _In_ LPCWSTR lpExistingFileName,
    _In_ LPCWSTR lpNewFileName,
    _In_opt_ LPPROGRESS_ROUTINE lpProgressRoutine,
    _In_opt_ LPVOID lpData,
    _In_opt_ LPBOOL pbCancel,
    _In_ DWORD dwCopyFlags,
    _In_ BOOL Flush);

BOOL
BasepHasNamedStreams(
    _In_ HANDLE File);

BOOL
BasepIsRemoteFile(
    _In_ HANDLE File);

VOID
BasepInitializeCopyRestart(
    _Out_ PCOPY_RESTART_STATE State,
    _In_ const FILE_BASIC_INFORMATION *Basic,
    _In_ LONGLONG Size,
    _In_ ULONG NamedCount,
    _In_ LONGLONG NamedSize);

NTSTATUS
BasepSaveCopyRestart(
    _In_ HANDLE File,
    _In_ HANDLE Data,
    _Inout_ PCOPY_RESTART_STATE State,
    _In_ ULONG Stream,
    _In_ LONGLONG BytesCopied);

NTSTATUS
BasepFinishCopyRestart(
    _In_ HANDLE Source,
    _In_ HANDLE Destination,
    _Out_writes_bytes_(COPY_RESTART_CHUNK_SIZE) PVOID Buffer,
    _In_ LONGLONG Size,
    _In_ ULONG Alignment,
    _Inout_ PBOOLEAN KeepDestination);

BOOL
BasepSetReadOnly(
    _In_ HANDLE File,
    _In_ BOOL ReadOnly);

HANDLE
BasepOpenUnfinishedCopy(
    _In_ HANDLE Source,
    _In_ PCWSTR NewName,
    _In_ ULONG SourceAttributes,
    _Inout_ PCOPY_RESTART_STATE State,
    _Out_ PBOOL Exists,
    _Out_ PBOOL ReadOnlyCleared);
