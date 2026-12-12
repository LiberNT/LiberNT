/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate explicit stdio stream locking
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

typedef struct _LOCK_THREAD_DATA
{
    FILE *Stream;
    HANDLE Started;
    HANDLE Contend;
    HANDLE AtAcquire;
    HANDLE Acquired;
    HANDLE AllowUnlock;
    HANDLE Released;
    HANDLE Thread;
    int AcquireErrno;
    unsigned long AcquireDosError;
    unsigned int MainLocks;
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

    SetEvent(Data->Started);
    if (WaitForSingleObject(Data->Contend, INFINITE) != WAIT_OBJECT_0)
    {
        SetEvent(Data->Released);
        return 1;
    }

    ResetState();
    SetEvent(Data->AtAcquire);
    _lock_file(Data->Stream);
    Data->AcquireErrno = errno;
    Data->AcquireDosError = DosError();
    SetEvent(Data->Acquired);
    if (WaitForSingleObject(Data->AllowUnlock, INFINITE) == WAIT_OBJECT_0)
        _unlock_file(Data->Stream);
    SetEvent(Data->Released);
    return 0;
}

static void CloseFixtureEvents(LOCK_THREAD_DATA *Data)
{
    if (Data->Started)
        CloseHandle(Data->Started);
    if (Data->Contend)
        CloseHandle(Data->Contend);
    if (Data->AtAcquire)
        CloseHandle(Data->AtAcquire);
    if (Data->Acquired)
        CloseHandle(Data->Acquired);
    if (Data->AllowUnlock)
        CloseHandle(Data->AllowUnlock);
    if (Data->Released)
        CloseHandle(Data->Released);
}

static int CheckLocking(FILE *Stream)
{
    LOCK_THREAD_DATA *Data = calloc(1, sizeof(*Data));
    DWORD Wait;

    ok(Data != NULL, "lock thread fixture allocation failed\n");
    if (!Data)
        return TRUE;

    Data->Stream = Stream;
    Data->Started = CreateEventA(NULL, TRUE, FALSE, NULL);
    Data->Contend = CreateEventA(NULL, TRUE, FALSE, NULL);
    Data->AtAcquire = CreateEventA(NULL, TRUE, FALSE, NULL);
    Data->Acquired = CreateEventA(NULL, TRUE, FALSE, NULL);
    Data->AllowUnlock = CreateEventA(NULL, TRUE, FALSE, NULL);
    Data->Released = CreateEventA(NULL, TRUE, FALSE, NULL);
    ok(Data->Started != NULL && Data->Contend != NULL && Data->AtAcquire != NULL &&
       Data->Acquired != NULL && Data->AllowUnlock != NULL && Data->Released != NULL,
       "lock thread event creation failed\n");
    if (!Data->Started || !Data->Contend || !Data->AtAcquire ||
        !Data->Acquired || !Data->AllowUnlock || !Data->Released)
        goto Done;

    ResetState();
    _lock_file(Stream);
    Data->MainLocks++;
    _lock_file(Stream);
    Data->MainLocks++;
    _unlock_file(Stream);
    Data->MainLocks--;
    ok(errno == 7 && DosError() == 7,
       "recursive lock: expected errno/doserrno 7, got %d/%lu\n", errno, DosError());

    ok(_fputc_nolock('x', Stream) == 'x',
       "locked stream: fputc_nolock did not write x\n");
    ok(_fflush_nolock(Stream) == 0,
       "locked stream: fflush_nolock failed\n");
    ok(errno == 7 && DosError() == 7,
       "locked stream: nolock operations changed errno/doserrno to %d/%lu\n", errno, DosError());

    Data->Thread = CreateThread(NULL, 0, LockThreadProc, Data, 0, NULL);
    ok(Data->Thread != NULL,
       "lock thread: CreateThread failed\n");
    if (!Data->Thread)
        goto Done;

    Wait = WaitForSingleObject(Data->Started, 5000);
    ok(Wait == WAIT_OBJECT_0,
       "lock thread: startup wait result %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        goto Done;

    SetEvent(Data->Contend);
    Wait = WaitForSingleObject(Data->AtAcquire, 5000);
    ok(Wait == WAIT_OBJECT_0,
       "lock thread: acquisition-start wait result %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        goto Done;

    Wait = WaitForSingleObject(Data->Acquired, 50);
    ok(Wait == WAIT_TIMEOUT,
       "lock thread: acquired while main thread still held the lock, wait %lu\n", Wait);

    _unlock_file(Stream);
    Data->MainLocks--;
    Wait = WaitForSingleObject(Data->Acquired, 5000);
    ok(Wait == WAIT_OBJECT_0,
       "lock thread: acquire-after-unlock wait result %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        goto Done;
    ok(Data->AcquireErrno == 7,
       "lock thread: expected errno 7 after acquire, got %d\n", Data->AcquireErrno);
    ok(Data->AcquireDosError == 7,
       "lock thread: expected doserrno 7 after acquire, got %lu\n", Data->AcquireDosError);

    SetEvent(Data->AllowUnlock);
    Wait = WaitForSingleObject(Data->Released, 5000);
    ok(Wait == WAIT_OBJECT_0,
       "lock thread: release wait result %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        goto Done;

    ResetState();
    _lock_file(Stream);
    Data->MainLocks++;
    _unlock_file(Stream);
    Data->MainLocks--;
    ok(errno == 7 && DosError() == 7,
       "post-thread lock: expected errno/doserrno 7, got %d/%lu\n", errno, DosError());

Done:
    while (Data->MainLocks != 0)
    {
        _unlock_file(Stream);
        Data->MainLocks--;
    }
    if (Data->Contend)
        SetEvent(Data->Contend);
    if (Data->AllowUnlock)
        SetEvent(Data->AllowUnlock);
    if (Data->Thread)
    {
        Wait = WaitForSingleObject(Data->Thread, 5000);
        ok(Wait == WAIT_OBJECT_0,
           "lock thread: thread wait result %lu\n", Wait);
        if (Wait != WAIT_OBJECT_0)
        {
            CloseHandle(Data->Thread);
            return FALSE;
        }
        CloseHandle(Data->Thread);
    }
    CloseFixtureEvents(Data);
    free(Data);
    return TRUE;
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

    if (CheckLocking(Stream))
    {
        ok(_fclose_nolock(Stream) == 0,
           "fclose_nolock failed\n");
    }
}
