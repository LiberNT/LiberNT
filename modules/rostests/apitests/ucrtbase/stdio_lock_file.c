/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate explicit stdio stream locking
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>
#include <windows.h>

typedef struct _LOCK_THREAD_DATA
{
    FILE *Stream;
    HANDLE BeforeLock;
    HANDLE Acquired;
    HANDLE Released;
    int AcquireErrno;
    unsigned long AcquireDosError;
} LOCK_THREAD_DATA;

static unsigned long DosError(void)
{
    unsigned long Value = 0;
    _get_doserrno(&Value);
    return Value;
}

static void ResetState(void)
{
    errno = 7;
    _set_doserrno(7);
}

static DWORD WINAPI LockThreadProc(LPVOID Parameter)
{
    LOCK_THREAD_DATA *Data = Parameter;

    ResetState();
    SetEvent(Data->BeforeLock);
    _lock_file(Data->Stream);
    Data->AcquireErrno = errno;
    Data->AcquireDosError = DosError();
    SetEvent(Data->Acquired);
    _unlock_file(Data->Stream);
    SetEvent(Data->Released);
    return 0;
}

static void CheckLocking(FILE *Stream)
{
    LOCK_THREAD_DATA Data = { 0 };
    HANDLE Thread;
    DWORD Wait;

    Data.Stream = Stream;
    Data.BeforeLock = CreateEventA(NULL, TRUE, FALSE, NULL);
    Data.Acquired = CreateEventA(NULL, TRUE, FALSE, NULL);
    Data.Released = CreateEventA(NULL, TRUE, FALSE, NULL);
    ok(Data.BeforeLock != NULL && Data.Acquired != NULL && Data.Released != NULL,
       "lock thread event creation failed\n");
    if (!Data.BeforeLock || !Data.Acquired || !Data.Released)
        goto CleanupEvents;

    ResetState();
    _lock_file(Stream);
    _lock_file(Stream);
    _unlock_file(Stream);
    ok(errno == 7 && DosError() == 7,
       "recursive lock: expected errno/doserrno 7, got %d/%lu\n", errno, DosError());

    ok(_fputc_nolock('x', Stream) == 'x',
       "locked stream: fputc_nolock did not write x\n");
    ok(_fflush_nolock(Stream) == 0,
       "locked stream: fflush_nolock failed\n");
    ok(errno == 7 && DosError() == 7,
       "locked stream: nolock operations changed errno/doserrno to %d/%lu\n", errno, DosError());

    Thread = CreateThread(NULL, 0, LockThreadProc, &Data, 0, NULL);
    ok(Thread != NULL,
       "lock thread: CreateThread failed\n");
    if (!Thread)
    {
        _unlock_file(Stream);
        goto CleanupEvents;
    }

    Wait = WaitForSingleObject(Data.BeforeLock, 5000);
    ok(Wait == WAIT_OBJECT_0,
       "lock thread: before-lock wait result %lu\n", Wait);
    Sleep(75);
    Wait = WaitForSingleObject(Data.Acquired, 0);
    ok(Wait == WAIT_TIMEOUT,
       "lock thread: acquired while main thread still held the lock, wait %lu\n", Wait);

    _unlock_file(Stream);
    Wait = WaitForSingleObject(Data.Acquired, 5000);
    ok(Wait == WAIT_OBJECT_0,
       "lock thread: acquire-after-unlock wait result %lu\n", Wait);
    ok(Data.AcquireErrno == 7,
       "lock thread: expected errno 7 after acquire, got %d\n", Data.AcquireErrno);
    ok(Data.AcquireDosError == 7,
       "lock thread: expected doserrno 7 after acquire, got %lu\n", Data.AcquireDosError);

    Wait = WaitForSingleObject(Data.Released, 5000);
    ok(Wait == WAIT_OBJECT_0,
       "lock thread: release wait result %lu\n", Wait);
    Wait = WaitForSingleObject(Thread, 5000);
    ok(Wait == WAIT_OBJECT_0,
       "lock thread: thread wait result %lu\n", Wait);
    CloseHandle(Thread);

    ResetState();
    _lock_file(Stream);
    _unlock_file(Stream);
    ok(errno == 7 && DosError() == 7,
       "post-thread lock: expected errno/doserrno 7, got %d/%lu\n", errno, DosError());

CleanupEvents:
    if (Data.BeforeLock)
        CloseHandle(Data.BeforeLock);
    if (Data.Acquired)
        CloseHandle(Data.Acquired);
    if (Data.Released)
        CloseHandle(Data.Released);
}

START_TEST(stdio_lock_file)
{
    FILE *Stream = tmpfile();

    ok(Stream != NULL,
       "tmpfile failed\n");
    if (Stream == NULL)
        return;

    ResetState();
    _lock_file(stdout);
    _unlock_file(stdout);
    ok(errno == 7 && DosError() == 7,
       "stdout lock: expected errno/doserrno 7, got %d/%lu\n", errno, DosError());

    CheckLocking(Stream);

    ok(_fclose_nolock(Stream) == 0,
       "fclose_nolock failed\n");
}
