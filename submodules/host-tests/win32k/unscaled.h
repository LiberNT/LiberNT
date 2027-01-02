/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     No thread of a test sees a scaled screen
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "subsystems/win/win32k/win32kfull/dpivirt.h"

ULONG NTAPI W32kGetVirtualDpi(VOID) { return 0; }
VOID NTAPI W32kSetDpiVirtualization(BOOLEAN Enable) { (VOID)Enable; }
ULONG NTAPI W32kCallerVirtualDpi(VOID) { return 0; }
BOOLEAN W32kCurrentThreadDpiUnaware(VOID) { return FALSE; }

__attribute__((weak)) ULONG W32kWindowVirtualDpi(PW32K_WINDOW Window)
{
    (VOID)Window;
    return 0;
}

__attribute__((weak)) LONG W32kWindowMetric(PW32K_WINDOW Window, INT Index)
{
    (VOID)Window;
    return W32kGetSystemMetric(Index);
}

VOID W32kDpiExpandDirty(PW32K_WINDOW TopLevel, const RECT *WindowRect, const RECT *ClientRect, PRECTL Dirty)
{
    (VOID)TopLevel;
    (VOID)WindowRect;
    (VOID)ClientRect;
    (VOID)Dirty;
}

ULONG W32kDpiContentArea(PW32K_WINDOW TopLevel, const RECT *WindowRect, const RECT *ClientRect, PRECT Area, PSIZE Size)
{
    (VOID)TopLevel;
    (VOID)WindowRect;
    (VOID)ClientRect;
    (VOID)Area;
    (VOID)Size;
    return 0;
}
