/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check composition.remote_refresh boundary cases
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "framepacing.h"

int main(void)
{
    /* 60 Hz in microseconds. A synchronized remote present took 15 ms. */
    if (DwmShouldWaitForRefresh(15000, 16666, 1))
        return 1;
    if (!DwmShouldWaitForRefresh(15000, 16666, 0))
        return 2;
    if (!DwmShouldWaitForRefresh(12000, 16000, 1) ||
        DwmShouldWaitForRefresh(12001, 16000, 1))
        return 3;
    if (DwmShouldWaitForRefresh(16000, 16000, 0) ||
        DwmShouldWaitForRefresh(17000, 16000, 1) ||
        DwmShouldWaitForRefresh(0, 0, 1))
        return 4;
    if (!DwmShouldWaitForRefresh(1000, 8333, 1) ||
        DwmShouldWaitForRefresh(8000, 8333, 1))
        return 5;
    return 0;
}
