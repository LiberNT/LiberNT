/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An open that a driver keeps waiting ends when it is cancelled or its thread is told to end
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "IoCancelOpen.h"

#define UNTOUCHED_STATUS ((NTSTATUS)0x5A5A5A5A)
#define UNTOUCHED_HANDLE ((HANDLE)(ULONG_PTR)0x5A5A5A58)
#define WAITER_EXIT_CODE 0x1234

typedef struct _WAITER
{
    PCWSTR Name;
    BOOLEAN Query;
    HANDLE Thread;
    DWORD ThreadId;
    NTSTATUS Status;
    HANDLE Handle;
    IO_STATUS_BLOCK IoStatus;
} WAITER, *PWAITER;

typedef struct _IDLE
{
    HANDLE Ready;
    HANDLE Stop;
} IDLE, *PIDLE;

static BOOLEAN ThreadStuck;

static
DWORD
WINAPI
WaiterThread(
    _In_ PVOID Parameter)
{
    PWAITER Waiter = Parameter;
    FILE_BASIC_INFORMATION Basic;
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, Waiter->Name);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (Waiter->Query)
        Waiter->Status = NtQueryAttributesFile(&Attributes, &Basic);
    else
        Waiter->Status = NtOpenFile(&Waiter->Handle, FILE_READ_DATA | SYNCHRONIZE, &Attributes, &Waiter->IoStatus,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
    return WAITER_EXIT_CODE;
}

static
DWORD
WINAPI
IdleThread(
    _In_ PVOID Parameter)
{
    PIDLE Idle = Parameter;

    SignalObjectAndWait(Idle->Ready, Idle->Stop, CANCEL_OPEN_WAIT_LIMIT, FALSE);
    return WAITER_EXIT_CODE;
}

static
BOOLEAN
WaitHeld(
    _In_ HANDLE Thread)
{
    DWORD Error = KmtSendUlongToDriver(IOCTL_CANCEL_OPEN_WAIT_HELD, HandleToUlong(Thread));

    ok_eq_int(Error, ERROR_SUCCESS);
    return Error == ERROR_SUCCESS;
}

static
BOOLEAN
WaitEnded(
    _In_ HANDLE Thread)
{
    DWORD Result = WaitForSingleObject(Thread, CANCEL_OPEN_WAIT_LIMIT);

    ok_eq_ulong(Result, (ULONG)WAIT_OBJECT_0);
    if (Result != WAIT_OBJECT_0)
        ThreadStuck = TRUE;
    return Result == WAIT_OBJECT_0;
}

static
ULONG
Release(
    _In_ NTSTATUS Status)
{
    ULONG Value = (ULONG)Status;
    DWORD Length = sizeof(Value);

    ok_eq_int(KmtSendBufferToDriver(IOCTL_CANCEL_OPEN_RELEASE, &Value, sizeof(Value), &Length), ERROR_SUCCESS);
    return Value;
}

/* After a failure: a thread that is ended by force while it starts can keep the test program from exiting */
static
VOID
LetGo(VOID)
{
    ok_eq_int(KmtSendToDriver(IOCTL_CANCEL_OPEN_LET_GO), ERROR_SUCCESS);
}

static
DWORD
Finish(
    _Inout_ PWAITER Waiter)
{
    DWORD ExitCode = 0;

    if (!WaitEnded(Waiter->Thread))
    {
        CloseHandle(Waiter->Thread);
        return 0;
    }
    GetExitCodeThread(Waiter->Thread, &ExitCode);
    CloseHandle(Waiter->Thread);
    if (Waiter->Handle != UNTOUCHED_HANDLE)
        NtClose(Waiter->Handle);
    return ExitCode;
}

/* The waiter shares the test's processor: above it, whatever wakes it has run before the test goes on, below it not */
static
BOOLEAN
Start(
    _Out_ PWAITER Waiter,
    _In_ PCWSTR Name,
    _In_ BOOLEAN Query,
    _In_ INT Priority)
{
    BOOLEAN Resumed;

    RtlZeroMemory(Waiter, sizeof(*Waiter));
    Waiter->Name = Name;
    Waiter->Query = Query;
    Waiter->Status = UNTOUCHED_STATUS;
    Waiter->Handle = UNTOUCHED_HANDLE;
    Waiter->IoStatus.Status = UNTOUCHED_STATUS;
    Waiter->IoStatus.Information = 0x5A5A;

    Waiter->Thread = CreateThread(NULL, 0, WaiterThread, Waiter, CREATE_SUSPENDED, &Waiter->ThreadId);
    ok(Waiter->Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Waiter->Thread == NULL)
        return FALSE;
    ok(SetThreadAffinityMask(Waiter->Thread, 1) != 0, "SetThreadAffinityMask failed: %lu\n", GetLastError());
    ok(SetThreadPriority(Waiter->Thread, Priority), "SetThreadPriority failed: %lu\n", GetLastError());
    Resumed = ResumeThread(Waiter->Thread) == 1;
    ok(Resumed, "ResumeThread failed: %lu\n", GetLastError());
    if (Resumed && WaitHeld(Waiter->Thread))
        return TRUE;
    LetGo();
    if (!Resumed)
        TerminateThread(Waiter->Thread, 0x4321);
    Finish(Waiter);
    return FALSE;
}

static
NTSTATUS
Cancel(
    _In_ HANDLE Thread,
    _In_opt_ PIO_STATUS_BLOCK Which)
{
    IO_STATUS_BLOCK IoStatus;

    return NtCancelSynchronousIoFile(Thread, Which, &IoStatus);
}

static
CANCEL_OPEN_STATE
Query(VOID)
{
    CANCEL_OPEN_STATE State;
    DWORD Length = sizeof(State);

    RtlZeroMemory(&State, sizeof(State));
    ok_eq_int(KmtSendBufferToDriver(IOCTL_CANCEL_OPEN_QUERY, &State, sizeof(State), &Length), ERROR_SUCCESS);
    return State;
}

static
BOOLEAN
Reset(VOID)
{
    if (skip(!ThreadStuck, "A thread of an earlier test has not ended\n"))
        return FALSE;
    ok_eq_int(KmtSendToDriver(IOCTL_CANCEL_OPEN_RESET), ERROR_SUCCESS);
    return TRUE;
}

static
VOID
TestCancelled(
    _In_ PCWSTR Name,
    _In_ BOOLEAN IsQuery,
    _In_ ULONG Creates,
    _In_ ULONG Closes)
{
    CANCEL_OPEN_STATE State;
    static WAITER Waiter;

    if (!Reset())
        return;
    if (!Start(&Waiter, Name, IsQuery, THREAD_PRIORITY_TIME_CRITICAL))
        return;
    ok_eq_hex(Cancel(Waiter.Thread, NULL), STATUS_SUCCESS);
    State = Query();
    ok_eq_ulong(State.CancelCalls, 1UL);
    ok_eq_ulong(State.Held, 0UL);
    ok_eq_ulong(Release(STATUS_DEVICE_BUSY), 0UL);
    ok_eq_ulong(Finish(&Waiter), (ULONG)WAITER_EXIT_CODE);
    ok_eq_hex(Waiter.Status, STATUS_CANCELLED);
    ok_eq_pointer(Waiter.Handle, UNTOUCHED_HANDLE);
    ok_eq_hex(Waiter.IoStatus.Status, UNTOUCHED_STATUS);
    ok_eq_ulongptr(Waiter.IoStatus.Information, (ULONG_PTR)0x5A5A);
    State = Query();
    ok_eq_ulong(State.Creates, Creates);
    ok_eq_ulong(State.Cleanups, Closes);
    ok_eq_ulong(State.Closes, Closes);
}

static
VOID
TestStatusBlock(VOID)
{
    IO_STATUS_BLOCK Other;
    static WAITER Waiter;

    if (!Reset())
        return;
    if (!Start(&Waiter, CANCEL_OPEN_DEVICE L"\\Wait", FALSE, THREAD_PRIORITY_TIME_CRITICAL))
        return;
    ok_eq_hex(Cancel(Waiter.Thread, &Other), STATUS_NOT_FOUND);
    ok_eq_hex(Cancel(Waiter.Thread, &Waiter.IoStatus), STATUS_NOT_FOUND);
    ok_eq_hex(Cancel(GetCurrentThread(), NULL), STATUS_NOT_FOUND);
    ok_eq_ulong(Query().CancelCalls, 0UL);
    ok_eq_ulong(Release(STATUS_SUCCESS), 1UL);
    Finish(&Waiter);
    ok_eq_hex(Waiter.Status, STATUS_SUCCESS);
}

static
VOID
TestSuccessAfterCancel(
    _In_ PCWSTR Name,
    _In_ BOOLEAN Deaf)
{
    CANCEL_OPEN_STATE State;
    static WAITER Waiter;

    if (!Reset())
        return;
    if (!Start(&Waiter, Name, FALSE, THREAD_PRIORITY_TIME_CRITICAL))
        return;
    ok_eq_hex(Cancel(Waiter.Thread, NULL), STATUS_SUCCESS);
    State = Query();
    ok_eq_ulong(State.CancelCalls, Deaf ? 0UL : 1UL);
    ok_eq_ulong(State.Held, Deaf ? 1UL : 0UL);
    ok_eq_ulong(State.HeldMarkedCancelled, Deaf ? 1UL : 0UL);
    ok_eq_ulong(Release(STATUS_SUCCESS), Deaf ? 1UL : 0UL);
    ok_eq_ulong(Finish(&Waiter), (ULONG)WAITER_EXIT_CODE);
    ok_eq_hex(Waiter.Status, STATUS_SUCCESS);
    ok(Waiter.Handle != UNTOUCHED_HANDLE, "The open returned no handle\n");
    ok_eq_hex(Waiter.IoStatus.Status, STATUS_SUCCESS);
    State = Query();
    ok_eq_ulong(State.Cleanups, 1UL);
    ok_eq_ulong(State.Closes, 1UL);
}

static
VOID
TestRedirectAfterCancel(VOID)
{
    static WAITER Waiter;

    if (!Reset())
        return;
    if (!Start(&Waiter, CANCEL_OPEN_DEVICE L"\\DeafRedirect", FALSE, THREAD_PRIORITY_TIME_CRITICAL))
        return;
    ok_eq_hex(Cancel(Waiter.Thread, NULL), STATUS_SUCCESS);
    ok_eq_ulong(Release(STATUS_SUCCESS), 1UL);
    Finish(&Waiter);
    ok_eq_hex(Waiter.Status, STATUS_SUCCESS);
    ok(Waiter.Handle != UNTOUCHED_HANDLE, "The open returned no handle\n");
    ok_eq_ulong(Query().Creates, 2UL);
}

static
VOID
TestOneOfTwo(VOID)
{
    CANCEL_OPEN_STATE State;
    static WAITER First, Second;

    if (!Reset())
        return;
    if (!Start(&First, CANCEL_OPEN_DEVICE L"\\Wait", FALSE, THREAD_PRIORITY_TIME_CRITICAL))
        return;
    if (Start(&Second, CANCEL_OPEN_DEVICE L"\\Wait", FALSE, THREAD_PRIORITY_TIME_CRITICAL))
    {
        ok_eq_hex(Cancel(First.Thread, NULL), STATUS_SUCCESS);
        State = Query();
        ok_eq_ulong(State.CancelCalls, 1UL);
        ok_eq_ulong(State.Held, 1UL);
        ok_eq_ulong(State.HeldMarkedCancelled, 0UL);
        ok_eq_ulong(Release(STATUS_SUCCESS), 1UL);
        Finish(&Second);
        ok_eq_hex(Second.Status, STATUS_SUCCESS);
    }
    Release(STATUS_DEVICE_BUSY);
    Finish(&First);
    ok_eq_hex(First.Status, STATUS_CANCELLED);
}

static
VOID
TestCompletedBeforeCancel(VOID)
{
    CANCEL_OPEN_STATE State;
    static WAITER Waiter;

    if (!Reset())
        return;
    if (!Start(&Waiter, CANCEL_OPEN_DEVICE L"\\Wait", FALSE, THREAD_PRIORITY_IDLE))
        return;
    ok_eq_ulong(Release(STATUS_SUCCESS), 1UL);
    Cancel(Waiter.Thread, NULL);
    ok_eq_ulong(Finish(&Waiter), (ULONG)WAITER_EXIT_CODE);
    ok_eq_hex(Waiter.Status, STATUS_SUCCESS);
    State = Query();
    ok_eq_ulong(State.CancelCalls, 0UL);
    ok_eq_ulong(State.Cleanups, 1UL);
    ok_eq_ulong(State.Closes, 1UL);
}

static
VOID
TestTerminated(
    _In_ PCWSTR Name,
    _In_ BOOLEAN Deaf)
{
    CANCEL_OPEN_STATE State;
    static WAITER Waiter;

    if (!Reset())
        return;
    if (!Start(&Waiter, Name, FALSE, THREAD_PRIORITY_TIME_CRITICAL))
        return;
    ok(TerminateThread(Waiter.Thread, 0x4321), "TerminateThread failed: %lu\n", GetLastError());
    State = Query();
    ok_eq_ulong(State.CancelCalls, Deaf ? 0UL : 1UL);
    ok_eq_ulong(State.Held, Deaf ? 1UL : 0UL);
    ok_eq_ulong(State.HeldMarkedCancelled, Deaf ? 1UL : 0UL);
    ok_eq_ulong(Release(STATUS_DEVICE_BUSY), Deaf ? 1UL : 0UL);
    ok_eq_ulong(Finish(&Waiter), 0x4321UL);
    ok_eq_hex(Waiter.Status, UNTOUCHED_STATUS);
    State = Query();
    ok_eq_ulong(State.Cleanups, 0UL);
    ok_eq_ulong(State.Closes, 0UL);
}

static
VOID
TestAlerted(VOID)
{
    CANCEL_OPEN_STATE State;
    static WAITER Waiter;

    if (!Reset())
        return;
    if (!Start(&Waiter, CANCEL_OPEN_DEVICE L"\\Wait", FALSE, THREAD_PRIORITY_TIME_CRITICAL))
        return;
    ok_eq_int(KmtSendUlongToDriver(IOCTL_CANCEL_OPEN_ALERT, HandleToUlong(Waiter.Thread)), ERROR_SUCCESS);
    ok_eq_int(KmtSendUlongToDriver(IOCTL_CANCEL_OPEN_ALERT, HandleToUlong(Waiter.Thread)), ERROR_SUCCESS);
    State = Query();
    ok_eq_ulong(State.CancelCalls, 0UL);
    ok_eq_ulong(State.Held, 1UL);
    ok_eq_ulong(State.HeldMarkedCancelled, 0UL);
    ok_eq_ulong(Release(STATUS_SUCCESS), 1UL);
    Finish(&Waiter);
    ok_eq_hex(Waiter.Status, STATUS_SUCCESS);
}

static
VOID
TestOpenOnExit(
    _In_ BOOLEAN Terminated,
    _In_ BOOLEAN Alerted)
{
    BOOLEAN Cancelled = Terminated || Alerted;
    CANCEL_OPEN_STATE State;
    CANCEL_OPEN_EXIT Exit;
    static IDLE Idle;
    BOOLEAN Resumed;
    HANDLE Thread;
    DWORD ThreadId, Length = 0;

    if (!Reset())
        return;
    Idle.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Idle.Stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Idle.Ready != NULL && Idle.Stop != NULL, "CreateEventW failed: %lu\n", GetLastError());
    if (Idle.Ready == NULL || Idle.Stop == NULL)
    {
        if (Idle.Ready != NULL)
            CloseHandle(Idle.Ready);
        if (Idle.Stop != NULL)
            CloseHandle(Idle.Stop);
        return;
    }
    Thread = CreateThread(NULL, 0, IdleThread, &Idle, CREATE_SUSPENDED, &ThreadId);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread != NULL)
    {
        SetThreadAffinityMask(Thread, 1);
        SetThreadPriority(Thread, THREAD_PRIORITY_TIME_CRITICAL);
        Exit.ThreadId = ThreadId;
        Exit.Alert = Alerted;
        ok_eq_int(KmtSendBufferToDriver(IOCTL_CANCEL_OPEN_ON_EXIT, &Exit, sizeof(Exit), &Length), ERROR_SUCCESS);
        Resumed = ResumeThread(Thread) == 1;
        ok(Resumed, "ResumeThread failed: %lu\n", GetLastError());
        if (Resumed)
            ok_eq_ulong(WaitForSingleObject(Idle.Ready, CANCEL_OPEN_WAIT_LIMIT), (ULONG)WAIT_OBJECT_0);
        if (Terminated || !Resumed)
            ok(TerminateThread(Thread, 0x4321), "TerminateThread failed: %lu\n", GetLastError());
        else
            ok(SetEvent(Idle.Stop), "SetEvent failed: %lu\n", GetLastError());
        if (!WaitHeld(Thread))
        {
            SetEvent(Idle.Stop);
            LetGo();
        }
        State = Query();
        ok_eq_ulong(State.CancelCalls, Cancelled ? 1UL : 0UL);
        ok_eq_ulong(State.Held, Cancelled ? 0UL : 1UL);
        ok_eq_ulong(Release(STATUS_SUCCESS), Cancelled ? 0UL : 1UL);
        if (!WaitEnded(Thread))
        {
            CloseHandle(Thread);
            return;
        }
        ok_eq_hex(Query().ExitOpenStatus, Cancelled ? STATUS_CANCELLED : STATUS_SUCCESS);
        CloseHandle(Thread);
    }
    CloseHandle(Idle.Ready);
    CloseHandle(Idle.Stop);
}

START_TEST(IoCancelOpen)
{
    DWORD_PTR Affinity;
    DWORD Error;

    Error = KmtLoadAndOpenDriver(L"IoCancelOpen", FALSE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error)
        return;

    Error = KmtSendToDriver(IOCTL_CANCEL_OPEN_REGISTER);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (skip(Error == ERROR_SUCCESS, "The driver could not set up its providers\n"))
    {
        KmtSendToDriver(IOCTL_CANCEL_OPEN_TEAR_DOWN);
        KmtCloseDriver();
        KmtUnloadDriver();
        return;
    }

    Affinity = SetThreadAffinityMask(GetCurrentThread(), 1);
    ok(Affinity != 0, "SetThreadAffinityMask failed: %lu\n", GetLastError());

    TestCancelled(CANCEL_OPEN_DEVICE L"\\Wait", FALSE, 1, 0);
    TestCancelled(CANCEL_OPEN_DEVICE L"\\Wait", TRUE, 1, 0);
    TestCancelled(CANCEL_OPEN_DEVICE L"\\Redirect", FALSE, 2, 0);
    TestCancelled(CANCEL_OPEN_DEVICE L"\\Open", TRUE, 1, 1);
    TestCancelled(CANCEL_OPEN_UNC L"\\pend\\file", FALSE, 0, 0);
    TestCancelled(CANCEL_OPEN_UNC L"\\later\\file", FALSE, 0, 0);
    TestRedirectAfterCancel();
    TestStatusBlock();
    TestSuccessAfterCancel(CANCEL_OPEN_DEVICE L"\\Succeed", FALSE);
    TestSuccessAfterCancel(CANCEL_OPEN_DEVICE L"\\Deaf", TRUE);
    TestOneOfTwo();
    TestCompletedBeforeCancel();
    TestTerminated(CANCEL_OPEN_DEVICE L"\\Wait", FALSE);
    TestTerminated(CANCEL_OPEN_DEVICE L"\\Deaf", TRUE);
    TestTerminated(CANCEL_OPEN_UNC L"\\pend\\file", FALSE);
    TestTerminated(CANCEL_OPEN_UNC L"\\later\\file", FALSE);
    TestAlerted();
    TestOpenOnExit(TRUE, FALSE);
    TestOpenOnExit(FALSE, FALSE);
    TestOpenOnExit(FALSE, TRUE);

    if (Affinity != 0)
        SetThreadAffinityMask(GetCurrentThread(), Affinity);
    if (skip(!ThreadStuck, "The driver stays, a thread still uses it\n"))
    {
        KmtCloseDriver();
        return;
    }
    ok_eq_int(KmtSendToDriver(IOCTL_CANCEL_OPEN_TEAR_DOWN), ERROR_SUCCESS);
    KmtCloseDriver();
    KmtUnloadDriver();
}
