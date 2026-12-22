/*
 * PROJECT:     LiberNT host tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the type and value of Radeon high-bit register masks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>

#ifdef RADEON_EVERGREEN
#include <drivers/directx/radeon/upstream/evergreend.h>
#else
#include <drivers/directx/radeon/upstream/r600d.h>
#endif

#define HIGH_BIT(Mask) (_Generic((Mask), unsigned int: 1, default: 0) && (Mask) == 0x80000000U)

int
main(void)
{
    const int Checks[] =
    {
        HIGH_BIT(RB_RPTR_WR_ENA),
        HIGH_BIT(IH_WPTR_OVERFLOW_CLEAR),
        HIGH_BIT(RB_INT_ENABLE),
#ifdef RADEON_EVERGREEN
        HIGH_BIT(SE_BROADCAST_WRITES)
#else
        HIGH_BIT(GUI_ACTIVE),
        HIGH_BIT(PREZ_MUST_WAIT_FOR_POSTZ_DONE),
        HIGH_BIT(RB_INT_STAT),
        HIGH_BIT(PACKET3_CP_DMA_CP_SYNC)
#endif
    };
    size_t Index;
    int Failures = 0;

    for (Index = 0; Index < sizeof(Checks) / sizeof(Checks[0]); Index++)
    {
        if (!Checks[Index])
            Failures++;
    }

    printf("%zu checks, %d failures\n", Index, Failures);
    return Failures != 0;
}
