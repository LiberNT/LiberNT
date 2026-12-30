/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     WM_SIZE sent on minimize carries the iconic client size
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static BOOL CustomFrame;
static UINT SizeCount;
static WPARAM LastSizeType;
static LPARAM LastSizeValue;

static LRESULT CALLBACK MinimizeSizeProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_NCCALCSIZE && wParam && CustomFrame)
        return 0;
    if (Message == WM_SIZE)
    {
        SizeCount++;
        LastSizeType = wParam;
        LastSizeValue = lParam;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void MinimizeSizePump(DWORD Milliseconds)
{
    DWORD Start = GetTickCount();
    MSG Msg;

    while (GetTickCount() - Start < Milliseconds)
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
        Sleep(5);
    }
}

static void TestMinimizeSize(BOOL Custom)
{
    RECT Client;
    HWND Window;

    CustomFrame = Custom;
    Window = CreateWindowExW(0, L"MinimizeSizeMessage", L"minimize size", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             100, 80, 500, 400, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (Window == NULL)
        return;
    MinimizeSizePump(200);

    SizeCount = 0;
    ShowWindow(Window, SW_MINIMIZE);
    MinimizeSizePump(300);
    GetClientRect(Window, &Client);
    ok(IsIconic(Window), "custom %d: the window is not minimized\n", Custom);
    ok(SizeCount == 1, "custom %d: %u WM_SIZE messages on minimize\n", Custom, SizeCount);
    ok(LastSizeType == SIZE_MINIMIZED, "custom %d: WM_SIZE type %Iu\n", Custom, LastSizeType);
    ok(LastSizeValue == MAKELPARAM(Client.right, Client.bottom),
       "custom %d: WM_SIZE %u x %u, client %ld x %ld\n", Custom, LOWORD(LastSizeValue), HIWORD(LastSizeValue),
       Client.right, Client.bottom);
    if (Custom)
        ok(Client.right > 0 && Client.bottom > 0, "custom frame: minimized client %ld x %ld\n", Client.right, Client.bottom);
    else
        ok(Client.right == 0 && Client.bottom == 0, "standard frame: minimized client %ld x %ld\n", Client.right, Client.bottom);

    SizeCount = 0;
    ShowWindow(Window, SW_RESTORE);
    MinimizeSizePump(300);
    GetClientRect(Window, &Client);
    ok(SizeCount == 1, "custom %d: %u WM_SIZE messages on restore\n", Custom, SizeCount);
    ok(LastSizeType == SIZE_RESTORED, "custom %d: restore WM_SIZE type %Iu\n", Custom, LastSizeType);
    ok(LastSizeValue == MAKELPARAM(Client.right, Client.bottom),
       "custom %d: restore WM_SIZE %u x %u, client %ld x %ld\n", Custom, LOWORD(LastSizeValue),
       HIWORD(LastSizeValue), Client.right, Client.bottom);

    DestroyWindow(Window);
}

START_TEST(MinimizeSizeMessage)
{
    WNDCLASSW Class = {0};

    Class.lpfnWndProc = MinimizeSizeProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = L"MinimizeSizeMessage";
    RegisterClassW(&Class);

    TestMinimizeSize(FALSE);
    TestMinimizeSize(TRUE);

    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
