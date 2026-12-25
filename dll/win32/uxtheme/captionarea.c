/*
 * PROJECT:     LiberNT uxtheme.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tells the windows whose client area takes the place of the caption
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "uxthemep.h"
#include <libernt/dwmframe.h>

/* The caption buttons of DWM show through a client area only where the frame is extended below them. */
static BOOL
ThemeDwmButtonsReachClient(HWND hWnd, const WINDOWINFO *wi)
{
    const RECT *Close;
    ULONG_PTR Extended;
    PWND_DATA Data;

    if (!ThemeDwmHasCaptionButtons(hWnd, wi))
        return FALSE;
    if (wi->dwExStyle & WS_EX_NOREDIRECTIONBITMAP)
        return TRUE;
    Extended = (ULONG_PTR)GetPropW(hWnd, DWM_PROP_BACKDROP_NC_EXTEND);
    if (Extended <= 1 || !GetPropW(hWnd, DWM_PROP_FRAME_ALPHA))
        return FALSE;
    Data = ThemeGetWndData(hWnd);
    if (!Data)
        return FALSE;
    Close = &Data->rcCaptionButtons[CLOSEBUTTON];
    ASSERT(!IsRectEmpty(Close));
    return (LONGLONG)(wi->rcClient.top - wi->rcWindow.top) + (LONGLONG)(Extended - 1) >= Close->bottom;
}

BOOL
ThemeHasCustomCaptionInset(HWND hWnd, const WINDOWINFO *wi)
{
    return !(wi->dwStyle & WS_MINIMIZE) &&
           wi->rcClient.top - wi->rcWindow.top <= (LONG)wi->cyWindowBorders &&
           !ThemeDwmButtonsReachClient(hWnd, wi);
}
