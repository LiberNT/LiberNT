/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Preserve a timer expiry while writeback is active
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "fixture.h"

int main(void)
{
    Scenario = "timer expires during the second slow write";
    ResetWorld();
    CmpCmdInit(FALSE);
    CmSetLazyFlushState(TRUE);
    AddHive(0, 1, 0);
    AddHive(1, 1, 0);
    WriteOutcome[1] = 1;
    SlowWrites = 2;
    CmpLazyFlush();
    AdvanceTime(50000000LL);
    RunLazyDpc();
    RunWorkerIfQueued();
    CHECK(SlowWrites == 0);
    CHECK(!CmpLazyWorkItemActive);
    CHECK(CmpLazyFlushPending);
    CHECK(LazyTimerState == TIMER_ARMED);
    WriteOutcome[0] = WriteOutcome[1] = 0;
    AdvanceTime(50000000LL);
    RunLazyDpc();
    CHECK(WorkItemQueued);
    RunWorkerIfQueued();
    CHECK(!Hives[0].Hive.DirtyCount && !Hives[1].Hive.DirtyCount);
    CHECK(LazyAttempts[0] == 1 && LazyAttempts[1] == 2);
    AdvanceTime(50000000LL);
    RunLazyDpc();
    RunWorkerIfQueued();
    CHECK(!CmpLazyFlushPending && !CmpLazyWorkItemActive && !WorkItemQueued);
    CHECK(LazyTimerState != TIMER_ARMED);
    return 0;
}
