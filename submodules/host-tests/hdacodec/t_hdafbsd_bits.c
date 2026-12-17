/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The bit scans the HD Audio codec code uses number every bit as FreeBSD's do
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "compat/hdafbsd.h"
#undef printf
#include <stdio.h>

static int Failures;

static void Check(unsigned Mask, int First, int Last)
{
    if (ffs((int)Mask) != First || fls((int)Mask) != Last)
    {
        Failures++;
        fprintf(stderr, "0x%08x: ffs %d and fls %d, expected %d and %d\n", Mask, ffs((int)Mask), fls((int)Mask), First, Last);
    }
}

int main(void)
{
    int Bit;

    Check(0, 0, 0);
    Check(0xffffffff, 1, 32);
    for (Bit = 0; Bit < 32; Bit++)
    {
        Check(1u << Bit, Bit + 1, Bit + 1);
        Check((1u << Bit) | 1, 1, Bit + 1);
        Check((1u << Bit) | 0x80000000u, Bit + 1, 32);
    }
    return Failures != 0;
}
