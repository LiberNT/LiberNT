/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compositor and system cost samples shared by the cost measurements
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

typedef struct _IDLE_SAMPLE
{
    ULONGLONG DwmTime100ns;
    ULONGLONG DwmCycles;
    ULONGLONG BusyTime100ns;
    ULONGLONG TotalTime100ns;
    ULONGLONG Dpcs;
    ULONGLONG ContextSwitches;
    ULONGLONG Qpc;
    BOOL DwmFound;
} IDLE_SAMPLE;

VOID IdleSample(_Out_ IDLE_SAMPLE *Sample);
