/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Hook procedure that UipiHooks installs as a global hook
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>

static LONG KeyboardCalls[2];

LRESULT CALLBACK UipiKeyboardProc(int Code, WPARAM wParam, LPARAM lParam)
{
    if (Code == HC_ACTION && !(lParam & 0x80000000))
    {
        if (wParam == VK_F22)
            InterlockedIncrement(&KeyboardCalls[0]);
        else if (wParam == VK_F24)
            InterlockedIncrement(&KeyboardCalls[1]);
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

LONG WINAPI UipiKeyboardCalls(BOOL Child)
{
    return KeyboardCalls[Child ? 1 : 0];
}
