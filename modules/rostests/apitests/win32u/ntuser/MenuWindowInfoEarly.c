/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Ask for the menu of a menu window that is still being created
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../win32nt.h"

static BOOL Asked;

static LRESULT CALLBACK
HookProc(int Code, WPARAM wParam, LPARAM lParam)
{
    MENUBARINFO Info = { sizeof(Info) };
    WCHAR Name[16] = L"";

    if (Code != HCBT_CREATEWND || !GetClassNameW((HWND)wParam, Name, _countof(Name)) || wcscmp(Name, L"#32768"))
        return CallNextHookEx(NULL, Code, wParam, lParam);

    Asked = TRUE;
    SetWindowLongPtrW((HWND)wParam, 0, 0x1234);
    SetLastError(0xdeadbeef);
    ok(!GetMenuBarInfo((HWND)wParam, OBJID_CLIENT, 0, &Info), "GetMenuBarInfo succeeded\n");
    ok(GetLastError() == ERROR_INVALID_MENU_HANDLE, "error %lu\n", GetLastError());
    return 1;
}

START_TEST(MenuWindowInfoEarly)
{
    MENUBARINFO Info = { sizeof(Info) };
    HWND Window;
    HHOOK Hook;

    Window = CreateWindowExW(0, MAKEINTRESOURCEW(32768), L"", WS_POPUP, 0, 0, 50, 50, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "no menu window, error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    ok(!GetMenuBarInfo(Window, OBJID_CLIENT, 0, &Info), "GetMenuBarInfo succeeded without a menu\n");
    ok(GetLastError() == ERROR_INVALID_MENU_HANDLE, "error %lu\n", GetLastError());
    DestroyWindow(Window);

    Hook = SetWindowsHookExW(WH_CBT, HookProc, NULL, GetCurrentThreadId());
    Window = CreateWindowExW(0, MAKEINTRESOURCEW(32768), L"", WS_POPUP, 0, 0, 50, 50, NULL, NULL, NULL, NULL);
    UnhookWindowsHookEx(Hook);
    ok(Asked, "the hook did not see the window\n");
    ok(Window == NULL, "the window was created\n");
}
