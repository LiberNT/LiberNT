/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test floating-point exception code state
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <process.h>

typedef struct _THREAD_RESULT
{
    int NonNull;
    int Initial;
    int AfterWrite;
    int ErrnoAfterWrite;
} THREAD_RESULT;

static unsigned __stdcall ThreadProc(void *Argument)
{
    THREAD_RESULT *Result = Argument;
    int *Code = __fpecode();

    Result->NonNull = Code != NULL;
    Result->Initial = Code ? *Code : -99;
    if (Code)
    {
        errno = 7;
        *Code = 123;
        Result->AfterWrite = *Code;
        Result->ErrnoAfterWrite = errno;
    }
    return 0;
}

START_TEST(runtime_fpecode)
{
    THREAD_RESULT Result = {0};
    uintptr_t Thread;
    unsigned int ThreadId = 0;
    int *Code;

    errno = 7;
    Code = __fpecode();
    ok(Code != NULL, "__fpecode returned null\n");
    ok(errno == 7, "__fpecode errno is %d, expected 7\n", errno);
    if (Code == NULL)
        return;

    ok(*Code == 0, "initial fpecode is %d, expected 0\n", *Code);
    *Code = 77;
    ok(_fpecode == 77, "written fpecode is %d, expected 77\n", _fpecode);

    Thread = _beginthreadex(NULL, 0, ThreadProc, &Result, 0, &ThreadId);
    ok(Thread != 0, "_beginthreadex failed with errno %d\n", errno);
    ok(ThreadId != 0, "_beginthreadex returned a zero thread id\n");
    if (Thread)
    {
        ok(WaitForSingleObject((HANDLE)Thread, INFINITE) == WAIT_OBJECT_0,
           "waiting for the fpecode thread failed\n");
        ok(CloseHandle((HANDLE)Thread) != 0,
           "closing the fpecode thread handle failed\n");
    }

    ok(Result.NonNull, "thread __fpecode returned null\n");
    ok(Result.Initial == 0, "thread initial fpecode is %d, expected 0\n", Result.Initial);
    ok(Result.AfterWrite == 123, "thread written fpecode is %d, expected 123\n", Result.AfterWrite);
    ok(Result.ErrnoAfterWrite == 7, "thread write errno is %d, expected 7\n", Result.ErrnoAfterWrite);
    ok(*Code == 77, "main fpecode after the thread is %d, expected 77\n", *Code);
    *Code = 0;
    ok(_fpecode == 0, "restored fpecode is %d, expected 0\n", _fpecode);
}
