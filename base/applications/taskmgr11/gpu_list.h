/*
 * PROJECT:     LiberNT Task Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Choice of the GPUs and engines the Performance page shows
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

static inline int TmGpuGraphEngines(const ULONG *engineTypes, const double *utilization, int engineCount,
                                    int *graph, int graphCount)
{
    static const ULONG preferred[] =
    {
        DXGK_ENGINE_TYPE_3D,
        DXGK_ENGINE_TYPE_COPY,
        DXGK_ENGINE_TYPE_VIDEO_ENCODE,
        DXGK_ENGINE_TYPE_VIDEO_DECODE,
        DXGK_ENGINE_TYPE_VIDEO_PROCESSING,
    };
    BOOL taken[32] = { FALSE };
    int selected[32];
    int preferredCount;
    int slots;
    int slot = 0;
    int p;
    int i;

    if (engineCount > (int)(sizeof(taken) / sizeof(taken[0])))
        engineCount = (int)(sizeof(taken) / sizeof(taken[0]));
    slots = engineCount < graphCount ? engineCount : graphCount;
    for (p = 0; p < (int)(sizeof(preferred) / sizeof(preferred[0])) && slot < slots; p++)
    {
        for (i = 0; i < engineCount; i++)
        {
            if (engineTypes[i] == preferred[p])
            {
                taken[i] = TRUE;
                selected[slot++] = i;
                break;
            }
        }
    }
    preferredCount = slot;
    for (i = 0; i < engineCount && slot < slots; i++)
    {
        if (!taken[i])
        {
            taken[i] = TRUE;
            selected[slot++] = i;
        }
    }
    /* Only hidden siblings compete for a graph. Keep visible nodes in place on ties. */
    for (i = 0; i < engineCount; i++)
    {
        if (taken[i])
            continue;
        for (p = 0; p < preferredCount; p++)
        {
            int current = selected[p];
            if (engineTypes[i] != engineTypes[current])
                continue;
            if (utilization[i] > utilization[current] ||
                (utilization[i] == utilization[current] && i == graph[p]))
                selected[p] = i;
            break;
        }
    }
    for (i = 0; i < slot; i++)
        graph[i] = selected[i];
    return slot;
}
