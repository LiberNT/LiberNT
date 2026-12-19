/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the frame of an MDI child painted while no window is in the foreground
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define FRAMECLASS L"NcPaintNoForegroundFrame"
#define CHILDCLASS L"NcPaintNoForegroundChild"

static HDESK s_Desktop;
static BOOL s_ThreadDesktop, s_Made;
static HWND s_Foreground, s_Active;
static LRESULT s_Painted = -1, s_PaintedTop = -1;
static DWORD s_Done;
static HANDLE s_Ready, s_Switched;

typedef VOID (WINAPI *SET_THEME_APP_PROPERTIES)(DWORD);
typedef DWORD (WINAPI *GET_THEME_APP_PROPERTIES)(VOID);

static LRESULT CALLBACK ChildProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    return DefMDIChildProcW(hWnd, Msg, wParam, lParam);
}

static DWORD WINAPI Painter(LPVOID Parameter)
{
    CLIENTCREATESTRUCT Client = { NULL, 1 };
    HWND Frame, MdiClient, Child, Top;

    s_ThreadDesktop = SetThreadDesktop(s_Desktop);
    if (!s_ThreadDesktop)
        return 1;

    Frame = CreateWindowExW(0, FRAMECLASS, L"frame", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            0, 0, 400, 300, NULL, NULL, GetModuleHandleW(NULL), NULL);
    MdiClient = Frame ? CreateWindowExW(0, L"MDICLIENT", NULL, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
                                        0, 0, 380, 260, Frame, NULL, GetModuleHandleW(NULL), &Client) : NULL;
    Child = MdiClient ? CreateWindowExW(WS_EX_MDICHILD, CHILDCLASS, L"child",
                                        WS_CHILD | WS_VISIBLE | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME,
                                        10, 10, 200, 150, MdiClient, NULL, GetModuleHandleW(NULL), NULL) : NULL;
    Top = CreateWindowExW(0, FRAMECLASS, L"top", WS_OVERLAPPEDWINDOW,
                          50, 50, 200, 150, NULL, NULL, GetModuleHandleW(NULL), NULL);
    s_Made = Frame && MdiClient && Child && Top;
    if (s_Made)
    {
        ShowWindow(Frame, SW_SHOWNOACTIVATE);
        ShowWindow(Top, SW_SHOWNOACTIVATE);
    }
    SetEvent(s_Ready);
    WaitForSingleObject(s_Switched, 30000);
    if (s_Made)
    {
        s_Foreground = GetForegroundWindow();
        s_Active = GetActiveWindow();
        s_Painted = DefWindowProcW(Child, WM_NCPAINT, 1, 0);
        s_PaintedTop = DefWindowProcW(Top, WM_NCPAINT, 1, 0);
    }
    if (Top)
        DestroyWindow(Top);
    if (Frame)
        DestroyWindow(Frame);
    s_Done = 1;
    return 0;
}

START_TEST(NcPaintNoForeground)
{
    WNDCLASSW Class = { 0 };
    HDESK Input;
    HANDLE Thread;
    HMODULE Theme;
    SET_THEME_APP_PROPERTIES SetProperties;
    GET_THEME_APP_PROPERTIES GetProperties;
    DWORD Properties = 0;
    DWORD Wait;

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
    Class.lpszClassName = FRAMECLASS;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());
    Class.lpfnWndProc = ChildProc;
    Class.lpszClassName = CHILDCLASS;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    Input = OpenInputDesktop(0, FALSE, DESKTOP_SWITCHDESKTOP);
    ok(Input != NULL, "OpenInputDesktop failed: %lu\n", GetLastError());
    s_Desktop = CreateDesktopW(L"NcPaintNoForeground", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(s_Desktop != NULL, "CreateDesktopW failed: %lu\n", GetLastError());
    if (!Input || !s_Desktop)
        return;

    s_Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    s_Switched = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, Painter, NULL, 0, NULL);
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
    ok(s_Done == 1, "the painting thread did not finish\n");
    ok(s_Foreground == NULL, "foreground window %p on the new desktop\n", s_Foreground);
    ok(s_Active == NULL, "active window %p on the new desktop\n", s_Active);
    ok(s_Painted == 0, "WM_NCPAINT of the MDI child returned %Id\n", (ptrdiff_t)s_Painted);
    ok(s_PaintedTop == 0, "WM_NCPAINT of the top-level window returned %Id\n", (ptrdiff_t)s_PaintedTop);

    CloseHandle(s_Ready);
    CloseHandle(s_Switched);
    ok(CloseDesktop(s_Desktop), "CloseDesktop failed: %lu\n", GetLastError());
    CloseDesktop(Input);
    if (SetProperties && GetProperties)
        SetProperties(Properties);
    UnregisterClassW(CHILDCLASS, GetModuleHandleW(NULL));
    UnregisterClassW(FRAMECLASS, GetModuleHandleW(NULL));
}
