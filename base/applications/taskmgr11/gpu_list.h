/*
 * PROJECT:     LiberNT Task Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Choice of the adapters the Performance page lists as GPUs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static inline int TmGpuSelect(const BOOL *software, int count, int *listed)
{
    int listedCount = 0;
    int i;

    for (i = 0; i < count; i++)
    {
        if (!software[i])
            listed[listedCount++] = i;
    }
    return listedCount;
}
