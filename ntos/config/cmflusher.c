/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Getting what the registry changed onto the disk, in its own time
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

#include "cmpriv.h"

/* GLOBALS ********************************************************************/

LONG CmpLazyFlushPending = 0;
ULONG CmpLazyFlushCount = 1;
ULONG CmpLazyFlushHiveCount = CMP_LAZY_FLUSH_HIVES;
ULONG CmpLazyFlushIntervalInSeconds = CMP_LAZY_FLUSH_SECONDS;

KTIMER CmpLazyFlushTimer;
KDPC CmpLazyFlushDpc;
WORK_QUEUE_ITEM CmpLazyWorkItem;

KTIMER CmpEnableLazyFlushTimer;
KDPC CmpEnableLazyFlushDpc;

/* PRIVATE DATA ***************************************************************/

static KSPIN_LOCK CmpLazyFlushTimerLock;
#define CMP_LAZY_FLUSH_HELD         ((LONG64)(1ULL << 63))
#define CMP_LAZY_FLUSH_TIME_MASK    ((LONG64)((1ULL << 63) - 1))
#define CMP_LAZY_FLUSH_HELD_FOREVER (CMP_LAZY_FLUSH_HELD | CMP_LAZY_FLUSH_TIME_MASK)

static volatile LONG64 CmpLazyFlushHoldState = CMP_LAZY_FLUSH_HELD_FOREVER;

static ULONG CmpLastFailedPosition;
static BOOLEAN CmpFlusherStarted = FALSE;
static LONG CmpLazyWorkItemActive = 0;
static ULONG CmpNextHealthyHive;
static BOOLEAN CmpReserveRetry;

/* PRIVATE FUNCTIONS **********************************************************/

static LONG64
CmpReadLazyFlushHoldState(
    VOID)
{
    return InterlockedCompareExchange64(&CmpLazyFlushHoldState, 0, 0);
}

static VOID
CmpWriteLazyFlushHoldState(
    _In_ LONG64 NewState)
{
    InterlockedExchange64(&CmpLazyFlushHoldState, NewState);
}

static BOOLEAN
CmpLazyFlushIsHeld(
    VOID)
{
    return (CmpReadLazyFlushHoldState() & CMP_LAZY_FLUSH_HELD) != 0;
}

/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * Writes out one hive that has something waiting, and says whether it found
 * anything to do, so the lazy flusher can spread the work over several turns.
 */
BOOLEAN
NTAPI
CmpDoFlushNextHive(
    _In_ BOOLEAN ForceFlush,
    _Out_opt_ PBOOLEAN Error,
    _Out_opt_ PULONG DirtyCount,
    _Inout_updates_(CMP_LAZY_FLUSH_HIVES) PULONG_PTR Tried,
    _In_ ULONG TriedCount)
{
    PLIST_ENTRY Entry;
    PCMHIVE Hive = NULL;
    PCMHIVE Candidate;
    ULONG HealthyPosition = 0;
    PCMHIVE FailedHive = NULL;
    ULONG Position = 0;
    ULONG Selected = 0;
    ULONG Index;
    NTSTATUS Status;

    if (Error != NULL) *Error = FALSE;
    if (DirtyCount != NULL) *DirtyCount = 0;

    CmpLockRegistry();
    if (!ForceFlush && HvShutdownComplete)
    {
        CmpUnlockRegistry();
        return FALSE;
    }

    ExAcquirePushLockShared(&CmpHiveListHeadLock);

    for (Entry = CmpHiveListHead.Flink;
         Entry != &CmpHiveListHead;
         Entry = Entry->Flink)
    {
        Position++;
        Candidate = CONTAINING_RECORD(Entry, CMHIVE, HiveList);

        if (Candidate->Hive.HiveFlags & HIVE_VOLATILE) continue;
        if (Candidate->Hive.HiveFlags & HIVE_NOLAZYFLUSH) continue;
        if (!ForceFlush && Candidate->Hive.DirtyCount == 0) continue;
        for (Index = 0; Index < TriedCount; Index++)
        {
            if (Tried[Index] == (ULONG_PTR)Candidate) break;
        }
        if (Index < TriedCount) continue;

        if (!ForceFlush && Candidate->DiskFileBad)
        {
            if (FailedHive == NULL || (Selected <= CmpLastFailedPosition && Position > CmpLastFailedPosition))
            {
                FailedHive = Candidate;
                Selected = Position;
            }
            continue;
        }

        if (Hive == NULL || (HealthyPosition <= CmpNextHealthyHive && Position > CmpNextHealthyHive))
        {
            Hive = Candidate;
            HealthyPosition = Position;
        }
        if (ForceFlush || (!CmpReserveRetry && HealthyPosition > CmpNextHealthyHive)) break;
    }

    if (Hive == NULL || (CmpReserveRetry && FailedHive != NULL))
        Hive = FailedHive;
    else if (!ForceFlush)
        CmpNextHealthyHive = HealthyPosition;
    if (Hive != NULL)
    {
        if (Hive == FailedHive) CmpLastFailedPosition = Selected;
        Tried[TriedCount] = (ULONG_PTR)Hive;
        CmpReferenceHive(Hive);
    }

    ExReleasePushLockShared(&CmpHiveListHeadLock);

    if (Hive == NULL)
    {
        CmpUnlockRegistry();
        return FALSE;
    }

    if (DirtyCount != NULL) *DirtyCount = Hive->Hive.DirtyCount;

    Status = ForceFlush ? CmpFlushHiveToDisk(Hive, TRUE) : CmpLazyFlushHive(Hive);
    if (!NT_SUCCESS(Status) && Error != NULL) *Error = TRUE;

    CmpDereferenceHive(Hive);
    CmpUnlockRegistry();
    return TRUE;
}

BOOLEAN
NTAPI
CmpDoFlushAll(
    _In_ BOOLEAN ForceFlush)
{
    BOOLEAN Result = TRUE;
    PLIST_ENTRY Entry;
    PCMHIVE Hive;
    NTSTATUS Status;

    if (CmpNoWrite) return TRUE;

    CmpBeginStarveWriters();

    ExAcquirePushLockShared(&CmpHiveListHeadLock);

    for (Entry = CmpHiveListHead.Flink;
         Entry != &CmpHiveListHead;
         Entry = Entry->Flink)
    {
        Hive = CONTAINING_RECORD(Entry, CMHIVE, HiveList);

        if (Hive->Hive.HiveFlags & HIVE_VOLATILE) continue;
        if (!ForceFlush && Hive->Hive.DirtyCount == 0) continue;

        Status = CmpFlushHiveToDisk(Hive, ForceFlush);
        if (!NT_SUCCESS(Status)) Result = FALSE;
    }

    ExReleasePushLockShared(&CmpHiveListHeadLock);

    CmpEndStarveWriters();
    return Result;
}

VOID
NTAPI
CmpLazyFlushWorker(
    _In_ PVOID Parameter)
{
    ULONG Flushed = 0;
    ULONG_PTR Tried[CMP_LAZY_FLUSH_HIVES] = {0};

    UNREFERENCED_PARAMETER(Parameter);

    InterlockedExchange(&CmpLazyFlushPending, 0);

    CmpLockRegistry();
    if (HvShutdownComplete)
    {
        CmpUnlockRegistry();
        InterlockedExchange(&CmpLazyWorkItemActive, 0);
        return;
    }
    CmpUnlockRegistry();

    CmpFlushSelfHealQueue();

    while (Flushed < CmpLazyFlushHiveCount && Flushed < CMP_LAZY_FLUSH_HIVES)
    {
        CmpReserveRetry = Flushed + 1 == CmpLazyFlushHiveCount;
        if (!CmpDoFlushNextHive(FALSE, NULL, NULL, Tried, Flushed)) break;
        Flushed++;
    }

    InterlockedExchange(&CmpLazyWorkItemActive, 0);

    if (Flushed != 0) CmpLazyFlush();
}

VOID
NTAPI
CmpLazyFlushDpcRoutine(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(DeferredContext);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    KeAcquireSpinLock(&CmpLazyFlushTimerLock, &OldIrql);
    if (!CmpFlusherStarted)
    {
        KeReleaseSpinLock(&CmpLazyFlushTimerLock, OldIrql);
        return;
    }

    if (InterlockedCompareExchange(&CmpLazyWorkItemActive, 1, 0) != 0)
    {
        InterlockedExchange(&CmpLazyFlushPending, 0);
        KeReleaseSpinLock(&CmpLazyFlushTimerLock, OldIrql);
        CmpLazyFlush();
        return;
    }

    ExQueueWorkItem(&CmpLazyWorkItem, DelayedWorkQueue);
    KeReleaseSpinLock(&CmpLazyFlushTimerLock, OldIrql);
}

VOID
NTAPI
CmpEnableLazyFlushDpcRoutine(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    LONG64 OldState;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(DeferredContext);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    for (;;)
    {
        OldState = CmpReadLazyFlushHoldState();
        if (!(OldState & CMP_LAZY_FLUSH_HELD)) return;
        if (KeQueryInterruptTime() < (ULONGLONG)(OldState & CMP_LAZY_FLUSH_TIME_MASK)) return;
        if (InterlockedCompareExchange64(&CmpLazyFlushHoldState,
                                         OldState & ~CMP_LAZY_FLUSH_HELD,
                                         OldState) == OldState) return;
    }
}

/*
 * Asked for by whoever dirtied a hive. Nothing is written here: a timer is
 * set so that a burst of changes costs one write rather than many.
 */
VOID
NTAPI
CmpLazyFlush(VOID)
{
    LARGE_INTEGER Due;
    KIRQL OldIrql;

    if (CmpNoWrite || CmpLazyFlushIsHeld()) return;

    KeAcquireSpinLock(&CmpLazyFlushTimerLock, &OldIrql);
    if (CmpFlusherStarted && InterlockedCompareExchange(&CmpLazyFlushPending, 1, 0) == 0)
    {
        Due.QuadPart = Int32x32To64(CmpLazyFlushIntervalInSeconds, -10000000);
        KeSetTimer(&CmpLazyFlushTimer, Due, &CmpLazyFlushDpc);
    }
    KeReleaseSpinLock(&CmpLazyFlushTimerLock, OldIrql);
}

/*
 * Setup turns lazy flushing off while it writes a great deal, and back on a
 * moment later, so the writes land in one go.
 */
VOID
NTAPI
CmSetLazyFlushState(
    _In_ BOOLEAN Enable)
{
    LARGE_INTEGER Due;
    KIRQL OldIrql;
    ULONGLONG Now;
    ULONGLONG Deadline;
    LONG64 OldState;

    if (Enable)
    {
        for (;;)
        {
            OldState = CmpReadLazyFlushHoldState();
            if (!(OldState & CMP_LAZY_FLUSH_HELD)) return;
            if (InterlockedCompareExchange64(&CmpLazyFlushHoldState,
                                             OldState & ~CMP_LAZY_FLUSH_HELD,
                                             OldState) == OldState) return;
        }
    }

    Now = KeQueryInterruptTime();
    Deadline = Now + Int32x32To64(CmpLazyFlushIntervalInSeconds * 2, 10000000);
    if (Deadline < Now || Deadline > (ULONGLONG)CMP_LAZY_FLUSH_TIME_MASK)
    {
        Deadline = (ULONGLONG)CMP_LAZY_FLUSH_TIME_MASK;
    }
    KeAcquireSpinLock(&CmpLazyFlushTimerLock, &OldIrql);
    if (CmpFlusherStarted)
    {
        CmpWriteLazyFlushHoldState((LONG64)Deadline | CMP_LAZY_FLUSH_HELD);
        Due.QuadPart = Int32x32To64(CmpLazyFlushIntervalInSeconds * 2, -10000000);
        KeSetTimer(&CmpEnableLazyFlushTimer, Due, &CmpEnableLazyFlushDpc);
    }
    KeReleaseSpinLock(&CmpLazyFlushTimerLock, OldIrql);
}

CODE_SEG("INIT")
VOID
NTAPI
CmpCmdInit(
    _In_ BOOLEAN SetupBoot)
{
    KeInitializeSpinLock(&CmpLazyFlushTimerLock);
    KeInitializeTimer(&CmpLazyFlushTimer);
    KeInitializeDpc(&CmpLazyFlushDpc, CmpLazyFlushDpcRoutine, NULL);
    ExInitializeWorkItem(&CmpLazyWorkItem, CmpLazyFlushWorker, NULL);

    KeInitializeTimer(&CmpEnableLazyFlushTimer);
    KeInitializeDpc(&CmpEnableLazyFlushDpc,
                    CmpEnableLazyFlushDpcRoutine,
                    NULL);

    CmpFlusherStarted = TRUE;
    CmpWriteLazyFlushHoldState(CMP_LAZY_FLUSH_HELD_FOREVER);

    if (SetupBoot) CmpWasSetupBoot = TRUE;
}

VOID
NTAPI
CmpShutdownWorkers(VOID)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&CmpLazyFlushTimerLock, &OldIrql);
    if (CmpFlusherStarted)
    {
        CmpFlusherStarted = FALSE;
        CmpWriteLazyFlushHoldState(CMP_LAZY_FLUSH_HELD_FOREVER);
        KeCancelTimer(&CmpLazyFlushTimer);
        KeCancelTimer(&CmpEnableLazyFlushTimer);
        InterlockedExchange(&CmpLazyFlushPending, 0);
    }
    KeReleaseSpinLock(&CmpLazyFlushTimerLock, OldIrql);
}

/*
 * The registry's last act. Everything still waiting is written, the hives are
 * closed for business and the caches are run down.
 */
VOID
NTAPI
CmShutdownSystem(VOID)
{
    CmpShutdownWorkers();

    CmpLockRegistryExclusive();

    CmpDoFlushAll(TRUE);
    HvShutdownComplete = TRUE;

    CmpUnlockRegistry();

    CmpRunDownDelayDerefKCBEngine();
}
