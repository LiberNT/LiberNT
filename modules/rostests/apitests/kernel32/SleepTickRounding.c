/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that a short sleep ends on the first clock tick after its interval
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

START_TEST(SleepTickRounding)
{
    DWORD Adjustment, Increment;
    BOOL AdjustmentDisabled;

    ok(GetSystemTimeAdjustment(&Adjustment, &Increment, &AdjustmentDisabled), "GetSystemTimeAdjustment failed: %lu\n", GetLastError());
    ok(Increment != 0, "The clock increment is 0\n");

    /* TODO: that a short sleep ends on the first clock tick after its interval needs a non-timing check */
}
