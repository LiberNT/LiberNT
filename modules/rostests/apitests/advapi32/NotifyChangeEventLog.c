/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test NotifyChangeEventLog
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define GUARD 60000

static HANDLE Writer;

static VOID
WriteEvent(VOID)
{
    PCWSTR Text = L"NotifyChangeEventLog";

    ok(ReportEventW(Writer, EVENTLOG_INFORMATION_TYPE, 0, 1, NULL, 1, 0, &Text, NULL), "ReportEventW failed: %lu\n", GetLastError());
}

static DWORD WINAPI
WaitThread(PVOID Event)
{
    return WaitForSingleObject(Event, GUARD);
}

static VOID
ExpectNotify(INT Line, HANDLE Log, HANDLE Event, DWORD Expected)
{
    DWORD Error;

    SetLastError(0xdeadbeef);
    Error = NotifyChangeEventLog(Log, Event) ? ERROR_SUCCESS : GetLastError();
    ok_(__FILE__, Line)(Error == Expected, "got %lu, expected %lu\n", Error, Expected);
}

#define NOTIFY(Log, Event, Expected) ExpectNotify(__LINE__, Log, Event, Expected)

static VOID
TestHandles(HANDLE Event)
{
    const HANDLE Log = OpenEventLogW(NULL, L"Application");
    const HANDLE Mutex = CreateMutexW(NULL, FALSE, NULL);
    WCHAR Path[MAX_PATH];
    HANDLE Backup;

    ok(Log != NULL, "OpenEventLogW failed: %lu\n", GetLastError());
    NOTIFY(NULL, Event, ERROR_INVALID_HANDLE);
    NOTIFY(Log, NULL, ERROR_INVALID_HANDLE);
    NOTIFY(Log, (HANDLE)0x0FFFFFF0, ERROR_INVALID_HANDLE);
    NOTIFY(Log, Mutex, ERROR_SUCCESS);
    NOTIFY(Log, Event, ERROR_SUCCESS);
    NOTIFY(Log, Event, ERROR_SUCCESS);
    NOTIFY(Log, Event, ERROR_SUCCESS);
    NOTIFY(Log, Event, ERROR_SUCCESS);
    NOTIFY(Log, Event, ERROR_NO_SYSTEM_RESOURCES);
    NOTIFY(Log, NULL, ERROR_NO_SYSTEM_RESOURCES);

    GetTempPathW(ARRAYSIZE(Path), Path);
    wcscat(Path, L"LntNotify.evt");
    DeleteFileW(Path);
    ok(BackupEventLogW(Log, Path), "BackupEventLogW failed: %lu\n", GetLastError());
    Backup = OpenBackupEventLogW(NULL, Path);
    ok(Backup != NULL, "OpenBackupEventLogW failed: %lu\n", GetLastError());
    NOTIFY(Backup, Event, ERROR_INVALID_HANDLE);
    CloseEventLog(Backup);
    DeleteFileW(Path);

    ok(CloseEventLog(Log), "CloseEventLog failed: %lu\n", GetLastError());
    CloseHandle(Mutex);
}

static VOID
TestPulse(VOID)
{
    const HANDLE Log = OpenEventLogW(NULL, L"Application");
    const HANDLE Watched = CreateEventW(NULL, TRUE, FALSE, NULL);
    const HANDLE Unwatched = CreateEventW(NULL, TRUE, FALSE, NULL);
    const HANDLE Automatic = CreateEventW(NULL, FALSE, FALSE, NULL);
    HANDLE Thread;
    DWORD Code = WAIT_FAILED;

    NOTIFY(Log, Unwatched, ERROR_SUCCESS);
    NOTIFY(Log, Automatic, ERROR_SUCCESS);
    if (!NotifyChangeEventLog(Log, Watched))
    {
        skip("Notifications do not work\n");
        return;
    }
    Thread = CreateThread(NULL, 0, WaitThread, Watched, 0, NULL);
    /* A pulse is lost when the thread does not wait yet, so write until one reaches it */
    do
        WriteEvent();
    while (WaitForSingleObject(Thread, 100) == WAIT_TIMEOUT);
    ok(GetExitCodeThread(Thread, &Code), "GetExitCodeThread failed: %lu\n", GetLastError());
    ok(Code == WAIT_OBJECT_0, "got %lu\n", Code);
    ok(WaitForSingleObject(Watched, 0) == WAIT_TIMEOUT, "still signaled\n");
    ok(WaitForSingleObject(Unwatched, 0) == WAIT_TIMEOUT, "still signaled\n");
    ok(WaitForSingleObject(Automatic, 0) == WAIT_TIMEOUT, "still signaled\n");
    CloseHandle(Thread);
    ok(CloseEventLog(Log), "CloseEventLog failed: %lu\n", GetLastError());
    CloseHandle(Automatic);
    CloseHandle(Unwatched);
    CloseHandle(Watched);
}

START_TEST(NotifyChangeEventLog)
{
    const HANDLE Event = CreateEventW(NULL, TRUE, FALSE, NULL);

    Writer = RegisterEventSourceW(NULL, L"LntNotify");
    ok(Writer != NULL, "RegisterEventSourceW failed: %lu\n", GetLastError());
    TestHandles(Event);
    TestPulse();
    DeregisterEventSource(Writer);
    CloseHandle(Event);
}
