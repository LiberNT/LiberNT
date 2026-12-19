/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The screen rectangle the window manager lays windows out on
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "eng/engfullp.h"
#include "screen.h"

VOID
W32kGetScreenRect(
    _Out_ PRECT Rect)
{
    PW32K_PDEV Pdev = W32kGetPrimaryPdev();

    Rect->left = 0;
    Rect->top = 0;
    if (Pdev != NULL && Pdev->GdiInfo.ulHorzRes != 0 && Pdev->GdiInfo.ulVertRes != 0)
    {
        Rect->right = (LONG)Pdev->GdiInfo.ulHorzRes;
        Rect->bottom = (LONG)Pdev->GdiInfo.ulVertRes;
        return;
    }

    /* FIXME: no display yet; the desktop takes the default mode size until one starts */
    Rect->right = 1024;
    Rect->bottom = 768;
}
