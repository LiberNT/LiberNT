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
static volatile LONG ChildState;

static unsigned __stdcall LocaleLockThread(void *Argument)
{
    (void)Argument;
    InterlockedExchange(&ChildState, 1);
    while (InterlockedCompareExchange(&ChildState, 0, 0) == 1)
        Sleep(1);
    LockLocalesFn();
    InterlockedExchange(&ChildState, 3);
    UnlockLocalesFn();
    InterlockedExchange(&ChildState, 4);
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
    uintptr_t Thread;
    unsigned ThreadId = 0;
    unsigned Attempt;
    long State;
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

    InterlockedExchange(&ChildState, 0);
    Thread = _beginthreadex(NULL, 0, LocaleLockThread, NULL, 0, &ThreadId);
    ok(Thread != 0, "_beginthreadex failed with errno %d\n", errno);
    ok(ThreadId != 0, "_beginthreadex returned a zero thread id\n");
    if (Thread == 0)
        return;

    for (Attempt = 0; Attempt < 1000; ++Attempt)
    {
        State = InterlockedCompareExchange(&ChildState, 0, 0);
        if (State != 0)
            break;
        Sleep(5);
    }
    ok(State == 1, "child initial state is %ld, expected started state 1\n", State);

    ResetState();
    LockLocalesFn();
    CheckPreservedState("first lock");

    ResetState();
    LockLocalesFn();
    CheckPreservedState("recursive lock");

    InterlockedExchange(&ChildState, 2);
    Sleep(100);
    State = InterlockedCompareExchange(&ChildState, 0, 0);
    ok(State == 2, "child state while locked is %ld, expected blocked state 2\n", State);

    ResetState();
    UnlockLocalesFn();
    CheckPreservedState("first unlock");
    Sleep(100);
    State = InterlockedCompareExchange(&ChildState, 0, 0);
    ok(State == 2, "child state after one unlock is %ld, expected still blocked state 2\n", State);

    ResetState();
    UnlockLocalesFn();
    CheckPreservedState("final unlock");

    WaitResult = WaitForSingleObject((HANDLE)Thread, 5000);
    ok(WaitResult == WAIT_OBJECT_0,
       "waiting for the locale-lock child returned %lu, expected %lu\n",
       WaitResult, (DWORD)WAIT_OBJECT_0);
    if (WaitResult != WAIT_OBJECT_0)
        TerminateThread((HANDLE)Thread, 99);
    ok(CloseHandle((HANDLE)Thread) != 0,
       "closing the locale-lock child handle failed\n");

    State = InterlockedCompareExchange(&ChildState, 0, 0);
    ok(State == 4, "final child state is %ld, expected released state 4\n", State);
}
