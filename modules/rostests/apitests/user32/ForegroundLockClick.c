/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a click activates a window while another process holds the foreground lock
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <strsafe.h>

#define READY_EVENT L"ForegroundLockClickReady"
#define CHILD_X     420
#define CHILD_Y     100
#define CHILD_CX    240
#define CHILD_CY    160
#define GOT_DOWN    0x01
#define GOT_UP      0x02
#define FOREGROUND  0x04
#define CHILD_ERROR 0x80

static BOOL ParentClicked;
static ULONG ChildResult;
static HWND ChildWindow;
static POINT StartPoint;

static LRESULT CALLBACK
ParentProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_LBUTTONUP)
        ParentClicked = TRUE;
    return DefWindowProcW(hWnd, Message, wParam, lParam);
}

static LRESULT CALLBACK
ChildProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    POINT Point;

    switch (Message)
    {
        case WM_LBUTTONDOWN:
            ChildResult |= GOT_DOWN;
            break;
        case WM_LBUTTONUP:
            ChildResult |= GOT_UP;
            break;
        case WM_MOUSEMOVE:
            Point.x = (SHORT)LOWORD(lParam);
            Point.y = (SHORT)HIWORD(lParam);
            ClientToScreen(hWnd, &Point);
            if (Point.x != StartPoint.x || Point.y != StartPoint.y)
            {
                if (GetForegroundWindow() == hWnd)
                    ChildResult |= FOREGROUND;
                PostQuitMessage(0);
            }
            break;
    }
    return DefWindowProcW(hWnd, Message, wParam, lParam);
}

static VOID
RunChild(VOID)
{
    WNDCLASSW Class = { 0 };
    HANDLE Ready;
    MSG Message;

    StartPoint.x = CHILD_X + CHILD_CX / 2;
    StartPoint.y = CHILD_Y + CHILD_CY / 2;
    Ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, READY_EVENT);
    Class.lpfnWndProc = ChildProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"ForegroundLockClickChild";
    if (!Ready || !RegisterClassW(&Class))
        ExitProcess(CHILD_ERROR);
    ChildWindow = CreateWindowExW(0, Class.lpszClassName, L"ForegroundLockClick child", WS_POPUP,
                                  CHILD_X, CHILD_Y, CHILD_CX, CHILD_CY, NULL, NULL, Class.hInstance, NULL);
    if (!ChildWindow)
        ExitProcess(CHILD_ERROR);
    ShowWindow(ChildWindow, SW_SHOWNOACTIVATE);
    UpdateWindow(ChildWindow);
    SetEvent(Ready);
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    ExitProcess(ChildResult);
}

static VOID
MouseInput(INPUT *Input, DWORD Flags, LONG X, LONG Y)
{
    ZeroMemory(Input, sizeof(*Input));
    Input->type = INPUT_MOUSE;
    Input->mi.dwFlags = Flags;
    if (Flags & MOUSEEVENTF_ABSOLUTE)
    {
        Input->mi.dx = MulDiv(X, 65535, GetSystemMetrics(SM_CXSCREEN) - 1);
        Input->mi.dy = MulDiv(Y, 65535, GetSystemMetrics(SM_CYSCREEN) - 1);
    }
}

static BOOL
ClickParent(HWND hWnd)
{
    INPUT Input[2];
    POINT Center = { 150, 160 };
    MSG Message;

    if (!SetCursorPos(Center.x, Center.y) || WindowFromPoint(Center) != hWnd)
    {
        skip("The window to click is covered by %p\n", WindowFromPoint(Center));
        return FALSE;
    }
    MouseInput(&Input[0], MOUSEEVENTF_LEFTDOWN, 0, 0);
    MouseInput(&Input[1], MOUSEEVENTF_LEFTUP, 0, 0);
    if (SendInput(ARRAYSIZE(Input), Input, sizeof(INPUT)) != ARRAYSIZE(Input))
    {
        ok(FALSE, "SendInput failed: %lu\n", GetLastError());
        return FALSE;
    }
    while (!ParentClicked && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    return ParentClicked;
}

START_TEST(ForegroundLockClick)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Child;
    WNDCLASSW Class = { 0 };
    HANDLE Ready, Objects[2];
    INPUT Input[3];
    POINT Cursor, Center;
    char **Arguments;
    HWND hWnd;
    DWORD Result, Wait;
    BOOL Locked;

    if (winetest_get_mainargs(&Arguments) >= 3 && !strcmp(Arguments[2], "child"))
    {
        RunChild();
        return;
    }

    GetCursorPos(&Cursor);
    Class.lpfnWndProc = ParentProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"ForegroundLockClick";
    RegisterClassW(&Class);
    hWnd = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"ForegroundLockClick", WS_POPUP | WS_VISIBLE,
                           50, 100, 200, 120, NULL, NULL, Class.hInstance, NULL);
    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!hWnd)
        return;
    UpdateWindow(hWnd);
    if (!ClickParent(hWnd))
    {
        DestroyWindow(hWnd);
        SetCursorPos(Cursor.x, Cursor.y);
        return;
    }
    ok(GetForegroundWindow() == hWnd, "The clicked window %p is not the foreground window %p\n", hWnd,
       GetForegroundWindow());

    Locked = LockSetForegroundWindow(LSFW_LOCK);
    ok(Locked, "LockSetForegroundWindow(LSFW_LOCK) failed: %lu\n", GetLastError());

    Ready = CreateEventW(NULL, TRUE, FALSE, READY_EVENT);
    ok(Ready != NULL, "CreateEventW failed: %lu\n", GetLastError());
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\" ForegroundLockClick child", Path);
    if (!Ready || !CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Child))
    {
        ok(FALSE, "CreateProcessW failed: %lu\n", GetLastError());
        if (Locked)
            LockSetForegroundWindow(LSFW_UNLOCK);
        DestroyWindow(hWnd);
        SetCursorPos(Cursor.x, Cursor.y);
        return;
    }
    Objects[0] = Ready;
    Objects[1] = Child.hProcess;
    Wait = WaitForMultipleObjects(ARRAYSIZE(Objects), Objects, FALSE, INFINITE);
    ok(Wait == WAIT_OBJECT_0, "The child did not get ready: %lu\n", Wait);

    if (Wait == WAIT_OBJECT_0)
    {
        Center.x = CHILD_X + CHILD_CX / 2;
        Center.y = CHILD_Y + CHILD_CY / 2;
        ok(SetCursorPos(Center.x, Center.y), "SetCursorPos failed: %lu\n", GetLastError());
        ok(WindowFromPoint(Center) == FindWindowW(L"ForegroundLockClickChild", NULL),
           "The child window is covered by %p\n", WindowFromPoint(Center));
        MouseInput(&Input[0], MOUSEEVENTF_LEFTDOWN, 0, 0);
        MouseInput(&Input[1], MOUSEEVENTF_LEFTUP, 0, 0);
        MouseInput(&Input[2], MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE, Center.x + 10, Center.y + 10);
        ok(SendInput(ARRAYSIZE(Input), Input, sizeof(INPUT)) == ARRAYSIZE(Input), "SendInput failed: %lu\n",
           GetLastError());
    }
    else
    {
        TerminateProcess(Child.hProcess, CHILD_ERROR);
    }

    WaitForSingleObject(Child.hProcess, INFINITE);
    Result = CHILD_ERROR;
    GetExitCodeProcess(Child.hProcess, &Result);
    ok(!(Result & CHILD_ERROR), "The child failed: 0x%lx\n", Result);
    ok(Result & GOT_DOWN, "The click on the child window was swallowed: 0x%lx\n", Result);
    ok(Result & GOT_UP, "The child window did not receive the button release: 0x%lx\n", Result);
    ok(Result & FOREGROUND, "The clicked child window did not become the foreground window: 0x%lx\n", Result);

    CloseHandle(Child.hProcess);
    CloseHandle(Child.hThread);
    CloseHandle(Ready);
    if (Locked)
        LockSetForegroundWindow(LSFW_UNLOCK);
    DestroyWindow(hWnd);
    SetCursorPos(Cursor.x, Cursor.y);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
