/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CPACR_EL1 value that the ARM64 HAL prepares for a starting processor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/hal/arm64/start.c"
#include <hostrt.h>

int main(void)
{
    static const UINT64 Inputs[] = { 0, 0x0000000005010000ULL, ~0ULL };
    static const UINT64 Keep = ~((3ULL << 16) | (3ULL << 20) | (3ULL << 24));
    unsigned Index;

    for (Index = 0; Index < sizeof(Inputs) / sizeof(Inputs[0]); Index++)
    {
        UINT64 Output = HalpArm64CpacrWithBaseFpSimd(Inputs[Index]);

        HOST_CHECK((Output & (3ULL << 20)) == (3ULL << 20));
        HOST_CHECK((Output & (3ULL << 16)) == 0);
        HOST_CHECK((Output & (3ULL << 24)) == 0);
        HOST_CHECK((Output & Keep) == (Inputs[Index] & Keep));
    }
    return HOST_CHECK_DONE();
}
