/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a menu stops counting when its thread ended while the menu was open
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef enum
{
    PopupOpen,
    PopupWithSubMenuOpen,
    SystemMenuOpen
} OPEN_MENU;

typedef struct
{
    OPEN_MENU Kind;
    HMENU Menu;
    HANDLE Shown;
} OPENER;

static HDESK Desktop;

static const char *Names[] = { "popup", "popup with a submenu", "system menu" };

static DWORD
Count(void)
{
    return GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
}

static LRESULT CALLBACK
OwnerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    /* The thread never leaves this call, so it always ends with its menu open */
    if (Message == WM_ENTERIDLE && wParam == MSGF_MENU)
    {
        SetEvent((HANDLE)GetWindowLongPtrW(Window, GWLP_USERDATA));
        WaitForSingleObject(GetCurrentThread(), INFINITE);
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD WINAPI
OpenerThread(PVOID Parameter)
{
    OPENER *Opener = Parameter;
    HMENU Menu = Opener->Menu;
    HWND Window;

    ok(SetThreadDesktop(Desktop), "SetThreadDesktop failed with %lu\n", GetLastError());
    Window = CreateWindowExW(0, L"MenuOfEndedThread", L"MenuOfEndedThread", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             0, 0, 200, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
    SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)Opener->Shown);
    if (Opener->Kind == SystemMenuOpen)
        Menu = GetSystemMenu(Window, FALSE);
    TrackPopupMenu(Menu, 0, 10, 10, 0, Window, NULL);
    return 0;
}

static void
TestKind(OPEN_MENU Kind, UINT Round)
{
    OPENER Opener = { Kind, NULL, CreateEventW(NULL, FALSE, FALSE, NULL) };
    HANDLE Handles[2];
    DWORD Before = Count(), After;

    if (Kind != SystemMenuOpen)
    {
        Opener.Menu = CreatePopupMenu();
        AppendMenuW(Opener.Menu, MF_STRING, 1, L"one");
        if (Kind == PopupWithSubMenuOpen)
        {
            HMENU SubMenu = CreatePopupMenu();

            AppendMenuW(SubMenu, MF_STRING, 2, L"two");
            AppendMenuW(Opener.Menu, MF_POPUP, (UINT_PTR)SubMenu, L"more");
        }
    }

    Handles[0] = Opener.Shown;
    Handles[1] = CreateThread(NULL, 0, OpenerThread, &Opener, 0, NULL);
    ok(WaitForMultipleObjects(2, Handles, FALSE, INFINITE) == WAIT_OBJECT_0, "%s: the menu did not open\n", Names[Kind]);
    ok(TerminateThread(Handles[1], 0), "%s: TerminateThread failed with %lu\n", Names[Kind], GetLastError());
    ok_long(WaitForSingleObject(Handles[1], INFINITE), WAIT_OBJECT_0);

    if (Opener.Menu)
    {
        ok(IsMenu(Opener.Menu), "%s: the menu went with the thread\n", Names[Kind]);
        ok(DestroyMenu(Opener.Menu), "%s: DestroyMenu failed with %lu\n", Names[Kind], GetLastError());
        ok(!IsMenu(Opener.Menu), "%s: the menu still exists\n", Names[Kind]);
    }
    After = Count();
    if (Round)
        ok(After == Before, "%s, round %u: %lu objects, before %lu\n", Names[Kind], Round, After, Before);

    CloseHandle(Handles[1]);
    CloseHandle(Opener.Shown);
}

START_TEST(MenuOfEndedThread)
{
    WNDCLASSW Class = { 0 };
    UINT Round, Kind;

    /* On a desktop of its own, no other program holds a window of the test while it sends a message */
    Desktop = CreateDesktopW(L"MenuOfEndedThread", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Desktop != NULL, "CreateDesktop failed with %lu\n", GetLastError());
    ok(SetThreadDesktop(Desktop), "SetThreadDesktop failed with %lu\n", GetLastError());

    Class.lpfnWndProc = OwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MenuOfEndedThread";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed with %lu\n", GetLastError());

    /* The first round also loads what the process keeps */
    for (Round = 0; Round < 3; Round++)
        for (Kind = PopupOpen; Kind <= SystemMenuOpen; Kind++)
            TestKind(Kind, Round);
}
