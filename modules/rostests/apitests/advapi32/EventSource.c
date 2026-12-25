/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test event sources and logs registered while the event log service runs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <winbase.h>
#include <winreg.h>

#define EVENTLOG_KEY L"SYSTEM\\CurrentControlSet\\Services\\EventLog\\"
#define RECORD_BYTES 0x10000

static WCHAR Suffix[32];

static BOOL
CreateKey(PCWSTR Log, PCWSTR Source)
{
    WCHAR Path[256];
    HKEY Key;
    LONG Error;

    swprintf(Path, ARRAYSIZE(Path), Source != NULL ? EVENTLOG_KEY L"%ls\\%ls" : EVENTLOG_KEY L"%ls", Log, Source);
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW(%ls) failed: %ld\n", Path, Error);
    if (Error == ERROR_SUCCESS)
        RegCloseKey(Key);
    return Error == ERROR_SUCCESS;
}

static void
DeleteKey(PCWSTR Log, PCWSTR Source)
{
    WCHAR Path[256];

    swprintf(Path, ARRAYSIZE(Path), Source != NULL ? EVENTLOG_KEY L"%ls\\%ls" : EVENTLOG_KEY L"%ls", Log, Source);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, Path);
}

static ULONG
CountEvents(PCWSTR LogName, PCWSTR Source)
{
    DWORD Bytes, Needed, Offset;
    EVENTLOGRECORD *Record;
    ULONG Count = 0;
    PBYTE Buffer;
    HANDLE Log;

    Log = OpenEventLogW(NULL, LogName);
    ok(Log != NULL, "OpenEventLogW(%ls) failed: %lu\n", LogName, GetLastError());
    if (Log == NULL)
        return 0;
    Buffer = HeapAlloc(GetProcessHeap(), 0, RECORD_BYTES);
    while (ReadEventLogW(Log, EVENTLOG_SEQUENTIAL_READ | EVENTLOG_FORWARDS_READ, 0, Buffer, RECORD_BYTES, &Bytes, &Needed))
    {
        for (Offset = 0; Offset < Bytes; Offset += Record->Length)
        {
            Record = (EVENTLOGRECORD *)(Buffer + Offset);
            Count += !_wcsicmp((PCWSTR)(Record + 1), Source);
        }
    }
    ok(GetLastError() == ERROR_HANDLE_EOF, "Reading %ls ended with error %lu\n", LogName, GetLastError());
    HeapFree(GetProcessHeap(), 0, Buffer);
    CloseEventLog(Log);
    return Count;
}

static void
Report(PCWSTR Source, ULONG Events)
{
    HANDLE Log;

    Log = RegisterEventSourceW(NULL, Source);
    ok(Log != NULL, "RegisterEventSourceW(%ls) failed: %lu\n", Source, GetLastError());
    for (; Log != NULL && Events != 0; Events--)
        ok(ReportEventW(Log, EVENTLOG_INFORMATION_TYPE, 0, 1, NULL, 0, 0, NULL, NULL), "ReportEventW(%ls) failed: %lu\n", Source, GetLastError());
    if (Log != NULL)
        ok(DeregisterEventSource(Log), "DeregisterEventSource failed: %lu\n", GetLastError());
}

static void
CheckCounts(PCWSTR Source, ULONG Application, ULONG System)
{
    ULONG Count;

    Count = CountEvents(L"Application", Source);
    ok(Count == Application, "%ls: %lu events in Application, expected %lu\n", Source, Count, Application);
    Count = CountEvents(L"System", Source);
    ok(Count == System, "%ls: %lu events in System, expected %lu\n", Source, Count, System);
}

static void
TestKnownLogs(void)
{
    WCHAR Name[64], Upper[64];

    swprintf(Name, ARRAYSIZE(Name), L"LntSys%ls", Suffix);
    if (!CreateKey(L"System", Name))
        return;
    Report(Name, 2);
    CheckCounts(Name, 0, 2);
    wcscpy(Upper, Name);
    _wcsupr(Upper);
    Report(Upper, 1);
    CheckCounts(Name, 0, 3);
    DeleteKey(L"System", Name);

    swprintf(Name, ARRAYSIZE(Name), L"LntApp%ls", Suffix);
    if (!CreateKey(L"Application", Name))
        return;
    Report(Name, 1);
    CheckCounts(Name, 1, 0);
    DeleteKey(L"Application", Name);
}

static void
TestUnknownSource(void)
{
    WCHAR Name[64];

    swprintf(Name, ARRAYSIZE(Name), L"LntNone%ls", Suffix);
    Report(Name, 1);
    CheckCounts(Name, 1, 0);
}

static void
TestNewLog(void)
{
    WCHAR LogName[64], Source[64];
    ULONG Count;

    swprintf(LogName, ARRAYSIZE(LogName), L"LntLog%ls", Suffix);
    swprintf(Source, ARRAYSIZE(Source), L"LntNew%ls", Suffix);
    if (!CreateKey(LogName, NULL) || !CreateKey(LogName, Source))
        return;
    Report(Source, 3);
    CheckCounts(Source, 0, 0);
    Count = CountEvents(LogName, Source);
    ok(Count == 3, "%lu events in the new log\n", Count);
    Report(LogName, 1);
    CheckCounts(LogName, 0, 0);
    Count = CountEvents(LogName, LogName);
    ok(Count == 1, "%lu events of the new log itself\n", Count);
    DeleteKey(LogName, Source);
    DeleteKey(LogName, NULL);
}

START_TEST(EventSource)
{
    swprintf(Suffix, ARRAYSIZE(Suffix), L"%lx%lx", GetCurrentProcessId(), GetTickCount());
    TestKnownLogs();
    TestUnknownSource();
    TestNewLog();
}
