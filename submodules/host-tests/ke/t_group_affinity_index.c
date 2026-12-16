/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Processor indices map to the right bit of their group, whatever the group size
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "ntos/ke/procgrp.c"
#include <hostrt.h>

ULONG KiMaximumGroupSize;

int main(void)
{
    for (KiMaximumGroupSize = 1; KiMaximumGroupSize <= 64; KiMaximumGroupSize *= 2)
    {
        KAFFINITY_EX Affinity = { .Count = 1, .Size = 20 };
        ULONG Index = 19 * KiMaximumGroupSize + KiMaximumGroupSize - 1;
        KAFFINITY Mask = (KAFFINITY)1 << (KiMaximumGroupSize - 1);
        KeAddProcessorAffinityEx(&Affinity, Index);
        HOST_CHECK_MSG(Affinity.Count == 20 && Affinity.Bitmap[19] == Mask, "group size %u", KiMaximumGroupSize);
        HOST_CHECK(KeCheckProcessorAffinityEx(&Affinity, Index));
        HOST_CHECK(!KeCheckProcessorAffinityEx(&Affinity, Index - KiMaximumGroupSize));
        KeRemoveProcessorAffinityEx(&Affinity, Index);
        HOST_CHECK(!KeCheckProcessorAffinityEx(&Affinity, Index) && !Affinity.Bitmap[19]);
        KeAddProcessorAffinityEx(&Affinity, 65536 * KiMaximumGroupSize);
        HOST_CHECK(!Affinity.Bitmap[0]);
    }
    return HOST_CHECK_DONE();
}
