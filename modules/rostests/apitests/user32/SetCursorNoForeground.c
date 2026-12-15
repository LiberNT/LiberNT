/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test a click on an owner window while no window is in the foreground
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"SetCursorNoForeground"

static HDESK s_Desktop;
static BOOL s_ThreadDesktop, s_Made;
static HWND s_Foreground;
static DWORD s_Done;
static HANDLE s_Ready, s_Switched;

typedef VOID (WINAPI *SET_THEME_APP_PROPERTIES)(DWORD);
typedef DWORD (WINAPI *GET_THEME_APP_PROPERTIES)(VOID);

static DWORD WINAPI Clicker(LPVOID Parameter)
{
    HWND Owner, Popup, Top;

    s_ThreadDesktop = SetThreadDesktop(s_Desktop);
    if (!s_ThreadDesktop)
        return 1;

    Owner = CreateWindowExW(0, CLASSNAME, L"owner", WS_OVERLAPPEDWINDOW,
                            0, 0, 300, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
    Popup = Owner ? CreateWindowExW(0, CLASSNAME, L"popup", WS_POPUP | WS_CAPTION,
                                    40, 40, 200, 120, Owner, NULL, GetModuleHandleW(NULL), NULL) : NULL;
    Top = CreateWindowExW(0, CLASSNAME, L"top", WS_OVERLAPPEDWINDOW,
                          80, 80, 200, 120, NULL, NULL, GetModuleHandleW(NULL), NULL);
    s_Made = Owner && Popup && Top;
    if (s_Made)
    {
        ShowWindow(Owner, SW_SHOWNOACTIVATE);
        ShowWindow(Popup, SW_SHOWNOACTIVATE);
        ShowWindow(Top, SW_SHOWNOACTIVATE);
        SetWindowPos(Top, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    SetEvent(s_Ready);
    WaitForSingleObject(s_Switched, 30000);
    if (s_Made)
    {
        s_Foreground = GetForegroundWindow();
        DefWindowProcW(Owner, WM_SETCURSOR, (WPARAM)Owner, MAKELPARAM(HTERROR, WM_LBUTTONDOWN));
    }
    if (Top)
        DestroyWindow(Top);
    if (Owner)
        DestroyWindow(Owner);
    s_Done = 1;
    return 0;
}

START_TEST(SetCursorNoForeground)
{
    WNDCLASSW Class = { 0 };
    HDESK Input;
    HANDLE Thread;
    HMODULE Theme;
    SET_THEME_APP_PROPERTIES SetProperties;
    GET_THEME_APP_PROPERTIES GetProperties;
    DWORD Properties = 0, Wait;

    Theme = LoadLibraryW(L"uxtheme.dll");
    SetProperties = Theme ? (SET_THEME_APP_PROPERTIES)GetProcAddress(Theme, "SetThemeAppProperties") : NULL;
    GetProperties = Theme ? (GET_THEME_APP_PROPERTIES)GetProcAddress(Theme, "GetThemeAppProperties") : NULL;
    if (SetProperties && GetProperties)
    {
        Properties = GetProperties();
        SetProperties(0);
    }

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    Input = OpenInputDesktop(0, FALSE, DESKTOP_SWITCHDESKTOP);
    ok(Input != NULL, "OpenInputDesktop failed: %lu\n", GetLastError());
    s_Desktop = CreateDesktopW(L"SetCursorNoForeground", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(s_Desktop != NULL, "CreateDesktopW failed: %lu\n", GetLastError());
    if (!Input || !s_Desktop)
        return;

    s_Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    s_Switched = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, Clicker, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread)
    {
        Wait = WaitForSingleObject(s_Ready, 30000);
        ok(Wait == WAIT_OBJECT_0, "the windows were not ready: %lu\n", Wait);
        ok(SwitchDesktop(s_Desktop), "SwitchDesktop failed: %lu\n", GetLastError());
        SetEvent(s_Switched);
        Wait = WaitForSingleObject(Thread, 30000);
        ok(Wait == WAIT_OBJECT_0, "WaitForSingleObject returned %lu\n", Wait);
        CloseHandle(Thread);
    }

    ok(SwitchDesktop(Input), "SwitchDesktop back failed: %lu\n", GetLastError());
    ok(s_ThreadDesktop, "SetThreadDesktop failed\n");
    ok(s_Made, "the windows were not created\n");
    ok(s_Done == 1, "the clicking thread did not finish\n");
    ok(s_Foreground == NULL, "foreground window %p on the new desktop\n", s_Foreground);

    CloseHandle(s_Ready);
    CloseHandle(s_Switched);
    ok(CloseDesktop(s_Desktop), "CloseDesktop failed: %lu\n", GetLastError());
    CloseDesktop(Input);
    if (SetProperties && GetProperties)
        SetProperties(Properties);
    UnregisterClassW(CLASSNAME, GetModuleHandleW(NULL));
}
