/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Every processor runs again after each debugger freeze, while the others flush their TLBs
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define KD_FREEZE_ROUNDS 100
#define KD_FREEZE_MAX_WORKERS 32

typedef struct _KD_FREEZE_WORKER
{
    PKTHREAD Thread;
    ULONG Processor;
    volatile LONG Iterations;
    volatile LONG Mapped;
} KD_FREEZE_WORKER, *PKD_FREEZE_WORKER;

static volatile LONG KdFreezeStop;

static KSTART_ROUTINE KdFreezeWorker;

static
VOID
NTAPI
KdFreezeWorker(
    _In_ PVOID Context)
{
    PKD_FREEZE_WORKER Worker = Context;
    PHYSICAL_ADDRESS Low, High, Skip;
    PMDL Mdl;

    KeSetSystemAffinityThreadEx(AFFINITY_MASK(Worker->Processor));

    Low.QuadPart = 0;
    High.QuadPart = -1;
    Skip.QuadPart = 0;
    Mdl = MmAllocatePagesForMdlEx(Low, High, Skip, PAGE_SIZE, MmCached, 0);
    if (Mdl != NULL && MmGetMdlByteCount(Mdl) != PAGE_SIZE)
    {
        MmFreePagesFromMdl(Mdl);
        ExFreePool(Mdl);
        Mdl = NULL;
    }

    while (!InterlockedCompareExchange(&KdFreezeStop, 0, 0))
    {
        if (Mdl != NULL)
        {
            PVOID Address = MmMapLockedPagesSpecifyCache(Mdl, KernelMode, MmCached, NULL, FALSE, NormalPagePriority);

            if (Address != NULL)
            {
                *(volatile LONG *)Address = Worker->Iterations;
                MmUnmapLockedPages(Address, Mdl);
                InterlockedIncrement(&Worker->Mapped);
            }
        }
        InterlockedIncrement(&Worker->Iterations);
        YieldProcessor();
    }

    if (Mdl != NULL)
    {
        MmFreePagesFromMdl(Mdl);
        ExFreePool(Mdl);
    }
    PsTerminateSystemThread(STATUS_SUCCESS);
}

START_TEST(KdFreezeThaw)
{
    KD_FREEZE_WORKER Workers[KD_FREEZE_MAX_WORKERS];
    LONG Before[KD_FREEZE_MAX_WORKERS];
    LARGE_INTEGER Interval, Timeout;
    KAFFINITY OldAffinity;
    ULONG Count, Index, Round, Started;
    HANDLE Handle;
    NTSTATUS Status;

    if (skip(KD_DEBUGGER_ENABLED, "The kernel debugger is not enabled\n"))
        return;

    Count = KeQueryActiveProcessorCount(NULL);
    if (skip(Count > 1, "Only one processor\n"))
        return;
    if (Count > KD_FREEZE_MAX_WORKERS + 1)
        Count = KD_FREEZE_MAX_WORKERS + 1;

    OldAffinity = KeSetSystemAffinityThreadEx(AFFINITY_MASK(0));
    RtlZeroMemory(Workers, sizeof(Workers));
    KdFreezeStop = 0;

    Started = 0;
    for (Index = 0; Index < Count - 1; Index++)
    {
        Workers[Index].Processor = Index + 1;
        Status = PsCreateSystemThread(&Handle, THREAD_ALL_ACCESS, NULL, NULL, NULL, KdFreezeWorker, &Workers[Index]);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            break;
        Status = ObReferenceObjectByHandle(Handle, SYNCHRONIZE, *PsThreadType, KernelMode, (PVOID *)&Workers[Index].Thread, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ZwClose(Handle);
        Started++;
    }

    Interval.QuadPart = -10 * 1000;
    for (Round = 0; Round < 500; Round++)
    {
        for (Index = 0; Index < Started; Index++)
        {
            if (Workers[Index].Iterations == 0)
                break;
        }
        if (Index == Started)
            break;
        KeDelayExecutionThread(KernelMode, FALSE, &Interval);
    }
    ok(Index == Started, "Worker %lu never ran\n", Index);

    for (Round = 0; Round < KD_FREEZE_ROUNDS; Round++)
        KdRefreshDebuggerNotPresent();

    for (Index = 0; Index < Started; Index++)
        Before[Index] = Workers[Index].Iterations;
    Interval.QuadPart = -10 * 1000;
    for (Round = 0; Round < 500; Round++)
    {
        for (Index = 0; Index < Started; Index++)
        {
            if (Workers[Index].Iterations == Before[Index])
                break;
        }
        if (Index == Started)
            break;
        KeDelayExecutionThread(KernelMode, FALSE, &Interval);
    }
    for (Index = 0; Index < Started; Index++)
    {
        ok(Workers[Index].Iterations > Before[Index], "Processor %lu did not run again after %u freezes\n",
           Workers[Index].Processor, KD_FREEZE_ROUNDS);
        ok(Workers[Index].Mapped > 0, "Processor %lu never mapped and unmapped its page\n", Workers[Index].Processor);
    }

    InterlockedExchange(&KdFreezeStop, 1);
    Timeout.QuadPart = -10 * 1000 * 1000 * 5LL;
    for (Index = 0; Index < Started; Index++)
    {
        if (Workers[Index].Thread == NULL)
            continue;
        Status = KeWaitForSingleObject(Workers[Index].Thread, Executive, KernelMode, FALSE, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ObDereferenceObject(Workers[Index].Thread);
    }

    KeRevertToUserAffinityThreadEx(OldAffinity);
}

/* EOF */
