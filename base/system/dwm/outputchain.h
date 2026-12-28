/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Buffers of an output's swap chain and what each one lacks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "gpurepair.h"

/* One buffer on the display, one for each queued present, one to draw into. */
#define DWM_OUTPUT_LATENCY 1
#define DWM_OUTPUT_BUFFERS (DWM_OUTPUT_LATENCY + 2)

typedef struct _DWM_OUTPUT_HISTORY
{
    /* Repairs of the presented frames, the newest first. */
    DWM_REPAIR_SET Repairs[DWM_OUTPUT_BUFFERS - 1];
} DWM_OUTPUT_HISTORY;

static inline void
DwmOutputPresented(DWM_OUTPUT_HISTORY *History, const DWM_REPAIR_SET *Repair)
{
    ULONG Index;

    for (Index = ARRAYSIZE(History->Repairs) - 1; Index != 0; --Index)
        History->Repairs[Index] = History->Repairs[Index - 1];
    History->Repairs[0] = *Repair;
}

static inline ULONG
DwmOutputCount(ULONG Presented)
{
    return min(Presented + 1, DWM_OUTPUT_BUFFERS);
}
