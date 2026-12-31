/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a thread of a thread pool cannot be ended
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <pseh/pseh2.h>

static HANDLE Reached;
static HANDLE Continue;
static HANDLE Worker;
static NTSTATUS ExitStatus;

static NTSTATUS CheckWorker(HANDLE Thread)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        TpCheckTerminateWorker(Thread);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static NTSTATUS CheckExit(void)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        RtlExitUserThread(1);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static void RunOnWorker(void)
{
    ok_ntstatus(CheckWorker(NULL), STATUS_INVALID_THREAD);
    ok_ntstatus(CheckWorker(NtCurrentThread()), STATUS_INVALID_THREAD);
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &Worker, 0, FALSE, DUPLICATE_SAME_ACCESS);
    SetEvent(Reached);
    WaitForSingleObject(Continue, INFINITE);
    SetEvent(Reached);
}

static VOID CALLBACK PoolCallback(PTP_CALLBACK_INSTANCE Instance, PVOID Context)
{
    RunOnWorker();
}

static VOID CALLBACK ExitCallback(PTP_CALLBACK_INSTANCE Instance, PVOID Context)
{
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &Worker, 0, FALSE, DUPLICATE_SAME_ACCESS);
    SetEvent(Reached);
    ExitStatus = CheckExit();
    SetEvent(Reached);
    SuspendThread(GetCurrentThread());
}

static DWORD WINAPI WorkItem(PVOID Context)
{
    RunOnWorker();
    return 0;
}

static VOID CALLBACK TimerCallback(PVOID Context, BOOLEAN Fired)
{
    RunOnWorker();
}

static DWORD WINAPI PlainThread(PVOID Context)
{
    ok_ntstatus(CheckWorker(NULL), STATUS_SUCCESS);
    ok_ntstatus(CheckWorker(NtCurrentThread()), STATUS_SUCCESS);
    ExitThread(7);
}

static void CheckFromOutside(void)
{
    WaitForSingleObject(Reached, INFINITE);
    ok_ntstatus(CheckWorker(Worker), STATUS_INVALID_THREAD);
    CloseHandle(Worker);
    SetEvent(Continue);
    WaitForSingleObject(Reached, INFINITE);
}

START_TEST(ThreadPoolExit)
{
    HANDLE Thread, Timer, Signaled;
    HANDLE Handles[2];
    DWORD ExitCode;

    Reached = CreateEventW(NULL, FALSE, FALSE, NULL);
    Continue = CreateEventW(NULL, FALSE, FALSE, NULL);
    Signaled = CreateEventW(NULL, TRUE, TRUE, NULL);

    ok_ntstatus(CheckWorker(NULL), STATUS_SUCCESS);
    ok_ntstatus(CheckWorker(NtCurrentThread()), STATUS_SUCCESS);
    ok_ntstatus(CheckWorker((HANDLE)(ULONG_PTR)0x1230), STATUS_SUCCESS);

    Thread = CreateThread(NULL, 0, PlainThread, NULL, 0, NULL);
    WaitForSingleObject(Thread, INFINITE);
    ok(GetExitCodeThread(Thread, &ExitCode) && ExitCode == 7, "Exit code is %lu\n", ExitCode);
    ok_ntstatus(CheckWorker(Thread), STATUS_SUCCESS);
    CloseHandle(Thread);

    ok(TrySubmitThreadpoolCallback(PoolCallback, NULL, NULL), "No callback, error %lu\n", GetLastError());
    CheckFromOutside();

    ok(QueueUserWorkItem(WorkItem, NULL, WT_EXECUTELONGFUNCTION), "No work item, error %lu\n", GetLastError());
    CheckFromOutside();

    ok(CreateTimerQueueTimer(&Timer, NULL, TimerCallback, NULL, 0, 0, WT_EXECUTEINTIMERTHREAD), "No timer, error %lu\n", GetLastError());
    CheckFromOutside();
    ok(DeleteTimerQueueTimer(NULL, Timer, INVALID_HANDLE_VALUE), "Timer not deleted, error %lu\n", GetLastError());

    ok(RegisterWaitForSingleObject(&Timer, Signaled, TimerCallback, NULL, INFINITE, WT_EXECUTEINWAITTHREAD | WT_EXECUTEONLYONCE), "No wait, error %lu\n", GetLastError());
    CheckFromOutside();
    ok(UnregisterWaitEx(Timer, INVALID_HANDLE_VALUE), "Wait not removed, error %lu\n", GetLastError());

    /* A refused exit has already told the DLLs that the thread is gone, so nothing may follow it here */
    ok(TrySubmitThreadpoolCallback(ExitCallback, NULL, NULL), "No callback, error %lu\n", GetLastError());
    WaitForSingleObject(Reached, INFINITE);
    Handles[0] = Reached;
    Handles[1] = Worker;
    ok_long(WaitForMultipleObjects(_countof(Handles), Handles, FALSE, INFINITE), WAIT_OBJECT_0);
    ok_ntstatus(ExitStatus, STATUS_INVALID_THREAD);
    CloseHandle(Worker);

    CloseHandle(Signaled);
    CloseHandle(Continue);
    CloseHandle(Reached);
}
