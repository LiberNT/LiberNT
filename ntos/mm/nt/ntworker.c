/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/nt/ntworker.c
 * PURPOSE:     Memory manager background worker integration
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <mm/nt/mint.h>

#define MI_ZERO_PAGE_BATCH 64
#define MI_POOL_TRIM_PASSES 10

static KEVENT MiBalanceEvent;
static KEVENT MiModifiedWriterEvent;
static KEVENT MiDereferenceSegmentEvent;
static KEVENT MiZeroPageEvent;
static volatile LONG MiZeroPageWaiting;
static ULONG MiReservePages;

static
ULONG
MiReserveFloor(
    _In_ PMI_PFN_DATABASE Db)
{
    UNREFERENCED_PARAMETER(Db);

    if (PsGetCurrentThread()->MemoryMaker)
        return 0;

    return (KeGetCurrentIrql() > APC_LEVEL) ? MiReservePages / 4 : MiReservePages;
}

static
ULONG
MiReservePageCount(VOID)
{
    ULONG64 Value = (ULONG64)MmNumberOfPhysicalPages * (PAGE_SIZE / 1024) * 16;
    ULONG64 Bit = 1ULL << 62;
    ULONG64 Root = 0;

    while (Bit > Value)
        Bit >>= 2;

    while (Bit != 0)
    {
        if (Value >= Root + Bit)
        {
            Value -= Root + Bit;
            Root = (Root >> 1) + Bit;
        }
        else
        {
            Root >>= 1;
        }
        Bit >>= 2;
    }

    if (Root < 128)
        Root = 128;
    else if (Root > 262144)
        Root = 262144;

    return (ULONG)(Root / (PAGE_SIZE / 1024));
}

static
VOID
NTAPI
MiBalanceSetManager(
    _In_ PVOID Context)
{
    LARGE_INTEGER Period;
    ULONG Idle = 0;

    UNREFERENCED_PARAMETER(Context);

    InterlockedOr((PLONG)&PsGetCurrentThread()->SameThreadPassiveFlags, PSP_SAME_THREAD_MEMORY_MAKER_BIT);
    Period.QuadPart = -10 * 1000 * 1000;
    KeSetPriorityThread(KeGetCurrentThread(), LOW_REALTIME_PRIORITY + 1);

    for (;;)
    {
        KeWaitForSingleObject(&MiBalanceEvent, WrFreePage, KernelMode, FALSE, &Period);

        if (MiBalanceMemory(&MiSystem, &MiProcessManager) != 0)
        {
            KeSetEvent(&MiModifiedWriterEvent, 0, FALSE);
            MiSignalMemoryAvailable();
            Idle = 0;
            ExTrimPoolHeaps();
        }
        else if (++Idle >= MI_POOL_TRIM_PASSES)
        {
            Idle = 0;
            ExTrimPoolHeaps();
        }

        MmAvailablePages = (PFN_COUNT)MiPfnAvailablePages(&MiSystem.Pfn);
        if (MmAvailablePages < MiProcessManager.AvailableHigh)
            KeSetEvent(&MiModifiedWriterEvent, 0, FALSE);
        if (MmAvailablePages < MiProcessManager.AvailableLow && MiSystem.UnusedSegmentCount != 0)
        {
            MI_ATOMIC_WRITE32(&MiSystem.UnusedSegmentPressureRequest, 1);
            if (MiDereferenceSegmentEvent.Header.Type == SynchronizationEvent)
                KeSetEvent(&MiDereferenceSegmentEvent, 0, FALSE);
        }
        MiUpdateMemoryNotification(MmAvailablePages);
        MmQuerySystemCommitCharge(NULL);
    }
}

static
VOID
NTAPI
MiModifiedPageWriter(
    _In_ PVOID Context)
{
    LARGE_INTEGER Period;

    UNREFERENCED_PARAMETER(Context);

    InterlockedOr((PLONG)&PsGetCurrentThread()->SameThreadPassiveFlags, PSP_SAME_THREAD_MEMORY_MAKER_BIT);
    Period.QuadPart = -3 * 10 * 1000 * 1000;
    KeSetPriorityThread(KeGetCurrentThread(), LOW_REALTIME_PRIORITY + 1);

    for (;;)
    {
        KeWaitForSingleObject(&MiModifiedWriterEvent, WrPageOut, KernelMode, FALSE, &Period);

        while (MiWriteBackPages(&MiSystem, &MiProcessManager, 256) != 0)
            MiSignalMemoryAvailable();
    }
}

static
VOID
NTAPI
MiDereferenceSegmentThread(
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);

    KeSetPriorityThread(KeGetCurrentThread(), LOW_REALTIME_PRIORITY + 2);

    for (;;)
    {
        KeWaitForSingleObject(&MiDereferenceSegmentEvent, Executive, KernelMode, FALSE, NULL);
        MiSegmentDrainDeleting(&MiSystem, MAXULONG);
        if (InterlockedExchange(&MiSystem.UnusedSegmentPressureRequest, 0) != 0)
        {
            MiSegmentTrimUnusedPressure(&MiSystem, 64);
        }
        MiSegmentTrimUnused(&MiSystem);
    }
}

static
VOID
MiUnusedSegmentsExceeded(
    _Inout_ PMI_SYSTEM System)
{
    UNREFERENCED_PARAMETER(System);

    KeSetEvent(&MiDereferenceSegmentEvent, 0, FALSE);
}

VOID
MiWakeBalanceSetManager(VOID)
{
    /* Pool commits can fail before phase 1 creates the balance set manager
     * and initializes its event; there is nobody to wake yet. */
    if (MiBalanceEvent.Header.Type != SynchronizationEvent)
        return;
    KeSetEvent(&MiBalanceEvent, 0, FALSE);
}

NTSTATUS
MiWorkerThreadsInitialize(VOID)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    NTSTATUS Status;
    HANDLE Handle;

    KeInitializeEvent(&MiBalanceEvent, SynchronizationEvent, FALSE);
    KeInitializeEvent(&MiModifiedWriterEvent, SynchronizationEvent, FALSE);
    MiMemoryEventInitialize();
    MiMemoryNotificationInitialize();
    MiReservePages = MiReservePageCount();
    MI_ATOMIC_WRITE_POINTER(&MiSystem.Pfn.ReserveFloor, (PVOID)MiReserveFloor);

    InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);

    Status = PsCreateSystemThread(&Handle, THREAD_ALL_ACCESS, &ObjectAttributes, NULL, NULL, MiBalanceSetManager,
                                  NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    ZwClose(Handle);

    Status = PsCreateSystemThread(&Handle, THREAD_ALL_ACCESS, &ObjectAttributes, NULL, NULL, MiModifiedPageWriter,
                                  NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    ZwClose(Handle);

    KeInitializeEvent(&MiDereferenceSegmentEvent, SynchronizationEvent, FALSE);
    Status = PsCreateSystemThread(&Handle, THREAD_ALL_ACCESS, &ObjectAttributes, NULL, NULL,
                                  MiDereferenceSegmentThread, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    ZwClose(Handle);
    MiSystem.UnusedSegmentsExceeded = MiUnusedSegmentsExceeded;
    KeSetEvent(&MiDereferenceSegmentEvent, 0, FALSE);

    /* NVS's memory balancer does not scan scheduler ready queues. Start
     * the shared scheduler balance-set manager too, so threads readied at
     * their base priority cannot starve behind continuously boosted peers. */
    Status = PsCreateSystemThread(&Handle, THREAD_ALL_ACCESS, &ObjectAttributes, NULL, NULL,
                                  KeBalanceSetManager, NULL);
    if (NT_SUCCESS(Status)) ZwClose(Handle);
    return Status;
}

static
VOID
MiZeroPageNotify(
    _Inout_ PMI_PFN_DATABASE Db)
{
    UNREFERENCED_PARAMETER(Db);

    if (InterlockedCompareExchange(&MiZeroPageWaiting, 0, 1) == 1)
        KeSetEvent(&MiZeroPageEvent, 0, FALSE);
}

VOID
NTAPI
MmZeroPageThread(VOID)
{
    LARGE_INTEGER Period;

    Period.QuadPart = -10 * 1000 * 1000;
    KeSetPriorityThread(KeGetCurrentThread(), 0);
    KeInitializeEvent(&MiZeroPageEvent, SynchronizationEvent, FALSE);
    MiSystem.Pfn.FreeNotify = MiZeroPageNotify;

    for (;;)
    {
        InterlockedExchange(&MiZeroPageWaiting, 1);
        if (MiPfnZeroFreePages(&MiSystem.Pfn, MI_ZERO_PAGE_BATCH) != 0)
            continue;

        KeWaitForSingleObject(&MiZeroPageEvent, WrFreePage, KernelMode, FALSE, &Period);
    }
}
