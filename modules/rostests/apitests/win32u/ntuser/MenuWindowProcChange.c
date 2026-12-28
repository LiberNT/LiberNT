/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Track a popup menu whose window gets another window procedure while it is created
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../win32nt.h"

enum { UNCHANGED, REPLACED, FORWARDED, MODES };

static HMENU Menu;
static HWND MenuWindow;
static WNDPROC MenuProc;
static UINT Mode, Opened;

static LRESULT CALLBACK
ForwardProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    return CallWindowProcW(MenuProc, Window, Message, wParam, lParam);
}

static LRESULT CALLBACK
OwnerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_INITMENUPOPUP)
    {
        Opened++;
        EndMenu();
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static LRESULT CALLBACK
HookProc(int Code, WPARAM wParam, LPARAM lParam)
{
    HWND Window = (HWND)wParam;
    WCHAR Name[16] = L"";

    if (Code == HCBT_CREATEWND && GetClassNameW(Window, Name, _countof(Name)) && !wcscmp(Name, L"#32768"))
    {
        MenuWindow = Window;
        SetLastError(0xdeadbeef);
        ok(SetWindowLongPtrW(Window, 0, 0) == 0, "mode %u: the first extra bytes are not 0\n", Mode);
        ok(GetLastError() == ERROR_ACCESS_DENIED, "mode %u: error %lu\n", Mode, GetLastError());
        if (Mode == REPLACED)
            SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)DefWindowProcW);
        else if (Mode == FORWARDED)
            MenuProc = (WNDPROC)SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)ForwardProc);
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

START_TEST(MenuWindowProcChange)
{
    static const UINT Order[] = { UNCHANGED, FORWARDED, REPLACED };
    WNDCLASSW Class = { 0 };
    HWND Owner;
    HHOOK Hook;
    UINT i;

    Class.lpfnWndProc = OwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MenuWindowProcChange";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed with error %lu\n", GetLastError());
    Owner = CreateWindowExW(0, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0, 50, 50, NULL, NULL, Class.hInstance, NULL);
    ok(Owner != NULL, "no window, error %lu\n", GetLastError());
    SetForegroundWindow(Owner);
    Menu = CreatePopupMenu();
    AppendMenuW(Menu, MF_STRING, 1, L"item");

    for (i = 0; i < _countof(Order); i++)
    {
        Mode = Order[i];
        MenuWindow = NULL;
        Opened = 0;
        Hook = SetWindowsHookExW(WH_CBT, HookProc, NULL, GetCurrentThreadId());
        ok(TrackPopupMenuEx(Menu, TPM_RETURNCMD, 10, 10, Owner, NULL) == 0, "mode %u: an item was chosen\n", Mode);
        UnhookWindowsHookEx(Hook);
        ok(MenuWindow != NULL, "mode %u: no menu window\n", Mode);
        ok(!IsWindow(MenuWindow), "mode %u: the menu window is left\n", Mode);
        ok(Opened == (Mode != REPLACED), "mode %u: the menu opened %u times\n", Mode, Opened);
    }
    DestroyMenu(Menu);
    DestroyWindow(Owner);
}
