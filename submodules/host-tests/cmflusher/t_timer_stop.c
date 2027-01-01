/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check timer publication concurrent with shutdown
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "flusher.h"

int main(void)
{
    Scenario = "shutdown overlaps publication of a delayed enable";
    ResetWorld();
    ShutdownAtPublication = TRUE;
    CmSetLazyFlushState(FALSE);
    CHECK(ShutdownCompleted == 1 && !CmpFlusherStarted);
    CHECK(!HostTimerSet(&CmpEnableLazyFlushTimer));
    CHECK(!HeldLock && !ShutdownWaiter);

    Scenario = "shutdown before queued expiry while worker is idle";
    ResetWorld();
    CmpLazyFlush();
    AdvanceTime(SECONDS(5));
    CmpShutdownWorkers();
    RunDpcIfQueued(&CmpLazyFlushDpc);
    CHECK(!CmpLazyFlushPending && !CmpLazyWorkItemActive && HostQueuedWorkItems() == 0);

    Scenario = "shutdown prevents a late busy DPC from rearming";
    ResetWorld();
    CmpLazyWorkItemActive = 1;
    CmpLazyFlush();
    AdvanceTime(SECONDS(5));
    CmpShutdownWorkers();
    RunDpcIfQueued(&CmpLazyFlushDpc);
    CHECK(!CmpLazyFlushPending && HostQueuedWorkItems() == 0);
    CHECK(!HostTimerSet(&CmpLazyFlushTimer));

    Scenario = "shutdown during dirty notification";
    ResetWorld();
    ShutdownAtPublication = TRUE;
    CmpLazyFlush();
    CHECK(ShutdownCompleted == 1 && !CmpFlusherStarted);
    CHECK(!HostTimerSet(&CmpLazyFlushTimer) && !CmpLazyFlushPending);

    Scenario = "shutdown between the hold check and the timer lock";
    ResetWorld();
    ShutdownBeforeTimerLock = TRUE;
    CmpLazyFlush();
    CHECK(ShutdownCompleted == 1 && !CmpFlusherStarted);
    CHECK(!HostTimerSet(&CmpLazyFlushTimer) && !CmpLazyFlushPending);

    Scenario = "shutdown before a delayed enable takes the timer lock";
    ResetWorld();
    ShutdownBeforeTimerLock = TRUE;
    CmSetLazyFlushState(FALSE);
    CHECK(ShutdownCompleted == 1 && !CmpFlusherStarted);
    CHECK(!HostTimerSet(&CmpEnableLazyFlushTimer) && CmpLazyFlushHoldState == CMP_LAZY_FLUSH_HELD_FOREVER);
    return HOST_CHECK_DONE();
}
