/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate _beginthread thread creation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <process.h>

typedef uintptr_t (__cdecl *BEGINTHREAD)(void (__cdecl *)(void *), unsigned, void *);
typedef void (__cdecl *ENDTHREAD)(void);

typedef struct _BEGIN_ARGS
{
    HANDLE Started;
    HANDLE Finish;
    HANDLE Done;
    int Input;
    int Seen;
    int Completed;
} BEGIN_ARGS;

static BEGINTHREAD p_beginthread;
static ENDTHREAD p_endthread;
static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void __cdecl ImplicitThread(void *Context)
{
    BEGIN_ARGS *Args = (BEGIN_ARGS *)Context;
    Args->Seen = Args->Input;
    SetEvent(Args->Started);
    WaitForSingleObject(Args->Finish, INFINITE);
    Args->Completed = 1;
    SetEvent(Args->Done);
}

static void __cdecl ExplicitThread(void *Context)
{
    BEGIN_ARGS *Args = (BEGIN_ARGS *)Context;
    Args->Seen = Args->Input;
    Args->Completed = 1;
    SetEvent(Args->Done);
    p_endthread();
    Args->Completed = 99;
    SetEvent(Args->Started);
}

static void CloseEvents(BEGIN_ARGS *Args)
{
    CloseHandle(Args->Started);
    CloseHandle(Args->Finish);
    CloseHandle(Args->Done);
}

static void CreateEvents(BEGIN_ARGS *Args)
{
    Args->Started = CreateEventW(NULL, TRUE, FALSE, NULL);
    Args->Finish = CreateEventW(NULL, TRUE, FALSE, NULL);
    Args->Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Args->Started != NULL && Args->Finish != NULL && Args->Done != NULL,
       "event creation failed\n");
}

START_TEST(thread_begin)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    _invalid_parameter_handler OldHandler;
    BEGIN_ARGS Args;
    uintptr_t Handle;
    DWORD WaitResult;
    DWORD ThreadId;
    int Error;

    p_beginthread = (BEGINTHREAD)GetProcAddress(Ucrt, "_beginthread");
    p_endthread = (ENDTHREAD)GetProcAddress(Ucrt, "_endthread");
    ok(p_beginthread != NULL, "_beginthread export is missing\n");
    ok(p_endthread != NULL, "_endthread export is missing\n");
    if (!p_beginthread || !p_endthread)
        return;

    memset(&Args, 0, sizeof(Args));
    CreateEvents(&Args);
    Args.Input = 1234;
    errno = 7;
    Handle = p_beginthread(ImplicitThread, 0, &Args);
    Error = errno;
    ok(Handle != (uintptr_t)-1, "implicit create failed\n");
    ok(Error == 7, "implicit create errno %d expected 7\n", Error);
    if (Handle != (uintptr_t)-1)
    {
        WaitResult = WaitForSingleObject(Args.Started, 5000);
        ok(WaitResult == WAIT_OBJECT_0, "implicit started wait %lu\n", WaitResult);
        ThreadId = GetThreadId((HANDLE)Handle);
        ok(ThreadId != 0, "implicit thread id is zero\n");
        ok(Args.Seen == 1234, "implicit argument %d expected 1234\n", Args.Seen);
        SetEvent(Args.Finish);
        WaitResult = WaitForSingleObject(Args.Done, 5000);
        ok(WaitResult == WAIT_OBJECT_0, "implicit done wait %lu\n", WaitResult);
        ok(Args.Completed == 1, "implicit completed %d expected 1\n", Args.Completed);
    }
    CloseEvents(&Args);

    memset(&Args, 0, sizeof(Args));
    CreateEvents(&Args);
    Args.Input = 4321;
    errno = 7;
    Handle = p_beginthread(ExplicitThread, 0, &Args);
    Error = errno;
    ok(Handle != (uintptr_t)-1, "explicit create failed\n");
    ok(Error == 7, "explicit create errno %d expected 7\n", Error);
    if (Handle != (uintptr_t)-1)
    {
        WaitResult = WaitForSingleObject(Args.Done, 5000);
        ok(WaitResult == WAIT_OBJECT_0, "explicit done wait %lu\n", WaitResult);
        ok(Args.Seen == 4321, "explicit argument %d expected 4321\n", Args.Seen);
        Sleep(20);
        ok(Args.Completed == 1, "explicit end returned to procedure\n");
        ok(WaitForSingleObject(Args.Started, 0) == WAIT_TIMEOUT,
           "explicit end executed trailing statements\n");
    }
    CloseEvents(&Args);

    OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);
    errno = 7;
    Handle = p_beginthread(NULL, 0, NULL);
    Error = errno;
    ok(Handle == (uintptr_t)-1, "null procedure handle %p expected -1\n", (void *)Handle);
    ok(Error == EINVAL, "null procedure errno %d expected %d\n", Error, EINVAL);
    ok(InvalidParameters == 1, "null procedure handlers %u expected 1\n", InvalidParameters);
    _set_invalid_parameter_handler(OldHandler);
}
