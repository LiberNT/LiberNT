/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decide whether the compositor should wait for vertical blank
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#pragma once

/* Present1 already asks for one refresh. On a remote display an extra
 * vblank wait for a short remainder can cost another complete refresh. */
static inline int
DwmShouldWaitForRefresh(unsigned long long elapsed, unsigned long long period, int remote)
{
    return elapsed < period && (!remote || period - elapsed >= period / 4);
}
