/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate _beginthread thread creation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <process.h>
#include <stdlib.h>

typedef uintptr_t (__cdecl *BEGINTHREAD)(void (__cdecl *)(void *), unsigned, void *);
typedef void (__cdecl *ENDTHREAD)(void);

typedef struct _BEGIN_ARGS
{
    HANDLE Started;
    HANDLE Finish;
    HANDLE Release;
    HANDLE Done;
    HANDLE Trailing;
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
    SetEvent(Args->Started);
    WaitForSingleObject(Args->Release, INFINITE);
    Args->Completed = 1;
    SetEvent(Args->Done);
    p_endthread();
    Args->Completed = 99;
    SetEvent(Args->Trailing);
}

static void CloseEvents(BEGIN_ARGS *Args)
{
    if (Args->Started)
        CloseHandle(Args->Started);
    if (Args->Finish)
        CloseHandle(Args->Finish);
    if (Args->Release)
        CloseHandle(Args->Release);
    if (Args->Done)
        CloseHandle(Args->Done);
    if (Args->Trailing)
        CloseHandle(Args->Trailing);
}

static int CreateEvents(BEGIN_ARGS *Args)
{
    Args->Started = CreateEventW(NULL, TRUE, FALSE, NULL);
    Args->Finish = CreateEventW(NULL, TRUE, FALSE, NULL);
    Args->Release = CreateEventW(NULL, TRUE, FALSE, NULL);
    Args->Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    Args->Trailing = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Args->Started != NULL && Args->Finish != NULL && Args->Release != NULL &&
       Args->Done != NULL && Args->Trailing != NULL,
       "event creation failed\n");
    return Args->Started != NULL && Args->Finish != NULL && Args->Release != NULL &&
           Args->Done != NULL && Args->Trailing != NULL;
}

static void ReleaseThread(BEGIN_ARGS *Args)
{
    if (Args->Finish)
        SetEvent(Args->Finish);
    if (Args->Release)
        SetEvent(Args->Release);
}

static int JoinThread(HANDLE JoinHandle, const char *Name)
{
    DWORD WaitResult = WaitForSingleObject(JoinHandle, 5000);

    ok(WaitResult == WAIT_OBJECT_0, "%s thread join wait %lu\n", Name, WaitResult);
    return WaitResult == WAIT_OBJECT_0;
}

static void RetireFixture(BEGIN_ARGS *Args)
{
    CloseEvents(Args);
    free(Args);
}

static int DuplicateThreadHandle(uintptr_t Handle, HANDLE *JoinHandle, const char *Name)
{
    BOOL Duplicated = DuplicateHandle(GetCurrentProcess(), (HANDLE)Handle,
                                      GetCurrentProcess(), JoinHandle,
                                      0, FALSE, DUPLICATE_SAME_ACCESS);

    ok(Duplicated, "%s thread handle duplication failed\n", Name);
    return Duplicated;
}

static void CheckImplicit(void)
{
    BEGIN_ARGS *Args = calloc(1, sizeof(*Args));
    HANDLE JoinHandle = NULL;
    uintptr_t Handle;
    DWORD WaitResult;
    int Error;

    ok(Args != NULL, "implicit fixture allocation failed\n");
    if (!Args)
        return;
    if (!CreateEvents(Args))
    {
        CloseEvents(Args);
        free(Args);
        return;
    }
    Args->Input = 1234;
    errno = 7;
    Handle = p_beginthread(ImplicitThread, 0, Args);
    Error = errno;
    ok(Handle != (uintptr_t)-1, "implicit create failed\n");
    ok(Error == 7, "implicit create errno %d expected 7\n", Error);
    if (Handle == (uintptr_t)-1)
    {
        CloseEvents(Args);
        free(Args);
        return;
    }

    if (!DuplicateThreadHandle(Handle, &JoinHandle, "implicit"))
    {
        ReleaseThread(Args);
        return;
    }

    WaitResult = WaitForSingleObject(Args->Started, 5000);
    ok(WaitResult == WAIT_OBJECT_0, "implicit started wait %lu\n", WaitResult);
    if (WaitResult != WAIT_OBJECT_0)
    {
        ReleaseThread(Args);
        if (JoinThread(JoinHandle, "implicit"))
            RetireFixture(Args);
        CloseHandle(JoinHandle);
        return;
    }

    ok(GetThreadId((HANDLE)Handle) != 0, "implicit thread id is zero\n");
    SetEvent(Args->Finish);
    WaitResult = WaitForSingleObject(Args->Done, 5000);
    ok(WaitResult == WAIT_OBJECT_0, "implicit done wait %lu\n", WaitResult);
    if (JoinThread(JoinHandle, "implicit"))
    {
        ok(Args->Seen == 1234, "implicit argument %d expected 1234\n", Args->Seen);
        ok(Args->Completed == 1, "implicit completed %d expected 1\n", Args->Completed);
        RetireFixture(Args);
    }
    CloseHandle(JoinHandle);
}

static void CheckExplicit(void)
{
    BEGIN_ARGS *Args = calloc(1, sizeof(*Args));
    HANDLE JoinHandle = NULL;
    uintptr_t Handle;
    DWORD WaitResult;
    int Error;

    ok(Args != NULL, "explicit fixture allocation failed\n");
    if (!Args)
        return;
    if (!CreateEvents(Args))
    {
        CloseEvents(Args);
        free(Args);
        return;
    }
    Args->Input = 4321;
    errno = 7;
    Handle = p_beginthread(ExplicitThread, 0, Args);
    Error = errno;
    ok(Handle != (uintptr_t)-1, "explicit create failed\n");
    ok(Error == 7, "explicit create errno %d expected 7\n", Error);
    if (Handle == (uintptr_t)-1)
    {
        CloseEvents(Args);
        free(Args);
        return;
    }

    if (!DuplicateThreadHandle(Handle, &JoinHandle, "explicit"))
    {
        ReleaseThread(Args);
        return;
    }

    WaitResult = WaitForSingleObject(Args->Started, 5000);
    ok(WaitResult == WAIT_OBJECT_0, "explicit started wait %lu\n", WaitResult);
    if (WaitResult != WAIT_OBJECT_0)
    {
        ReleaseThread(Args);
        if (JoinThread(JoinHandle, "explicit"))
            RetireFixture(Args);
        CloseHandle(JoinHandle);
        return;
    }

    SetEvent(Args->Release);
    WaitResult = WaitForSingleObject(Args->Done, 5000);
    ok(WaitResult == WAIT_OBJECT_0, "explicit done wait %lu\n", WaitResult);
    if (JoinThread(JoinHandle, "explicit"))
    {
        ok(Args->Seen == 4321, "explicit argument %d expected 4321\n", Args->Seen);
        ok(Args->Completed == 1, "explicit end returned to procedure\n");
        ok(WaitForSingleObject(Args->Trailing, 0) == WAIT_TIMEOUT,
           "explicit end executed trailing statements\n");
        RetireFixture(Args);
    }
    CloseHandle(JoinHandle);
}

START_TEST(thread_begin)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    _invalid_parameter_handler OldHandler;
    uintptr_t Handle;
    int Error;

    p_beginthread = (BEGINTHREAD)GetProcAddress(Ucrt, "_beginthread");
    p_endthread = (ENDTHREAD)GetProcAddress(Ucrt, "_endthread");
    ok(p_beginthread != NULL, "_beginthread export is missing\n");
    ok(p_endthread != NULL, "_endthread export is missing\n");
    if (!p_beginthread || !p_endthread)
        return;

    CheckImplicit();
    CheckExplicit();

    OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);
    errno = 7;
    Handle = p_beginthread(NULL, 0, NULL);
    Error = errno;
    ok(Handle == (uintptr_t)-1, "null procedure handle %p expected -1\n", (void *)Handle);
    ok(Error == EINVAL, "null procedure errno %d expected %d\n", Error, EINVAL);
    ok(InvalidParameters == 1, "null procedure handlers %u expected 1\n", InvalidParameters);
    _set_invalid_parameter_handler(OldHandler);
}
