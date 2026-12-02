/*
 * PROJECT:         LiberNT kernel-mode tests
 * LICENSE:         GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:         Kernel-Mode Test Suite work item API
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static KEVENT WorkDone;
static volatile LONG WorkRuns;
static PETHREAD WorkThread;
static KIRQL WorkIrql;

static WORK_QUEUE_ITEM ExItem;

static
VOID
NTAPI
ExWorkRoutine(
    _In_ PVOID Parameter)
{
    ok_eq_pointer(Parameter, (PVOID)(ULONG_PTR)0xBEEF);
    WorkIrql = KeGetCurrentIrql();
    WorkThread = PsGetCurrentThread();
    InterlockedIncrement(&WorkRuns);
    KeSetEvent(&WorkDone, IO_NO_INCREMENT, FALSE);
}

static
VOID
TestExQueueWorkItem(VOID)
{
    NTSTATUS Status;
    LARGE_INTEGER Timeout;

    KeInitializeEvent(&WorkDone, NotificationEvent, FALSE);
    WorkRuns = 0;
    WorkThread = NULL;

    ExInitializeWorkItem(&ExItem, ExWorkRoutine, (PVOID)(ULONG_PTR)0xBEEF);
    ExQueueWorkItem(&ExItem, DelayedWorkQueue);

    Timeout.QuadPart = -10 * 1000 * 1000 * 10;
    Status = KeWaitForSingleObject(&WorkDone, Executive, KernelMode, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(WorkRuns, 1L);
    ok_eq_uint(WorkIrql, PASSIVE_LEVEL);
    ok(WorkThread != PsGetCurrentThread(), "work ran on caller thread\n");
    ok_bool_true(PsIsSystemThread(WorkThread), "worker is system thread");
}

static PIO_WORKITEM IoItem;

static
VOID
NTAPI
IoWorkRoutine(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID Context)
{
    ok(DeviceObject != NULL, "DeviceObject NULL in work routine\n");
    ok_eq_pointer(Context, (PVOID)(ULONG_PTR)0xF00D);
    WorkIrql = KeGetCurrentIrql();
    InterlockedIncrement(&WorkRuns);
    KeSetEvent(&WorkDone, IO_NO_INCREMENT, FALSE);
}

static
VOID
TestIoWorkItem(VOID)
{
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;
    LARGE_INTEGER Timeout;

    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &DeviceObject);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    IoItem = IoAllocateWorkItem(DeviceObject);
    ok(IoItem != NULL, "IoAllocateWorkItem failed\n");
    if (IoItem != NULL)
    {
        KeInitializeEvent(&WorkDone, NotificationEvent, FALSE);
        WorkRuns = 0;

        IoQueueWorkItem(IoItem, IoWorkRoutine, CriticalWorkQueue, (PVOID)(ULONG_PTR)0xF00D);

        Timeout.QuadPart = -10 * 1000 * 1000 * 10;
        Status = KeWaitForSingleObject(&WorkDone, Executive, KernelMode, FALSE, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_long(WorkRuns, 1L);
        ok_eq_uint(WorkIrql, PASSIVE_LEVEL);

        IoFreeWorkItem(IoItem);
    }

    IoDeleteDevice(DeviceObject);
}

#define BLOCKER_COUNT 64

static WORK_QUEUE_ITEM Blockers[BLOCKER_COUNT];
static WORK_QUEUE_ITEM Probe;
static KEVENT BlockerRelease;
static KEVENT ProbeDone;
static volatile LONG BlockersStarted;
static volatile LONG BlockersFinished;

static
VOID
NTAPI
BlockerRoutine(
    _In_ PVOID Parameter)
{
    LARGE_INTEGER Timeout;

    UNREFERENCED_PARAMETER(Parameter);
    InterlockedIncrement(&BlockersStarted);
    Timeout.QuadPart = -30LL * 10 * 1000 * 1000;
    KeWaitForSingleObject(&BlockerRelease, Executive, KernelMode, FALSE, &Timeout);
    InterlockedIncrement(&BlockersFinished);
}

static
VOID
NTAPI
ProbeRoutine(
    _In_ PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    KeSetEvent(&ProbeDone, IO_NO_INCREMENT, FALSE);
}

static
VOID
TestDelayedQueueBlocked(VOID)
{
    LARGE_INTEGER Interval;
    LARGE_INTEGER Start;
    LARGE_INTEGER Now;
    NTSTATUS Status;
    ULONG Index;
    ULONG Waited;

    KeInitializeEvent(&BlockerRelease, NotificationEvent, FALSE);
    KeInitializeEvent(&ProbeDone, NotificationEvent, FALSE);
    BlockersStarted = 0;
    BlockersFinished = 0;

    KeQuerySystemTime(&Start);
    for (Index = 0; Index < BLOCKER_COUNT; Index++)
    {
        ExInitializeWorkItem(&Blockers[Index], BlockerRoutine, NULL);
        ExQueueWorkItem(&Blockers[Index], DelayedWorkQueue);
    }
    ExInitializeWorkItem(&Probe, ProbeRoutine, NULL);
    ExQueueWorkItem(&Probe, DelayedWorkQueue);

    Interval.QuadPart = -10LL * 1000 * 1000;
    Status = KeWaitForSingleObject(&ProbeDone, Executive, KernelMode, FALSE, &Interval);
    KeQuerySystemTime(&Now);
    ok(Status == STATUS_SUCCESS,
       "work queued behind %d blocked delayed items did not run within 1000 ms, %ld running\n",
       BLOCKER_COUNT, BlockersStarted);
    ok_eq_long(BlockersStarted, (LONG)BLOCKER_COUNT);
    trace("delayed queue: probe after %I64d ms, %ld of %d blockers running\n",
          (Now.QuadPart - Start.QuadPart) / 10000, BlockersStarted, BLOCKER_COUNT);

    KeSetEvent(&BlockerRelease, IO_NO_INCREMENT, FALSE);
    Interval.QuadPart = -10LL * 1000 * 100;
    for (Waited = 0; BlockersFinished < BLOCKER_COUNT && Waited < 120000; Waited += 100)
        KeDelayExecutionThread(KernelMode, FALSE, &Interval);
    ok_eq_long(BlockersFinished, (LONG)BLOCKER_COUNT);
    Interval.QuadPart = -10LL * 1000 * 1000 * 120;
    ok_eq_hex(KeWaitForSingleObject(&ProbeDone, Executive, KernelMode, FALSE, &Interval), STATUS_SUCCESS);
}

START_TEST(ExWorkItem)
{
    TestExQueueWorkItem();
    TestIoWorkItem();
    TestDelayedQueueBlocked();
}
