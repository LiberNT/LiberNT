/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise pending hive repair at the shutdown boundary
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "flusher.h"

static void QueueRepair(void)
{
    ResetWorld();
    AddHive(0, 1, FALSE);
    Hives[0].Hive.HiveFlags |= HIVE_HAS_BEEN_REPLACED;
    CmpQueueSelfHeal(&Hives[0], CM_CHECK_REGISTRY_GOOD);
    CHECK(!IsListEmpty(&CmpSelfHealQueueListHead));
}

int main(void)
{
    Scenario = "active repair writes and releases its entry";
    QueueRepair();
    CmpFlushSelfHealQueue();
    CHECK(FlushAttempts[0] == 1 && HostPoolAllocations == HostPoolFrees);
    CHECK(!(Hives[0].Hive.HiveFlags & HIVE_HAS_BEEN_REPLACED));

    Scenario = "shutdown wins the lock after the repair is dequeued";
    QueueRepair();
    CmpLazyFlush();
    AdvanceTime(SECONDS(5));
    RunDpcIfQueued(&CmpLazyFlushDpc);
    ShutdownBeforeLock = 2;
    HostRunWorkItems();
    CHECK(HvShutdownComplete);
    CHECK(FlushAttempts[0] == 1 && HostPoolAllocations == HostPoolFrees);
    CHECK(IsListEmpty(&CmpSelfHealQueueListHead));
    return HOST_CHECK_DONE();
}
