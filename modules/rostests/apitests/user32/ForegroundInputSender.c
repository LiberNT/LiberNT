/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which background process may call SetForegroundWindow: the sender of the last input, not the parent of a new process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"ForegroundInputSenderTest"
#define HELPER_TITLE L"ForegroundInputSender helper"
#define TEST_WAIT 20000

#define WM_TAKE_FOREGROUND (WM_APP + 1)
#define WM_SEND_KEY (WM_APP + 2)
#define WM_END_HELPER (WM_APP + 3)

typedef enum _SENT_INPUT
{
    KeyPress,
    KeyRelease,
    MouseMove,
    MouseWheel
} SENT_INPUT;

static void SendTestInput(SENT_INPUT Kind)
{
    INPUT Input[2] = { 0 };
    UINT Count = 1;

    Input[0].type = (Kind == KeyPress || Kind == KeyRelease) ? INPUT_KEYBOARD : INPUT_MOUSE;
    switch (Kind)
    {
        case KeyPress:
            Input[0].ki.wVk = VK_F13;
            Input[1] = Input[0];
            Input[1].ki.dwFlags = KEYEVENTF_KEYUP;
            Count = 2;
            break;
        case KeyRelease:
            Input[0].ki.wVk = VK_F13;
            Input[0].ki.dwFlags = KEYEVENTF_KEYUP;
            break;
        case MouseMove:
            Input[0].mi.dx = 1;
            Input[0].mi.dwFlags = MOUSEEVENTF_MOVE;
            break;
        case MouseWheel:
            Input[0].mi.mouseData = WHEEL_DELTA;
            Input[0].mi.dwFlags = MOUSEEVENTF_WHEEL;
            break;
    }
    ok(SendInput(Count, Input, sizeof(INPUT)) == Count, "SendInput failed: %lu\n", GetLastError());
}

static LRESULT CALLBACK WindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
        case WM_TAKE_FOREGROUND:
            return SetForegroundWindow(Window);
        case WM_SEND_KEY:
            SendTestInput(KeyPress);
            return TRUE;
        case WM_END_HELPER:
            PostQuitMessage(0);
            return TRUE;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static HWND CreateTestWindow(PCWSTR Title)
{
    return CreateWindowExW(0, CLASSNAME, Title, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 240, 180, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
}

static void Drain(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static BOOL StartRole(PCWSTR Role, PROCESS_INFORMATION *Process)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 80];
    STARTUPINFOW Startup = { sizeof(Startup) };

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    wsprintfW(Command, L"\"%s\" ForegroundInputSender %s", Path, Role);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, DETACHED_PROCESS, NULL, NULL, &Startup, Process))
    {
        ok(FALSE, "CreateProcessW failed: %lu\n", GetLastError());
        return FALSE;
    }
    return TRUE;
}

static BOOL WaitForProcess(HANDLE Process)
{
    DWORD Result;

    while ((Result = MsgWaitForMultipleObjects(1, &Process, FALSE, TEST_WAIT, QS_ALLINPUT)) == WAIT_OBJECT_0 + 1)
        Drain();
    return Result == WAIT_OBJECT_0;
}

static void RunHelper(void)
{
    HANDLE Ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"ForegroundInputSenderReady");
    HWND Window = CreateTestWindow(HELPER_TITLE);
    MSG Msg;

    ok(Window != NULL && Ready != NULL, "the helper did not start: %lu\n", GetLastError());
    SetForegroundWindow(Window);
    Drain();
    SetEvent(Ready);
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    DestroyWindow(Window);
    CloseHandle(Ready);
}

static void HelperTakesForeground(HWND Window, HWND Helper)
{
    DWORD ProcessId = 0;

    GetWindowThreadProcessId(Helper, &ProcessId);
    SendTestInput(KeyPress);
    SetForegroundWindow(Window);
    ok(AllowSetForegroundWindow(ProcessId), "AllowSetForegroundWindow failed: %lu\n", GetLastError());
    ok(SendMessageW(Helper, WM_TAKE_FOREGROUND, 0, 0), "the helper did not take the foreground\n");
    Drain();
    ok(GetForegroundWindow() == Helper, "the foreground window is %p, not the helper %p\n", GetForegroundWindow(), Helper);
    SendMessageW(Helper, WM_SEND_KEY, 0, 0);
}

static void TestSender(HWND Window, HWND Helper)
{
    SENT_INPUT Kind;
    HWND New;
    POINT Point;
    BOOL Result;

    HelperTakesForeground(Window, Helper);
    Result = SetForegroundWindow(Window);
    ok(!Result, "SetForegroundWindow succeeded after the input of another process\n");
    ok(GetForegroundWindow() == Helper, "the foreground window is %p\n", GetForegroundWindow());

    GetCursorPos(&Point);
    SetCursorPos(Point.x + 1, Point.y);
    Result = SetForegroundWindow(Window);
    ok(!Result, "SetForegroundWindow succeeded after SetCursorPos\n");
    SetCursorPos(Point.x, Point.y);

    for (Kind = KeyPress; Kind <= MouseWheel; Kind++)
    {
        winetest_push_context("input %d", Kind);
        HelperTakesForeground(Window, Helper);
        SendTestInput(Kind);

        New = CreateTestWindow(L"");
        Drain();
        ok(GetForegroundWindow() == Helper, "a new window took the foreground from %p to %p\n", Helper, GetForegroundWindow());
        DestroyWindow(New);

        Result = SetForegroundWindow(Window);
        Drain();
        ok(Result, "SetForegroundWindow failed after the own input\n");
        ok(GetForegroundWindow() == Window, "the foreground window is %p, expected %p\n", GetForegroundWindow(), Window);
        winetest_pop_context();
    }
}

static void TestParent(HWND Window, HWND Helper)
{
    PROCESS_INFORMATION Process;
    BOOL Result;
    UINT Round;

    HelperTakesForeground(Window, Helper);
    Result = SetForegroundWindow(Window);
    ok(!Result, "SetForegroundWindow succeeded before a child started\n");

    if (!StartRole(L"child", &Process))
        return;
    ok(WaitForProcess(Process.hProcess), "the child did not end\n");
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);

    for (Round = 0; Round < 2; Round++)
    {
        SendMessageW(Helper, WM_SEND_KEY, 0, 0);
        Result = SetForegroundWindow(Window);
        Drain();
        /* Windows PE has no shell and lets the parent take it */
        ok(!Result || broken(Result), "round %u: SetForegroundWindow succeeded after a child started\n", Round);
        ok(GetForegroundWindow() == (Result ? Window : Helper), "round %u: the foreground window is %p\n", Round,
           GetForegroundWindow());
        HelperTakesForeground(Window, Helper);
    }
}

START_TEST(ForegroundInputSender)
{
    PROCESS_INFORMATION Process;
    WNDCLASSW Class = { 0 };
    HANDLE Handles[2];
    HWND Window, Helper;
    char **Arguments;
    int Count;

    Count = winetest_get_mainargs(&Arguments);
    if (Count >= 3 && strcmp(Arguments[2], "child") == 0)
    {
        Drain();
        return;
    }

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());
    if (Count >= 3)
    {
        RunHelper();
        return;
    }

    Window = CreateTestWindow(L"ForegroundInputSender");
    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    SendTestInput(KeyPress);
    ok(SetForegroundWindow(Window), "the test window did not take the foreground\n");
    Drain();

    Handles[0] = CreateEventW(NULL, TRUE, FALSE, L"ForegroundInputSenderReady");
    if (StartRole(L"helper", &Process))
    {
        Handles[1] = Process.hProcess;
        while (MsgWaitForMultipleObjects(ARRAYSIZE(Handles), Handles, FALSE, TEST_WAIT, QS_ALLINPUT) == WAIT_OBJECT_0 + 2)
            Drain();
        Helper = FindWindowW(CLASSNAME, HELPER_TITLE);
        ok(Helper != NULL, "the helper has no window\n");
        if (Helper != NULL)
        {
            TestSender(Window, Helper);
            TestParent(Window, Helper);
            SendMessageW(Helper, WM_END_HELPER, 0, 0);
        }
        ok(WaitForProcess(Process.hProcess), "the helper did not end\n");
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    CloseHandle(Handles[0]);
    DestroyWindow(Window);
    UnregisterClassW(CLASSNAME, GetModuleHandleW(NULL));
}
