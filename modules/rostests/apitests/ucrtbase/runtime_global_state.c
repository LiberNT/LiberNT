/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for runtime global and thread state accessors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct _THREAD_RESULT
{
    DWORD MainId;
    unsigned long ThreadId;
    uintptr_t ThreadHandle;
    int IdErrno;
    int HandleErrno;
} THREAD_RESULT;

static DWORD WINAPI ThreadProc(LPVOID Argument)
{
    THREAD_RESULT *Result = Argument;

    errno = 7;
    Result->ThreadId = __threadid();
    Result->IdErrno = errno;
    errno = 7;
    Result->ThreadHandle = __threadhandle();
    Result->HandleErrno = errno;
    return 0;
}

START_TEST(runtime_global_state)
{
    THREAD_RESULT Result = {0};
    HANDLE Thread;
    uintptr_t ThreadHandle;
    unsigned long ThreadId;
    int *Commode;
    int *FMode;
    int Error;

    errno = 7;
    FMode = __p__fmode();
    Error = errno;
    ok(FMode != NULL, "__p__fmode returned null\n");
    ok_eq_int(Error, 7);
    if (FMode)
    {
        ok_eq_hex(*FMode, _O_TEXT);
        *FMode = _O_BINARY;
        ok_eq_hex(_fmode, _O_BINARY);
        *FMode = _O_TEXT;
        ok_eq_hex(_fmode, _O_TEXT);
    }

    errno = 7;
    Commode = __p__commode();
    Error = errno;
    ok(Commode != NULL, "__p__commode returned null\n");
    ok_eq_int(Error, 7);
    if (Commode)
    {
        ok_eq_int(*Commode, 0);
        *Commode = 123;
        ok_eq_int(_commode, 123);
        *Commode = 0;
        ok_eq_int(_commode, 0);
    }

    errno = 7;
    ThreadId = __threadid();
    Error = errno;
    ok_eq_int(ThreadId, GetCurrentThreadId());
    ok_eq_int(Error, 7);
    errno = 7;
    ThreadHandle = __threadhandle();
    Error = errno;
    ok(ThreadHandle == (uintptr_t)GetCurrentThread(),
       "main thread handle is 0x%Ix, expected 0x%Ix\n",
       ThreadHandle, (uintptr_t)GetCurrentThread());
    ok_eq_int(Error, 7);

    Result.MainId = GetCurrentThreadId();
    Thread = CreateThread(NULL, 0, ThreadProc, &Result, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with error %lu\n", GetLastError());
    if (Thread)
    {
        ok(WaitForSingleObject(Thread, INFINITE) == WAIT_OBJECT_0,
           "waiting for the state thread failed\n");
        ok(CloseHandle(Thread) != 0, "closing the state thread handle failed\n");
    }

    ok(Result.ThreadId != 0, "worker __threadid is zero\n");
    ok(Result.ThreadId != Result.MainId,
       "worker thread id %lu equals main thread id %lu\n",
       Result.ThreadId, Result.MainId);
    ok_eq_int(Result.IdErrno, 7);
    ok(Result.ThreadHandle == (uintptr_t)GetCurrentThread(),
       "worker thread handle is 0x%Ix, expected 0x%Ix\n",
       Result.ThreadHandle, (uintptr_t)GetCurrentThread());
    ok_eq_int(Result.HandleErrno, 7);
}
