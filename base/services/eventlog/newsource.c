/*
 * PROJECT:     LiberNT Event Log Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Find event sources and logs registered after the service started
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "eventlog.h"
#include <winreg.h>

#define NDEBUG
#include <debug.h>

#define MAX_KEY_NAME_LENGTH 256

static SRWLOCK RegistrationLock = SRWLOCK_INIT;

static BOOL
IsSourceOfLog(HKEY LogKey, PCWSTR LogName, PCWSTR Source)
{
    HKEY SourceKey;

    if (_wcsicmp(LogName, Source) == 0)
        return TRUE;
    if (RegOpenKeyExW(LogKey, Source, 0, KEY_QUERY_VALUE, &SourceKey) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(SourceKey);
    return TRUE;
}

static PEVENTSOURCE
AddSourceOfLog(HKEY LogKey, PWSTR LogName, PCWSTR Source)
{
    PLOGFILE LogFile = LogfListItemByName(LogName);

    if (LogFile == NULL)
        LogFile = LoadLogFile(LogKey, LogName);
    if (LogFile == NULL || !AddNewEventSource(LogFile, Source))
        return NULL;
    return GetEventSourceByName(Source);
}

static PEVENTSOURCE
AddRegisteredSource(HKEY RootKey, PCWSTR Source)
{
    WCHAR LogName[MAX_KEY_NAME_LENGTH];
    PEVENTSOURCE EventSource;
    HKEY LogKey;
    DWORD Index, Length;
    BOOL Found;

    for (Index = 0; ; Index++)
    {
        Length = ARRAYSIZE(LogName);
        if (RegEnumKeyExW(RootKey, Index, LogName, &Length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            return NULL;
        if (RegOpenKeyExW(RootKey, LogName, 0, KEY_ALL_ACCESS, &LogKey) != ERROR_SUCCESS)
            continue;
        Found = IsSourceOfLog(LogKey, LogName, Source);
        EventSource = Found ? AddSourceOfLog(LogKey, LogName, Source) : NULL;
        RegCloseKey(LogKey);
        if (Found)
            return EventSource;
    }
}

PEVENTSOURCE
FindEventSource(PCWSTR Name)
{
    PEVENTSOURCE EventSource = GetEventSourceByName(Name);
    HKEY RootKey;

    if (EventSource != NULL || *Name == UNICODE_NULL || wcschr(Name, L'\\') != NULL)
        return EventSource;

    AcquireSRWLockExclusive(&RegistrationLock);
    EventSource = GetEventSourceByName(Name);
    if (EventSource == NULL &&
        RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\EventLog", 0, KEY_ENUMERATE_SUB_KEYS, &RootKey) == ERROR_SUCCESS)
    {
        EventSource = AddRegisteredSource(RootKey, Name);
        RegCloseKey(RootKey);
    }
    ReleaseSRWLockExclusive(&RegistrationLock);

    ASSERT(EventSource == NULL || EventSource->LogFile != NULL);
    ASSERT(EventSource == NULL || _wcsicmp(EventSource->szName, Name) == 0);
    return EventSource;
}
