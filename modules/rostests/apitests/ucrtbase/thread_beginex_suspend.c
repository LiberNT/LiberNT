/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate suspended _beginthreadex threads
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <process.h>
#include <stdlib.h>

typedef uintptr_t (__cdecl *BEGINTHREADEX)(void *, unsigned, unsigned (__stdcall *)(void *), void *, unsigned, unsigned *);

typedef struct _SUSPEND_ARGS
{
    int Started;
    int Input;
    int Seen;
} SUSPEND_ARGS;

static unsigned __stdcall SuspendedThread(void *Context)
{
    SUSPEND_ARGS *Args = (SUSPEND_ARGS *)Context;
    Args->Started = 1;
    Args->Seen = Args->Input;
    return 37;
}

START_TEST(thread_beginex_suspend)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    BEGINTHREADEX p_beginthreadex;
    SUSPEND_ARGS *Args;
    uintptr_t HandleValue;
    HANDLE Handle;
    DWORD Result;
    DWORD ExitCode = 0;
    unsigned ThreadId = 0;
    int Error;

    p_beginthreadex = (BEGINTHREADEX)GetProcAddress(Ucrt, "_beginthreadex");
    ok(p_beginthreadex != NULL, "_beginthreadex export is missing\n");
    if (!p_beginthreadex)
        return;

    Args = calloc(1, sizeof(*Args));
    ok(Args != NULL, "suspended state allocation failed\n");
    if (!Args)
        return;
    Args->Input = 1357;
    errno = 7;
    HandleValue = p_beginthreadex(NULL, 0, SuspendedThread, Args, CREATE_SUSPENDED, &ThreadId);
    Error = errno;
    Handle = (HANDLE)HandleValue;
    ok(Handle != NULL, "suspended create failed\n");
    ok(Error == 7, "suspended create errno %d expected 7\n", Error);
    ok(ThreadId != 0, "suspended thread id output is zero\n");
    if (!Handle)
    {
        free(Args);
        return;
    }

    ok(GetThreadId(Handle) == ThreadId, "suspended id %lu expected %u\n", GetThreadId(Handle), ThreadId);
    Result = ResumeThread(Handle);
    ok(Result == 1, "first resume count %lu expected 1\n", Result);
    Result = WaitForSingleObject(Handle, 5000);
    ok(Result == WAIT_OBJECT_0, "suspended wait result %lu\n", Result);
    if (Result == WAIT_OBJECT_0)
    {
        ok(GetExitCodeThread(Handle, &ExitCode) && ExitCode == 37,
           "suspended exit code %lu expected 37\n", ExitCode);
        ok(Args->Started == 1, "suspended thread did not start\n");
        ok(Args->Seen == 1357, "suspended argument %d expected 1357\n", Args->Seen);
        free(Args);
    }
    ok(CloseHandle(Handle), "suspended close failed\n");

    Args = calloc(1, sizeof(*Args));
    ok(Args != NULL, "null-id state allocation failed\n");
    if (!Args)
        return;
    Args->Input = 2468;
    errno = 7;
    HandleValue = p_beginthreadex(NULL, 0, SuspendedThread, Args, 0, NULL);
    Error = errno;
    Handle = (HANDLE)HandleValue;
    ok(Handle != NULL, "null id create failed\n");
    ok(Error == 7, "null id create errno %d expected 7\n", Error);
    if (Handle)
    {
        Result = WaitForSingleObject(Handle, 5000);
        ok(Result == WAIT_OBJECT_0, "null id wait result %lu\n", Result);
        if (Result == WAIT_OBJECT_0)
        {
            ok(Args->Started == 1, "null id thread did not start\n");
            ok(Args->Seen == 2468, "null id argument %d expected 2468\n", Args->Seen);
            free(Args);
        }
        ok(CloseHandle(Handle), "null id close failed\n");
    }
    else
    {
        free(Args);
    }
}
