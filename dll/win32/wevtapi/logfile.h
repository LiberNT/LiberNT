/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read and write saved event log files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windef.h>
#include <winbase.h>

typedef struct _LOG_WRITER LOG_WRITER, *PLOG_WRITER;

DWORD
OpenLogFile(
    _In_ PCWSTR Path,
    _Outptr_ PWSTR *FullPath,
    _Outptr_opt_ PWSTR *FinalPath,
    _Out_ PHANDLE Log);

DWORD
GetEventRecordId(
    _In_ const EVENTLOGRECORD *Record);

PCWSTR
GetEventPath(
    _In_ const EVENTLOGRECORD *Event);

PCWSTR
GetEventChannel(
    _In_ const EVENTLOGRECORD *Event);

PCWSTR
GetSavedChannel(
    _In_ const EVENTLOGRECORD *Record);

DWORD
CreateLogFile(
    _In_ PCWSTR Path,
    _In_ BOOL Overwrite,
    _Outptr_ PLOG_WRITER *Writer);

DWORD
WriteLogEvent(
    _Inout_ PLOG_WRITER Writer,
    _In_ const EVENTLOGRECORD *Record,
    _In_ PCWSTR Channel);

DWORD
CloseLogFile(
    _In_ PLOG_WRITER Writer,
    _In_ DWORD Status);
