/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test invalid-parameter handler state behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <new.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>

static volatile unsigned GlobalCalls;
static volatile unsigned ThreadCalls;
static volatile unsigned ChildCalls;
static volatile unsigned GlobalNoInfo;
static volatile unsigned ThreadNoInfo;
static volatile unsigned ChildNoInfo;

static void RecordHandler(const wchar_t *Expression,
                          const wchar_t *Function,
                          const wchar_t *File,
                          unsigned int Line,
                          uintptr_t Reserved,
                          volatile unsigned *Calls,
                          volatile unsigned *NoInfo)
{
    ++*Calls;
    if (Expression == NULL && Function == NULL && File == NULL &&
        Line == 0 && Reserved == 0)
        ++*NoInfo;
}

static void __cdecl GlobalHandler(const wchar_t *Expression,
                                  const wchar_t *Function,
                                  const wchar_t *File,
                                  unsigned int Line,
                                  uintptr_t Reserved)
{
    RecordHandler(Expression, Function, File, Line, Reserved,
                  &GlobalCalls, &GlobalNoInfo);
}

static void __cdecl ThreadHandler(const wchar_t *Expression,
                                  const wchar_t *Function,
                                  const wchar_t *File,
                                  unsigned int Line,
                                  uintptr_t Reserved)
{
    RecordHandler(Expression, Function, File, Line, Reserved,
                  &ThreadCalls, &ThreadNoInfo);
}

static void __cdecl ChildHandler(const wchar_t *Expression,
                                 const wchar_t *Function,
                                 const wchar_t *File,
                                 unsigned int Line,
                                 uintptr_t Reserved)
{
    RecordHandler(Expression, Function, File, Line, Reserved,
                  &ChildCalls, &ChildNoInfo);
}

typedef struct _THREAD_RESULT
{
    int InitialThreadLocalNull;
    int GlobalVisible;
    int SetInitialReturnedNull;
    int GetAfterSet;
    int ClearReturnedChild;
    int GetAfterClearNull;
    int InvalidResult;
    int InvalidErrno;
    unsigned long InvalidDosErrno;
    unsigned GlobalBefore;
    unsigned GlobalAfterNoTls;
    unsigned GlobalNoInfoAfterNoTls;
    unsigned ChildAfterTls;
    unsigned ChildNoInfoAfterTls;
} THREAD_RESULT;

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

static int TriggerInvalid(void)
{
    return _set_new_mode(2);
}

static void ExpectInvalid(const char *Label,
                          unsigned ExpectedGlobal,
                          unsigned ExpectedThread,
                          unsigned ExpectedChild,
                          unsigned ExpectedGlobalNoInfo,
                          unsigned ExpectedThreadNoInfo,
                          unsigned ExpectedChildNoInfo)
{
    int Result;

    ResetState();
    Result = TriggerInvalid();
    ok(Result == -1, "%s trigger returned %d, expected -1\n", Label, Result);
    ok(errno == EINVAL, "%s trigger errno is %d, expected %d\n",
       Label, errno, EINVAL);
    ok(DosError() == 7, "%s trigger doserrno is %lu, expected 7\n",
       Label, DosError());
    ok(GlobalCalls == ExpectedGlobal,
       "%s global handler count is %u, expected %u\n",
       Label, GlobalCalls, ExpectedGlobal);
    ok(ThreadCalls == ExpectedThread,
       "%s thread handler count is %u, expected %u\n",
       Label, ThreadCalls, ExpectedThread);
    ok(ChildCalls == ExpectedChild,
       "%s child handler count is %u, expected %u\n",
       Label, ChildCalls, ExpectedChild);
    ok(GlobalNoInfo == ExpectedGlobalNoInfo,
       "%s global no-info count is %u, expected %u\n",
       Label, GlobalNoInfo, ExpectedGlobalNoInfo);
    ok(ThreadNoInfo == ExpectedThreadNoInfo,
       "%s thread no-info count is %u, expected %u\n",
       Label, ThreadNoInfo, ExpectedThreadNoInfo);
    ok(ChildNoInfo == ExpectedChildNoInfo,
       "%s child no-info count is %u, expected %u\n",
       Label, ChildNoInfo, ExpectedChildNoInfo);
}

static unsigned __stdcall ThreadProc(void *Argument)
{
    THREAD_RESULT *Result = Argument;
    _invalid_parameter_handler Old;

    Result->InitialThreadLocalNull =
        _get_thread_local_invalid_parameter_handler() == NULL;
    Result->GlobalVisible = _get_invalid_parameter_handler() == GlobalHandler;
    Result->GlobalBefore = GlobalCalls;
    ResetState();
    Result->InvalidResult = TriggerInvalid();
    Result->InvalidErrno = errno;
    _get_doserrno(&Result->InvalidDosErrno);
    Result->GlobalAfterNoTls = GlobalCalls;
    Result->GlobalNoInfoAfterNoTls = GlobalNoInfo;

    Old = _set_thread_local_invalid_parameter_handler(ChildHandler);
    Result->SetInitialReturnedNull = Old == NULL;
    Result->GetAfterSet =
        _get_thread_local_invalid_parameter_handler() == ChildHandler;
    TriggerInvalid();
    Result->ChildAfterTls = ChildCalls;
    Result->ChildNoInfoAfterTls = ChildNoInfo;

    Old = _set_thread_local_invalid_parameter_handler(NULL);
    Result->ClearReturnedChild = Old == ChildHandler;
    Result->GetAfterClearNull =
        _get_thread_local_invalid_parameter_handler() == NULL;
    return 0;
}

START_TEST(runtime_handler_state)
{
    _invalid_parameter_handler Old;
    THREAD_RESULT Result = {0};
    uintptr_t Thread;
    unsigned ThreadId = 0;

    ResetState();
    ok(_get_invalid_parameter_handler() == NULL,
       "initial global handler is not null\n");
    ok(_get_thread_local_invalid_parameter_handler() == NULL,
       "initial thread-local handler is not null\n");
    CheckPreservedState("initial getters");

    ResetState();
    Old = _set_invalid_parameter_handler(GlobalHandler);
    ok(Old == NULL, "first global setter did not return null\n");
    ok(_get_invalid_parameter_handler() == GlobalHandler,
       "global getter does not return the installed handler\n");
    CheckPreservedState("global setter");

    ResetState();
    Old = _set_thread_local_invalid_parameter_handler(ThreadHandler);
    ok(Old == NULL, "first thread-local setter did not return null\n");
    ok(_get_thread_local_invalid_parameter_handler() == ThreadHandler,
       "thread-local getter does not return the installed handler\n");
    CheckPreservedState("thread-local setter");

    ExpectInvalid("thread-local precedence", 0, 1, 0, 0, 1, 0);

    ResetState();
    Old = _set_thread_local_invalid_parameter_handler(NULL);
    ok(Old == ThreadHandler,
       "clearing the thread-local handler did not return the old handler\n");
    ok(_get_thread_local_invalid_parameter_handler() == NULL,
       "thread-local getter is not null after clearing\n");
    CheckPreservedState("thread-local clear");

    ExpectInvalid("global fallback", 1, 1, 0, 1, 1, 0);

    ResetState();
    Old = _set_thread_local_invalid_parameter_handler(ThreadHandler);
    ok(Old == NULL, "reinstalling the thread-local handler did not return null\n");
    ok(_get_thread_local_invalid_parameter_handler() == ThreadHandler,
       "reinstalled thread-local handler is not visible\n");
    CheckPreservedState("thread-local reinstall");

    Thread = _beginthreadex(NULL, 0, ThreadProc, &Result, 0, &ThreadId);
    ok(Thread != 0, "_beginthreadex failed with errno %d\n", errno);
    ok(ThreadId != 0, "_beginthreadex returned a zero thread id\n");
    if (Thread)
    {
        ok(WaitForSingleObject((HANDLE)Thread, INFINITE) == WAIT_OBJECT_0,
           "waiting for the handler-state thread failed\n");
        ok(CloseHandle((HANDLE)Thread) != 0,
           "closing the handler-state thread handle failed\n");
    }

    ok(Result.InitialThreadLocalNull,
       "child thread did not start with a null thread-local handler\n");
    ok(Result.GlobalVisible,
       "child thread does not see the process-global handler\n");
    ok(Result.InvalidResult == -1,
       "child invalid trigger returned %d, expected -1\n", Result.InvalidResult);
    ok(Result.InvalidErrno == EINVAL,
       "child invalid trigger errno is %d, expected %d\n",
       Result.InvalidErrno, EINVAL);
    ok(Result.InvalidDosErrno == 7,
       "child invalid trigger doserrno is %lu, expected 7\n",
       Result.InvalidDosErrno);
    ok(Result.GlobalBefore == 1,
       "child initial global count is %u, expected 1\n", Result.GlobalBefore);
    ok(Result.GlobalAfterNoTls == 2,
       "child fallback global count is %u, expected 2\n", Result.GlobalAfterNoTls);
    ok(Result.GlobalNoInfoAfterNoTls == 2,
       "child fallback global no-info count is %u, expected 2\n",
       Result.GlobalNoInfoAfterNoTls);
    ok(Result.SetInitialReturnedNull,
       "child thread-local setter did not return null initially\n");
    ok(Result.GetAfterSet,
       "child thread-local getter does not return the child handler\n");
    ok(Result.ChildAfterTls == 1,
       "child handler count is %u, expected 1\n", Result.ChildAfterTls);
    ok(Result.ChildNoInfoAfterTls == 1,
       "child no-info count is %u, expected 1\n", Result.ChildNoInfoAfterTls);
    ok(Result.ClearReturnedChild,
       "clearing the child handler did not return it\n");
    ok(Result.GetAfterClearNull,
       "child thread-local getter is not null after clearing\n");

    ok(_get_thread_local_invalid_parameter_handler() == ThreadHandler,
       "child thread changed the main thread-local handler\n");
    ok(GlobalCalls == 2, "final global count is %u, expected 2\n", GlobalCalls);
    ok(ThreadCalls == 1, "final main thread count is %u, expected 1\n", ThreadCalls);
    ok(ChildCalls == 1, "final child count is %u, expected 1\n", ChildCalls);

    ResetState();
    _invalid_parameter_noinfo();
    CheckPreservedState("direct no-info thread-local dispatch");
    ok(GlobalCalls == 2, "direct thread global count is %u, expected 2\n", GlobalCalls);
    ok(ThreadCalls == 2, "direct thread count is %u, expected 2\n", ThreadCalls);
    ok(ChildCalls == 1, "direct thread child count is %u, expected 1\n", ChildCalls);
    ok(ThreadNoInfo == 2, "direct thread no-info count is %u, expected 2\n", ThreadNoInfo);

    Old = _set_thread_local_invalid_parameter_handler(NULL);
    ok(Old == ThreadHandler, "direct-test clear did not return the thread handler\n");
    ResetState();
    _invalid_parameter_noinfo();
    CheckPreservedState("direct no-info global dispatch");
    ok(GlobalCalls == 3, "direct global count is %u, expected 3\n", GlobalCalls);
    ok(ThreadCalls == 2, "direct global thread count is %u, expected 2\n", ThreadCalls);
    ok(ChildCalls == 1, "direct global child count is %u, expected 1\n", ChildCalls);
    ok(GlobalNoInfo == 3, "direct global no-info count is %u, expected 3\n", GlobalNoInfo);
    Old = _set_thread_local_invalid_parameter_handler(ThreadHandler);
    ok(Old == NULL, "direct-test reinstall did not return null\n");

    ResetState();
    Old = _set_invalid_parameter_handler(NULL);
    ok(Old == GlobalHandler,
       "clearing the global handler did not return the old handler\n");
    ok(_get_invalid_parameter_handler() == NULL,
       "global getter is not null after clearing\n");
    CheckPreservedState("global clear");

    ResetState();
    Old = _set_thread_local_invalid_parameter_handler(NULL);
    ok(Old == ThreadHandler,
       "final thread-local clear did not return the old handler\n");
    ok(_get_thread_local_invalid_parameter_handler() == NULL,
       "final thread-local getter is not null\n");
    CheckPreservedState("final thread-local clear");
}
