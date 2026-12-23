/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Task Manager refresh intervals and interface rates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "app.h"
#include <apitest.h>

START_TEST(sampling)
{
    const ULONGLONG Boundary = 1ULL << 32;
    const ULONGLONG Deltas[] = { 0, Boundary - 1, Boundary, Boundary + 1, 4600000000ULL, 9500000000ULL };
    NetSnapshot Net = {};

    ok(TmTimerMs(SPD_HIGH) > 0 && TmTimerMs(SPD_HIGH) < TmTimerMs(SPD_NORMAL), "High refresh speed\n");
    ok(TmTimerMs(SPD_NORMAL) < TmTimerMs(SPD_LOW), "Low refresh speed\n");
    ok(TmTimerMs(SPD_PAUSED) == 0, "Paused refresh speed\n");

    Net.prevIn = Boundary + 9;
    Net.prevOut = Boundary * 2 + 7;
    for (ULONGLONG Delta : Deltas)
    {
        ok(TmOctetRate(Boundary + 9 + Delta, Net.prevIn, 4) == Delta / 4.0, "Receive delta %I64u\n", Delta);
        ok(TmOctetRate(Boundary * 2 + 7 + Delta, Net.prevOut, 1) == Delta, "Send delta %I64u\n", Delta);
    }
    ok(TmOctetRate(2, Net.prevIn, 1) == 0, "Counter reset\n");
    ok(TmOctetRate(10, 1, 0) == 0, "Empty interval\n");
}
