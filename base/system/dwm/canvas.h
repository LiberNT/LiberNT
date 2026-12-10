/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decides when the composition canvas must follow the virtual desktop
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

static __inline BOOL
DwmCanvasMoved(LONG CanvasW, LONG CanvasH, LONG OriginX, LONG OriginY,
               LONG DesktopW, LONG DesktopH, LONG DesktopX, LONG DesktopY)
{
    return CanvasW != DesktopW || CanvasH != DesktopH || OriginX != DesktopX || OriginY != DesktopY;
}

/* The canvas starts at the virtual desktop's origin, which is left of or above the primary when a display sits there. */
static __inline POINT
DwmCanvasViewportOrigin(LONG OriginX, LONG OriginY)
{
    POINT Viewport;

    Viewport.x = -OriginX;
    Viewport.y = -OriginY;
    return Viewport;
}
