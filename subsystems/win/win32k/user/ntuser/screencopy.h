/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Whether dwm's copy of the composed desktop still shows what the screen shows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _DWM_SCREEN_COPY
{
    volatile LONG Current;
    /* The frame dwm composes now already went into the copy. */
    volatile LONG InFrame;
} DWM_SCREEN_COPY;

static __inline BOOLEAN
DwmScreenCopyIsCurrent(DWM_SCREEN_COPY *Copy)
{
    return InterlockedCompareExchange(&Copy->Current, FALSE, FALSE) != FALSE;
}

static __inline VOID
DwmScreenCopyStored(DWM_SCREEN_COPY *Copy)
{
    InterlockedExchange(&Copy->Current, TRUE);
    InterlockedExchange(&Copy->InFrame, TRUE);
}

static __inline VOID
DwmScreenCopyFrameFetched(DWM_SCREEN_COPY *Copy, BOOLEAN Dirty)
{
    InterlockedExchange(&Copy->InFrame, FALSE);
    if (Dirty)
        InterlockedExchange(&Copy->Current, FALSE);
}

/* Composition content that arrives between the fetch and the drawing goes into the same frame, which the fetch did not
 * call dirty. An occluded output presents no frame that would tell. */
static __inline VOID
DwmScreenCopyContentTaken(DWM_SCREEN_COPY *Copy)
{
    InterlockedExchange(&Copy->Current, FALSE);
}

static __inline VOID
DwmScreenCopyFramePresented(DWM_SCREEN_COPY *Copy)
{
    if (!InterlockedExchange(&Copy->InFrame, FALSE))
        InterlockedExchange(&Copy->Current, FALSE);
}
