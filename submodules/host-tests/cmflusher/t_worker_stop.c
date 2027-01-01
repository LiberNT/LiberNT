/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check queued workers after the final registry flush
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "flusher.h"

int main(void)
{
    Scenario = "a worker queued before shutdown writes nothing after the last flush";
    ResetWorld();
    AddHive(0, 1, FALSE);
    CmpQueueSelfHeal(&Hives[0], CM_CHECK_REGISTRY_GOOD);
    CmpLazyFlush();
    AdvanceTime(SECONDS(5));
    RunDpcIfQueued(&CmpLazyFlushDpc);
    CHECK(HostQueuedWorkItems() == 1);
    CmpShutdownWorkers();
    WriteFails[0] = TRUE;
    CHECK(!CmpDoFlushAll(TRUE));
    HvShutdownComplete = TRUE;
    WriteFails[0] = FALSE;
    HostRunWorkItems();
    CHECK(LazyAttempts[0] == 0 && !IsListEmpty(&CmpSelfHealQueueListHead));
    CHECK(FlushAttempts[0] == 1 && Hives[0].Hive.DirtyCount == 1);
    CHECK(!CmpLazyFlushPending && !CmpLazyWorkItemActive && HostQueuedWorkItems() == 0);

    Scenario = "a worker begun before shutdown writes nothing after the last flush";
    ResetWorld();
    AddHive(0, 1, FALSE);
    CmpLazyFlush();
    AdvanceTime(SECONDS(5));
    RunDpcIfQueued(&CmpLazyFlushDpc);
    WriteFails[0] = TRUE;
    ShutdownBeforeLock = 2;
    HostRunWorkItems();
    CHECK(HvShutdownComplete && LazyAttempts[0] == 0);
    CHECK(FlushAttempts[0] == 1 && Hives[0].Hive.DirtyCount == 1);
    CHECK(!CmpLazyFlushPending && !CmpLazyWorkItemActive && HostQueuedWorkItems() == 0);
    CHECK(!HostTimerSet(&CmpLazyFlushTimer));
    return HOST_CHECK_DONE();
}
