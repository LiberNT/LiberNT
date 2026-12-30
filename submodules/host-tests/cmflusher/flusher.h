/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive the registry flusher with scripted hive writes and timer events
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "ntos/config/cmflusher.c"
#include "ntos/config/cmselfheal.c"
#include <hostrt.h>

#define CHECK(Condition) HOST_CHECK_MSG(Condition, "%s: %s", Scenario, #Condition)
#define MAXHIVES 32
#define SECONDS(Count) ((LONGLONG)(Count) * 10000000)

LIST_ENTRY CmpHiveListHead, CmpSelfHealQueueListHead;
EX_PUSH_LOCK CmpHiveListHeadLock;
KGUARDED_MUTEX CmpSelfHealQueueLock;
BOOLEAN CmpNoWrite, HvShutdownComplete, CmpWasSetupBoot;

static const char *Scenario = "setup";
static CMHIVE Hives[MAXHIVES];
static BOOLEAN WriteFails[MAXHIVES];
static ULONG FlushAttempts[MAXHIVES], LazyAttempts[MAXHIVES];
static LONG RegistryReaders, RegistryWriters;
static ULONG ShutdownBeforeLock, SlowWrites;
static BOOLEAN HoldBeforeCommit, HoldPublished, ShutdownAtPublication, ShutdownBeforeTimerLock;
static PKSPIN_LOCK HeldLock, ShutdownWaiter;
static ULONG ShutdownCompleted;

static void DuringWrite(void);

VOID NTAPI CmpLockRegistry(VOID)
{
    if (ShutdownBeforeLock && --ShutdownBeforeLock == 0)
        CmShutdownSystem();
    CHECK(RegistryWriters == 0);
    RegistryReaders++;
}

VOID NTAPI CmpLockRegistryExclusive(VOID)
{
    CHECK(RegistryWriters == 0 && RegistryReaders == 0);
    RegistryWriters++;
}

VOID NTAPI CmpUnlockRegistry(VOID)
{
    CHECK(RegistryReaders + RegistryWriters == 1);
    RegistryReaders = RegistryWriters = 0;
}

VOID NTAPI CmpBeginStarveWriters(VOID) { }
VOID NTAPI CmpEndStarveWriters(VOID) { }
VOID NTAPI CmpRunDownDelayDerefKCBEngine(VOID) { }

VOID NTAPI CmpReferenceHive(PCMHIVE Hive) { Hive->ReferenceCount++; }

VOID NTAPI CmpDereferenceHive(PCMHIVE Hive)
{
    CHECK(Hive->ReferenceCount != 0);
    Hive->ReferenceCount--;
}

static NTSTATUS WriteHive(PCMHIVE Hive)
{
    if (WriteFails[Hive - Hives])
    {
        Hive->DiskFileBad = TRUE;
        return STATUS_REGISTRY_IO_FAILED;
    }
    Hive->DiskFileBad = FALSE;
    Hive->Hive.DirtyCount = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI CmpFlushHiveToDisk(PCMHIVE Hive, BOOLEAN Force)
{
    CHECK(Force);
    FlushAttempts[Hive - Hives]++;
    return WriteHive(Hive);
}

NTSTATUS NTAPI CmpLazyFlushHive(PCMHIVE Hive)
{
    CHECK(RegistryReaders == 1 && Hive->ReferenceCount == 1);
    if (SlowWrites)
        DuringWrite();
    LazyAttempts[Hive - Hives]++;
    return WriteHive(Hive);
}

LONG64 _InterlockedCompareExchange64(LONG64 volatile *Target, LONG64 Exchange, LONG64 Comparand)
{
    LONG64 Old = __sync_val_compare_and_swap(Target, Comparand, Exchange);

    if (HoldBeforeCommit)
    {
        HoldBeforeCommit = FALSE;
        HoldPublished = TRUE;
        CmSetLazyFlushState(FALSE);
    }
    return Old;
}

KIRQL KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK Lock)
{
    KIRQL OldIrql;

    if (ShutdownBeforeTimerLock)
    {
        ShutdownBeforeTimerLock = FALSE;
        CmpShutdownWorkers();
        ShutdownCompleted++;
    }
    OldIrql = KfRaiseIrql(DISPATCH_LEVEL);
    if (ShutdownWaiter == Lock)
        ShutdownWaiter = NULL;
    KefAcquireSpinLockAtDpcLevel(Lock);
    HeldLock = Lock;
    return OldIrql;
}

VOID KeReleaseSpinLock(PKSPIN_LOCK Lock, KIRQL OldIrql)
{
    CHECK(HeldLock == Lock);
    HeldLock = NULL;
    KefReleaseSpinLockFromDpcLevel(Lock);
    KeLowerIrql(OldIrql);
    if (ShutdownWaiter == Lock)
    {
        CmpShutdownWorkers();
        CHECK(ShutdownWaiter == NULL);
        ShutdownCompleted++;
    }
}

BOOLEAN KeSetTimer(PKTIMER Timer, LARGE_INTEGER DueTime, PKDPC Dpc)
{
    if (ShutdownAtPublication)
    {
        ShutdownAtPublication = FALSE;
        if (HeldLock != NULL)
        {
            ShutdownWaiter = HeldLock;
        }
        else
        {
            CmpShutdownWorkers();
            ShutdownCompleted++;
        }
    }
    CHECK(DueTime.QuadPart < 0);
    DueTime.QuadPart = (LONGLONG)HostGetInterruptTime() - DueTime.QuadPart;
    return KeSetTimerEx(Timer, DueTime, 0, Dpc);
}

static void ExpireDueTimer(PKTIMER Timer)
{
    if (HostTimerSet(Timer) && HostGetInterruptTime() >= Timer->DueTime.QuadPart)
        HostExpireTimer(Timer);
}

static void AdvanceTime(LONGLONG Delta)
{
    HostSetInterruptTime(HostGetInterruptTime() + (ULONG64)Delta);
    ExpireDueTimer(&CmpLazyFlushTimer);
    ExpireDueTimer(&CmpEnableLazyFlushTimer);
}

static BOOLEAN DpcQueued(PKDPC Dpc) { return Dpc->DpcData != NULL; }

static void RunDpcIfQueued(PKDPC Dpc)
{
    if (DpcQueued(Dpc))
        HostRunDpc(Dpc);
    CHECK(HostQueuedWorkItems() <= 1);
}

static void ResetWorld(void)
{
    InitializeListHead(&CmpHiveListHead);
    InitializeListHead(&CmpSelfHealQueueListHead);
    KeInitializeGuardedMutex(&CmpSelfHealQueueLock);
    RtlZeroMemory(Hives, sizeof(Hives));
    RtlZeroMemory(WriteFails, sizeof(WriteFails));
    RtlZeroMemory(FlushAttempts, sizeof(FlushAttempts));
    RtlZeroMemory(LazyAttempts, sizeof(LazyAttempts));
    CHECK(HostQueuedWorkItems() == 0);
    CHECK(RegistryReaders == 0 && RegistryWriters == 0 && HeldLock == NULL);
    CmpLazyFlushPending = 0;
    CmpLazyWorkItemActive = 0;
    HvShutdownComplete = FALSE;
    HoldPublished = FALSE;
    ShutdownCompleted = 0;
    HostSetInterruptTime(SECONDS(100));
    CmpCmdInit(FALSE);
    CmSetLazyFlushState(TRUE);
}

static void AddHive(ULONG Index, ULONG Dirty, BOOLEAN Bad)
{
    Hives[Index].Hive.DirtyCount = Dirty;
    Hives[Index].DiskFileBad = Bad;
    InsertTailList(&CmpHiveListHead, &Hives[Index].HiveList);
}

static BOOLEAN FlushArms(void)
{
    LONG Pending = CmpLazyFlushPending;
    BOOLEAN Armed;

    CmpLazyFlushPending = 0;
    CmpLazyFlush();
    Armed = KeCancelTimer(&CmpLazyFlushTimer);
    if (Armed)
        CmpLazyFlushPending = Pending;
    return Armed;
}

static void DuringWrite(void)
{
    CHECK(CmpLazyWorkItemActive);
    if (SlowWrites == 2)
        CmpLazyFlush();
    --SlowWrites;
    AdvanceTime(SECONDS(3));
    RunDpcIfQueued(&CmpLazyFlushDpc);
    CHECK(HostQueuedWorkItems() == 0);
}
