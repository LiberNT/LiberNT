/*
 * PROJECT:     LiberNT DirectX Diagnostic Tool
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     End a rendering test when a mouse button is pressed outside its window
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

VOID D3DTestClickBegin(PD3DTEST_CLICK Click, const RECT *Window, BOOL Down)
{
    Click->Window = *Window;
    Click->Down = Down;
}

BOOL D3DTestClickOutside(PD3DTEST_CLICK Click, BOOL Down, POINT Cursor)
{
    BOOL Pressed = Down && !Click->Down;

    Click->Down = Down;
    return Pressed && !PtInRect(&Click->Window, Cursor);
}
