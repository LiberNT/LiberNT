/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate _beginthreadex thread creation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <process.h>
#include <stdlib.h>

typedef uintptr_t (__cdecl *BEGINTHREADEX)(void *, unsigned, unsigned (__stdcall *)(void *), void *, unsigned, unsigned *);
typedef void (__cdecl *ENDTHREADEX)(unsigned);

typedef struct _BEGINEX_ARGS
{
    int Input;
    int Seen;
    int Completed;
} BEGINEX_ARGS;

static BEGINTHREADEX p_beginthreadex;
static ENDTHREADEX p_endthreadex;
static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static unsigned __stdcall ExplicitExitThread(void *Context)
{
    BEGINEX_ARGS *Args = (BEGINEX_ARGS *)Context;
    Args->Seen = Args->Input;
    Args->Completed = 1;
    p_endthreadex(55);
    Args->Completed = 99;
    return 99;
}

START_TEST(thread_beginex)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    _invalid_parameter_handler OldHandler;
    BEGINEX_ARGS *Args;
    uintptr_t HandleValue;
    HANDLE Handle;
    DWORD WaitResult;
    DWORD ExitCode = 0;
    unsigned ThreadId = 77;
    int Error;

    p_beginthreadex = (BEGINTHREADEX)GetProcAddress(Ucrt, "_beginthreadex");
    p_endthreadex = (ENDTHREADEX)GetProcAddress(Ucrt, "_endthreadex");
    ok(p_beginthreadex != NULL, "_beginthreadex export is missing\n");
    ok(p_endthreadex != NULL, "_endthreadex export is missing\n");
    if (!p_beginthreadex || !p_endthreadex)
        return;

    Args = calloc(1, sizeof(*Args));
    ok(Args != NULL, "worker state allocation failed\n");
    if (!Args)
        return;
    Args->Input = 2468;
    errno = 7;
    HandleValue = p_beginthreadex(NULL, 0, ExplicitExitThread, Args, 0, &ThreadId);
    Error = errno;
    Handle = (HANDLE)HandleValue;
    ok(Handle != NULL, "create failed\n");
    ok(Error == 7, "create errno %d expected 7\n", Error);
    ok(ThreadId != 77 && ThreadId != 0, "thread id output %u\n", ThreadId);
    if (Handle)
    {
        ok(GetThreadId(Handle) == ThreadId, "handle thread id %lu expected %u\n", GetThreadId(Handle), ThreadId);
        WaitResult = WaitForSingleObject(Handle, 5000);
        ok(WaitResult == WAIT_OBJECT_0, "wait result %lu\n", WaitResult);
        if (WaitResult == WAIT_OBJECT_0)
        {
            ok(GetExitCodeThread(Handle, &ExitCode) && ExitCode == 55,
               "exit code %lu expected 55\n", ExitCode);
            ok(Args->Seen == 2468, "argument %d expected 2468\n", Args->Seen);
            ok(Args->Completed == 1, "endthreadex returned to procedure\n");
            free(Args);
        }
        ok(CloseHandle(Handle), "close handle failed\n");
    }
    else
    {
        free(Args);
    }

    OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);
    ThreadId = 77;
    errno = 7;
    HandleValue = p_beginthreadex(NULL, 0, NULL, NULL, 0, &ThreadId);
    Error = errno;
    ok(HandleValue == 0, "null procedure handle %p expected null\n", (void *)HandleValue);
    ok(Error == EINVAL, "null procedure errno %d expected %d\n", Error, EINVAL);
    ok(ThreadId == 77, "null procedure thread id %u expected unchanged\n", ThreadId);
    ok(InvalidParameters == 1, "null procedure handlers %u expected 1\n", InvalidParameters);
    _set_invalid_parameter_handler(OldHandler);
}
