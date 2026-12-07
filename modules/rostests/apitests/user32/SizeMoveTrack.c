/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test keyboard sizing of a window whose maximum tracking size is INT_MAX
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define SIZE_X 240
#define SIZE_Y 76
#define SIZE_CX 400
#define SIZE_CY 300

#define SIZE_CLASS L"SizeMoveTrack"

static POINT MaxTrack;

static LRESULT CALLBACK
SizeWindowProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    if (Message == WM_GETMINMAXINFO && MaxTrack.x != 0)
    {
        ((MINMAXINFO *)lParam)->ptMaxTrackSize = MaxTrack;
        return 0;
    }
    if (Message == WM_TIMER)
    {
        KillTimer(Window, wParam);
        PostMessageW(Window, WM_KEYDOWN, VK_RETURN, 0);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static VOID
SizeWithKeys(
    _In_ LONG MaxX,
    _In_ LONG MaxY,
    _In_ UINT Edge,
    _Out_ RECT *Rect)
{
    HWND Window;
    MSG Message;

    MaxTrack.x = MaxX;
    MaxTrack.y = MaxY;
    SetRectEmpty(Rect);
    Window = CreateWindowExW(0, SIZE_CLASS, L"SizeMoveTrack", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             SIZE_X, SIZE_Y, SIZE_CX, SIZE_CY, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Window == NULL)
        return;
    SetForegroundWindow(Window);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);

    GetWindowRect(Window, Rect);
    if (Edge == WMSZ_RIGHT)
        SetCursorPos(Rect->right - 1, (Rect->top + Rect->bottom) / 2);
    else
        SetCursorPos((Rect->left + Rect->right) / 2, Rect->bottom - 1);
    PostMessageW(Window, WM_NULL, 0, 0);
    PeekMessageW(&Message, Window, WM_NULL, WM_NULL, PM_REMOVE);
    PostMessageW(Window, WM_KEYDOWN, Edge == WMSZ_RIGHT ? VK_RIGHT : VK_DOWN, 0);
    SetTimer(Window, 1, 10, NULL);
    SendMessageW(Window, WM_SYSCOMMAND, SC_SIZE + Edge, 0);

    GetWindowRect(Window, Rect);
    DestroyWindow(Window);
    MaxTrack.x = 0;
    MaxTrack.y = 0;
}

static VOID
TestSizing(
    _In_ LONG MaxX,
    _In_ LONG MaxY)
{
    RECT Rect;
    LONG Width, Height;

    SizeWithKeys(MaxX, MaxY, WMSZ_RIGHT, &Rect);
    Width = Rect.right - Rect.left;
    Height = Rect.bottom - Rect.top;
    ok(Rect.left == SIZE_X && Rect.top == SIZE_Y, "Right-edge sizing with max track %ld,%ld moved the window to %ld,%ld\n",
       MaxX, MaxY, Rect.left, Rect.top);
    ok(Width > SIZE_CX && Width < SIZE_CX + 64, "Right-edge sizing with max track %ld,%ld gave width %ld\n", MaxX, MaxY, Width);
    ok(Height == SIZE_CY, "Right-edge sizing with max track %ld,%ld gave height %ld\n", MaxX, MaxY, Height);

    SizeWithKeys(MaxX, MaxY, WMSZ_BOTTOM, &Rect);
    Width = Rect.right - Rect.left;
    Height = Rect.bottom - Rect.top;
    ok(Rect.left == SIZE_X && Rect.top == SIZE_Y, "Bottom-edge sizing with max track %ld,%ld moved the window to %ld,%ld\n",
       MaxX, MaxY, Rect.left, Rect.top);
    ok(Width == SIZE_CX, "Bottom-edge sizing with max track %ld,%ld gave width %ld\n", MaxX, MaxY, Width);
    ok(Height > SIZE_CY && Height < SIZE_CY + 64, "Bottom-edge sizing with max track %ld,%ld gave height %ld\n", MaxX, MaxY, Height);
}

START_TEST(SizeMoveTrack)
{
    WNDCLASSW Class = { 0 };

    Class.lpfnWndProc = SizeWindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    Class.lpszClassName = SIZE_CLASS;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());

    TestSizing(INT_MAX, INT_MAX);
    TestSizing(INT_MAX - SIZE_X, INT_MAX - SIZE_Y);

    UnregisterClassW(SIZE_CLASS, GetModuleHandleW(NULL));
}
