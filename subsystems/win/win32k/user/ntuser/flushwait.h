/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     How long DwmFlush waits for the compositor
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#define DWM_FLUSH_WAIT (5 * 10000000ULL)
#define DWM_FLUSH_DRAW_LIMIT (6 * DWM_FLUSH_WAIT)

typedef struct _DWM_FLUSH_CLOCK
{
    ULONGLONG Frame;
    ULONGLONG Presented;
    ULONGLONG Deadline;
    ULONGLONG Limit;
} DWM_FLUSH_CLOCK;

static __inline VOID
DwmFlushClockStart(DWM_FLUSH_CLOCK *Clock, ULONGLONG Frame, ULONGLONG Presented, ULONGLONG Now)
{
    Clock->Frame = Frame;
    Clock->Presented = Presented;
    Clock->Deadline = Now + DWM_FLUSH_WAIT;
    Clock->Limit = Now + DWM_FLUSH_DRAW_LIMIT;
}

/* A compositor still on its way to the awaited frame is slow, not stuck: the wait starts again with every frame it
 * presents and while it draws one, up to the limit for a single frame. */
static __inline BOOLEAN
DwmFlushClockExpired(DWM_FLUSH_CLOCK *Clock, ULONGLONG Issued, ULONGLONG Presented, ULONGLONG Now)
{
    BOOLEAN Drawing = Presented < Clock->Frame && Issued > Presented;

    if (Clock->Presented < Clock->Frame && Presented != Clock->Presented)
    {
        Clock->Presented = Presented;
        Clock->Deadline = Now + DWM_FLUSH_WAIT;
        Clock->Limit = Now + DWM_FLUSH_DRAW_LIMIT;
    }
    if (Now < Clock->Deadline)
        return FALSE;
    if (!Drawing || Now >= Clock->Limit)
        return TRUE;
    Clock->Deadline = min(Now + DWM_FLUSH_WAIT, Clock->Limit);
    return FALSE;
}
