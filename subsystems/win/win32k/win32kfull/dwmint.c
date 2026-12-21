/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Services the desktop compositor calls into the window manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

/* FIXME: whether a process other than the compositor is refused is not measured */
BOOL
APIENTRY
NtUserReleaseDwmHitTestWaiters(VOID)
{
    PAGED_CODE();

    /* No thread waits on the compositor for a hit test: every hit test is answered by the window manager itself */
    return TRUE;
}
