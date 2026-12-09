/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for CRT terminate-handler state
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <windows.h>

typedef void (__cdecl *terminate_handler)(void);
typedef terminate_handler (__cdecl *GET_TERMINATE)(void);
typedef terminate_handler (__cdecl *SET_TERMINATE)(terminate_handler);

static GET_TERMINATE p_get_terminate;
static SET_TERMINATE p_set_terminate;
static terminate_handler p_abort;

static void __cdecl TerminateHandlerA(void)
{
}

static void __cdecl TerminateHandlerB(void)
{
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

typedef struct _THREAD_RESULT
{
    terminate_handler Initial;
    terminate_handler Old;
    terminate_handler After;
    int Error;
    unsigned long DosError;
} THREAD_RESULT;

static DWORD WINAPI TerminateThreadProc(LPVOID Parameter)
{
    THREAD_RESULT *Result = Parameter;

    ResetState();
    Result->Initial = p_get_terminate();
    Result->Old = p_set_terminate(TerminateHandlerB);
    Result->After = p_get_terminate();
    Result->Error = errno;
    Result->DosError = DosError();
    return 0;
}

static void CheckInitial(void)
{
    terminate_handler Initial;

    ResetState();
    Initial = p_get_terminate();
    ok(Initial != NULL,
       "initial terminate handler is NULL\n");
    ok(Initial == p_abort,
       "initial terminate handler %p is not abort %p\n", (void *)Initial, (void *)p_abort);
    ok(errno == 7,
       "initial query changed errno to %d\n", errno);
    ok(DosError() == 7,
       "initial query changed doserrno to %lu\n", DosError());
}

static void CheckMainTransitions(void)
{
    terminate_handler Old;
    terminate_handler After;

    ResetState();
    Old = p_set_terminate(TerminateHandlerA);
    After = p_get_terminate();
    ok(Old == p_abort,
       "set A: expected previous abort handler %p, got %p\n", (void *)p_abort, (void *)Old);
    ok(After == TerminateHandlerA,
       "set A: expected active handler A %p, got %p\n", (void *)TerminateHandlerA, (void *)After);
    ok(errno == 7 && DosError() == 7,
       "set A: expected errno/doserrno 7, got %d/%lu\n", errno, DosError());

    ResetState();
    Old = p_set_terminate(NULL);
    After = p_get_terminate();
    ok(Old == TerminateHandlerA,
       "set NULL: expected previous handler A %p, got %p\n", (void *)TerminateHandlerA, (void *)Old);
    ok(After == p_abort,
       "set NULL: expected default abort handler %p, got %p\n", (void *)p_abort, (void *)After);
    ok(errno == 7 && DosError() == 7,
       "set NULL: expected errno/doserrno 7, got %d/%lu\n", errno, DosError());

    ResetState();
    Old = p_set_terminate(TerminateHandlerA);
    After = p_get_terminate();
    ok(Old == p_abort,
       "restore A: expected previous abort handler %p, got %p\n", (void *)p_abort, (void *)Old);
    ok(After == TerminateHandlerA,
       "restore A: expected active handler A %p, got %p\n", (void *)TerminateHandlerA, (void *)After);
    ok(errno == 7 && DosError() == 7,
       "restore A: expected errno/doserrno 7, got %d/%lu\n", errno, DosError());
}

static void CheckThreadLocalState(void)
{
    THREAD_RESULT Result = { 0 };
    HANDLE Thread;
    DWORD Wait;
    terminate_handler After;

    Thread = CreateThread(NULL, 0, TerminateThreadProc, &Result, 0, NULL);
    ok(Thread != NULL,
       "thread state: CreateThread failed\n");
    if (!Thread)
        return;

    Wait = WaitForSingleObject(Thread, 10000);
    ok(Wait == WAIT_OBJECT_0,
       "thread state: wait result %lu\n", Wait);
    CloseHandle(Thread);

    ok(Result.Initial == p_abort,
       "thread state: expected initial abort handler %p, got %p\n",
       (void *)p_abort, (void *)Result.Initial);
    ok(Result.Old == p_abort,
       "thread state: expected previous abort handler %p, got %p\n",
       (void *)p_abort, (void *)Result.Old);
    ok(Result.After == TerminateHandlerB,
       "thread state: expected active handler B %p, got %p\n",
       (void *)TerminateHandlerB, (void *)Result.After);
    ok(Result.Error == 7,
       "thread state: expected errno 7, got %d\n", Result.Error);
    ok(Result.DosError == 7,
       "thread state: expected doserrno 7, got %lu\n", Result.DosError);

    ResetState();
    After = p_get_terminate();
    ok(After == TerminateHandlerA,
       "thread state: expected main handler A %p after thread, got %p\n",
       (void *)TerminateHandlerA, (void *)After);
    ok(errno == 7 && DosError() == 7,
       "thread state: main query changed errno/doserrno to %d/%lu\n", errno, DosError());
}

START_TEST(runtime_terminate)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);

    p_get_terminate = (GET_TERMINATE)GetProcAddress(Ucrt, "_get_terminate");
    p_set_terminate = (SET_TERMINATE)GetProcAddress(Ucrt, "set_terminate");
    p_abort = (terminate_handler)GetProcAddress(Ucrt, "abort");
    ok(p_get_terminate != NULL,
       "_get_terminate export is missing\n");
    ok(p_set_terminate != NULL,
       "set_terminate export is missing\n");
    ok(p_abort != NULL,
       "abort export is missing\n");
    if (!p_get_terminate || !p_set_terminate || !p_abort)
        return;

    CheckInitial();
    CheckMainTransitions();
    CheckThreadLocalState();

    p_set_terminate(NULL);
}
