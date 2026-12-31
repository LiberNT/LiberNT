/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Information of an open file by its class
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "winternl.h"

typedef enum _QUERY_KIND
{
    QueryNone,
    QueryFile,
    QueryVolume,
    QueryDirectory,
    QueryDirectoryRestart
} QUERY_KIND;

static const struct
{
    UCHAR Kind;
    UCHAR Class;
} Queries[] =
{
    [FileBasicInfo] = { QueryFile, FileBasicInformation },
    [FileStandardInfo] = { QueryFile, FileStandardInformation },
    [FileNameInfo] = { QueryFile, FileNameInformation },
    [FileStreamInfo] = { QueryFile, FileStreamInformation },
    [FileCompressionInfo] = { QueryFile, FileCompressionInformation },
    [FileAttributeTagInfo] = { QueryFile, FileAttributeTagInformation },
    [FileIdBothDirectoryInfo] = { QueryDirectory, FileIdBothDirectoryInformation },
    [FileIdBothDirectoryRestartInfo] = { QueryDirectoryRestart, FileIdBothDirectoryInformation },
    [FileRemoteProtocolInfo] = { QueryFile, FileRemoteProtocolInformation },
    [FileFullDirectoryInfo] = { QueryDirectory, FileFullDirectoryInformation },
    [FileFullDirectoryRestartInfo] = { QueryDirectoryRestart, FileFullDirectoryInformation },
    [FileStorageInfo] = { QueryVolume, FileFsSectorSizeInformation },
    [FileAlignmentInfo] = { QueryFile, FileAlignmentInformation },
    [FileIdInfo] = { QueryFile, FileIdInformation },
    [FileIdExtdDirectoryInfo] = { QueryDirectory, FileIdExtdDirectoryInformation },
    [FileIdExtdDirectoryRestartInfo] = { QueryDirectoryRestart, FileIdExtdDirectoryInformation },
    [FileCaseSensitiveInfo] = { QueryFile, FileCaseSensitiveInformation },
    [FileNormalizedNameInfo] = { QueryFile, FileNormalizedNameInformation }
};

BOOL
WINAPI
GetFileInformationByHandleEx(
    _In_ HANDLE hFile,
    _In_ FILE_INFO_BY_HANDLE_CLASS FileInformationClass,
    _Out_writes_bytes_(dwBufferSize) LPVOID lpFileInformation,
    _In_ DWORD dwBufferSize)
{
    ULONG Class = (ULONG)FileInformationClass;
    IO_STATUS_BLOCK Io = { 0 };
    NTSTATUS Status = STATUS_INVALID_PARAMETER;

    switch (Class < ARRAYSIZE(Queries) ? Queries[Class].Kind : QueryNone)
    {
        case QueryFile:
            Status = NtQueryInformationFile(hFile, &Io, lpFileInformation, dwBufferSize, Queries[Class].Class);
            /* A file without streams has nothing to give */
            if (Class == FileStreamInfo && NT_SUCCESS(Status) && !Io.Information)
                Status = STATUS_END_OF_FILE;
            break;

        case QueryVolume:
            Status = NtQueryVolumeInformationFile(hFile, &Io, lpFileInformation, dwBufferSize, Queries[Class].Class);
            break;

        case QueryDirectory:
        case QueryDirectoryRestart:
            Status = NtQueryDirectoryFile(hFile, NULL, NULL, NULL, &Io, lpFileInformation, dwBufferSize, Queries[Class].Class,
                                          FALSE, NULL, Queries[Class].Kind == QueryDirectoryRestart);
            break;

        default:
            break;
    }
    if (NT_SUCCESS(Status))
        return TRUE;
    SetLastError(RtlNtStatusToDosError(Status));
    return FALSE;
}
