/*
 * PROJECT:     LiberNT Internet Printing Port Monitor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bounded busy retry delays
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#pragma once

static unsigned int
IppMonBusyDelay(unsigned int Attempt, unsigned int Seed)
{
    unsigned int Minimum = 1000u << (Attempt < 2 ? Attempt : 2);

    Seed ^= Seed << 13;
    Seed ^= Seed >> 17;
    Seed ^= Seed << 5;
    return Minimum + Seed % Minimum;
}
