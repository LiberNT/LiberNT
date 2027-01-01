/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Files opened by their identifier and the bandwidth reserved for a file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include "../../include/fileops.h"

#define NDEBUG
#include <debug.h>

typedef struct _FILE_SFIO_RESERVE_INFORMATION
{
    ULONG RequestsPerPeriod;
    ULONG Period;
    BOOLEAN RetryFailures;
    BOOLEAN Discardable;
    ULONG RequestSize;
    ULONG NumOutstandingRequests;
} FILE_SFIO_RESERVE_INFORMATION;

typedef struct _FILE_SFIO_VOLUME_INFORMATION
{
    ULONG MaximumRequestsPerPeriod;
    ULONG MinimumPeriod;
    ULONG MinimumTransferSize;
} FILE_SFIO_VOLUME_INFORMATION;

static const struct
{
    ULONG Flag;
    ULONG Option;
} BasepIdOpenOptions[] =
{
    { FILE_FLAG_WRITE_THROUGH, FILE_WRITE_THROUGH },
    { FILE_FLAG_NO_BUFFERING, FILE_NO_INTERMEDIATE_BUFFERING },
    { FILE_FLAG_RANDOM_ACCESS, FILE_RANDOM_ACCESS },
    { FILE_FLAG_SEQUENTIAL_SCAN, FILE_SEQUENTIAL_ONLY },
    { FILE_FLAG_BACKUP_SEMANTICS, FILE_OPEN_FOR_BACKUP_INTENT },
    { FILE_FLAG_OPEN_REPARSE_POINT, FILE_OPEN_REPARSE_POINT },
    { FILE_FLAG_OPEN_NO_RECALL, FILE_OPEN_NO_RECALL }
};

HANDLE
WINAPI
OpenFileById(
    HANDLE hFile,
    LPFILE_ID_DESCRIPTOR lpFileID,
    DWORD dwDesiredAccess,
    DWORD dwShareMode,
    LPSECURITY_ATTRIBUTES lpSecurityAttributes,
    DWORD dwFlags)
{
    ULONG Options = FILE_OPEN_BY_FILE_ID, i;
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    HANDLE File;

    if (!lpFileID || lpFileID->dwSize < sizeof(*lpFileID) || lpFileID->Type >= MaximumFileIdType)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }

    /* The name is the binary identifier */
    C_ASSERT(FIELD_OFFSET(FILE_ID_DESCRIPTOR, FileId) == FIELD_OFFSET(FILE_ID_DESCRIPTOR, ObjectId));
    Name.Length = lpFileID->Type == FileIdType ? sizeof(lpFileID->FileId) : sizeof(lpFileID->ObjectId);
    Name.MaximumLength = Name.Length;
    Name.Buffer = (PWSTR)&lpFileID->FileId;
    InitializeObjectAttributes(&Attributes, &Name, 0, hFile, NULL);
    if (lpSecurityAttributes)
    {
        Attributes.SecurityDescriptor = lpSecurityAttributes->lpSecurityDescriptor;
        if (lpSecurityAttributes->bInheritHandle)
            Attributes.Attributes = OBJ_INHERIT;
    }

    if (!(dwFlags & FILE_FLAG_OVERLAPPED))
        Options |= FILE_SYNCHRONOUS_IO_NONALERT;
    for (i = 0; i < RTL_NUMBER_OF(BasepIdOpenOptions); i++)
    {
        if (dwFlags & BasepIdOpenOptions[i].Flag)
            Options |= BasepIdOpenOptions[i].Option;
    }
    Status = NtCreateFile(&File, dwDesiredAccess | SYNCHRONIZE | FILE_READ_ATTRIBUTES, &Attributes, &Io, NULL,
                          dwFlags & FILE_ATTRIBUTE_VALID_FLAGS, dwShareMode, FILE_OPEN, Options, NULL, 0);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return INVALID_HANDLE_VALUE;
    }
    return File;
}

BOOL
WINAPI
GetFileBandwidthReservation(
    HANDLE hFile,
    LPDWORD lpPeriodMilliseconds,
    LPDWORD lpBytesPerPeriod,
    LPBOOL pDiscardable,
    LPDWORD lpTransferSize,
    LPDWORD lpNumOutstandingRequests)
{
    FILE_SFIO_RESERVE_INFORMATION Reserve;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    Status = NtQueryInformationFile(hFile, &Io, &Reserve, sizeof(Reserve), FileSfioReserveInformation);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    *lpPeriodMilliseconds = Reserve.Period;
    *lpBytesPerPeriod = Reserve.RequestsPerPeriod * Reserve.RequestSize;
    *pDiscardable = Reserve.Discardable;
    *lpTransferSize = Reserve.RequestSize;
    *lpNumOutstandingRequests = Reserve.NumOutstandingRequests;
    return TRUE;
}

BOOL
WINAPI
SetFileBandwidthReservation(
    HANDLE hFile,
    DWORD nPeriodMilliseconds,
    DWORD nBytesPerPeriod,
    BOOL bDiscardable,
    LPDWORD lpTransferSize,
    LPDWORD lpNumOutstandingRequests)
{
    FILE_SFIO_RESERVE_INFORMATION Reserve = { 0 };
    FILE_SFIO_VOLUME_INFORMATION Volume;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    /* The volume tells the size of one transfer, the reservation counts whole transfers */
    Status = NtQueryInformationFile(hFile, &Io, &Volume, sizeof(Volume), FileSfioVolumeInformation);
    if (NT_SUCCESS(Status))
    {
        Reserve.RequestSize = max(Volume.MinimumTransferSize, 1);
        Reserve.RequestsPerPeriod = nBytesPerPeriod / Reserve.RequestSize + !!(nBytesPerPeriod % Reserve.RequestSize);
        Reserve.Period = nPeriodMilliseconds;
        Reserve.Discardable = !!bDiscardable;
        Status = NtSetInformationFile(hFile, &Io, &Reserve, sizeof(Reserve), FileSfioReserveInformation);
    }
    if (NT_SUCCESS(Status))
        Status = NtQueryInformationFile(hFile, &Io, &Reserve, sizeof(Reserve), FileSfioReserveInformation);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    *lpTransferSize = Reserve.RequestSize;
    *lpNumOutstandingRequests = Reserve.NumOutstandingRequests;
    return TRUE;
}
