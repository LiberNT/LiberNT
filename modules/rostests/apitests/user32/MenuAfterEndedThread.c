/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that EndMenu ends a menu after another thread ended with its menu open
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define WM_AFTER_END (WM_USER + 1)

typedef enum
{
    PopupOpen,
    MenuBarOpen
} OPEN_MENU;

typedef struct
{
    OPEN_MENU Kind;
    BOOL Ends;
    HANDLE Shown;
    HMENU Menu;
    BOOL Tracking;
    UINT Idle;
    UINT Handled;
    BOOL HandledInMenu;
} OPENER;

static HDESK Desktop;

static const char *Names[] = { "popup", "menu bar" };

static LRESULT CALLBACK
OwnerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    OPENER *Opener = (OPENER *)GetWindowLongPtrW(Window, GWLP_USERDATA);

    if (Message == WM_ENTERIDLE && wParam == MSGF_MENU)
    {
        Opener->Idle++;
        if (!Opener->Ends)
        {
            SetEvent(Opener->Shown);
            WaitForSingleObject(GetCurrentThread(), INFINITE);
        }
        if (Opener->Idle == 1)
        {
            ok(EndMenu(), "EndMenu failed with %lu\n", GetLastError());
            /* This message wakes a menu that EndMenu did not reach */
            ok(PostMessageW(Window, WM_AFTER_END, 0, 0), "PostMessage failed with %lu\n", GetLastError());
        }
        return 0;
    }
    if (Message == WM_AFTER_END)
    {
        Opener->Handled++;
        Opener->HandledInMenu = Opener->Tracking;
        EndMenu();
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD WINAPI
OpenerThread(PVOID Parameter)
{
    OPENER *Opener = Parameter;
    HMENU Bar = NULL;
    HWND Window;
    MSG Message;

    ok(SetThreadDesktop(Desktop), "SetThreadDesktop failed with %lu\n", GetLastError());
    Opener->Menu = CreatePopupMenu();
    ok(AppendMenuW(Opener->Menu, MF_STRING, 1, L"one"), "AppendMenu failed with %lu\n", GetLastError());
    if (Opener->Kind == MenuBarOpen)
    {
        Bar = CreateMenu();
        ok(AppendMenuW(Bar, MF_POPUP, (UINT_PTR)Opener->Menu, L"&File"), "AppendMenu failed with %lu\n", GetLastError());
    }
    Window = CreateWindowExW(0, L"MenuAfterEndedThread", L"MenuAfterEndedThread", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             0, 0, 200, 200, NULL, Bar, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindow failed with %lu\n", GetLastError());
    SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)Opener);

    Opener->Tracking = TRUE;
    if (Opener->Kind == MenuBarOpen)
        SendMessageW(Window, WM_SYSCOMMAND, SC_KEYMENU, 'f');
    else
        TrackPopupMenu(Opener->Menu, 0, 10, 10, 0, Window, NULL);
    Opener->Tracking = FALSE;

    while (Opener->Idle && !Opener->Handled && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    DestroyWindow(Window);
    if (Opener->Kind == PopupOpen)
        DestroyMenu(Opener->Menu);
    return 0;
}

static void
KillWithMenu(OPEN_MENU Kind)
{
    OPENER Opener = { Kind, FALSE, CreateEventW(NULL, FALSE, FALSE, NULL) };
    HANDLE Handles[2] = { Opener.Shown, CreateThread(NULL, 0, OpenerThread, &Opener, 0, NULL) };

    ok(WaitForMultipleObjects(2, Handles, FALSE, INFINITE) == WAIT_OBJECT_0, "%s: the menu did not open\n", Names[Kind]);
    ok(TerminateThread(Handles[1], 0), "%s: TerminateThread failed with %lu\n", Names[Kind], GetLastError());
    ok_long(WaitForSingleObject(Handles[1], INFINITE), WAIT_OBJECT_0);
    if (Kind == PopupOpen)
        ok(DestroyMenu(Opener.Menu), "DestroyMenu failed with %lu\n", GetLastError());
    CloseHandle(Handles[1]);
    CloseHandle(Opener.Shown);
}

static void
EndOwnMenu(const char *After, OPEN_MENU Kind)
{
    OPENER Opener = { Kind, TRUE };
    HANDLE Thread = CreateThread(NULL, 0, OpenerThread, &Opener, 0, NULL);

    ok_long(WaitForSingleObject(Thread, INFINITE), WAIT_OBJECT_0);
    ok(Opener.Idle == 1, "%s after %s: %u idle messages\n", Names[Kind], After, Opener.Idle);
    ok(Opener.Handled == 1, "%s after %s: %u messages handled\n", Names[Kind], After, Opener.Handled);
    ok(!Opener.HandledInMenu, "%s after %s: EndMenu did not end the menu\n", Names[Kind], After);
    CloseHandle(Thread);
}

START_TEST(MenuAfterEndedThread)
{
    WNDCLASSW Class = { 0 };
    UINT Killed, Kind;

    Desktop = CreateDesktopW(L"MenuAfterEndedThread", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Desktop != NULL, "CreateDesktop failed with %lu\n", GetLastError());
    ok(SetThreadDesktop(Desktop), "SetThreadDesktop failed with %lu\n", GetLastError());

    Class.lpfnWndProc = OwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MenuAfterEndedThread";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed with %lu\n", GetLastError());

    EndOwnMenu("nothing", PopupOpen);
    EndOwnMenu("nothing", MenuBarOpen);
    for (Killed = PopupOpen; Killed <= MenuBarOpen; Killed++)
    {
        for (Kind = PopupOpen; Kind <= MenuBarOpen; Kind++)
        {
            KillWithMenu(Killed);
            EndOwnMenu(Names[Killed], Kind);
        }
    }
}
