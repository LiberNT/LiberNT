/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Preserve a timer expiry while writeback is active
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "flusher.h"

int main(void)
{
    Scenario = "timer expires during the second slow write";
    ResetWorld();
    CmpCmdInit(FALSE);
    CmSetLazyFlushState(TRUE);
    AddHive(0, 1, FALSE);
    AddHive(1, 1, FALSE);
    WriteFails[1] = TRUE;
    SlowWrites = 2;
    CmpLazyFlush();
    AdvanceTime(SECONDS(5));
    RunDpcIfQueued(&CmpLazyFlushDpc);
    HostRunWorkItems();
    CHECK(SlowWrites == 0);
    CHECK(!CmpLazyWorkItemActive);
    CHECK(CmpLazyFlushPending);
    CHECK(HostTimerSet(&CmpLazyFlushTimer));
    WriteFails[0] = WriteFails[1] = FALSE;
    AdvanceTime(SECONDS(5));
    RunDpcIfQueued(&CmpLazyFlushDpc);
    CHECK(HostQueuedWorkItems() == 1);
    HostRunWorkItems();
    CHECK(!Hives[0].Hive.DirtyCount && !Hives[1].Hive.DirtyCount);
    CHECK(LazyAttempts[0] == 1 && LazyAttempts[1] == 2);
    AdvanceTime(SECONDS(5));
    RunDpcIfQueued(&CmpLazyFlushDpc);
    HostRunWorkItems();
    CHECK(!CmpLazyFlushPending && !CmpLazyWorkItemActive && HostQueuedWorkItems() == 0);
    CHECK(!HostTimerSet(&CmpLazyFlushTimer));
    return HOST_CHECK_DONE();
}
