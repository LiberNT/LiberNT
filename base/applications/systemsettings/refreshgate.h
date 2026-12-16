/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Defer page rebuilds while a dropdown menu is open
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static __inline int
SettingsShouldRebuildNow(int MenuOpen, int *DeferredRefresh)
{
    if (MenuOpen)
    {
        if (DeferredRefresh)
            *DeferredRefresh = 1;
        return 0;
    }
    if (DeferredRefresh)
        *DeferredRefresh = 0;
    return 1;
}

static __inline int
SettingsTakeDeferredRefresh(int MenuOpen, int *DeferredRefresh)
{
    if (MenuOpen || !DeferredRefresh || !*DeferredRefresh)
        return 0;
    *DeferredRefresh = 0;
    return 1;
}
