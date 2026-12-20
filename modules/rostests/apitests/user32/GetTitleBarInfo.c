/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests where GetTitleBarInfo places the title bar next to the system menu
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef struct _TITLE_BAR_CASE
{
    PCSTR Name;
    PCWSTR Class;
    DWORD Style;
    DWORD ExStyle;
    BOOL SystemMenuBox;
} TITLE_BAR_CASE;

static const TITLE_BAR_CASE Cases[] =
{
    { "overlapped", L"GetTitleBarInfoIcon", WS_OVERLAPPEDWINDOW, 0, TRUE },
    { "class without an icon", L"GetTitleBarInfoPlain", WS_OVERLAPPEDWINDOW, 0, TRUE },
    { "dialog frame", L"GetTitleBarInfoIcon", WS_POPUP | WS_CAPTION | WS_SYSMENU, WS_EX_DLGMODALFRAME, TRUE },
    { "tool window", L"GetTitleBarInfoIcon", WS_OVERLAPPEDWINDOW, WS_EX_TOOLWINDOW, FALSE },
    { "no system menu", L"GetTitleBarInfoIcon", WS_OVERLAPPED | WS_CAPTION, 0, FALSE },
};

START_TEST(GetTitleBarInfo)
{
    WNDCLASSW Class = { 0 };
    TITLEBARINFO Info;
    RECT Window;
    HWND Wnd;
    MSG Msg;
    LONG Offset, Expected, Hit;
    ULONG i;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hIcon = LoadIconW(NULL, (PCWSTR)IDI_APPLICATION);
    Class.hCursor = LoadCursorW(NULL, (PCWSTR)IDC_ARROW);
    Class.hbrBackground = (HBRUSH)(COLOR_3DFACE + 1);
    Class.lpszClassName = L"GetTitleBarInfoIcon";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());
    Class.hIcon = NULL;
    Class.lpszClassName = L"GetTitleBarInfoPlain";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Wnd = CreateWindowExW(Cases[i].ExStyle, Cases[i].Class, L"Title", Cases[i].Style | WS_VISIBLE,
                              100, 100, 400, 200, NULL, NULL, Class.hInstance, NULL);
        ok(Wnd != NULL, "%s: CreateWindowExW failed: %lu\n", Cases[i].Name, GetLastError());
        if (Wnd == NULL)
            continue;
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);

        ZeroMemory(&Info, sizeof(Info));
        Info.cbSize = sizeof(Info);
        ok(GetTitleBarInfo(Wnd, &Info), "%s: GetTitleBarInfo failed: %lu\n", Cases[i].Name, GetLastError());
        ok(GetWindowRect(Wnd, &Window), "%s: GetWindowRect failed: %lu\n", Cases[i].Name, GetLastError());

        Offset = (Info.rcTitleBar.left - Window.left) - (Window.right - Info.rcTitleBar.right);
        Expected = Cases[i].SystemMenuBox ? GetSystemMetrics(SM_CYSIZE) : 0;
        ok(Offset == Expected, "%s: the title bar starts %ld past the frame, expected %ld\n",
           Cases[i].Name, Offset, Expected);
        ok(Info.rcTitleBar.top - Window.top == Window.right - Info.rcTitleBar.right,
           "%s: the title bar starts %ld below the window top, the frame is %ld wide\n",
           Cases[i].Name, Info.rcTitleBar.top - Window.top, Window.right - Info.rcTitleBar.right);

        if (Cases[i].SystemMenuBox && !(Cases[i].ExStyle & WS_EX_DLGMODALFRAME))
        {
            Hit = (LONG)SendMessageW(Wnd, WM_NCHITTEST, 0,
                                     MAKELPARAM(Info.rcTitleBar.left - GetSystemMetrics(SM_CXSMICON) / 2,
                                                (Info.rcTitleBar.top + Info.rcTitleBar.bottom) / 2));
            ok(Hit == HTSYSMENU, "%s: half a small icon before the title bar hits %ld\n", Cases[i].Name, Hit);
            Hit = (LONG)SendMessageW(Wnd, WM_NCHITTEST, 0,
                                     MAKELPARAM(Info.rcTitleBar.left,
                                                (Info.rcTitleBar.top + Info.rcTitleBar.bottom) / 2));
            ok(Hit == HTCAPTION, "%s: the start of the title bar hits %ld\n", Cases[i].Name, Hit);
        }

        DestroyWindow(Wnd);
    }

    UnregisterClassW(L"GetTitleBarInfoIcon", Class.hInstance);
    UnregisterClassW(L"GetTitleBarInfoPlain", Class.hInstance);
}
