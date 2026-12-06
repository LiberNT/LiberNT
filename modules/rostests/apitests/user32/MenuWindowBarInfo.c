/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test GetMenuBarInfo on the window of a popup menu tracked by another thread
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define CLASSNAME L"MenuWindowBarInfo"
#define WM_QUERY_DONE (WM_APP + 1)

static HWND s_Owner;
static HWND s_MenuWindow;
static HMENU s_Menu;
static HANDLE s_Thread;
static MENUBARINFO s_Info;
static BOOL s_Ret;
static DWORD s_Error;
static BOOL s_ShortRet;
static DWORD s_ShortError;
static WCHAR s_Class[16];

static DWORD WINAPI QueryThread(PVOID Parameter)
{
    MENUBARINFO Info = { sizeof(Info) };

    UNREFERENCED_PARAMETER(Parameter);
    GetClassNameW(s_MenuWindow, s_Class, _countof(s_Class));
    s_Info.cbSize = sizeof(s_Info);
    SetLastError(0xdeadbeef);
    s_Ret = GetMenuBarInfo(s_MenuWindow, OBJID_CLIENT, 0, &s_Info);
    s_Error = GetLastError();

    Info.cbSize = sizeof(Info) - 1;
    SetLastError(0xdeadbeef);
    s_ShortRet = GetMenuBarInfo(s_MenuWindow, OBJID_CLIENT, 0, &Info);
    s_ShortError = GetLastError();

    SendMessageW(s_Owner, WM_QUERY_DONE, 0, 0);
    return 0;
}

static LRESULT CALLBACK
WndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_ENTERIDLE && wParam == MSGF_MENU && !s_Thread)
    {
        s_MenuWindow = (HWND)lParam;
        s_Thread = CreateThread(NULL, 0, QueryThread, NULL, 0, NULL);
        ok(s_Thread != NULL, "CreateThread failed with error %lu\n", GetLastError());
        if (!s_Thread)
            EndMenu();
        return 0;
    }
    if (uMsg == WM_QUERY_DONE)
    {
        EndMenu();
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

START_TEST(MenuWindowBarInfo)
{
    WNDCLASSW wc = { 0 };

    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&wc) != 0, "RegisterClassW failed with error %lu\n", GetLastError());
    s_Owner = CreateWindowW(CLASSNAME, CLASSNAME, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 200, NULL, NULL, wc.hInstance, NULL);
    ok(s_Owner != NULL, "CreateWindowW failed with error %lu\n", GetLastError());
    if (!s_Owner)
        return;

    s_Menu = CreatePopupMenu();
    AppendMenuW(s_Menu, MF_STRING, 100, L"First");
    AppendMenuW(s_Menu, MF_STRING, 101, L"Second");
    SetForegroundWindow(s_Owner);
    TrackPopupMenuEx(s_Menu, TPM_RETURNCMD, 10, 10, s_Owner, NULL);
    ok(s_Thread != NULL, "the menu loop never went idle\n");
    if (s_Thread)
    {
        ok(WaitForSingleObject(s_Thread, INFINITE) == WAIT_OBJECT_0, "the query thread did not end\n");
        CloseHandle(s_Thread);
        ok(!wcscmp(s_Class, L"#32768"), "WM_ENTERIDLE window class is %ls\n", s_Class);
        ok(s_Ret, "GetMenuBarInfo failed with error %lu\n", s_Error);
        ok(s_Info.hMenu == s_Menu, "hMenu is %p, expected %p\n", s_Info.hMenu, s_Menu);
        ok(s_Info.rcBar.right > s_Info.rcBar.left, "empty bar rectangle\n");
        ok(!s_ShortRet, "GetMenuBarInfo succeeded with a short size\n");
        ok(s_ShortError == ERROR_INVALID_PARAMETER, "short size error is %lu\n", s_ShortError);
    }

    DestroyMenu(s_Menu);
    DestroyWindow(s_Owner);
    UnregisterClassW(CLASSNAME, wc.hInstance);
}
