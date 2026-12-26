/*
 * PROJECT:     LiberNT Task Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sampling intervals and throughput calculations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

enum UpdateSpeed { SPD_HIGH = 0, SPD_NORMAL = 1, SPD_LOW = 2, SPD_PAUSED = 3 };

static inline UINT TmTimerMs(DWORD speed)
{
    switch (speed)
    {
    case SPD_HIGH:   return 500;
    case SPD_NORMAL: return 1000;
    case SPD_LOW:    return 4000;
    default:         return 0;
    }
}

static inline double TmOctetRate(ULONGLONG current, ULONGLONG previous, double seconds)
{
    return seconds > 0 && current >= previous ? (current - previous) / seconds : 0;
}
