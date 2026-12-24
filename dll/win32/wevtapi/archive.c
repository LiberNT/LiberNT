/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Archive exported event logs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include "wevtapi_private.h"
#include "logfile.h"

/* TODO: store the texts of the events for the locale beside the log, in LocaleMetaData */
BOOL
WINAPI
EvtArchiveExportedLog(
    _In_opt_ EVT_HANDLE Session,
    _In_ LPCWSTR LogFilePath,
    _In_ LCID Locale,
    _In_ DWORD Flags)
{
    PWSTR FullPath;
    HANDLE Log;
    DWORD Error;

    UNREFERENCED_PARAMETER(Locale);

    if (Session != NULL)
        Error = ERROR_INVALID_HANDLE;
    else if (LogFilePath == NULL || *LogFilePath == UNICODE_NULL || Flags != 0)
        Error = ERROR_INVALID_PARAMETER;
    else
        Error = OpenLogFile(LogFilePath, &FullPath, NULL, &Log);
    if (Error == ERROR_SUCCESS)
    {
        HeapFree(GetProcessHeap(), 0, FullPath);
        CloseEventLog(Log);
    }
    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}
