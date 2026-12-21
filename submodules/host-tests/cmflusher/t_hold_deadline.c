/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Preserve a newer hold across stale timer callbacks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "fixture.h"

int main(void)
{
    Scenario = "a stale enable-timer callback does not clear the newer hold";
    ResetWorld();
    CmSetLazyFlushState(FALSE);
    CHECK(FlushWouldArm() == 0);
    AdvanceTime(11LL * 10000000LL);
    CHECK(EnableDpcQueued == 1);

    CmSetLazyFlushState(FALSE);

    RunEnableDpc();
    CHECK(FlushWouldArm() == 0);

    CHECK(EnableTimerState == TIMER_ARMED);
    AdvanceTime(11LL * 10000000LL);
    CHECK(EnableDpcQueued == 1);
    RunEnableDpc();
    CHECK(FlushWouldArm() == 1);

    Scenario = "a hold published while a release commit is in flight survives";
    ResetWorld();
    CmSetLazyFlushState(FALSE);
    CHECK(FlushWouldArm() == 0);
    AdvanceTime(11LL * 10000000LL);
    CHECK(EnableDpcQueued == 1);
    InjectArmed = 1;
    RunEnableDpc();
    CHECK(InjectFired == 1);
    CHECK(FlushWouldArm() == 0);

    CHECK(EnableTimerState == TIMER_ARMED);
    AdvanceTime(11LL * 10000000LL);
    CHECK(EnableDpcQueued == 1);
    RunEnableDpc();
    CHECK(FlushWouldArm() == 1);

    Scenario = "a single hold is released when its timer expires";
    ResetWorld();
    CmSetLazyFlushState(FALSE);
    CHECK(FlushWouldArm() == 0);
    AdvanceTime(11LL * 10000000LL);
    CHECK(EnableDpcQueued == 1);
    RunEnableDpc();
    CHECK(FlushWouldArm() == 1);

    Scenario = "an explicit enable releases the hold at once";
    ResetWorld();
    CmSetLazyFlushState(FALSE);
    CHECK(FlushWouldArm() == 0);
    CmSetLazyFlushState(TRUE);
    CHECK(FlushWouldArm() == 1);
    return 0;
}
