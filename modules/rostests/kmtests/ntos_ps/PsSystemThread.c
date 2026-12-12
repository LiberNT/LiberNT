/*
 * PROJECT:         LiberNT kernel-mode tests
 * LICENSE:         GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:         Kernel-Mode Test Suite system thread API
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static KEVENT ThreadRunning;
static KEVENT ThreadContinue;
static volatile LONG InsideThread;
static PETHREAD ObservedThread;
static BOOLEAN ObservedIsSystem;

static
VOID
NTAPI
SystemThreadRoutine(
    _In_ PVOID Context)
{
    ok_eq_pointer(Context, (PVOID)(ULONG_PTR)0x1234);
    InterlockedExchange(&InsideThread, 1);
    ObservedThread = PsGetCurrentThread();
    ObservedIsSystem = PsIsSystemThread(PsGetCurrentThread());
    KeSetEvent(&ThreadRunning, IO_NO_INCREMENT, FALSE);
    KeWaitForSingleObject(&ThreadContinue, Executive, KernelMode, FALSE, NULL);
    PsTerminateSystemThread(STATUS_PIPE_BROKEN);
}

static
VOID
TestSystemThread(VOID)
{
    HANDLE ThreadHandle;
    PETHREAD Thread;
    NTSTATUS Status;
    LARGE_INTEGER Timeout;
    OBJECT_ATTRIBUTES ObjectAttributes;

    KeInitializeEvent(&ThreadRunning, NotificationEvent, FALSE);
    KeInitializeEvent(&ThreadContinue, NotificationEvent, FALSE);
    InsideThread = 0;
    ObservedThread = NULL;

    InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, &ObjectAttributes, NULL, NULL, SystemThreadRoutine, (PVOID)(ULONG_PTR)0x1234);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Status = ObReferenceObjectByHandle(ThreadHandle, THREAD_ALL_ACCESS, *PsThreadType, KernelMode, (PVOID *)&Thread, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Timeout.QuadPart = -10 * 1000 * 1000 * 10;
    Status = KeWaitForSingleObject(&ThreadRunning, Executive, KernelMode, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(InsideThread, 1L);
    ok_eq_pointer(ObservedThread, Thread);
    ok_bool_true(ObservedIsSystem, "PsIsSystemThread in system thread");

    KeSetEvent(&ThreadContinue, IO_NO_INCREMENT, FALSE);
    Status = KeWaitForSingleObject(Thread, Executive, KernelMode, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);

    ObDereferenceObject(Thread);
    ObCloseHandle(ThreadHandle, KernelMode);
}

static KEVENT WaitReasonReady;
static KEVENT WaitReasonRelease;

static
VOID
NTAPI
WaitReasonThreadRoutine(
    _In_ PVOID Context)
{
    LARGE_INTEGER Timeout;

    UNREFERENCED_PARAMETER(Context);

    Timeout.QuadPart = -10LL * 1000 * 1000 * 10;
    KeSetEvent(&WaitReasonReady, IO_NO_INCREMENT, TRUE);
    KeWaitForSingleObject(&WaitReasonRelease, UserRequest, KernelMode, FALSE, &Timeout);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
VOID
TestWaitReason(VOID)
{
    SYSTEM_THREAD_INFORMATION Information;
    OBJECT_ATTRIBUTES ObjectAttributes;
    LARGE_INTEGER Timeout;
    HANDLE ThreadHandle;
    PETHREAD Thread;
    NTSTATUS Status;
    ULONG Length;
    ULONG Polls;

    KeInitializeEvent(&WaitReasonReady, NotificationEvent, FALSE);
    KeInitializeEvent(&WaitReasonRelease, NotificationEvent, FALSE);

    InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, &ObjectAttributes, NULL, NULL, WaitReasonThreadRoutine, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Status = ObReferenceObjectByHandle(ThreadHandle, THREAD_ALL_ACCESS, *PsThreadType, KernelMode, (PVOID *)&Thread, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        KeSetEvent(&WaitReasonRelease, IO_NO_INCREMENT, FALSE);
        ObCloseHandle(ThreadHandle, KernelMode);
        return;
    }

    Timeout.QuadPart = -5LL * 1000 * 1000 * 10;
    Status = KeWaitForSingleObject(&WaitReasonReady, Executive, KernelMode, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Timeout.QuadPart = 0;
    Status = KeWaitForSingleObject(Thread, Executive, KernelMode, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_TIMEOUT);

    /* Waking this thread does not wait for the other one to block: poll until it is seen waiting */
    Timeout.QuadPart = -10LL * 1000;
    for (Polls = 0; Polls < 1000; Polls++)
    {
        RtlZeroMemory(&Information, sizeof(Information));
        Status = ZwQueryInformationThread(ThreadHandle,
                                          ThreadSystemThreadInformation,
                                          &Information,
                                          sizeof(Information),
                                          &Length);
        if (!NT_SUCCESS(Status) || (Information.ThreadState == Waiting))
            break;
        KeDelayExecutionThread(KernelMode, FALSE, &Timeout);
    }
    trace("seen waiting after %lu polls\n", Polls);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_ulong(Length, (ULONG)sizeof(Information));
        ok_eq_ulong(Information.ThreadState, (ULONG)Waiting);
        ok_eq_ulong(Information.WaitReason, (ULONG)UserRequest);
        ok_eq_pointer(Information.ClientId.UniqueThread, PsGetThreadId(Thread));
    }

    KeSetEvent(&WaitReasonRelease, IO_NO_INCREMENT, FALSE);
    Timeout.QuadPart = -5LL * 1000 * 1000 * 10;
    Status = KeWaitForSingleObject(Thread, Executive, KernelMode, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);

    ObDereferenceObject(Thread);
    ObCloseHandle(ThreadHandle, KernelMode);
}

static
VOID
TestCurrentIdentity(VOID)
{
    PEPROCESS Process = PsGetCurrentProcess();
    PETHREAD Thread = PsGetCurrentThread();

    ok(Process != NULL, "PsGetCurrentProcess NULL\n");
    ok(Thread != NULL, "PsGetCurrentThread NULL\n");
    ok_eq_pointer(Process, IoGetCurrentProcess());
    ok_eq_pointer((PVOID)Thread, (PVOID)KeGetCurrentThread());

    ok_eq_pointer(PsGetThreadId(Thread), PsGetCurrentThreadId());
    ok_eq_pointer(PsGetProcessId(Process), PsGetCurrentProcessId());
    ok_eq_pointer(PsGetThreadProcessId(Thread), PsGetCurrentProcessId());
    ok_eq_pointer(PsGetThreadProcess(Thread), Process);

    ok(PsInitialSystemProcess != NULL, "PsInitialSystemProcess NULL\n");
    ok(PsGetProcessId(PsInitialSystemProcess) == (HANDLE)(ULONG_PTR)4, "system pid %p\n", PsGetProcessId(PsInitialSystemProcess));
}

static
VOID
TestLookup(VOID)
{
    PEPROCESS Process = NULL;
    PETHREAD Thread = NULL;
    NTSTATUS Status;

    Status = PsLookupProcessByProcessId(PsGetCurrentProcessId(), &Process);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_pointer(Process, PsGetCurrentProcess());
        ObDereferenceObject(Process);
    }

    Status = PsLookupThreadByThreadId(PsGetCurrentThreadId(), &Thread);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_pointer(Thread, PsGetCurrentThread());
        ObDereferenceObject(Thread);
    }

    Process = (PEPROCESS)(ULONG_PTR)1;
    Status = PsLookupProcessByProcessId((HANDLE)(ULONG_PTR)0xFFFFF, &Process);
    ok_eq_hex(Status, STATUS_INVALID_CID);
    ok_eq_pointer(Process, (PEPROCESS)(ULONG_PTR)1);
}

START_TEST(PsSystemThread)
{
    TestSystemThread();
    TestWaitReason();
    TestCurrentIdentity();
    TestLookup();
}
