/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise pending hive repair at the shutdown boundary
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define TEST_SELF_HEAL
#include "fixture.h"

typedef struct
{
    LIST_ENTRY ListEntry;
    PCMHIVE Hive;
} CM_SELF_HEAL_ENTRY, *PCM_SELF_HEAL_ENTRY;

static LIST_ENTRY CmpSelfHealQueueListHead;
static CM_SELF_HEAL_ENTRY Repair;
static int Released;

static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY Head)
{
    PLIST_ENTRY First = Head->Flink;
    Head->Flink = First->Flink;
    Head->Flink->Blink = Head;
    return First;
}

static void AcquireRegistry(void)
{
    if (ShutdownInsideWorker)
    {
        ShutdownInsideWorker = 0;
        CmShutdownSystem();
    }
}

#undef CmpLockRegistry
#define CmpLockRegistry() AcquireRegistry()
#define HIVE_HAS_BEEN_REPLACED 0x100
#define KeAcquireGuardedMutex(Lock) ((void)0)
#define KeReleaseGuardedMutex(Lock) ((void)0)
#define IsListEmpty(Head) ((Head)->Flink == (Head))
#define ExFreePool(Entry) (++Released)
#include "cmselfheal.inc"

static void QueueRepair(void)
{
    ResetWorld();
    AddHive(0, 1, 0);
    Hives[0].Hive.HiveFlags |= HIVE_HAS_BEEN_REPLACED;
    InitializeListHead(&CmpSelfHealQueueListHead);
    Repair.Hive = &Hives[0];
    InsertTailList(&CmpSelfHealQueueListHead, &Repair.ListEntry);
    Released = 0;
}

int main(void)
{
    Scenario = "active repair writes and releases its entry";
    QueueRepair();
    CmpFlushSelfHealQueue();
    CHECK(FlushAttempts[0] == 1 && Released == 1);
    CHECK(!(Hives[0].Hive.HiveFlags & HIVE_HAS_BEEN_REPLACED));

    Scenario = "shutdown wins the lock after the repair is dequeued";
    QueueRepair();
    CmpLazyFlush();
    AdvanceTime(50000000LL);
    RunLazyDpc();
    ShutdownInsideWorker = 1;
    RunWorkerIfQueued();
    CHECK(HvShutdownComplete);
    CHECK(FlushAttempts[0] == 1 && Released == 1);
    CHECK(IsListEmpty(&CmpSelfHealQueueListHead));
    return 0;
}
