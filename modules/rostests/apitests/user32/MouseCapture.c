/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Which window gets the mouse buttons while a window of a background thread has the capture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct _BUTTON_EVENT
{
    HWND Window;
    UINT Message;
} BUTTON_EVENT;

static BUTTON_EVENT g_Events[16];
static volatile LONG g_EventCount;
static LONG g_Checked;
static HANDLE g_Arrived, g_Ready;
static HWND g_Front, g_Back;
static LONG g_CaptureLost;
static LPARAM g_CaptureTaker;

#define WM_TEST_CAPTURE (WM_APP + 1)

static LRESULT CALLBACK
CaptureWndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    LONG Index;

    switch (Msg)
    {
        case WM_MOUSEACTIVATE:
            if (hWnd == g_Back)
                return MA_NOACTIVATE;
            break;
        case WM_CAPTURECHANGED:
            if (hWnd == g_Front)
            {
                g_CaptureLost++;
                g_CaptureTaker = lParam;
            }
            return 0;
        case WM_TEST_CAPTURE:
            SetCapture(hWnd);
            return GetCapture() == hWnd;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
            if (hWnd == g_Back && Msg == WM_LBUTTONDOWN)
                SetCapture(hWnd);
            if (hWnd == g_Back && Msg == WM_LBUTTONUP)
                ReleaseCapture();
            Index = InterlockedIncrement(&g_EventCount) - 1;
            if (Index < (LONG)_countof(g_Events))
            {
                g_Events[Index].Window = hWnd;
                g_Events[Index].Message = Msg;
            }
            ReleaseSemaphore(g_Arrived, 1, NULL);
            return 0;
    }
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static HWND
CreateCaptureWindow(DWORD ExStyle, int x)
{
    return CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | ExStyle, L"MouseCaptureTest", NULL, WS_POPUP | WS_VISIBLE,
                           x, 100, 200, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
}

static DWORD WINAPI
BackThread(PVOID Parameter)
{
    MSG Msg;

    g_Back = CreateCaptureWindow(WS_EX_NOACTIVATE, 100);
    SetEvent(g_Ready);
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    DestroyWindow(g_Back);
    return 0;
}

static void
PumpUntil(HANDLE Object)
{
    MSG Msg;

    while (MsgWaitForMultipleObjects(1, &Object, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
    }
}

static void
Button(DWORD Flags, int x, HWND Expected, const char *What)
{
    UINT Message = Flags == MOUSEEVENTF_LEFTDOWN ? WM_LBUTTONDOWN : WM_LBUTTONUP;

    SetCursorPos(x, 200);
    mouse_event(Flags, 0, 0, 0, 0);
    PumpUntil(g_Arrived);
    ok(g_Events[g_Checked].Message == Message, "%s: message %x\n", What, g_Events[g_Checked].Message);
    ok(g_Events[g_Checked].Window == Expected, "%s: went to the %s window\n", What,
       g_Events[g_Checked].Window == g_Front ? "foreground" : "background");
    g_Checked++;
}

START_TEST(MouseCapture)
{
    WNDCLASSW Class = {0};
    HANDLE Thread;
    DWORD ThreadId;
    POINT Old;
    HWND Previous;

    GetCursorPos(&Old);
    Class.lpfnWndProc = CaptureWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MouseCaptureTest";
    RegisterClassW(&Class);
    g_Arrived = CreateSemaphoreW(NULL, 0, _countof(g_Events), NULL);
    g_Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_Front = CreateCaptureWindow(0, 400);
    Thread = CreateThread(NULL, 0, BackThread, NULL, 0, &ThreadId);
    PumpUntil(g_Ready);
    ok(g_Front != NULL && g_Back != NULL, "No test windows\n");

    Button(MOUSEEVENTF_LEFTDOWN, 500, g_Front, "Press on the foreground window");
    Button(MOUSEEVENTF_LEFTUP, 500, g_Front, "Release on the foreground window");
    ok(GetForegroundWindow() == g_Front, "Foreground window %p\n", GetForegroundWindow());

    Button(MOUSEEVENTF_LEFTDOWN, 200, g_Back, "Press on the background window");
    ok(GetForegroundWindow() == g_Front, "Foreground window %p\n", GetForegroundWindow());
    Button(MOUSEEVENTF_LEFTUP, 500, g_Back, "Release outside the capturing background window");

    Button(MOUSEEVENTF_LEFTDOWN, 200, g_Back, "Second press on the background window");
    Button(MOUSEEVENTF_LEFTUP, 200, g_Back, "Second release on the background window");

    ok(SendMessageW(g_Back, WM_TEST_CAPTURE, 0, 0) == TRUE, "The background window has no capture\n");
    Button(MOUSEEVENTF_LEFTDOWN, 500, g_Front, "Press with a background capture and no button down");
    Button(MOUSEEVENTF_LEFTUP, 500, g_Front, "Release after it");

    g_CaptureLost = 0;
    g_CaptureTaker = 0;
    Previous = SetCapture(g_Front);
    ok(Previous == NULL, "Previous capture %p\n", Previous);
    ok(g_CaptureLost == 0, "WM_CAPTURECHANGED came %ld times\n", g_CaptureLost);
    Previous = SetCapture(g_Front);
    ok(Previous == g_Front, "Previous capture %p\n", Previous);
    ok(g_CaptureLost == 1, "WM_CAPTURECHANGED came %ld times\n", g_CaptureLost);
    ok(g_CaptureTaker == (LPARAM)g_Front, "New window %p\n", (PVOID)g_CaptureTaker);
    ok(GetCapture() == g_Front, "Capture %p\n", GetCapture());
    g_CaptureLost = 0;
    ReleaseCapture();
    ok(g_CaptureLost == 1, "WM_CAPTURECHANGED came %ld times\n", g_CaptureLost);

    PostThreadMessageW(ThreadId, WM_QUIT, 0, 0);
    PumpUntil(Thread);
    CloseHandle(Thread);
    DestroyWindow(g_Front);
    CloseHandle(g_Ready);
    CloseHandle(g_Arrived);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    SetCursorPos(Old.x, Old.y);
}
