/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Preserve a newer hold across stale timer callbacks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "flusher.h"

int main(void)
{
    Scenario = "a stale enable-timer callback does not clear the newer hold";
    ResetWorld();
    CmSetLazyFlushState(FALSE);
    CHECK(!FlushArms());
    AdvanceTime(SECONDS(11));
    CHECK(DpcQueued(&CmpEnableLazyFlushDpc));

    CmSetLazyFlushState(FALSE);

    RunDpcIfQueued(&CmpEnableLazyFlushDpc);
    CHECK(!FlushArms());

    CHECK(HostTimerSet(&CmpEnableLazyFlushTimer));
    AdvanceTime(SECONDS(11));
    CHECK(DpcQueued(&CmpEnableLazyFlushDpc));
    RunDpcIfQueued(&CmpEnableLazyFlushDpc);
    CHECK(FlushArms());

    Scenario = "a hold published while a release commit is in flight survives";
    ResetWorld();
    CmSetLazyFlushState(FALSE);
    CHECK(!FlushArms());
    AdvanceTime(SECONDS(11));
    CHECK(DpcQueued(&CmpEnableLazyFlushDpc));
    HoldBeforeCommit = TRUE;
    RunDpcIfQueued(&CmpEnableLazyFlushDpc);
    CHECK(HoldPublished);
    CHECK(!FlushArms());

    CHECK(HostTimerSet(&CmpEnableLazyFlushTimer));
    AdvanceTime(SECONDS(11));
    CHECK(DpcQueued(&CmpEnableLazyFlushDpc));
    RunDpcIfQueued(&CmpEnableLazyFlushDpc);
    CHECK(FlushArms());

    Scenario = "a single hold is released when its timer expires";
    ResetWorld();
    CmSetLazyFlushState(FALSE);
    CHECK(!FlushArms());
    AdvanceTime(SECONDS(11));
    CHECK(DpcQueued(&CmpEnableLazyFlushDpc));
    RunDpcIfQueued(&CmpEnableLazyFlushDpc);
    CHECK(FlushArms());

    Scenario = "an explicit enable releases the hold at once";
    ResetWorld();
    CmSetLazyFlushState(FALSE);
    CHECK(!FlushArms());
    CmSetLazyFlushState(TRUE);
    CHECK(FlushArms());
    return HOST_CHECK_DONE();
}
