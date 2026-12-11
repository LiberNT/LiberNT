/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Message hooks that hold back the timers and paints of the windows a test marks, or record the size,
 *              paint and show messages they receive
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windef.h>
#include <winbase.h>
#include <winuser.h>
#include <libernt/dwmframe.h>
#include "events.h"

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

LRESULT CALLBACK
RecordEventHook(INT Code, WPARAM wParam, LPARAM lParam)
{
    CWPRETSTRUCT *Msg = (CWPRETSTRUCT *)lParam;
    HWND Root = Code == HC_ACTION ? GetAncestor(Msg->hwnd, GA_ROOT) : NULL;
    ULONG Tag = Root ? (ULONG)(ULONG_PTR)GetPropW(Root, LNT_TEST_EVENT_PROP) : 0;

    if (Tag && (Msg->message == WM_SIZE || Msg->message == WM_ERASEBKGND || Msg->message == WM_PAINT ||
                Msg->message == WM_WINDOWPOSCHANGED))
    {
        HANDLE Mapping = OpenFileMappingW(FILE_MAP_WRITE, FALSE, LNT_TEST_EVENT_MAPPING);
        LNT_TEST_EVENTS *Events = Mapping ? MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, sizeof(*Events)) : NULL;

        if (Events && Events->Count < LNT_TEST_EVENT_MAX)
        {
            Events->Events[Events->Count].Tag = Tag;
            Events->Events[Events->Count].Message = Msg->message;
            Events->Events[Events->Count].Visible = IsWindowVisible(Msg->hwnd);
            Events->Events[Events->Count].Child = Root != Msg->hwnd;
            Events->Events[Events->Count].Held = GetPropW(GetDesktopWindow(), DWM_PROP_COMPOSITION_HOLD) != NULL;
            SetRectEmpty(&Events->Events[Events->Count].Region);
            GetWindowRgnBox(Msg->hwnd, &Events->Events[Events->Count].Region);
            Events->Count++;
        }
        if (Events)
            UnmapViewOfFile(Events);
        if (Mapping)
            CloseHandle(Mapping);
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
