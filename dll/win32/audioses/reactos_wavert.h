/*
 * LiberNT cyclic WaveRT buffer scheduling.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef __REACTOS_WAVERT_H
#define __REACTOS_WAVERT_H

#define REACTOS_RT_NOTIFICATION_COUNT 2

static inline DWORD reactos_wavert_wait_for_render_data(
    CRITICAL_SECTION *lock, HANDLE stop_event, HANDLE producer_event,
    HANDLE completion_event, const UINT32 *queued_frames,
    UINT32 period_frames, DWORD timeout_ms, UINT64 (*clock_100ns)(void))
{
    HANDLE handles[2] = {stop_event, producer_event};
    BOOL notify = TRUE;
    UINT64 started = clock_100ns();

    for (;;)
    {
        BOOL ready = *queued_frames >= period_frames;
        DWORD wait = WAIT_OBJECT_0 + 1, error = 0;
        UINT64 elapsed;

        if (!ready && !ResetEvent(producer_event))
            return WAIT_FAILED;
        LeaveCriticalSection(lock);
        if (notify && completion_event)
            SetEvent(completion_event);
        notify = FALSE;
        if (!ready)
        {
            elapsed = (clock_100ns() - started) / 10000;
            wait = elapsed >= timeout_ms ? WAIT_TIMEOUT :
                WaitForMultipleObjects(2, handles, FALSE, timeout_ms - (DWORD)elapsed);
        }
        if (wait == WAIT_FAILED)
            error = GetLastError();
        EnterCriticalSection(lock);
        if (wait == WAIT_FAILED)
            SetLastError(error);
        if (wait != WAIT_OBJECT_0 + 1 || *queued_frames >= period_frames)
            return wait;
    }
}

enum reactos_wavert_wake
{
    REACTOS_WAVERT_WAKE_PRODUCER,
    REACTOS_WAVERT_WAKE_SIGNAL,
    REACTOS_WAVERT_WAKE_TIMEOUT
};

/* Which half each driver signal was for.  A signal can come while the cursors
 * are still shortly before the end of its half, or be handled long after it. */
struct reactos_wavert_signals
{
    BOOL early;         /* a signal finished a half and the cursors have not left it yet */
    BOOL spare;         /* a signal was handled that can be for the half that still plays */
    UINT32 outstanding; /* halves the cursors finished whose signal was not handled yet */
};

struct reactos_wavert_position
{
    UINT32 playing;
    UINT32 released;
    BOOL advanced;
    BOOL writable;
};

/* Every signal finishes one half at most.  Returns TRUE if the signal finishes
 * the half the cursors are still in.  The waiting thread can hold one signal
 * while the event holds another one; when its wait timed out there is neither. */
static inline BOOL reactos_wavert_signal_finishes_half(struct reactos_wavert_signals *signals,
                                                       enum reactos_wavert_wake wake, BOOL event_set,
                                                       UINT32 crossings, BOOL near_end)
{
    UINT32 handled = (wake == REACTOS_WAVERT_WAKE_SIGNAL) + (event_set != FALSE);

    if (handled == 1 && !crossings && near_end && !signals->outstanding)
    {
        signals->spare = FALSE;
        return TRUE;
    }
    if (wake == REACTOS_WAVERT_WAKE_TIMEOUT && !event_set)
    {
        signals->outstanding = 0;
        if (crossings && signals->spare)
            --crossings;
        signals->spare = FALSE;
    }
    signals->outstanding = min(signals->outstanding + crossings, 2);
    signals->outstanding -= min(signals->outstanding, handled);
    if (handled)
        signals->spare = near_end;
    else if (crossings)
        signals->spare = FALSE;
    return FALSE;
}

/* The time until the cursors have left the playing half, for a wait that does
 * not depend on the driver's signal */
static inline DWORD reactos_wavert_boundary_ms(UINT32 period_frames, UINT32 frame_size, UINT32 rate,
                                               UINT32 playing, UINT64 play_offset)
{
    UINT64 buffer_bytes = (UINT64)period_frames * frame_size * REACTOS_RT_NOTIFICATION_COUNT;
    UINT64 end = ((UINT64)playing + 1) * period_frames * frame_size;
    UINT64 frames = (end + buffer_bytes - play_offset) % buffer_bytes / frame_size;

    return (DWORD)((frames * 1000 + rate - 1) / rate + 1);
}

/* A notification is a wakeup, not a count of completed periods.  In particular,
 * an auto-reset event can merge two completions into one wakeup.  Always use
 * the DMA cursors to select the released half, including on a timeout or a
 * producer wakeup.  Repeated cursor samples must not retire/refill it twice. */
static BOOL reactos_wavert_cyclic_position(UINT32 period_frames, UINT32 frame_size,
                                         UINT32 previous_period,
                                         enum reactos_wavert_wake wake, BOOL event_set,
                                         UINT64 play_offset, UINT64 write_offset,
                                         struct reactos_wavert_signals *signals,
                                         struct reactos_wavert_position *position)
{
    UINT64 period_bytes = (UINT64)period_frames * frame_size;
    BOOL near_end;

    if (!period_bytes || period_bytes > ~(UINT64)0 / REACTOS_RT_NOTIFICATION_COUNT ||
        previous_period >= REACTOS_RT_NOTIFICATION_COUNT ||
        play_offset >= period_bytes * REACTOS_RT_NOTIFICATION_COUNT ||
        write_offset >= period_bytes * REACTOS_RT_NOTIFICATION_COUNT)
        return FALSE;

    position->writable = (write_offset + period_bytes * REACTOS_RT_NOTIFICATION_COUNT - play_offset) %
                             (period_bytes * REACTOS_RT_NOTIFICATION_COUNT) < period_bytes;
    /* Without a notification, now or before, only a link cursor in the fetched half proves the hardware left the other one. */
    if (wake != REACTOS_WAVERT_WAKE_SIGNAL && !event_set && play_offset / period_bytes != write_offset / period_bytes &&
        write_offset / period_bytes != previous_period)
        position->writable = FALSE;
    position->playing = position->writable ? (UINT32)(write_offset / period_bytes) : previous_period;
    position->advanced = position->playing != previous_period;
    near_end = position->writable && write_offset % period_bytes > period_bytes / 2;
    if (position->advanced && signals->early && near_end)
    {
        position->playing = previous_period;
        position->advanced = FALSE;
    }
    else if (position->writable)
    {
        signals->early = reactos_wavert_signal_finishes_half(signals, wake, event_set, position->advanced,
                                                             near_end);
        if (signals->early)
        {
            position->playing = (position->playing + 1) % REACTOS_RT_NOTIFICATION_COUNT;
            position->advanced = TRUE;
        }
    }
    position->released = (position->playing + 1) % REACTOS_RT_NOTIFICATION_COUNT;
    return TRUE;
}

#endif /* __REACTOS_WAVERT_H */
