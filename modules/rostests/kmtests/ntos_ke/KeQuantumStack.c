/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel stack used on the running thread when its quantum ends
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define STACK_PATTERN   ((ULONG_PTR)0xC5A7C5A7)
#define FILL_DISTANCE   1024
#define QUANTUM_ENDS    8
#define BOOST           4

typedef struct _QUANTUM_STACK_CONTEXT
{
    ULONG Ends;
    ULONG Depth;
    ULONG Available;
} QUANTUM_STACK_CONTEXT, *PQUANTUM_STACK_CONTEXT;

static
DECLSPEC_NOINLINE
VOID
FillStack(
    _In_ ULONG_PTR Low)
{
    volatile ULONG_PTR *Word = (volatile ULONG_PTR *)Low;
    volatile ULONG_PTR *End = (volatile ULONG_PTR *)((ULONG_PTR)&Word - FILL_DISTANCE);

    while (Word < End)
        *Word++ = STACK_PATTERN;
}

static
DECLSPEC_NOINLINE
ULONG_PTR
LowestUsed(
    _In_ ULONG_PTR Low)
{
    volatile ULONG_PTR *Word = (volatile ULONG_PTR *)Low;

    while (*Word == STACK_PATTERN)
        Word++;
    return (ULONG_PTR)Word;
}

static
VOID
NTAPI
BoostDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    KeSetEvent((PKEVENT)DeferredContext, BOOST, FALSE);
}

static
VOID
NTAPI
QuantumStackThread(
    _In_ PVOID Parameter)
{
    PQUANTUM_STACK_CONTEXT Context = Parameter;
    PKTHREAD Thread = KeGetCurrentThread();
    KEVENT Event;
    KTIMER Timer;
    KDPC Dpc;
    KPRIORITY Boosted;
    ULONG_PTR Low, High;
    ULONGLONG Deadline;
    LARGE_INTEGER DueTime;
    ULONG Round, Depth;
    KIRQL OldIrql;

    IoGetStackLimits(&Low, &High);
    Context->Available = (ULONG)((ULONG_PTR)&Low - Low);
    KeInitializeEvent(&Event, SynchronizationEvent, FALSE);
    KeInitializeTimer(&Timer);
    KeInitializeDpc(&Dpc, BoostDpc, &Event);
    DueTime.QuadPart = -10LL * 1000;

    for (Round = 0; Round < QUANTUM_ENDS; Round++)
    {
        KeSetTimer(&Timer, DueTime, &Dpc);
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);

        KeRaiseIrql(HIGH_LEVEL, &OldIrql);
        Boosted = KeQueryPriorityThread(Thread);
        FillStack(Low);
        KeLowerIrql(OldIrql);

        Deadline = KeQueryInterruptTime() + 5ULL * 10 * 1000 * 1000;
        while (KeQueryPriorityThread(Thread) == Boosted && KeQueryInterruptTime() < Deadline)
            KeStallExecutionProcessor(10);
        if (KeQueryPriorityThread(Thread) < Boosted)
            Context->Ends++;

        Depth = (ULONG)((ULONG_PTR)&Low - LowestUsed(Low));
        Context->Depth = min(Context->Depth, Depth);
    }
    KeFlushQueuedDpcs();
}

START_TEST(KeQuantumStack)
{
    QUANTUM_STACK_CONTEXT Context;
    PKTHREAD Thread;

    RtlZeroMemory(&Context, sizeof(Context));
    Context.Depth = MAXULONG;
    Thread = KmtStartThread(QuantumStackThread, &Context);
    KmtFinishThread(Thread, NULL);

    trace("A quantum end used %lu of %lu bytes\n", Context.Depth, Context.Available);
    ok_eq_ulong(Context.Ends, (ULONG)QUANTUM_ENDS);
    ok(Context.Depth <= Context.Available / 8, "A quantum end used %lu of %lu bytes\n", Context.Depth, Context.Available);
}
