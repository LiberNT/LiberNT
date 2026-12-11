/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Holds the compositor back from attaching until it has a Direct3D device
 * COPYRIGHT:   Copyright 2026 Terrace Hung <terrace@terrace.zone>
 */
#pragma once

#include "gpuretry.h"

/*
 * Attaching makes win32k redirect every window into a backing that only the
 * Direct3D compositor puts on screen. Without a device nothing would reach the
 * screen, so the compositor stays detached, and win32k keeps drawing the
 * desktop directly, until a device has been prepared.
 */
typedef struct _DWM_GPU_ATTACH_OPS
{
    /* Starts preparing a device, or finds one ready; FALSE if no attempt could start. */
    BOOL (*Prepare)(void);
    /* TRUE while a started attempt is still running. */
    BOOL (*Preparing)(void);
    /* Collects a finished attempt; TRUE if a device is ready to compose with. */
    BOOL (*Ready)(void);
    /* Waits up to Milliseconds (INFINITE until woken); FALSE if the compositor must stop. */
    BOOL (*Wait)(void *Context, DWORD Milliseconds);
    /* Reports a failed attempt; Failures counts the failures so far. Optional. */
    void (*Failed)(void *Context, ULONG Failures);
    void *Context;
} DWM_GPU_ATTACH_OPS;

/* Returns TRUE once a device is ready, FALSE if asked to stop first. */
static __inline BOOL
DwmGpuWaitForDevice(const DWM_GPU_ATTACH_OPS *Ops)
{
    ULONG Failures = 0;
    ULONG Doublings = 0;

    for (;;)
    {
        if (Ops->Prepare())
        {
            while (Ops->Preparing())
            {
                if (!Ops->Wait(Ops->Context, INFINITE))
                    return FALSE;
            }
            if (Ops->Ready())
                return TRUE;
        }
        if (Failures != (ULONG)~0UL)
            ++Failures;
        if (Ops->Failed != NULL)
            Ops->Failed(Ops->Context, Failures);
        if (!Ops->Wait(Ops->Context, DwmGpuRetryDelay(Doublings)))
            return FALSE;
        if (Doublings < DWM_GPU_RETRY_MAX_DOUBLINGS)
            ++Doublings;
    }
}
