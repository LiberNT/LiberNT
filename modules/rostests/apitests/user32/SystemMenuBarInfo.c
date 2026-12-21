/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test GetMenuBarInfo on the system menu, its button, and the menu after its popup is destroyed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define TEST_CLASS L"SystemMenuBarInfo"
#define ICON_CLASS L"SystemMenuBarInfoIcon"

static BOOL QuerySystemMenuBar(HWND Window, LONG Item, MENUBARINFO *Info)
{
    ZeroMemory(Info, sizeof(*Info));
    Info->cbSize = sizeof(*Info);
    return GetMenuBarInfo(Window, OBJID_SYSMENU, Item, Info);
}

static void TestButton(const char *Name, PCWSTR Class, DWORD ExStyle, DWORD Style, HWND Parent, BOOL Button, int Show)
{
    LONG Size = GetSystemMetrics(SM_CYCAPTION) - 1, Edge = ExStyle & WS_EX_CLIENTEDGE ? GetSystemMetrics(SM_CXEDGE) : 0, Item;
    RECT Expected = { 0 }, Client;
    MENUBARINFO Info;
    HWND Window;

    Window = CreateWindowExW(ExStyle, Class, L"Button", Style, 100, 100, 320, 200, Parent, NULL,
                             GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "%s: CreateWindowExW failed: %lu\n", Name, GetLastError());
    if (!Window)
        return;
    if (Show != SW_HIDE)
        ShowWindow(Window, Show);

    if (Button)
    {
        GetClientRect(Window, &Client);
        MapWindowPoints(Window, NULL, (POINT *)&Client, 2);
        InflateRect(&Client, Edge, Edge);
        Expected.left = ExStyle & WS_EX_LAYOUTRTL ? Client.right - Size : Client.left;
        Expected.top = Client.top - ((Style & WS_CAPTION) == WS_CAPTION ? Size + 1 : 0);
        Expected.right = Expected.left + Size;
        Expected.bottom = Expected.top + Size;
    }

    for (Item = 0; Item <= 1; Item++)
    {
        ok(QuerySystemMenuBar(Window, Item, &Info), "%s: GetMenuBarInfo for item %ld failed: %lu\n", Name, Item, GetLastError());
        ok(EqualRect(&Info.rcBar, &Expected), "%s: item %ld is at %s, the button is at %s\n", Name, Item,
           wine_dbgstr_rect(&Info.rcBar), wine_dbgstr_rect(&Expected));
    }
    DestroyWindow(Window);
}

static void TestButtons(void)
{
    static const DWORD Caption = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    WNDCLASSW Class = { 0 };
    HWND Parent;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = TEST_CLASS;
    ok(RegisterClassW(&Class), "RegisterClassW failed: %lu\n", GetLastError());
    Class.lpszClassName = ICON_CLASS;
    Class.hIcon = LoadIconW(NULL, (PCWSTR)IDI_APPLICATION);
    ok(RegisterClassW(&Class), "RegisterClassW failed: %lu\n", GetLastError());

    TestButton("hidden", TEST_CLASS, 0, WS_OVERLAPPEDWINDOW, NULL, TRUE, SW_HIDE);
    TestButton("shown", TEST_CLASS, 0, WS_OVERLAPPEDWINDOW, NULL, TRUE, SW_SHOWNA);
    TestButton("maximized", TEST_CLASS, 0, WS_OVERLAPPEDWINDOW, NULL, TRUE, SW_SHOWMAXIMIZED);
    TestButton("caption", TEST_CLASS, 0, Caption, NULL, TRUE, SW_HIDE);
    TestButton("no frame", TEST_CLASS, 0, WS_POPUP | WS_SYSMENU, NULL, TRUE, SW_HIDE);
    TestButton("border", TEST_CLASS, 0, WS_POPUP | WS_BORDER | WS_SYSMENU, NULL, TRUE, SW_HIDE);
    TestButton("thick frame", TEST_CLASS, 0, WS_POPUP | WS_THICKFRAME | WS_SYSMENU, NULL, TRUE, SW_HIDE);
    TestButton("client edge", TEST_CLASS, WS_EX_CLIENTEDGE, WS_OVERLAPPEDWINDOW, NULL, TRUE, SW_HIDE);
    TestButton("right to left", TEST_CLASS, WS_EX_LAYOUTRTL, WS_OVERLAPPEDWINDOW, NULL, TRUE, SW_HIDE);
    TestButton("tool window", TEST_CLASS, WS_EX_TOOLWINDOW, WS_OVERLAPPEDWINDOW, NULL, FALSE, SW_HIDE);
    TestButton("tool window with an icon", ICON_CLASS, WS_EX_TOOLWINDOW, WS_OVERLAPPEDWINDOW, NULL, FALSE, SW_HIDE);
    TestButton("modal frame", TEST_CLASS, WS_EX_DLGMODALFRAME, Caption, NULL, FALSE, SW_HIDE);
    TestButton("modal frame with an icon", ICON_CLASS, WS_EX_DLGMODALFRAME, Caption, NULL, TRUE, SW_HIDE);

    Parent = CreateWindowExW(0, TEST_CLASS, L"Parent", WS_OVERLAPPEDWINDOW, 50, 60, 600, 400, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Parent != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    TestButton("child", TEST_CLASS, 0, WS_CHILD | WS_OVERLAPPEDWINDOW, Parent, TRUE, SW_HIDE);
    TestButton("child with a client edge", TEST_CLASS, WS_EX_CLIENTEDGE, WS_CHILD | WS_CAPTION | WS_SYSMENU, Parent, TRUE, SW_HIDE);
    DestroyWindow(Parent);

    UnregisterClassW(ICON_CLASS, GetModuleHandleW(NULL));
    UnregisterClassW(TEST_CLASS, GetModuleHandleW(NULL));
}

static void TestMenu(void)
{
    MENUBARINFO Info;
    HMENU Popup, Outer;
    BOOL Ret;
    HWND Window;

    Window = CreateWindowExW(0, L"Static", L"SystemMenuBarInfo", WS_OVERLAPPEDWINDOW,
                             10, 10, 200, 150, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!Window)
        return;

    Popup = GetSystemMenu(Window, FALSE);
    ok(Popup != NULL, "GetSystemMenu failed: %lu\n", GetLastError());

    Ret = QuerySystemMenuBar(Window, 0, &Info);
    ok(Ret, "GetMenuBarInfo for the system menu failed: %lu\n", GetLastError());
    Outer = Info.hMenu;
    ok(Outer != NULL && Outer != Popup, "GetMenuBarInfo returned %p, the popup is %p\n", Outer, Popup);
    ok(GetMenuItemCount(Outer) == 1, "the system menu has %d items\n", GetMenuItemCount(Outer));
    ok(GetSubMenu(Outer, 0) == Popup, "the system menu's item opens %p, the popup is %p\n", GetSubMenu(Outer, 0), Popup);

    Ret = QuerySystemMenuBar(Window, 1, &Info);
    ok(Ret && Info.hMenu == Outer, "GetMenuBarInfo for item 1 returned %d and %p\n", Ret, Info.hMenu);

    SetLastError(0xdeadbeef);
    Ret = QuerySystemMenuBar(Window, 2, &Info);
    ok(!Ret, "GetMenuBarInfo for item 2 of the system menu succeeded\n");
    ok(GetLastError() == 0xdeadbeef, "GetMenuBarInfo for item 2 set the last error to %lu\n", GetLastError());

    ok(DestroyMenu(Popup), "DestroyMenu failed for the popup: %lu\n", GetLastError());
    ok(!IsMenu(Popup), "the popup %p is still a menu\n", Popup);
    Ret = QuerySystemMenuBar(Window, 0, &Info);
    ok(Ret && Info.hMenu == Outer, "after the popup was destroyed GetMenuBarInfo returned %d and %p\n", Ret, Info.hMenu);
    ok(IsMenu(Outer), "the system menu %p is gone with its popup\n", Outer);

    DestroyWindow(Window);
}

static void TestTemplates(void)
{
    HINSTANCE Instance = GetModuleHandleW(NULL);
    CLIENTCREATESTRUCT Client = { NULL, 1 };
    HWND Frame, MdiClient, Child;
    HMENU Menu;

    Frame = CreateWindowExW(0, L"Static", NULL, WS_OVERLAPPEDWINDOW, 0, 0, 400, 300,
                            NULL, NULL, Instance, NULL);
    ok(Frame != NULL, "Create frame failed: %lu\n", GetLastError());
    if (!Frame)
        return;

    Menu = GetSystemMenu(Frame, FALSE);
    ok(Menu && GetMenuState(Menu, SC_CLOSE, MF_BYCOMMAND) != (UINT)-1, "Missing frame close command\n");
    ok(Menu && GetMenuState(Menu, SC_NEXTWINDOW, MF_BYCOMMAND) == (UINT)-1, "Unexpected frame next command\n");

    MdiClient = CreateWindowExW(0, L"MDICLIENT", NULL, WS_CHILD | WS_VISIBLE, 0, 0, 380, 260,
                                Frame, NULL, Instance, &Client);
    ok(MdiClient != NULL, "Create MDI client failed: %lu\n", GetLastError());
    if (MdiClient)
    {
        Child = CreateWindowExW(WS_EX_MDICHILD, L"Static", NULL, WS_CHILD | WS_CAPTION | WS_SYSMENU,
                                0, 0, 200, 150, MdiClient, NULL, Instance, NULL);
        ok(Child != NULL, "Create MDI child failed: %lu\n", GetLastError());
        if (Child)
        {
            Menu = GetSystemMenu(Child, FALSE);
            ok(Menu && GetMenuState(Menu, SC_CLOSE, MF_BYCOMMAND) != (UINT)-1, "Missing MDI close command\n");
            ok(Menu && GetMenuState(Menu, SC_NEXTWINDOW, MF_BYCOMMAND) != (UINT)-1, "Missing MDI next command\n");
        }
    }
    DestroyWindow(Frame);
}

START_TEST(SystemMenuBarInfo)
{
    TestTemplates();
    TestMenu();
    TestButtons();
}
