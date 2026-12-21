/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The list box of common controls version 6 scrolls a drag with a window timer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

START_TEST(ListBoxScrollTimer)
{
    INITCOMMONCONTROLSEX Init = { sizeof(Init), ICC_STANDARD_CLASSES };
    HMODULE Comctl = NULL;
    HWND ListBox;
    UINT Id, Killed = 0;
    INT i;

    InitCommonControlsEx(&Init);
    ok(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          (LPCWSTR)InitCommonControlsEx, &Comctl),
       "GetModuleHandleExW failed with error %lu\n", GetLastError());

    ListBox = CreateWindowExW(0, WC_LISTBOXW, L"", WS_POPUP | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY,
                              0, 0, 120, 60, NULL, NULL, NULL, NULL);
    ok(ListBox != NULL, "CreateWindowExW failed with error %lu\n", GetLastError());
    if (ListBox == NULL)
        return;
    ok((HMODULE)GetClassLongPtrW(ListBox, GCLP_HMODULE) == Comctl, "the list box class is not the common controls one\n");

    for (i = 0; i < 30; i++)
        SendMessageW(ListBox, LB_ADDSTRING, 0, (LPARAM)L"item");
    SendMessageW(ListBox, LB_SETCURSEL, 0, 0);

    SetCursorPos(10, 5);
    SendMessageW(ListBox, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(10, 5));
    ok(GetCapture() == ListBox, "the list box did not capture the mouse, capture %p\n", GetCapture());
    SetCursorPos(10, 200);
    SendMessageW(ListBox, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(10, 200));
    ok(SendMessageW(ListBox, LB_GETCARETINDEX, 0, 0) > 0, "the drag below the list box did not move the caret\n");

    for (Id = 1; Id <= 0xFFFF; Id++)
    {
        if (KillTimer(ListBox, Id))
            Killed++;
    }
    ok(Killed == 1, "a drag below the list box left %u window timers, expected 1\n", Killed);

    SendMessageW(ListBox, WM_LBUTTONUP, 0, MAKELPARAM(10, 200));
    ok(GetCapture() == NULL, "the list box kept the capture %p\n", GetCapture());
    DestroyWindow(ListBox);
}
