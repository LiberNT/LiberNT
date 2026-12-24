/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Open, clear and export event logs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <wchar.h>
#include "wevtapi_private.h"
#include "logfile.h"

#define NDEBUG
#include <libernt/debug.h>

#define EXPORT_SOURCES (EvtExportLogChannelPath | EvtExportLogFilePath)
#define EXPORT_OPTIONS (EvtExportLogTolerateQueryErrors | EvtExportLogOverwrite)

C_ASSERT(EvtExportLogChannelPath == (DWORD)EvtQueryChannelPath);
C_ASSERT(EvtExportLogFilePath == (DWORD)EvtQueryFilePath);
C_ASSERT(EvtExportLogTolerateQueryErrors == (DWORD)EvtQueryTolerateQueryErrors);

DWORD
OpenSavedLog(
    _In_ PCWSTR Path,
    _Outptr_ struct channel_handle **Handle)
{
    struct channel_handle *Log;
    PWSTR FullPath, FinalPath;
    SIZE_T Size;
    DWORD Error;

    *Handle = NULL;
    Log = alloc_channel(CHANNEL_LOG);
    if (Log == NULL)
        return ERROR_OUTOFMEMORY;
    Error = OpenLogFile(Path, &FullPath, &FinalPath, &Log->log);
    if (Error == ERROR_SUCCESS)
    {
        Size = (wcslen(FinalPath) + 1) * sizeof(WCHAR);
        Log->config = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, FIELD_OFFSET(struct channel_config, file) + Size);
        if (Log->config != NULL)
            CopyMemory(Log->config->file, FinalPath, Size);
        else
            Error = ERROR_OUTOFMEMORY;
        HeapFree(GetProcessHeap(), 0, FullPath);
        HeapFree(GetProcessHeap(), 0, FinalPath);
    }
    if (Error != ERROR_SUCCESS)
    {
        release_channel(Log);
        return Error;
    }
    *Handle = Log;
    return ERROR_SUCCESS;
}

static DWORD
CopyEvents(PEVENT_QUERY Query, PLOG_WRITER Writer, PCWSTR Channel)
{
    EVENTLOGRECORD *Event;
    DWORD Error;

    for (;;)
    {
        Error = ReadQueryEvent(Query, &Event, NULL);
        if (Error == ERROR_NO_MORE_ITEMS)
            return ERROR_SUCCESS;
        if (Error != ERROR_SUCCESS)
            return Error;
        Error = WriteLogEvent(Writer, Event, Channel != NULL ? Channel : GetEventChannel(Event));
        HeapFree(GetProcessHeap(), 0, Event);
        if (Error != ERROR_SUCCESS)
            return Error;
    }
}

static DWORD
ExportEvents(PCWSTR Path, PCWSTR Text, PCWSTR Target, DWORD Flags, PCWSTR Channel)
{
    struct channel_path *Channels = NULL;
    PEVENT_QUERY Query = NULL;
    PLOG_WRITER Writer;
    DWORD Error;

    Error = collect_channels(&Channels);
    if (Error == ERROR_SUCCESS)
        Error = OpenEventQuery(Channels, Path, Text, Flags & ~EvtExportLogOverwrite, &Query);
    if (Error == ERROR_SUCCESS)
        Error = CreateLogFile(Target, (Flags & EvtExportLogOverwrite) != 0, &Writer);
    if (Error == ERROR_SUCCESS)
        Error = CloseLogFile(Writer, CopyEvents(Query, Writer, Channel));
    CloseEventQuery(Query);
    free_channel_paths(Channels);
    return Error;
}

BOOL
WINAPI
EvtExportLog(
    _In_opt_ EVT_HANDLE Session,
    _In_opt_ LPCWSTR Path,
    _In_opt_ LPCWSTR Query,
    _In_ LPCWSTR TargetFilePath,
    _In_ DWORD Flags)
{
    const DWORD Source = Flags & EXPORT_SOURCES;
    DWORD Error;

    if (Session != NULL)
        Error = ERROR_INVALID_HANDLE;
    else if (TargetFilePath == NULL || *TargetFilePath == UNICODE_NULL || Source == 0 || Source == EXPORT_SOURCES ||
             (Flags & ~(EXPORT_SOURCES | EXPORT_OPTIONS)) != 0)
        Error = ERROR_INVALID_PARAMETER;
    else
        Error = ExportEvents(Path, Query, TargetFilePath, Flags, NULL);
    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}

static DWORD
NameBackupChannel(PCWSTR Backup, PCWSTR Channel)
{
    static const WCHAR Suffix[] = L".tmp";
    const SIZE_T Length = wcslen(Backup);
    PWSTR Copy;
    DWORD Error;

    Copy = HeapAlloc(GetProcessHeap(), 0, Length * sizeof(WCHAR) + sizeof(Suffix));
    if (Copy == NULL)
        return ERROR_OUTOFMEMORY;
    CopyMemory(Copy, Backup, Length * sizeof(WCHAR));
    CopyMemory(Copy + Length, Suffix, sizeof(Suffix));
    Error = ExportEvents(Backup, L"*", Copy, EvtExportLogFilePath, Channel);
    if (Error == ERROR_SUCCESS && !MoveFileExW(Copy, Backup, MOVEFILE_REPLACE_EXISTING))
    {
        Error = GetLastError();
        DeleteFileW(Copy);
    }
    HeapFree(GetProcessHeap(), 0, Copy);
    return Error;
}

static DWORD
ClearChannel(PCWSTR Name, PCWSTR Target)
{
    HANDLE Log = OpenEventLogW(NULL, Name);
    DWORD Attributes, Error = ERROR_SUCCESS;

    if (Log == NULL)
        return GetLastError();
    if (!ClearEventLogW(Log, Target))
        Error = GetLastError();
    CloseEventLog(Log);
    if (Error == ERROR_SUCCESS && Target != NULL)
        return NameBackupChannel(Target, Name);
    if (Error != ERROR_ALREADY_EXISTS)
        return Error;
    Attributes = GetFileAttributesW(Target);
    if (Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
        return ERROR_ACCESS_DENIED;
    return ERROR_FILE_EXISTS;
}

/* TODO: report the clearing of a log to the System log, as event 104 of Microsoft-Windows-Eventlog */
BOOL
WINAPI
EvtClearLog(
    _In_opt_ EVT_HANDLE Session,
    _In_ LPCWSTR ChannelPath,
    _In_opt_ LPCWSTR TargetFilePath,
    _In_ DWORD Flags)
{
    struct channel_path *Channels = NULL;
    const struct channel_path *Channel;
    DWORD Error;

    if (Session != NULL)
        Error = ERROR_INVALID_HANDLE;
    else if (ChannelPath == NULL || Flags != 0 || (TargetFilePath != NULL && *TargetFilePath == UNICODE_NULL))
        Error = ERROR_INVALID_PARAMETER;
    else
        Error = validate_channel_path(ChannelPath);
    if (Error == ERROR_SUCCESS)
        Error = collect_channels(&Channels);
    if (Error == ERROR_SUCCESS)
    {
        Channel = FindChannel(Channels, ChannelPath);
        Error = Channel != NULL ? ClearChannel(Channel->name, TargetFilePath) : ERROR_EVT_CHANNEL_NOT_FOUND;
    }
    free_channel_paths(Channels);
    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}
