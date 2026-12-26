/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check queued workers after the final registry flush
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "fixture.h"

int main(void)
{
    Scenario = "a worker queued before shutdown writes nothing after the last flush";
    ResetWorld();
    AddHive(0, 1, 0);
    CmpLazyFlush();
    AdvanceTime(50000000LL);
    RunLazyDpc();
    CHECK(WorkItemQueued);
    CmpShutdownWorkers();
    WriteOutcome[0] = 1;
    CHECK(!CmpDoFlushAll(TRUE));
    HvShutdownComplete = TRUE;
    WriteOutcome[0] = 0;
    RunWorkerIfQueued();
    CHECK(LazyAttempts[0] == 0 && SelfHealRuns == 0);
    CHECK(FlushAttempts[0] == 1 && Hives[0].Hive.DirtyCount == 1);
    CHECK(!CmpLazyFlushPending && !CmpLazyWorkItemActive && !WorkItemQueued);

    Scenario = "a worker begun before shutdown writes nothing after the last flush";
    ResetWorld();
    AddHive(0, 1, 0);
    CmpLazyFlush();
    AdvanceTime(50000000LL);
    RunLazyDpc();
    ShutdownInsideWorker = 1;
    RunWorkerIfQueued();
    CHECK(LazyAttempts[0] == 0 && SelfHealRuns == 1);
    CHECK(Hives[0].Hive.DirtyCount == 1);
    CHECK(!CmpLazyFlushPending && !CmpLazyWorkItemActive && !WorkItemQueued);
    CHECK(LazyTimerState != TIMER_ARMED);
    return 0;
}
