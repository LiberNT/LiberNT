/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test a click on a menu bar that WM_INITMENU rebuilds, and the popup window GetMenuBarInfo reports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static BOOL Rebuild;
static HMENU Popup;
static UINT Idles, Uninits, Selects, Sizes;
static HWND IdleWindow, IdleBarWindow, UninitBarWindow, EndBarWindow;

static void
FillBar(HMENU Bar)
{
    AppendMenuW(Bar, MF_POPUP, (UINT_PTR)Popup, L"First");
    AppendMenuW(Bar, MF_STRING, 100, L"Second");
}

static HWND
BarPopupWindow(HWND Window)
{
    MENUBARINFO Info;

    Info.cbSize = sizeof(Info);
    ok(GetMenuBarInfo(Window, OBJID_MENU, 1, &Info), "GetMenuBarInfo failed, error %lu\n", GetLastError());
    ok(Info.hMenu == GetMenu(Window), "menu %p, expected %p\n", Info.hMenu, GetMenu(Window));
    return Info.hwndMenu;
}

static LRESULT CALLBACK
WindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    HMENU Bar;
    RECT Rect;

    switch (Message)
    {
        case WM_INITMENU:
            if (Rebuild)
            {
                Bar = GetMenu(Window);
                while (GetMenuItemCount(Bar) > 0)
                    RemoveMenu(Bar, 0, MF_BYPOSITION);
                FillBar(Bar);
                Sizes = 0;
            }
            return 0;
        case WM_NCCALCSIZE:
            Sizes++;
            break;
        case WM_MENUSELECT:
            if ((HMENU)lParam == GetMenu(Window) && HIWORD(wParam) != 0xFFFF)
            {
                Selects++;
                ok(GetMenuItemRect(Window, (HMENU)lParam, LOWORD(wParam), &Rect), "GetMenuItemRect failed\n");
                ok(!IsRectEmpty(&Rect), "item %u has no place\n", LOWORD(wParam));
                ok(Sizes == 0, "%u WM_NCCALCSIZE\n", Sizes);
            }
            return 0;
        case WM_ENTERIDLE:
            if (Idles++ == 0)
            {
                IdleWindow = (HWND)lParam;
                IdleBarWindow = BarPopupWindow(Window);
                ok(EndMenu(), "EndMenu failed, error %lu\n", GetLastError());
            }
            return 0;
        case WM_UNINITMENUPOPUP:
            if (Uninits++ == 0)
                UninitBarWindow = BarPopupWindow(Window);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

START_TEST(RebuiltMenuBar)
{
    WNDCLASSW Class = {0};
    HWND Window;
    HMENU Bar;
    POINT Cursor;
    RECT Rect;
    MSG Message;
    UINT i;

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"RebuiltMenuBar";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    Popup = CreatePopupMenu();
    AppendMenuW(Popup, MF_STRING, 200, L"Item");
    Bar = CreateMenu();
    FillBar(Bar);
    Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"Bar", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 300,
                             200, NULL, Bar, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Window == NULL)
        return;

    GetCursorPos(&Cursor);
    for (i = 0; i < 2; i++)
    {
        Rebuild = (i == 1);
        Idles = Uninits = Selects = Sizes = 0;
        IdleWindow = IdleBarWindow = UninitBarWindow = NULL;
        ok(GetMenuItemRect(Window, Bar, 0, &Rect), "%u: GetMenuItemRect failed, error %lu\n", i, GetLastError());
        ok(BarPopupWindow(Window) == NULL, "%u: a popup window before the menu\n", i);

        /* Far enough from the first click not to be a double click */
        SetCursorPos(i == 0 ? Rect.left + 5 : Rect.right - 5, Rect.top + 5);
        mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
        ok(GetMessageW(&Message, NULL, WM_NCLBUTTONDOWN, WM_NCLBUTTONDOWN) > 0, "%u: no WM_NCLBUTTONDOWN\n", i);
        ok(Message.hwnd == Window && Message.wParam == HTMENU, "%u: window %p, hit %Iu\n", i, Message.hwnd, Message.wParam);
        DispatchMessageW(&Message);
        mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);

        ok(Selects != 0, "%u: no item was selected\n", i);
        ok(Idles != 0, "%u: the menu did not open\n", i);
        ok(Uninits == 1, "%u: %u popups closed\n", i, Uninits);
        ok(IdleWindow != NULL, "%u: no popup window\n", i);
        ok(IdleBarWindow == IdleWindow, "%u: popup window %p, expected %p\n", i, IdleBarWindow, IdleWindow);
        ok(UninitBarWindow == IdleWindow, "%u: popup window %p at the end, expected %p\n", i, UninitBarWindow, IdleWindow);
        EndBarWindow = BarPopupWindow(Window);
        ok(EndBarWindow == NULL, "%u: popup window %p after the menu\n", i, EndBarWindow);
    }

    SetCursorPos(Cursor.x, Cursor.y);
    DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
