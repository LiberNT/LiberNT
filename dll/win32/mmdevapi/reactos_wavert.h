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

struct reactos_wavert_position
{
    UINT32 playing;
    UINT32 released;
    BOOL advanced;
    BOOL writable;
    BOOL early;
};

/* A notification is a wakeup, not a count of completed periods.  In particular,
 * an auto-reset event can merge two completions into one wakeup.  Always use
 * the DMA cursors to select the released half, including on a timeout or a
 * producer wakeup.  Repeated cursor samples must not retire/refill it twice.
 * A driver can signal a finished half while the cursors it reports are still
 * shortly before its end.  The half counts as played then, and the stream stays
 * early until the cursors have followed. */
static BOOL reactos_wavert_cyclic_position(UINT32 period_frames, UINT32 frame_size,
                                         UINT32 previous_period, BOOL previous_early,
                                         BOOL notified, UINT64 play_offset,
                                         UINT64 write_offset,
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
    /* Without a notification only a link cursor in the fetched half proves the hardware left the other one. */
    if (!notified && play_offset / period_bytes != write_offset / period_bytes)
        position->writable = FALSE;
    position->playing = position->writable ? (UINT32)(write_offset / period_bytes) : previous_period;
    position->advanced = position->playing != previous_period;
    position->early = previous_early && !position->writable;
    near_end = position->writable && write_offset % period_bytes > period_bytes / 2;
    if (near_end && position->advanced && previous_early)
    {
        position->playing = previous_period;
        position->advanced = FALSE;
        position->early = TRUE;
    }
    else if (near_end && notified)
    {
        position->playing = (position->playing + 1) % REACTOS_RT_NOTIFICATION_COUNT;
        position->advanced = TRUE;
        position->early = TRUE;
    }
    position->released = (position->playing + 1) % REACTOS_RT_NOTIFICATION_COUNT;
    return TRUE;
}

#endif /* __REACTOS_WAVERT_H */
