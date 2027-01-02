/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check the RDP held-drag capture cadence without waiting for timers
 * COPYRIGHT:   Copyright 2026 phsbcode <phsb@nsgpremier.com>
 */

#include <apitest.h>
#include "dragcapture.h"

static void CheckInterval(const DRAG_CAPTURE_STATE *state, ULONGLONG now, BOOL suppressed,
                          BOOL gfx, DWORD expected)
{
    DWORD interval = DragCaptureInterval(state, now, 33, suppressed, gfx);
    ok(interval == expected, "Interval at %llu with suppressed=%d, gfx=%d is %lu, expected %lu\n",
       now, suppressed, gfx, interval, expected);
}

START_TEST(DragCapture)
{
    DRAG_CAPTURE_STATE state = {0};

    DragCaptureMotion(&state, 50, 50, 99, 33);
    CheckInterval(&state, 99, FALSE, TRUE, 33);
    DragCaptureButton(&state, TRUE, 50, 50);
    DragCaptureMotion(&state, 50, 50, 101, 33);
    CheckInterval(&state, 101, FALSE, TRUE, 33);

    DragCaptureMotion(&state, 51, 52, 102, 33);
    CheckInterval(&state, 102, FALSE, FALSE, 8);
    CheckInterval(&state, 103, TRUE, TRUE, 33);
    CheckInterval(&state, 134, FALSE, TRUE, 8);
    CheckInterval(&state, 135, FALSE, TRUE, 33);
    CheckInterval(&state, 200, FALSE, TRUE, 33);
    CheckInterval(&state, 201, FALSE, TRUE, 33);

    DragCaptureMotion(&state, 51, 52, 210, 33);
    CheckInterval(&state, 210, FALSE, TRUE, 33);
    DragCaptureMotion(&state, 52, 54, 211, 33);
    CheckInterval(&state, 211, FALSE, TRUE, 8);
    DragCaptureMotion(&state, 53, 56, 240, 33);
    CheckInterval(&state, 244, FALSE, TRUE, 33);
    state.Retry = TRUE;
    CheckInterval(&state, 244, FALSE, TRUE, 8);
    CheckInterval(&state, 244, FALSE, FALSE, 33);
    CheckInterval(&state, 244, TRUE, TRUE, 33);
    state.Retry = FALSE;
    CheckInterval(&state, 245, FALSE, TRUE, 33);
    state.Retry = TRUE;
    CheckInterval(&state, 338, FALSE, TRUE, 8);
    CheckInterval(&state, 339, FALSE, TRUE, 33);

    DragCaptureButton(&state, FALSE, 53, 56);
    CheckInterval(&state, 340, FALSE, TRUE, 33);
    ok(!state.Retry, "Button release did not clear a pending retry\n");
    DragCaptureButton(&state, TRUE, 53, 56);
    DragCaptureMotion(&state, 54, 57, 350, 5);
    ok(DragCaptureInterval(&state, 350, 5, FALSE, TRUE) == 5, "Increased an already faster cadence\n");
}
