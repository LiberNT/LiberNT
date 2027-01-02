/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test NotifyChangeEventLog
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static HANDLE Writer;

static VOID
WriteEvent(VOID)
{
    PCWSTR Text = L"NotifyChangeEventLog";

    ok(ReportEventW(Writer, EVENTLOG_INFORMATION_TYPE, 0, 1, NULL, 1, 0, &Text, NULL), "ReportEventW failed: %lu\n", GetLastError());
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
TestBackup(HANDLE Log, HANDLE Event)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    DWORD Length, Error;
    HANDLE Backup;

    Length = GetTempPathW(ARRAYSIZE(Directory), Directory);
    if (!Length || Length >= ARRAYSIZE(Directory) ||
        FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%lsLntNotify%lu-%lu.evt", Directory, GetCurrentProcessId(), GetTickCount())))
    {
        ok(FALSE, "Cannot build the backup path\n");
        return;
    }
    if (!BackupEventLogW(Log, Path))
    {
        Error = GetLastError();
        if (Error == ERROR_ACCESS_DENIED)
            skip("Backing up the log requires additional privileges\n");
        else
            ok(FALSE, "BackupEventLogW failed: %lu\n", Error);
        return;
    }
    Backup = OpenBackupEventLogW(NULL, Path);
    ok(Backup != NULL, "OpenBackupEventLogW failed: %lu\n", GetLastError());
    if (Backup)
    {
        NOTIFY(Backup, Event, ERROR_INVALID_HANDLE);
        CloseEventLog(Backup);
    }
    ok(DeleteFileW(Path), "DeleteFileW failed: %lu\n", GetLastError());
}

static VOID
TestHandles(HANDLE Event)
{
    HANDLE Log, Mutex;

    Log = OpenEventLogW(NULL, L"Application");
    ok(Log != NULL, "OpenEventLogW failed: %lu\n", GetLastError());
    Mutex = CreateMutexW(NULL, FALSE, NULL);
    ok(Mutex != NULL, "CreateMutexW failed: %lu\n", GetLastError());
    NOTIFY(NULL, Event, ERROR_INVALID_HANDLE);
    if (!Log || !Mutex)
        goto Cleanup;
    NOTIFY(Log, NULL, ERROR_INVALID_HANDLE);
    NOTIFY(Log, (HANDLE)0x0FFFFFF0, ERROR_INVALID_HANDLE);
    NOTIFY(Log, Mutex, ERROR_SUCCESS);
    NOTIFY(Log, Event, ERROR_SUCCESS);
    NOTIFY(Log, Event, ERROR_SUCCESS);
    NOTIFY(Log, Event, ERROR_SUCCESS);
    NOTIFY(Log, Event, ERROR_SUCCESS);
    NOTIFY(Log, Event, ERROR_NO_SYSTEM_RESOURCES);
    NOTIFY(Log, NULL, ERROR_NO_SYSTEM_RESOURCES);

    TestBackup(Log, Event);

Cleanup:
    if (Log)
        ok(CloseEventLog(Log), "CloseEventLog failed: %lu\n", GetLastError());
    if (Mutex)
        CloseHandle(Mutex);
}

static VOID
TestPulse(VOID)
{
    const HANDLE Watched = CreateEventW(NULL, TRUE, FALSE, NULL);
    const HANDLE Unwatched = CreateEventW(NULL, TRUE, FALSE, NULL);
    const HANDLE Automatic = CreateEventW(NULL, FALSE, FALSE, NULL);
    const HANDLE Log = OpenEventLogW(NULL, L"Application");

    ok(Log != NULL, "OpenEventLogW failed: %lu\n", GetLastError());
    ok(Watched && Unwatched && Automatic, "Cannot create notification events\n");
    if (!Log || !Watched || !Unwatched || !Automatic)
        goto Cleanup;
    NOTIFY(Log, Unwatched, ERROR_SUCCESS);
    NOTIFY(Log, Automatic, ERROR_SUCCESS);
    if (!NotifyChangeEventLog(Log, Watched))
    {
        skip("Notifications do not work\n");
        goto Cleanup;
    }

    /* A pulse clears even a signaled manual-reset event when no thread is waiting. */
    ok(SetEvent(Watched), "SetEvent failed: %lu\n", GetLastError());
    WriteEvent();
    ok(WaitForSingleObject(Watched, 0) == WAIT_TIMEOUT, "still signaled\n");
    ok(WaitForSingleObject(Unwatched, 0) == WAIT_TIMEOUT, "still signaled\n");
    ok(WaitForSingleObject(Automatic, 0) == WAIT_TIMEOUT, "still signaled\n");

Cleanup:
    if (Log)
        ok(CloseEventLog(Log), "CloseEventLog failed: %lu\n", GetLastError());
    if (Automatic)
        CloseHandle(Automatic);
    if (Unwatched)
        CloseHandle(Unwatched);
    if (Watched)
        CloseHandle(Watched);
}

START_TEST(NotifyChangeEventLog)
{
    const HANDLE Event = CreateEventW(NULL, TRUE, FALSE, NULL);

    ok(Event != NULL, "CreateEventW failed: %lu\n", GetLastError());
    if (Event)
    {
        TestHandles(Event);
        CloseHandle(Event);
    }
    Writer = RegisterEventSourceW(NULL, L"LntNotify");
    ok(Writer != NULL, "RegisterEventSourceW failed: %lu\n", GetLastError());
    if (Writer)
    {
        TestPulse();
        DeregisterEventSource(Writer);
    }
}
