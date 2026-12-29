/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A module that uses the button menu helper, loaded and unloaded by the second click test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <libernt/buttonmenu.h>

__declspec(dllexport)
VOID WINAPI
LntSkipFromModule(const RECT *Button)
{
    LntSkipButtonPress(Button);
}

__declspec(dllexport)
BOOL WINAPI
LntSkipPendingFromModule(VOID)
{
    return LntSkipGet(LNT_SKIP_HOOK) != NULL;
}
