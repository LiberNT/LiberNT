/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Active-list pruning predicate for cached GDI redirection views
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static inline BOOL
DwmViewIsLiveInFrame(ULONG ViewSurfaceId, ULONG ViewGeneration,
                     const DWM_WIN *Windows, ULONG Count)
{
    ULONG j;

    if (Count == 0 || Windows == NULL || Count > DWM_MAX_WINDOWS)
        return FALSE;

    for (j = 0; j < Count; j++)
    {
        if (Windows[j].BaseGlobalShare == 0 &&
            Windows[j].SurfaceId == ViewSurfaceId &&
            Windows[j].Generation == ViewGeneration)
        {
            return TRUE;
        }
    }

    return FALSE;
}
