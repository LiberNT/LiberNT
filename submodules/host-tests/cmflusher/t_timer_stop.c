/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check timer publication concurrent with shutdown
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "fixture.h"

int main(void)
{
    Scenario = "shutdown overlaps publication of a delayed enable";
    ResetWorld();
    ShutdownCompleted = 0;
    ShutdownAtPublication = 1;
    CmSetLazyFlushState(FALSE);
    CHECK(ShutdownCompleted == 1 && !CmpFlusherStarted);
    CHECK(EnableTimerState != TIMER_ARMED);
    CHECK(!HeldLock && !ShutdownWaiter);

    Scenario = "shutdown before queued expiry while worker is idle";
    ResetWorld();
    CmpLazyFlush();
    AdvanceTime(50000000LL);
    CmpShutdownWorkers();
    RunLazyDpc();
    CHECK(!CmpLazyFlushPending && !CmpLazyWorkItemActive && !WorkItemQueued);

    Scenario = "shutdown prevents a late busy DPC from rearming";
    ResetWorld();
    CmpLazyWorkItemActive = 1;
    CmpLazyFlush();
    AdvanceTime(50000000LL);
    CmpShutdownWorkers();
    RunLazyDpc();
    CHECK(!CmpLazyFlushPending && !WorkItemQueued);
    CHECK(LazyTimerState != TIMER_ARMED);

    Scenario = "shutdown during dirty notification";
    ResetWorld();
    ShutdownCompleted = 0;
    ShutdownAtPublication = 1;
    CmpLazyFlush();
    CHECK(ShutdownCompleted == 1 && !CmpFlusherStarted);
    CHECK(LazyTimerState != TIMER_ARMED && !CmpLazyFlushPending);
    return 0;
}
