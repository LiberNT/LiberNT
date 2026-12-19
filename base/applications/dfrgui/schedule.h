/*
 * PROJECT:     LiberNT Optimize Drives
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The recurring optimization, kept as a Task Scheduler job
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windef.h>
#include <winbase.h>

typedef enum _SCHEDULE_FREQUENCY
{
    ScheduleDaily,
    ScheduleWeekly,
    ScheduleMonthly,
    ScheduleOff
} SCHEDULE_FREQUENCY;

SCHEDULE_FREQUENCY ScheduleQuery(VOID);
HRESULT ScheduleSet(_In_ SCHEDULE_FREQUENCY Frequency);
