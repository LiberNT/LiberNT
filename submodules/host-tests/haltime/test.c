/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Stall end tick arithmetic tests
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <hal.h>
#include "hal/halx86/apic/halstall.h"
#include <hostrt.h>

#define MAX_TICK ((ULONG64)~((ULONG64)0))

int
main(void)
{
    HOST_CHECK(HalpComputeStallEndTime(1000, 1000, 500) == 501000);
    HOST_CHECK(HalpComputeStallEndTime(1000, 1000, 0) == 1000);
    HOST_CHECK(HalpComputeStallEndTime(0, 4291, 1500000) == 6436500000ULL);
    HOST_CHECK(HalpComputeStallEndTime(MAX_TICK - 5, 10, 1) == MAX_TICK);
    HOST_CHECK(HalpComputeStallEndTime(MAX_TICK - 1000, 1000, 1) == MAX_TICK);
    HOST_CHECK(HalpComputeStallEndTime(MAX_TICK, 1000, 1) == MAX_TICK);

    return HOST_CHECK_DONE();
}
