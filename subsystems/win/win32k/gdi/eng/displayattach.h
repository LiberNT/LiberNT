/*
 * PROJECT:     LiberNT Win32k subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decides whether a display with stored settings joins the desktop
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

static __inline BOOL
EngpSavedDisplayJoinsDesktop(DWORD dwSavedAttach, BOOL bKnownNoMonitor)
{
    return dwSavedAttach != 0 && !bKnownNoMonitor;
}

/* At start the display that registered first joins unless it was saved off the desktop or its monitor is gone */
static __inline BOOL
EngpFirstDisplayJoinsDesktop(BOOL bSaved, DWORD dwSavedAttach, BOOL bKnownNoMonitor)
{
    return (!bSaved || dwSavedAttach != 0) && !bKnownNoMonitor;
}
