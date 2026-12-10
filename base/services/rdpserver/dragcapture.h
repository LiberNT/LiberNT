/*
 * PROJECT:     LiberNT RDP console server
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Capture cadence during a held mouse drag
 * COPYRIGHT:   Copyright 2026 phsbcode <phsb@nsgpremier.com>
 */

#pragma once

#include <windows.h>

#define DRAG_CAPTURE_INTERVAL 8

typedef struct DRAG_CAPTURE_STATE
{
    BOOL ButtonDown, Retry;
    UINT16 X, Y;
    ULONGLONG LastMove, BoostUntil;
} DRAG_CAPTURE_STATE;

static inline void DragCaptureButton(DRAG_CAPTURE_STATE *state, BOOL down, UINT16 x, UINT16 y)
{
    state->ButtonDown = down;
    state->X = x;
    state->Y = y;
    state->LastMove = 0;
    state->BoostUntil = 0;
    state->Retry = FALSE;
}

static inline void DragCaptureMotion(DRAG_CAPTURE_STATE *state, UINT16 x, UINT16 y,
                                      ULONGLONG now, DWORD normal)
{
    if (!state->ButtonDown || (x == state->X && y == state->Y)) return;

    if (!state->LastMove || now - state->LastMove >= 3 * (ULONGLONG)normal)
        state->BoostUntil = now + normal;
    state->LastMove = now;
    state->X = x;
    state->Y = y;
}

static inline DWORD DragCaptureInterval(const DRAG_CAPTURE_STATE *state, ULONGLONG now,
                                        DWORD normal, BOOL suppressed, BOOL gfx)
{
    if (suppressed) return normal;
    if (now < state->BoostUntil)
        return min(normal, DRAG_CAPTURE_INTERVAL);
    if (state->Retry && gfx && state->ButtonDown && state->LastMove &&
        now - state->LastMove < 3 * (ULONGLONG)normal)
        return min(normal, DRAG_CAPTURE_INTERVAL);
    return normal;
}
