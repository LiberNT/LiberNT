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

#define CMP_LAZY_FLUSH_HELD         ((LONG64)(1ULL << 63))
#define CMP_LAZY_FLUSH_TIME_MASK    ((LONG64)((1ULL << 63) - 1))
#define CMP_LAZY_FLUSH_HELD_FOREVER (CMP_LAZY_FLUSH_HELD | CMP_LAZY_FLUSH_TIME_MASK)

static volatile LONG64 CmpLazyFlushHoldState = CMP_LAZY_FLUSH_HELD_FOREVER;

static PLIST_ENTRY CmpLazyFlushScanHint;
static PLIST_ENTRY CmpLazyFlushRetryHint;
static ULONG CmpLazyFlushRetryQuota;

static KSPIN_LOCK CmpLazyFlushTimerLock;
static BOOLEAN CmpFlusherStarted = FALSE;
static LONG CmpLazyWorkItemActive = 0;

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
    LONG64 OldState;
    LONG64 Seen;

    OldState = InterlockedCompareExchange64(&CmpLazyFlushHoldState, 0, 0);
    for (;;)
    {
        Seen = InterlockedCompareExchange64(&CmpLazyFlushHoldState, NewState, OldState);
        if (Seen == OldState) break;
        OldState = Seen;
    }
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
    _Inout_updates_to_(TriedCapacity, *TriedCount) PCMHIVE *TriedHives,
    _Inout_ PULONG TriedCount,
    _In_ ULONG TriedCapacity)
{
    PLIST_ENTRY Entry;
    PLIST_ENTRY End;
    PLIST_ENTRY Hint;
    PCMHIVE Hive = NULL;
    PCMHIVE Candidate;
    PCMHIVE FailedHive = NULL;
    BOOLEAN RetrySelected = FALSE;
    NTSTATUS Status;
    ULONG Index;
    ULONG Segment;

    if (Error != NULL) *Error = FALSE;
    if (DirtyCount != NULL) *DirtyCount = 0;

    CmpLockRegistry();

    /* A worker past its stop check can wait here behind the last flush */
    if (!ForceFlush && HvShutdownComplete)
    {
        CmpUnlockRegistry();
        return FALSE;
    }

    ExAcquirePushLockShared(&CmpHiveListHeadLock);

    Hint = CmpLazyFlushScanHint;
    if (Hint != NULL)
    {
        for (Entry = CmpHiveListHead.Flink;
             Entry != &CmpHiveListHead;
             Entry = Entry->Flink)
        {
            if (Entry == Hint) break;
        }
        if (Entry == &CmpHiveListHead) Hint = NULL;
    }

    if (!ForceFlush && CmpLazyFlushRetryQuota != 0)
    {
        /*
         * Give the retry class a bounded share of the pass before healthy
         * hives compete for the rest of the budget. The scan starts after a
         * dedicated rotating hint and wraps over the whole list, so a failed
         * hive is reached within one traversal no matter where it sits.
         */
        PLIST_ENTRY RetryHint = CmpLazyFlushRetryHint;
        PLIST_ENTRY RetryEntry;
        PLIST_ENTRY RetryEnd;

        if (RetryHint != NULL)
        {
            for (RetryEntry = CmpHiveListHead.Flink;
                 RetryEntry != &CmpHiveListHead;
                 RetryEntry = RetryEntry->Flink)
            {
                if (RetryEntry == RetryHint) break;
            }
            if (RetryEntry == &CmpHiveListHead) RetryHint = NULL;
        }

        for (Segment = 0; Segment < 2 && Hive == NULL; Segment++)
        {
            if (Segment == 0)
            {
                RetryEntry = (RetryHint != NULL) ? RetryHint->Flink : CmpHiveListHead.Flink;
                RetryEnd = &CmpHiveListHead;
            }
            else
            {
                if (RetryHint == NULL) break;
                RetryEntry = CmpHiveListHead.Flink;
                RetryEnd = RetryHint->Flink;
            }

            for (; RetryEntry != RetryEnd; RetryEntry = RetryEntry->Flink)
            {
                Candidate = CONTAINING_RECORD(RetryEntry, CMHIVE, HiveList);

                if (Candidate->Hive.HiveFlags & HIVE_VOLATILE) continue;
                if (Candidate->Hive.HiveFlags & HIVE_NOLAZYFLUSH) continue;
                if (Candidate->Hive.DirtyCount == 0) continue;
                if (!Candidate->DiskFileBad) continue;

                for (Index = 0; Index < *TriedCount; Index++)
                {
                    if (TriedHives[Index] == Candidate) break;
                }
                if (Index != *TriedCount) continue;

                CmpLazyFlushRetryQuota--;
                RetrySelected = TRUE;
                InterlockedExchangePointer((PVOID *)&CmpLazyFlushRetryHint, &Candidate->HiveList);
                Hive = Candidate;
                break;
            }
        }
    }

    for (Segment = 0; Segment < 2 && Hive == NULL; Segment++)
    {
        if (Segment == 0)
        {
            Entry = (Hint != NULL) ? Hint->Flink : CmpHiveListHead.Flink;
            End = &CmpHiveListHead;
        }
        else
        {
            if (Hint == NULL) break;
            Entry = CmpHiveListHead.Flink;
            End = Hint->Flink;
        }

        for (; Entry != End; Entry = Entry->Flink)
        {
            Candidate = CONTAINING_RECORD(Entry, CMHIVE, HiveList);

            if (Candidate->Hive.HiveFlags & HIVE_VOLATILE) continue;
            if (Candidate->Hive.HiveFlags & HIVE_NOLAZYFLUSH) continue;
            if (!ForceFlush && Candidate->Hive.DirtyCount == 0) continue;

            for (Index = 0; Index < *TriedCount; Index++)
            {
                if (TriedHives[Index] == Candidate) break;
            }
            if (Index != *TriedCount) continue;

            if (!ForceFlush && Candidate->DiskFileBad)
            {
                if (FailedHive == NULL) FailedHive = Candidate;
                continue;
            }

            Hive = Candidate;
            break;
        }
    }

    if (Hive == NULL) Hive = FailedHive;
    if (Hive != NULL)
    {
        CmpReferenceHive(Hive);
        if (!RetrySelected)
            InterlockedExchangePointer((PVOID *)&CmpLazyFlushScanHint, &Hive->HiveList);
        if (*TriedCount < TriedCapacity)
        {
            TriedHives[*TriedCount] = Hive;
            (*TriedCount)++;
        }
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
    BOOLEAN Error;
    BOOLEAN Stopped;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(Parameter);

    KeAcquireSpinLock(&CmpLazyFlushTimerLock, &OldIrql);
    InterlockedExchange(&CmpLazyFlushPending, 0);
    Stopped = !CmpFlusherStarted;
    KeReleaseSpinLock(&CmpLazyFlushTimerLock, OldIrql);

    if (Stopped)
    {
        InterlockedExchange(&CmpLazyWorkItemActive, 0);
        return;
    }

    CmpFlushSelfHealQueue();

    CmpLazyFlushRetryQuota = 1;

    {
        PCMHIVE TriedHives[CMP_LAZY_FLUSH_HIVES];
        ULONG TriedCount = 0;

        while (Flushed < CmpLazyFlushHiveCount)
        {
            if (!CmpDoFlushNextHive(FALSE, &Error, NULL, TriedHives, &TriedCount, CMP_LAZY_FLUSH_HIVES)) break;
            Flushed++;
        }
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
    ULONGLONG Now;
    ULONGLONG Deadline;
    LONG64 OldState;
    KIRQL OldIrql;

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
