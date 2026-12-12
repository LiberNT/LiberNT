/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate locale-lock ownership and recursion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <process.h>
#include <windows.h>

typedef void (__cdecl *LOCK_LOCALES_FN)(void);

static LOCK_LOCALES_FN LockLocalesFn;
static LOCK_LOCALES_FN UnlockLocalesFn;
static HANDLE ChildStartedEvent;
static HANDLE ChildAtAcquireEvent;
static HANDLE ChildAcquiredEvent;
static HANDLE ChildReleasedEvent;
static HANDLE ContendEvent;
static HANDLE AllowUnlockEvent;

static unsigned __stdcall LocaleLockThread(void *Argument)
{
    (void)Argument;
    SetEvent(ChildStartedEvent);
    if (WaitForSingleObject(ContendEvent, 5000) != WAIT_OBJECT_0)
    {
        SetEvent(ChildReleasedEvent);
        return 1;
    }

    SetEvent(ChildAtAcquireEvent);
    LockLocalesFn();
    SetEvent(ChildAcquiredEvent);
    WaitForSingleObject(AllowUnlockEvent, 5000);
    UnlockLocalesFn();
    SetEvent(ChildReleasedEvent);
    return 0;
}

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

static void CheckPreservedState(const char *Label)
{
    ok(errno == 7, "%s errno is %d, expected 7\n", Label, errno);
    ok(DosError() == 7, "%s doserrno is %lu, expected 7\n", Label, DosError());
}

START_TEST(thread_locale_lock)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    uintptr_t Thread = 0;
    unsigned ThreadId = 0;
    unsigned MainLocks = 0;
    DWORD WaitResult;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    LockLocalesFn = (LOCK_LOCALES_FN)GetProcAddress(Ucrtbase, "_lock_locales");
    UnlockLocalesFn = (LOCK_LOCALES_FN)GetProcAddress(Ucrtbase, "_unlock_locales");
    ok(LockLocalesFn != NULL, "_lock_locales is not exported\n");
    ok(UnlockLocalesFn != NULL, "_unlock_locales is not exported\n");
    if (!LockLocalesFn || !UnlockLocalesFn)
        return;

    ChildStartedEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    ChildAtAcquireEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    ChildAcquiredEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    ChildReleasedEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    ContendEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    AllowUnlockEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    ok(ChildStartedEvent != NULL && ChildAtAcquireEvent != NULL &&
       ChildAcquiredEvent != NULL && ChildReleasedEvent != NULL &&
       ContendEvent != NULL && AllowUnlockEvent != NULL,
       "creating locale-lock synchronization events failed with %lu\n", GetLastError());
    if (!ChildStartedEvent || !ChildAtAcquireEvent || !ChildAcquiredEvent ||
        !ChildReleasedEvent || !ContendEvent || !AllowUnlockEvent)
        goto done;

    Thread = _beginthreadex(NULL, 0, LocaleLockThread, NULL, 0, &ThreadId);
    ok(Thread != 0, "_beginthreadex failed with errno %d\n", errno);
    ok(ThreadId != 0, "_beginthreadex returned a zero thread id\n");
    if (Thread == 0)
        goto done;

    WaitResult = WaitForSingleObject(ChildStartedEvent, 5000);
    ok(WaitResult == WAIT_OBJECT_0,
       "waiting for locale-lock child startup returned %lu, expected %lu\n",
       WaitResult, (DWORD)WAIT_OBJECT_0);
    if (WaitResult != WAIT_OBJECT_0)
        goto done;

    ResetState();
    LockLocalesFn();
    MainLocks++;
    CheckPreservedState("first lock");

    ResetState();
    LockLocalesFn();
    MainLocks++;
    CheckPreservedState("recursive lock");

    SetEvent(ContendEvent);
    WaitResult = WaitForSingleObject(ChildAtAcquireEvent, 5000);
    ok(WaitResult == WAIT_OBJECT_0,
       "waiting for locale-lock child acquisition returned %lu, expected %lu\n",
       WaitResult, (DWORD)WAIT_OBJECT_0);
    if (WaitResult != WAIT_OBJECT_0)
        goto done;

    ResetState();
    UnlockLocalesFn();
    MainLocks--;
    CheckPreservedState("first unlock");
    WaitResult = WaitForSingleObject(ChildAcquiredEvent, 50);
    ok(WaitResult == WAIT_TIMEOUT,
       "child acquisition during contention returned %lu, expected %lu\n",
       WaitResult, (DWORD)WAIT_TIMEOUT);

    ResetState();
    UnlockLocalesFn();
    MainLocks--;
    CheckPreservedState("final unlock");

    WaitResult = WaitForSingleObject(ChildAcquiredEvent, 5000);
    ok(WaitResult == WAIT_OBJECT_0,
       "waiting for contended locale-lock acquisition returned %lu, expected %lu\n",
       WaitResult, (DWORD)WAIT_OBJECT_0);
    SetEvent(AllowUnlockEvent);

    WaitResult = WaitForSingleObject(ChildReleasedEvent, 5000);
    ok(WaitResult == WAIT_OBJECT_0,
       "waiting for locale-lock child release returned %lu, expected %lu\n",
       WaitResult, (DWORD)WAIT_OBJECT_0);

done:
    while (MainLocks != 0)
    {
        UnlockLocalesFn();
        MainLocks--;
    }
    SetEvent(ContendEvent);
    SetEvent(AllowUnlockEvent);
    if (Thread != 0)
    {
        WaitResult = WaitForSingleObject((HANDLE)Thread, 5000);
        ok(WaitResult == WAIT_OBJECT_0,
           "waiting for the locale-lock child returned %lu, expected %lu\n",
           WaitResult, (DWORD)WAIT_OBJECT_0);
        ok(CloseHandle((HANDLE)Thread) != 0,
           "closing the locale-lock child handle failed\n");
    }
    if (ChildStartedEvent)
        CloseHandle(ChildStartedEvent);
    if (ChildAtAcquireEvent)
        CloseHandle(ChildAtAcquireEvent);
    if (ChildAcquiredEvent)
        CloseHandle(ChildAcquiredEvent);
    if (ChildReleasedEvent)
        CloseHandle(ChildReleasedEvent);
    if (ContendEvent)
        CloseHandle(ContendEvent);
    if (AllowUnlockEvent)
        CloseHandle(AllowUnlockEvent);
}
