/*
 * PROJECT:     LiberNT Background Intelligent Transfer Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tells the clients of a job about its changes from a thread of its own
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

WINE_DEFAULT_DEBUG_CHANNEL(qmgr);

HANDLE notify_event;

/* Protects the callback and the pending events of every job; no other lock is taken inside */
static CRITICAL_SECTION notify_cs = { NULL, -1, 0, 0, 0, 0 };
static struct list notify_jobs = LIST_INIT(notify_jobs);

static ULONG wanted_events(const BackgroundCopyJobImpl *job)
{
    if (!job->callback || (job->notify_flags & BG_NOTIFY_DISABLE))
        return 0;
    return job->notify_flags;
}

void notify_job(BackgroundCopyJobImpl *job, ULONG event)
{
    EnterCriticalSection(&notify_cs);
    if (wanted_events(job) & event)
    {
        if (!job->pending_events)
        {
            IBackgroundCopyJob4_AddRef(&job->IBackgroundCopyJob4_iface);
            list_add_tail(&notify_jobs, &job->notify_entry);
        }
        job->pending_events |= event;
        SetEvent(notify_event);
    }
    LeaveCriticalSection(&notify_cs);
}

void notify_job_state(BackgroundCopyJobImpl *job, BG_JOB_STATE state)
{
    switch (state)
    {
    case BG_JOB_STATE_ERROR:
        notify_job(job, BG_NOTIFY_JOB_ERROR);
        break;
    case BG_JOB_STATE_TRANSFERRED:
        notify_job(job, BG_NOTIFY_JOB_TRANSFERRED);
        break;
    default:
        notify_job(job, BG_NOTIFY_JOB_MODIFICATION);
        break;
    }
}

void set_job_callback(BackgroundCopyJobImpl *job, IBackgroundCopyCallback2 *callback, BOOL callback2)
{
    IBackgroundCopyCallback2 *previous;

    EnterCriticalSection(&notify_cs);
    previous = job->callback;
    job->callback = callback;
    job->callback2 = callback2;
    LeaveCriticalSection(&notify_cs);

    if (previous)
        IBackgroundCopyCallback2_Release(previous);
}

static void call_job_error(BackgroundCopyJobImpl *job, IBackgroundCopyCallback2 *callback)
{
    IBackgroundCopyError *error = NULL;
    HRESULT hr = BG_E_ERROR_INFORMATION_UNAVAILABLE;

    EnterCriticalSection(&globalMgr.cs);
    if (job->state == BG_JOB_STATE_ERROR)
        hr = IBackgroundCopyJob4_GetError(&job->IBackgroundCopyJob4_iface, &error);
    LeaveCriticalSection(&globalMgr.cs);
    if (FAILED(hr))
        return;

    IBackgroundCopyCallback2_JobError(callback, (IBackgroundCopyJob *)&job->IBackgroundCopyJob4_iface, error);
    IBackgroundCopyError_Release(error);
}

/* TODO: call JobError and JobTransferred again while the client returns a failure */
BOOL deliver_job_events(void)
{
    BackgroundCopyJobImpl *job;
    IBackgroundCopyCallback2 *callback;
    struct list *entry;
    ULONG events;

    EnterCriticalSection(&notify_cs);
    if (!(entry = list_head(&notify_jobs)))
    {
        LeaveCriticalSection(&notify_cs);
        return FALSE;
    }
    job = LIST_ENTRY(entry, BackgroundCopyJobImpl, notify_entry);
    list_remove(entry);
    events = job->pending_events & wanted_events(job);
    job->pending_events = 0;
    if ((callback = job->callback))
        IBackgroundCopyCallback2_AddRef(callback);
    LeaveCriticalSection(&notify_cs);

    TRACE("job %p events %#lx\n", job, events);

    if (events & BG_NOTIFY_JOB_MODIFICATION)
        IBackgroundCopyCallback2_JobModification(callback, (IBackgroundCopyJob *)&job->IBackgroundCopyJob4_iface, 0);
    if (events & BG_NOTIFY_JOB_ERROR)
        call_job_error(job, callback);
    if (events & BG_NOTIFY_JOB_TRANSFERRED)
        IBackgroundCopyCallback2_JobTransferred(callback, (IBackgroundCopyJob *)&job->IBackgroundCopyJob4_iface);

    if (callback)
        IBackgroundCopyCallback2_Release(callback);
    IBackgroundCopyJob4_Release(&job->IBackgroundCopyJob4_iface);
    return TRUE;
}

DWORD WINAPI notify_thread(void *param)
{
    HANDLE events[2] = { stop_event, notify_event };

    while (WaitForMultipleObjects(2, events, FALSE, INFINITE) == WAIT_OBJECT_0 + 1)
    {
        while (WaitForSingleObject(stop_event, 0) != WAIT_OBJECT_0 && deliver_job_events())
            ;
    }
    return 0;
}
