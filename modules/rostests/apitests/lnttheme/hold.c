/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Message hook that holds back the timers and paints of the windows a test marks
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windef.h>
#include <winbase.h>
#include <winuser.h>

LRESULT CALLBACK
HoldMessagesHook(INT Code, WPARAM wParam, LPARAM lParam)
{
    MSG *Msg = (MSG *)lParam;

    if (Code == HC_ACTION && wParam == PM_REMOVE && Msg->hwnd &&
        ((Msg->message == WM_TIMER && GetPropW(Msg->hwnd, L"LiberNT.Test.HoldTimers")) ||
         (Msg->message == WM_PAINT && GetPropW(Msg->hwnd, L"LiberNT.Test.HoldPaint"))))
    {
        Msg->message = WM_NULL;
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

BOOL WINAPI
DllMain(HINSTANCE hInstance, DWORD Reason, LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(hInstance);
    return TRUE;
}
