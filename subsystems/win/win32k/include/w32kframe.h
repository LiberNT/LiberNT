/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The frame width rule the window manager and user32 share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The border around the caption and the client area, without WS_EX_CLIENTEDGE. A caption has the sizing border too when
 * there is a padded border, which images older than Windows Vista see folded into the sizing frame */
static __inline LONG
W32kFrameBorderWidth(ULONG Style, ULONG ExStyle, LONG DialogFrame, LONG SizeFrame, LONG PaddedBorder)
{
    LONG Width = 0;

    if ((ExStyle & (WS_EX_STATICEDGE | WS_EX_DLGMODALFRAME)) == WS_EX_STATICEDGE)
        Width = 1;
    else if ((ExStyle & WS_EX_DLGMODALFRAME) || (Style & (WS_THICKFRAME | WS_DLGFRAME)))
        Width = 2;
    if ((Style & (WS_BORDER | WS_DLGFRAME)) || (ExStyle & WS_EX_DLGMODALFRAME))
        Width++;
    if ((Style & WS_THICKFRAME) || ((Style & WS_CAPTION) == WS_CAPTION && PaddedBorder != 0))
        Width += SizeFrame - DialogFrame + PaddedBorder;
    return Width;
}
