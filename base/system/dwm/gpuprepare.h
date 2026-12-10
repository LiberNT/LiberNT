/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decides whether a Direct3D device prepared in the background still fits the primary output
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

static __inline BOOL
DwmGpuPreparedForPrimary(BOOL PrimaryKnown, LUID Primary, LUID PreparedFor)
{
    return PrimaryKnown && Primary.LowPart == PreparedFor.LowPart && Primary.HighPart == PreparedFor.HighPart;
}
