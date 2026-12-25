/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Preserve interface byte totals beyond the legacy MIB range
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include "../hostwdk/include/hostcheck.h"

typedef uint32_t UINT;
typedef int64_t LONG64;
#include "interface-stats.h"

unsigned int HostChecks, HostCheckFailures;

int main(void)
{
    SEND_RECV_STATS Stats = {0};
    int64_t Boundary = INT64_C(1) << 32;

    Stats.InBytes = UINT32_MAX;
    Stats.OutBytes = UINT32_MAX;
    Stats.InBytes += 1;
    Stats.OutBytes += 42;
    HOST_CHECK(Stats.InBytes == Boundary);
    HOST_CHECK(Stats.OutBytes == Boundary + 41);
    HOST_CHECK((UINT)Stats.InBytes == 0);
    HOST_CHECK((UINT)Stats.OutBytes == 41);
    Stats.InBytes += UINT32_MAX;
    Stats.InBytes += 2;
    HOST_CHECK(Stats.InBytes == 2 * Boundary + 1);
    return HOST_CHECK_DONE();
}
