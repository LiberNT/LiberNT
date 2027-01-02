/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the low-level mouse hook and messages for injected moves that leave the cursor in place
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef struct { INT Threshold1, Threshold2, Acceleration; } MOUSEINFO;

static UINT HookMessages[8];
static POINT HookPoints[8];
static ULONG HookCount;

static LRESULT CALLBACK
MouseLLProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    if (nCode == HC_ACTION && HookCount < ARRAYSIZE(HookMessages))
    {
        HookMessages[HookCount] = (UINT)wParam;
        HookPoints[HookCount] = ((MSLLHOOKSTRUCT *)lParam)->pt;
        HookCount++;
    }
    return CallNextHookEx(NULL, nCode, wParam, lParam);
}

static ULONG
CountMouseMoves(HWND hWnd)
{
    MSG Msg;
    ULONG Moves = 0;

    while (PeekMessageW(&Msg, hWnd, WM_MOUSEFIRST, WM_MOUSELAST, PM_REMOVE))
    {
        if (Msg.message == WM_MOUSEMOVE)
            Moves++;
    }
    return Moves;
}

/* The move a window gets when any program changes the windows on the screen comes from the system */
static ULONG
CountInputMoves(HWND hWnd)
{
    INPUT_MESSAGE_SOURCE Source;
    MSG Msg;
    ULONG Moves = 0;

    while (PeekMessageW(&Msg, hWnd, WM_MOUSEFIRST, WM_MOUSELAST, PM_REMOVE))
    {
        ok(GetCurrentInputMessageSource(&Source), "GetCurrentInputMessageSource failed: %lu\n", GetLastError());
        if (Msg.message == WM_MOUSEMOVE && Source.originId != IMO_SYSTEM)
            Moves++;
    }
    return Moves;
}

static void
SendMove(LONG dx, LONG dy, DWORD Flags)
{
    INPUT Input = { INPUT_MOUSE };

    Input.mi.dx = dx;
    Input.mi.dy = dy;
    Input.mi.dwFlags = MOUSEEVENTF_MOVE | Flags;
    ok(SendInput(1, &Input, sizeof(Input)) == 1, "SendInput failed: %lu\n", GetLastError());
}

static void
TestSubPixelMoves(void)
{
    MOUSEINFO Saved, Accel = { 6, 10, 1 };
    INT SavedSpeed, Speed = 1;

    ok(SystemParametersInfoW(SPI_GETMOUSE, 0, &Saved, 0), "SPI_GETMOUSE failed: %lu\n", GetLastError());
    ok(SystemParametersInfoW(SPI_GETMOUSESPEED, 0, &SavedSpeed, 0), "SPI_GETMOUSESPEED failed: %lu\n", GetLastError());
    ok(SystemParametersInfoW(SPI_SETMOUSE, 0, &Accel, 0), "SPI_SETMOUSE failed: %lu\n", GetLastError());
    ok(SystemParametersInfoW(SPI_SETMOUSESPEED, 0, (PVOID)(INT_PTR)Speed, 0), "SPI_SETMOUSESPEED failed: %lu\n", GetLastError());

    HookCount = 0;
    SendMove(1, 0, 0);
    SendMove(-1, 0, 0);
    ok_int(HookCount, 2);
    ok_int(HookMessages[0], WM_MOUSEMOVE);
    ok_int(HookMessages[1], WM_MOUSEMOVE);

    ok(SystemParametersInfoW(SPI_SETMOUSESPEED, 0, (PVOID)(INT_PTR)SavedSpeed, 0), "SPI_SETMOUSESPEED failed: %lu\n", GetLastError());
    ok(SystemParametersInfoW(SPI_SETMOUSE, 0, &Saved, 0), "SPI_SETMOUSE failed: %lu\n", GetLastError());
}

START_TEST(MouseLLNoMotion)
{
    WNDCLASSW Class = { 0 };
    HHOOK Hook;
    HWND hWnd, Other;
    POINT Pos;
    MSG Msg;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MouseLLNoMotion";
    RegisterClassW(&Class);
    hWnd = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE,
                           0, 0, 300, 300, NULL, NULL, Class.hInstance, NULL);
    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!hWnd)
        return;
    SetForegroundWindow(hWnd);
    ok(SetCursorPos(100, 100), "SetCursorPos failed: %lu\n", GetLastError());
    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);

    Hook = SetWindowsHookExW(WH_MOUSE_LL, MouseLLProc, Class.hInstance, 0);
    ok(Hook != NULL, "SetWindowsHookExW failed: %lu\n", GetLastError());
    if (!Hook)
    {
        DestroyWindow(hWnd);
        return;
    }

    HookCount = 0;
    SendMove(0, 0, 0);
    Other = CreateWindowExW(WS_EX_NOACTIVATE, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE,
                            320, 320, 10, 10, NULL, NULL, Class.hInstance, NULL);
    ok(Other != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    ok_int(HookCount, 0);
    GetCursorPos(&Pos);
    ok(Pos.x == 100 && Pos.y == 100, "cursor at (%ld,%ld)\n", Pos.x, Pos.y);
    ok_int(CountInputMoves(hWnd), 0);
    DestroyWindow(Other);

    ok(SetCursorPos(0, 100), "SetCursorPos failed: %lu\n", GetLastError());
    CountMouseMoves(hWnd);
    HookCount = 0;
    SendMove(-5, 0, 0);
    ok_int(HookCount, 1);
    ok_int(HookMessages[0], WM_MOUSEMOVE);
    ok(HookPoints[0].x < 0 && HookPoints[0].y == 100, "hook point (%ld,%ld)\n", HookPoints[0].x, HookPoints[0].y);
    GetCursorPos(&Pos);
    ok(Pos.x == 0 && Pos.y == 100, "cursor at (%ld,%ld)\n", Pos.x, Pos.y);

    ok(SetCursorPos(100, 100), "SetCursorPos failed: %lu\n", GetLastError());
    CountMouseMoves(hWnd);

    TestSubPixelMoves();
    CountMouseMoves(hWnd);

    HookCount = 0;
    SendMove(5, 0, 0);
    ok_int(HookCount, 1);
    ok_int(HookMessages[0], WM_MOUSEMOVE);
    GetCursorPos(&Pos);
    ok(Pos.x > 100 && Pos.y == 100, "cursor at (%ld,%ld)\n", Pos.x, Pos.y);
    ok_int(CountMouseMoves(hWnd), 1);

    UnhookWindowsHookEx(Hook);
    DestroyWindow(hWnd);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
