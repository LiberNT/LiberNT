/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GetPointerDeviceRects of INVALID_HANDLE_VALUE describes the virtual screen
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define HIMETRIC_PER_INCH 2540

START_TEST(PointerDeviceRects)
{
    DPI_AWARENESS_CONTEXT Previous;
    RECT Device, Display, Virtual, Expected;
    UINT Dpi;
    BOOL Result;

    Previous = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Dpi = GetDpiForSystem();
    ok(Dpi != 0, "no system DPI\n");
    SetRect(&Virtual, GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
            GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN),
            GetSystemMetrics(SM_YVIRTUALSCREEN) + GetSystemMetrics(SM_CYVIRTUALSCREEN));

    SetRectEmpty(&Device);
    SetRectEmpty(&Display);
    SetLastError(0xdeadbeef);
    Result = GetPointerDeviceRects(INVALID_HANDLE_VALUE, &Device, &Display);
    ok(Result, "GetPointerDeviceRects failed %lu\n", GetLastError());
    ok(EqualRect(&Display, &Virtual), "display %s, expected %s\n", wine_dbgstr_rect(&Display), wine_dbgstr_rect(&Virtual));
    if (Dpi != 0)
    {
        SetRect(&Expected, 0, 0, Virtual.right * HIMETRIC_PER_INCH / (LONG)Dpi, Virtual.bottom * HIMETRIC_PER_INCH / (LONG)Dpi);
        ok(EqualRect(&Device, &Expected), "device %s, expected %s\n", wine_dbgstr_rect(&Device), wine_dbgstr_rect(&Expected));
    }

    if (Previous != NULL)
        SetThreadDpiAwarenessContext(Previous);
}
