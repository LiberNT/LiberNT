/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test menus that the program destroys or ends while they are open
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#ifndef MN_SETHMENU
#define MN_SETHMENU 0x01E0
#endif
#ifndef WM_POPUPSYSTEMMENU
#define WM_POPUPSYSTEMMENU 0x0313
#endif

typedef enum
{
    PopupMenu,
    PopupWithSubMenu,
    SystemMenu,
    CaptionMenu,
    TaskbarMenu,
    MenuBar,
    ClickedMenuBar,
    SwitchedMenuBar
} MENU_KIND;

typedef struct
{
    const char *Name;
    MENU_KIND Kind;
    UINT Message;
    BOOL DeleteItem;
} CASE;

static const CASE Cases[] =
{
    { "popup, WM_INITMENUPOPUP", PopupMenu, WM_INITMENUPOPUP },
    { "popup, WM_ENTERIDLE", PopupMenu, WM_ENTERIDLE },
    { "popup, WM_UNINITMENUPOPUP", PopupMenu, WM_UNINITMENUPOPUP },
    { "popup, WM_EXITMENULOOP", PopupMenu, WM_EXITMENULOOP },
    { "popup with a submenu, WM_ENTERIDLE", PopupWithSubMenu, WM_ENTERIDLE },
    { "system menu, WM_ENTERIDLE", SystemMenu, WM_ENTERIDLE },
    { "caption menu, WM_ENTERIDLE", CaptionMenu, WM_ENTERIDLE },
    { "taskbar menu, WM_ENTERIDLE", TaskbarMenu, WM_ENTERIDLE },
    { "menu bar, WM_INITMENUPOPUP", MenuBar, WM_INITMENUPOPUP },
    { "menu bar, WM_ENTERIDLE", MenuBar, WM_ENTERIDLE },
    { "menu bar item, WM_ENTERIDLE", MenuBar, WM_ENTERIDLE, TRUE },
    { "menu bar with the mouse, WM_ENTERIDLE", ClickedMenuBar, WM_ENTERIDLE },
    { "menu bar after the system menu, WM_INITMENUPOPUP", SwitchedMenuBar, WM_INITMENUPOPUP },
    { "menu bar after the system menu, WM_NEXTMENU", SwitchedMenuBar, WM_NEXTMENU },
};

/* What the program does in WM_ENTERIDLE, and the message that waits then */
typedef enum
{
    CallEndMenu,
    SendCancelMode,
    DestroyOwner
} MENU_END;

typedef struct
{
    const char *Name;
    MENU_END End;
    BOOL OtherWindow;
    UINT Message;
    WPARAM Key;
} WAITING;

#define WM_THREADMESSAGE (WM_APP + 2)
#define WM_POSTED        (WM_APP + 1)

static const WAITING WaitingCases[] =
{
    { "EndMenu, thread message", CallEndMenu, FALSE, WM_THREADMESSAGE },
    { "EndMenu, WM_QUIT", CallEndMenu, FALSE, WM_QUIT },
    { "EndMenu, posted message", CallEndMenu, FALSE, WM_POSTED },
    { "EndMenu, key A", CallEndMenu, FALSE, WM_KEYDOWN, 'A' },
    { "EndMenu, arrow down", CallEndMenu, FALSE, WM_KEYDOWN, VK_DOWN },
    { "EndMenu, key for another window", CallEndMenu, TRUE, WM_KEYDOWN, VK_RETURN },
    { "WM_CANCELMODE, thread message", SendCancelMode, FALSE, WM_THREADMESSAGE },
    { "WM_CANCELMODE, WM_QUIT", SendCancelMode, FALSE, WM_QUIT },
    { "DestroyWindow, thread message", DestroyOwner, FALSE, WM_THREADMESSAGE },
    { "DestroyWindow, WM_QUIT", DestroyOwner, FALSE, WM_QUIT },
    { "DestroyWindow, key for another window", DestroyOwner, TRUE, WM_KEYDOWN, VK_RETURN },
};

static const CASE *Current;
static HDESK Desktop;
static HMENU Menu, SubMenu;
static UINT Destroyed, KeysPressed;
static BOOL BarOpen;
static HWND OtherWindow;
static const WAITING *Waiting;
static UINT Commands, Posted;

static BOOL
IsWindowMenu(MENU_KIND Kind)
{
    return Kind == SystemMenu || Kind == CaptionMenu || Kind == TaskbarMenu;
}

static BOOL
IsBar(MENU_KIND Kind)
{
    return Kind == MenuBar || Kind == ClickedMenuBar || Kind == SwitchedMenuBar;
}

static DWORD
Count(void)
{
    return GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
}

static LRESULT CALLBACK
OwnerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_COMMAND)
        Commands++;
    if (Message == WM_POSTED)
        Posted++;
    if (Message == WM_ENTERIDLE && Waiting)
    {
        const WAITING *Case = Waiting;

        Waiting = NULL;
        if (Case->End == DestroyOwner)
            DestroyWindow(Window);
        else if (Case->End == SendCancelMode)
            SendMessageW(Window, WM_CANCELMODE, 0, 0);
        else
            EndMenu();
        if (Case->Message == WM_QUIT)
            PostQuitMessage(7);
        else if (Case->Message == WM_THREADMESSAGE)
            PostThreadMessageW(GetCurrentThreadId(), WM_THREADMESSAGE, 0, 0);
        else
            PostMessageW(Case->OtherWindow ? OtherWindow : Window, Case->Message, Case->Key, 0);
        return 0;
    }
    if (Message == WM_INITMENUPOPUP && (HMENU)wParam == SubMenu)
        BarOpen = TRUE;
    /* The arrow key goes from the system menu to the menu bar, along its items, and back */
    if (Current && Current->Kind == SwitchedMenuBar && Message == WM_ENTERIDLE && !Destroyed && KeysPressed < 5)
    {
        KeysPressed++;
        PostMessageW(Window, WM_KEYDOWN, VK_RIGHT, 0);
        return 0;
    }
    if (Current && Message == Current->Message && !Destroyed && (Current->Kind != SwitchedMenuBar || BarOpen))
    {
        Destroyed++;
        if (IsWindowMenu(Current->Kind))
        {
            DestroyWindow(Window);
            return 0;
        }
        if (Current->DeleteItem)
        {
            ok(DeleteMenu(Menu, 1, MF_BYPOSITION), "%s: DeleteMenu failed with %lu\n", Current->Name, GetLastError());
        }
        else
        {
            if (IsBar(Current->Kind))
                ok(SetMenu(Window, NULL), "%s: SetMenu failed with %lu\n", Current->Name, GetLastError());
            ok(DestroyMenu(Menu), "%s: DestroyMenu failed with %lu\n", Current->Name, GetLastError());
        }
    }
    if (Message == WM_ENTERIDLE)
        EndMenu();
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void
TestCase(const CASE *Case, UINT Round)
{
    DWORD Before = Count(), After;
    HDESK Shown = NULL;
    HWND Window;
    RECT Item;
    MSG Msg;

    /* These menus open only for a window in the foreground */
    if (Case->Kind == TaskbarMenu || Case->Kind == ClickedMenuBar)
    {
        Shown = OpenInputDesktop(0, FALSE, DESKTOP_SWITCHDESKTOP);
        ok(Shown != NULL, "OpenInputDesktop failed with %lu\n", GetLastError());
        ok(SwitchDesktop(Desktop), "SwitchDesktop failed with %lu\n", GetLastError());
    }

    Window = CreateWindowExW(0, L"MenuDestroyedWhileOpen", L"MenuDestroyedWhileOpen", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             0, 0, 200, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "%s: CreateWindowEx failed with %lu\n", Case->Name, GetLastError());

    if (IsWindowMenu(Case->Kind))
    {
        Menu = GetSystemMenu(Window, FALSE);
    }
    else
    {
        Menu = IsBar(Case->Kind) ? CreateMenu() : CreatePopupMenu();
        AppendMenuW(Menu, MF_STRING, 1, L"one");
        if (Case->Kind != PopupMenu)
        {
            SubMenu = CreatePopupMenu();
            AppendMenuW(SubMenu, MF_STRING, 2, L"two");
            InsertMenuW(Menu, Case->Kind == SwitchedMenuBar ? 0 : 1, MF_BYPOSITION | MF_POPUP, (UINT_PTR)SubMenu, L"&more");
        }
    }

    Destroyed = 0;
    KeysPressed = 0;
    BarOpen = FALSE;
    if (IsBar(Case->Kind))
    {
        ok(SetMenu(Window, Menu), "%s: SetMenu failed with %lu\n", Case->Name, GetLastError());
        ok(GetMenuItemRect(Window, Menu, 1, &Item), "%s: GetMenuItemRect failed with %lu\n", Case->Name, GetLastError());
        if (Case->Kind == ClickedMenuBar)
        {
            SetForegroundWindow(Window);
            ok(GetForegroundWindow() == Window, "The window is not in the foreground\n");
        }
        Current = Case;
        if (Case->Kind == ClickedMenuBar)
        {
            POINT Point = { Item.left + 5, Item.top + 5 };

            ok(WindowFromPoint(Point) == Window, "Another window covers the menu bar\n");
            if (WindowFromPoint(Point) == Window)
            {
                SetCursorPos(Point.x, Point.y);
                mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
                mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
                /* The open menu takes the button release, so it only arrives here when the click opened none */
                while (!Destroyed && GetMessageW(&Msg, NULL, 0, 0) && Msg.message != WM_NCLBUTTONUP && Msg.message != WM_LBUTTONUP)
                    DispatchMessageW(&Msg);
            }
        }
        else
            SendMessageW(Window, WM_SYSCOMMAND, SC_KEYMENU, Case->Kind == SwitchedMenuBar ? ' ' : 'm');
    }
    else if (Case->Kind == CaptionMenu)
    {
        Current = Case;
        SendMessageW(Window, WM_CONTEXTMENU, (WPARAM)Window, MAKELPARAM(100, 15));
    }
    else if (Case->Kind == TaskbarMenu)
    {
        SetForegroundWindow(Window);
        ok(GetForegroundWindow() == Window, "The window is not in the foreground\n");
        Current = Case;
        SendMessageW(Window, WM_POPUPSYSTEMMENU, 0, MAKELPARAM(100, 15));
    }
    else
    {
        Current = Case;
        TrackPopupMenu(Menu, 0, 10, 10, 0, Window, NULL);
    }
    Current = NULL;
    ok(Destroyed == 1, "%s: the message did not come\n", Case->Name);
    ok(!IsMenu(Case->DeleteItem ? SubMenu : Menu), "%s: the menu still exists\n", Case->Name);

    if (IsWindowMenu(Case->Kind))
        ok(!IsWindow(Window), "%s: the window still exists\n", Case->Name);
    else
        ok(DestroyWindow(Window), "%s: DestroyWindow failed with %lu\n", Case->Name, GetLastError());

    if (Shown)
    {
        ok(SwitchDesktop(Shown), "SwitchDesktop failed with %lu\n", GetLastError());
        CloseDesktop(Shown);
    }

    After = Count();
    if (Round)
        ok(After == Before, "%s, round %u: %lu objects, before %lu\n", Case->Name, Round, After, Before);
}

static BOOL CALLBACK
CountOpenMenus(HWND Window, LPARAM Parameter)
{
    WCHAR Name[16];

    if (GetClassNameW(Window, Name, _countof(Name)) && !wcscmp(Name, L"#32768") && IsWindowVisible(Window))
        ++*(UINT *)Parameter;
    return TRUE;
}

/* A message that waits when the menu ends is for the program */
static void
TestWaitingMessage(const WAITING *Case, BOOL Bar)
{
    const char *Kind = Bar ? "menu bar" : "popup";
    HMENU Popup = CreatePopupMenu();
    UINT Left = 0, Open = 0;
    HWND Window;
    MSG Msg;

    Menu = Bar ? CreateMenu() : CreatePopupMenu();
    AppendMenuW(Popup, MF_STRING, 2, L"two");
    AppendMenuW(Menu, MF_STRING, 1, L"one");
    AppendMenuW(Menu, MF_POPUP, (UINT_PTR)Popup, L"&more");
    Window = CreateWindowExW(0, L"MenuDestroyedWhileOpen", NULL, WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             0, 0, 200, 200, NULL, Bar ? Menu : NULL, GetModuleHandleW(NULL), NULL);
    OtherWindow = CreateWindowExW(0, L"MenuDestroyedWhileOpen", NULL, WS_OVERLAPPEDWINDOW,
                                  0, 0, 200, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL && OtherWindow != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);

    Commands = Posted = 0;
    Waiting = Case;
    if (Bar)
        SendMessageW(Window, WM_SYSCOMMAND, SC_KEYMENU, 'm');
    else
        TrackPopupMenu(Menu, 0, 10, 10, 0, Window, NULL);
    ok(Waiting == NULL, "%s, %s: WM_ENTERIDLE did not come\n", Kind, Case->Name);
    ok(Posted == 0, "%s, %s: the menu delivered %u posted messages\n", Kind, Case->Name, Posted);
    ok(Commands == 0, "%s, %s: %u commands\n", Kind, Case->Name, Commands);
    EnumThreadWindows(GetCurrentThreadId(), CountOpenMenus, (LPARAM)&Open);
    ok(Open == 0, "%s, %s: %u open menus\n", Kind, Case->Name, Open);

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
    {
        if (Msg.message == Case->Message && (Msg.message == WM_QUIT || Msg.wParam == Case->Key))
            Left++;
    }
    ok(Left == 1, "%s, %s: %u messages left\n", Kind, Case->Name, Left);

    ok(IsWindow(Window) == (Case->End != DestroyOwner), "%s, %s: wrong window state\n", Kind, Case->Name);
    if (Case->End != DestroyOwner)
        DestroyWindow(Window);
    if (!Bar)
        ok(DestroyMenu(Menu), "DestroyMenu failed with %lu\n", GetLastError());
    DestroyWindow(OtherWindow);
}

/* Windows 11 ignores both menus here */
static void
TestMenuWindow(BOOL Other, UINT Round)
{
    DWORD Before = Count(), After;
    HMENU First = CreatePopupMenu(), Second = CreatePopupMenu();
    HWND Popup;

    Popup = CreateWindowExW(0, MAKEINTRESOURCEW(32768), NULL, WS_POPUP, 0, 0, 10, 10, NULL, NULL, GetModuleHandleW(NULL), First);
    ok(Popup != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    ok(DestroyMenu(First), "DestroyMenu failed with %lu\n", GetLastError());
    if (Other)
        SendMessageW(Popup, MN_SETHMENU, (WPARAM)Second, 0);
    else
        ok(DestroyWindow(Popup), "DestroyWindow failed with %lu\n", GetLastError());
    ok(!IsMenu(First), "The first menu still exists\n");
    if (Other)
        ok(DestroyWindow(Popup), "DestroyWindow failed with %lu\n", GetLastError());
    ok(DestroyMenu(Second), "DestroyMenu failed with %lu\n", GetLastError());

    After = Count();
    if (Round)
        ok(After == Before, "menu window, other %d, round %u: %lu objects, before %lu\n", Other, Round, After, Before);
}

START_TEST(MenuDestroyedWhileOpen)
{
    WNDCLASSW Class = { 0 };
    UINT Round, i;

    /* On a desktop of its own, no other program holds a window of the test while it sends a message */
    Desktop = CreateDesktopW(L"MenuDestroyedWhileOpen", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Desktop != NULL, "CreateDesktop failed with %lu\n", GetLastError());
    ok(SetThreadDesktop(Desktop), "SetThreadDesktop failed with %lu\n", GetLastError());

    Class.lpfnWndProc = OwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MenuDestroyedWhileOpen";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed with %lu\n", GetLastError());

    /* The first round also loads what the process keeps */
    for (Round = 0; Round < 3; Round++)
    {
        for (i = 0; i < _countof(Cases); i++)
            TestCase(&Cases[i], Round);
        TestMenuWindow(FALSE, Round);
        TestMenuWindow(TRUE, Round);
    }

    for (i = 0; i < _countof(WaitingCases); i++)
    {
        TestWaitingMessage(&WaitingCases[i], FALSE);
        TestWaitingMessage(&WaitingCases[i], TRUE);
    }
}
