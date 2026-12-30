/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Readying a thread while a processor runs a DPC
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define READY_DPC_MS    300
#define READY_PASSES    3
#define DPC_CPU         1

typedef struct _READY_CONTEXT
{
    KDPC Dpc;
    KEVENT Ready;
    KEVENT Wake;
    ULONG WaitCpu;
    LONGLONG Frequency;
    volatile LONG DpcStarted;
    volatile LONG Woken;
    LONG DpcSawWake;
    ULONG WakeCpu;
} READY_CONTEXT, *PREADY_CONTEXT;

static VOID NTAPI
BusyDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PREADY_CONTEXT Context = DeferredContext;
    LONGLONG Deadline;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    Deadline = KeQueryPerformanceCounter(NULL).QuadPart + Context->Frequency * READY_DPC_MS / 1000;
    InterlockedExchange(&Context->DpcStarted, 1);
    while (!ReadAcquire(&Context->Woken) && KeQueryPerformanceCounter(NULL).QuadPart < Deadline)
        YieldProcessor();
    Context->DpcSawWake = ReadAcquire(&Context->Woken);
}

static VOID NTAPI
WaiterThread(
    _In_ PVOID Parameter)
{
    PREADY_CONTEXT Context = Parameter;

    KeSetSystemAffinityThread(AFFINITY_MASK(Context->WaitCpu));
    KeSetEvent(&Context->Ready, IO_NO_INCREMENT, FALSE);
    KeWaitForSingleObject(&Context->Wake, Executive, KernelMode, FALSE, NULL);
    Context->WakeCpu = KeGetCurrentProcessorNumberEx(NULL);
    InterlockedExchange(&Context->Woken, 1);
    KeRevertToUserAffinityThread();
}

static
VOID
TestReadyDuringDpc(
    _In_ ULONG WaitCpu)
{
    READY_CONTEXT Context;
    LARGE_INTEGER Frequency;
    PKTHREAD Thread;
    LONGLONG Deadline;
    BOOLEAN Started;
    ULONG Pass;

    for (Pass = 0; Pass < READY_PASSES; Pass++)
    {
        RtlZeroMemory(&Context, sizeof(Context));
        KeQueryPerformanceCounter(&Frequency);
        Context.Frequency = Frequency.QuadPart;
        Context.WaitCpu = WaitCpu;
        KeInitializeEvent(&Context.Ready, NotificationEvent, FALSE);
        KeInitializeEvent(&Context.Wake, NotificationEvent, FALSE);
        KeInitializeDpc(&Context.Dpc, BusyDpc, &Context);
        KeSetTargetProcessorDpc(&Context.Dpc, (CCHAR)DPC_CPU);
        KeSetImportanceDpc(&Context.Dpc, HighImportance);

        Thread = KmtStartThread(WaiterThread, &Context);
        if (!Thread)
            break;
        KeWaitForSingleObject(&Context.Ready, Executive, KernelMode, FALSE, NULL);

        ok_bool_true(KeInsertQueueDpc(&Context.Dpc, NULL, NULL), "busy DPC queued");
        Deadline = KeQueryPerformanceCounter(NULL).QuadPart + Context.Frequency * 2;
        while (!(Started = (InterlockedCompareExchange(&Context.DpcStarted, 0, 0) != 0)) &&
               KeQueryPerformanceCounter(NULL).QuadPart < Deadline)
        {
            YieldProcessor();
        }
        KeSetEvent(&Context.Wake, IO_NO_INCREMENT, FALSE);
        KmtFinishThread(Thread, NULL);
        KeFlushQueuedDpcs();

        ok_bool_true(Started, "busy DPC started");
        ok_eq_ulong(Context.WakeCpu, WaitCpu);
        if (WaitCpu == DPC_CPU)
            ok(Context.DpcSawWake == 0, "Thread ran on processor %lu while it was running a DPC\n", WaitCpu);
        else
            ok(Context.DpcSawWake != 0, "Thread waited for the DPC on processor %lu instead of running on idle processor %lu\n", DPC_CPU, WaitCpu);
    }
}

START_TEST(KeDpcReadyThread)
{
    if (skip(KeNumberProcessors >= 2, "Two processors required\n"))
        return;

    KeSetSystemAffinityThread(1);
    TestReadyDuringDpc(DPC_CPU);
    if (!skip(KeNumberProcessors >= 3, "Three processors required\n"))
        TestReadyDuringDpc(DPC_CPU + 1);
    KeRevertToUserAffinityThread();
}
