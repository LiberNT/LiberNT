/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Places a desktop smaller than the monitor's mode on the monitor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#pragma once

static __inline RECT
DwmGpuStretchRect(LONG OutputWidth, LONG OutputHeight, LONG Width, LONG Height)
{
    RECT Rect = {0, 0, OutputWidth, OutputHeight};
    LONGLONG Across, Down;

    if (OutputWidth <= 0 || OutputHeight <= 0 || Width <= 0 || Height <= 0)
        return Rect;
    Across = (LONGLONG)OutputWidth * Height;
    Down = (LONGLONG)OutputHeight * Width;
    if (Across > Down)
    {
        LONG Fitted = (LONG)((Down + Height / 2) / Height);

        Rect.left = (OutputWidth - Fitted) / 2;
        Rect.right = Rect.left + Fitted;
    }
    else if (Across < Down)
    {
        LONG Fitted = (LONG)((Across + Width / 2) / Width);

        Rect.top = (OutputHeight - Fitted) / 2;
        Rect.bottom = Rect.top + Fitted;
    }
    return Rect;
}
