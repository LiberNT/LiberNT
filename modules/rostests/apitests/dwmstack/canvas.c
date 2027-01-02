/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests when the compositor rebuilds its canvas for a new desktop layout
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <apitest.h>
#include <windows.h>
#include "dwm/canvas.h"

START_TEST(canvas)
{
    ok_int(DwmCanvasMoved(4480, 2160, 0, 0, 4480, 2160, 0, 0), FALSE);
    ok_int(DwmCanvasMoved(4480, 2160, 0, 0, 4480, 2160, -640, 0), TRUE);
    ok_int(DwmCanvasMoved(4480, 2160, -640, 0, 4480, 2160, 0, 0), TRUE);
    ok_int(DwmCanvasMoved(4480, 2160, 0, 0, 4480, 2160, 0, -1080), TRUE);
    ok_int(DwmCanvasMoved(640, 480, 0, 0, 4480, 2160, 0, 0), TRUE);
    ok_int(DwmCanvasMoved(4480, 2160, 0, 0, 3840, 2160, 0, 0), TRUE);
    ok_int(DwmCanvasMoved(3840, 2160, 0, 0, 3840, 2400, 0, 0), TRUE);

    {
        POINT Viewport = DwmCanvasViewportOrigin(-1920, 0);
        ok(Viewport.x == 1920 && Viewport.y == 0, "a display left of the primary moves the primary right in the canvas: %ld,%ld\n", Viewport.x, Viewport.y);
        Viewport = DwmCanvasViewportOrigin(0, -1080);
        ok(Viewport.x == 0 && Viewport.y == 1080, "a display above the primary moves it down: %ld,%ld\n", Viewport.x, Viewport.y);
        Viewport = DwmCanvasViewportOrigin(0, 0);
        ok(Viewport.x == 0 && Viewport.y == 0, "a primary at the canvas origin stays: %ld,%ld\n", Viewport.x, Viewport.y);
    }

    ok_int(DwmOutputsChanged(L"\\\\.\\DISPLAY1", L"\\\\.\\DISPLAY1", 1, 1, 0, 0), FALSE);
    ok_int(DwmOutputsChanged(L"\\\\.\\DISPLAY1", L"\\\\.\\display1", 2, 2, 0, 0), FALSE);
    ok(DwmOutputsChanged(L"\\\\.\\DISPLAY1", L"\\\\.\\DISPLAY1", 1, 2, 0, 0), "a display that duplicates the main one left the outputs as they were\n");
    ok(DwmOutputsChanged(L"\\\\.\\DISPLAY1", L"\\\\.\\DISPLAY1", 2, 1, 0, 0), "a duplicate that left the desktop left the outputs as they were\n");
    ok(DwmOutputsChanged(L"\\\\.\\DISPLAY1", L"\\\\.\\DISPLAY1", 2, 2, 0, DMDO_180 << 2), "a display turned upside down left the outputs as they were\n");
    ok(DwmOutputsChanged(L"\\\\.\\DISPLAY1", L"\\\\.\\DISPLAY2", 2, 2, 0, 0), "another main display left the outputs as they were\n");
}
