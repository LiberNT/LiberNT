/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which DirectComposition window target a detach record names
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */
#pragma once

static __inline BOOL
DwmDCompDetachMatches(ULONG RecordBindingId, ULONGLONG RecordWindow, ULONG RecordTopmost,
                      ULONG TargetBindingId, ULONGLONG TargetWindow, ULONG TargetTopmost)
{
    if (RecordBindingId != 0)
        return TargetBindingId == RecordBindingId;
    return RecordWindow != 0 && TargetWindow == RecordWindow && TargetTopmost == RecordTopmost;
}
