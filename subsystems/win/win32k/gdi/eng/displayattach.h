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

/* A display leaves the desktop when its device was removed or its source reports no monitor */
static __inline BOOL
EngpDisplayLeavesDesktop(BOOL bRemoved, BOOL bAnswered, ULONG ulMonitor)
{
    return bRemoved || (bAnswered && ulMonitor == 0);
}

/* A device removed, or about to be, under one display of several only takes that display off the desktop */
static __inline BOOL
EngpRemovalDetachesDisplay(BOOL bOnDesktop, ULONG cDisplays)
{
    return bOnDesktop && cDisplays > 1;
}

/* The wait for the desktop ends once the pass that took the device's event has run */
static __inline BOOL
EngpRemovalQueryAnswered(BOOL bLeaving, BOOL bEventPending)
{
    return bLeaving && !bEventPending;
}

/* At start the display that registered first joins unless it was saved off the desktop or its monitor is gone */
static __inline BOOL
EngpFirstDisplayJoinsDesktop(BOOL bSaved, DWORD dwSavedAttach, BOOL bKnownNoMonitor)
{
    return (!bSaved || dwSavedAttach != 0) && !bKnownNoMonitor;
}
