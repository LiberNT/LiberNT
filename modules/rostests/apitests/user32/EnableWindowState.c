/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test EnableWindow: its result, the style bit, the messages it sends, focus and activation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define MAX_LOGGED 32

typedef struct _LOGGED_MESSAGE
{
    HWND Window;
    UINT Message;
    WPARAM WParam;
} LOGGED_MESSAGE;

static LOGGED_MESSAGE Log[MAX_LOGGED];
static UINT LogCount;

static LRESULT CALLBACK LoggingProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
    case WM_ENABLE:
    case WM_CANCELMODE:
    case WM_STYLECHANGING:
    case WM_STYLECHANGED:
    case WM_KILLFOCUS:
    case WM_SETFOCUS:
    case WM_ACTIVATE:
        if (LogCount < MAX_LOGGED)
        {
            Log[LogCount].Window = Window;
            Log[LogCount].Message = Message;
            Log[LogCount].WParam = (Message == WM_ENABLE || Message == WM_ACTIVATE) ? WParam : 0;
        }
        LogCount++;
        break;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static void ClearLog(void)
{
    LogCount = 0;
    ZeroMemory(Log, sizeof(Log));
}

static void CheckLog(int Line, const LOGGED_MESSAGE *Expected, UINT Count)
{
    UINT Index;

    ok_(__FILE__, Line)(LogCount == Count, "%u messages, expected %u\n", LogCount, Count);
    for (Index = 0; Index < Count && Index < LogCount; Index++)
    {
        ok_(__FILE__, Line)(Log[Index].Window == Expected[Index].Window &&
                            Log[Index].Message == Expected[Index].Message &&
                            Log[Index].WParam == Expected[Index].WParam,
                            "message %u: %p %#x %Iu, expected %p %#x %Iu\n", Index,
                            Log[Index].Window, Log[Index].Message, Log[Index].WParam,
                            Expected[Index].Window, Expected[Index].Message, Expected[Index].WParam);
    }
}

START_TEST(EnableWindowState)
{
    WNDCLASSW Class = { 0 };
    HWND Top, Child, Other;
    BOOL Result;

    Class.lpfnWndProc = LoggingProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"EnableWindowState";
    RegisterClassW(&Class);
    Top = CreateWindowExW(0, Class.lpszClassName, L"Top", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 200,
                          NULL, NULL, Class.hInstance, NULL);
    Child = CreateWindowExW(0, Class.lpszClassName, L"Child", WS_CHILD | WS_VISIBLE, 0, 0, 50, 50, Top, NULL,
                            Class.hInstance, NULL);
    Other = CreateWindowExW(0, Class.lpszClassName, L"Other", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 200, 200,
                            NULL, NULL, Class.hInstance, NULL);
    ok(Top && Child && Other, "CreateWindowEx failed, error %lu\n", GetLastError());
    if (!Top || !Child || !Other)
        return;

    SetActiveWindow(Top);
    SetFocus(Top);
    ok(GetFocus() == Top, "focus %p, expected %p\n", GetFocus(), Top);

    {
        const LOGGED_MESSAGE Expected[] = { { Top, WM_CANCELMODE, 0 }, { Top, WM_KILLFOCUS, 0 }, { Top, WM_ENABLE, FALSE } };
        ClearLog();
        Result = EnableWindow(Top, FALSE);
        ok(Result == FALSE, "disable of an enabled window returned %d\n", Result);
        CheckLog(__LINE__, Expected, RTL_NUMBER_OF(Expected));
        ok(!IsWindowEnabled(Top), "the window is enabled\n");
        ok(GetWindowLongW(Top, GWL_STYLE) & WS_DISABLED, "style %#lx\n", GetWindowLongW(Top, GWL_STYLE));
        ok(GetFocus() == NULL, "focus %p after disabling the focus window\n", GetFocus());
        ok(GetActiveWindow() == Top, "active %p after disabling the active window\n", GetActiveWindow());
        ok(IsWindowEnabled(Child), "the child of a disabled window reports disabled\n");
    }

    {
        const LOGGED_MESSAGE Expected[] = { { Top, WM_CANCELMODE, 0 } };
        ClearLog();
        Result = EnableWindow(Top, FALSE);
        ok(Result == TRUE, "disable of a disabled window returned %d\n", Result);
        CheckLog(__LINE__, Expected, RTL_NUMBER_OF(Expected));
    }

    {
        const LOGGED_MESSAGE Expected[] = { { Top, WM_ENABLE, TRUE } };
        ClearLog();
        Result = EnableWindow(Top, TRUE);
        ok(Result == TRUE, "enable of a disabled window returned %d\n", Result);
        CheckLog(__LINE__, Expected, RTL_NUMBER_OF(Expected));
        ok(IsWindowEnabled(Top), "the window is disabled\n");
    }

    {
        ClearLog();
        Result = EnableWindow(Top, TRUE);
        ok(Result == FALSE, "enable of an enabled window returned %d\n", Result);
        CheckLog(__LINE__, NULL, 0);
    }

    {
        const LOGGED_MESSAGE Expected[] = { { Child, WM_CANCELMODE, 0 }, { Child, WM_KILLFOCUS, 0 }, { Child, WM_ENABLE, FALSE } };
        SetFocus(Child);
        ok(GetFocus() == Child, "focus %p, expected %p\n", GetFocus(), Child);
        ClearLog();
        Result = EnableWindow(Child, FALSE);
        ok(Result == FALSE, "disable of an enabled child returned %d\n", Result);
        CheckLog(__LINE__, Expected, RTL_NUMBER_OF(Expected));
        ok(GetFocus() == NULL, "focus %p after disabling the focus child\n", GetFocus());
        EnableWindow(Child, TRUE);
    }

    {
        EnableWindow(Other, FALSE);
        SetLastError(0xdeadbeef);
        ok(SetActiveWindow(Other) == Top, "SetActiveWindow of a disabled window did not return the previous window\n");
        ok(GetActiveWindow() == Other, "active %p after activating a disabled window, expected %p\n", GetActiveWindow(), Other);
        EnableWindow(Other, TRUE);
    }

    SetLastError(0xdeadbeef);
    Result = EnableWindow((HWND)(ULONG_PTR)0xdead0, FALSE);
    ok(Result == FALSE, "EnableWindow of an invalid window returned %d\n", Result);
    ok(GetLastError() == ERROR_INVALID_WINDOW_HANDLE, "error %lu\n", GetLastError());

    DestroyWindow(Other);
    DestroyWindow(Top);
}
