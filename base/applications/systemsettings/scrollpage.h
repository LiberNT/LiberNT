/*
 * PROJECT:     LiberNT System Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Scrolling a page together with the controls on it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#pragma once

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Where a control belongs after the scroll, in client coordinates; it is clipped to the page and hidden outside of it */
typedef struct _SCROLL_CHILD
{
    HWND Window;
    RECT Place;
} SCROLL_CHILD;

/* Moves what the page shows up by the distance, or down if it is negative, and paints what comes into view. While more
 * steps follow, the controls that stay out of view wait; focus and other programs need their place once the page stops. */
void
SettingsScrollPage(HWND Window, const RECT *Page, int Distance, const SCROLL_CHILD *Children, UINT Count, BOOL More);

#ifdef __cplusplus
}
#endif
