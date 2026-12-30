/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a click activates a window while another process holds the foreground lock
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <strsafe.h>

#define CHILD_X     420
#define CHILD_Y     100
#define CHILD_CX    240
#define CHILD_CY    160
#define GOT_DOWN    0x01
#define GOT_UP      0x02
#define FOREGROUND  0x04
#define STOPPED     0x40
#define CHILD_ERROR 0x80

static BOOL ParentClicked;
static BOOL ControlClicked;
static BOOL OtherClicked;
static BOOL ActivationVetoed;
static BOOL UnlockInVeto;
static BOOL UnlockedInVeto;
static DWORD UnlockInVetoError;
static HWND OtherWindow;
static ULONG ChildResult;
static HWND ChildWindow;
static POINT StartPoint;
static HWND InputTarget;
static HWND InputMissed;
static BOOL InputWasMissed;
static POINT InputMissedAt;

static LRESULT CALLBACK
ParentProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_LBUTTONUP && hWnd == OtherWindow)
        OtherClicked = TRUE;
    else if (Message == WM_LBUTTONUP && (GetWindowLongPtrW(hWnd, GWL_STYLE) & WS_CHILD))
        ControlClicked = TRUE;
    else if (Message == WM_LBUTTONUP)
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
RunChild(char **Arguments)
{
    WNDCLASSW Class = { 0 };
    HANDLE Ready, Stop;
    MSG Message;
    DWORD Wait;

    StartPoint.x = CHILD_X + CHILD_CX / 2;
    StartPoint.y = CHILD_Y + CHILD_CY / 2;
    Ready = UlongToHandle(strtoul(Arguments[3], NULL, 10));
    Stop = UlongToHandle(strtoul(Arguments[4], NULL, 10));
    Class.lpfnWndProc = ChildProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"ForegroundLockClickChild";
    if (!RegisterClassW(&Class))
        ExitProcess(CHILD_ERROR);
    ChildWindow = CreateWindowExW(0, Class.lpszClassName, L"ForegroundLockClick child", WS_POPUP,
                                  CHILD_X, CHILD_Y, CHILD_CX, CHILD_CY, NULL, NULL, Class.hInstance, NULL);
    if (!ChildWindow)
        ExitProcess(CHILD_ERROR);
    ShowWindow(ChildWindow, SW_SHOWNOACTIVATE);
    UpdateWindow(ChildWindow);
    if (!SetEvent(Ready))
        ExitProcess(CHILD_ERROR);
    for (;;)
    {
        Wait = MsgWaitForMultipleObjects(1, &Stop, FALSE, INFINITE, QS_ALLINPUT);
        if (Wait == WAIT_OBJECT_0)
            ExitProcess(ChildResult | STOPPED);
        if (Wait != WAIT_OBJECT_0 + 1)
            ExitProcess(ChildResult | CHILD_ERROR);
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            if (Message.message == WM_QUIT)
                ExitProcess(ChildResult);
            DispatchMessageW(&Message);
        }
    }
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

static LRESULT CALLBACK
MouseHookProc(int Code, WPARAM wParam, LPARAM lParam)
{
    MSLLHOOKSTRUCT *Info = (MSLLHOOKSTRUCT *)lParam;
    HWND Window;

    if (Code == HC_ACTION && (Info->flags & LLMHF_INJECTED))
    {
        Window = WindowFromPoint(Info->pt);
        if (Window != InputTarget)
        {
            InputMissed = Window;
            InputMissedAt = Info->pt;
            InputWasMissed = TRUE;
        }
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static LRESULT CALLBACK
VetoHookProc(int Code, WPARAM wParam, LPARAM lParam)
{
    if (Code == HCBT_ACTIVATE && (HWND)wParam == OtherWindow)
    {
        ActivationVetoed = TRUE;
        if (UnlockInVeto)
        {
            UnlockInVeto = FALSE;
            SetLastError(0xdeadbeef);
            UnlockedInVeto = LockSetForegroundWindow(LSFW_UNLOCK);
            UnlockInVetoError = GetLastError();
        }
        return 1;
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static BOOL
TargetReachable(HWND Target, POINT Point, POINT Last)
{
    RECT Clip;

    if (!SetCursorPos(Point.x, Point.y))
    {
        ok(FALSE, "SetCursorPos failed: %lu\n", GetLastError());
        return FALSE;
    }
    if (!GetClipCursor(&Clip) || !PtInRect(&Clip, Point) || !PtInRect(&Clip, Last) ||
        WindowFromPoint(Point) != Target || WindowFromPoint(Last) != Target)
    {
        skip("The cursor cannot reach %p at (%ld,%ld): window %p\n", Target, Point.x, Point.y, WindowFromPoint(Point));
        return FALSE;
    }
    InputTarget = Target;
    InputMissed = NULL;
    InputWasMissed = FALSE;
    return TRUE;
}

static BOOL
WaitPumping(HANDLE Object, BOOL *Done, BOOL WatchInput)
{
    MSG Message;
    DWORD Wait;

    for (;;)
    {
        if (Done && *Done)
            return TRUE;
        if (WatchInput && InputWasMissed)
        {
            ok(FALSE, "The input reached window %p at (%ld,%ld) instead of %p\n", InputMissed, InputMissedAt.x,
               InputMissedAt.y, InputTarget);
            return FALSE;
        }
        Wait = MsgWaitForMultipleObjects(Object ? 1 : 0, &Object, FALSE, INFINITE, QS_ALLINPUT);
        if (Object && Wait == WAIT_OBJECT_0)
            return TRUE;
        if (Wait != WAIT_OBJECT_0 + (Object ? 1 : 0))
        {
            ok(FALSE, "MsgWaitForMultipleObjects returned %lu: %lu\n", Wait, GetLastError());
            return FALSE;
        }
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
}

static BOOL
ClickWindow(HWND hWnd, POINT Point, BOOL *Clicked)
{
    INPUT Input[2];

    if (!TargetReachable(hWnd, Point, Point))
        return FALSE;
    MouseInput(&Input[0], MOUSEEVENTF_LEFTDOWN, 0, 0);
    MouseInput(&Input[1], MOUSEEVENTF_LEFTUP, 0, 0);
    if (SendInput(ARRAYSIZE(Input), Input, sizeof(INPUT)) != ARRAYSIZE(Input))
    {
        ok(FALSE, "SendInput failed: %lu\n", GetLastError());
        return FALSE;
    }
    return WaitPumping(NULL, Clicked, TRUE);
}

START_TEST(ForegroundLockClick)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 64];
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Child = { 0 };
    WNDCLASSW Class = { 0 };
    HANDLE Ready = NULL, Stop = NULL, Objects[2];
    INPUT Input[3];
    POINT Cursor, Center, Last;
    char **Arguments;
    HWND hWnd = NULL, Control, Target;
    POINT ParentPoint = { 150, 160 }, ControlPoint = { 90, 130 }, OtherPoint = { 335, 160 };
    HHOOK Hook = NULL, VetoHook = NULL;
    DWORD Result, Wait, Length;
    BOOL HaveCursor, Locked = FALSE, Unlocked, Delivered = FALSE;
    HRESULT hr;
    int Count;

    Count = winetest_get_mainargs(&Arguments);
    if (Count >= 3 && !strcmp(Arguments[2], "child"))
    {
        if (Count < 5)
            ExitProcess(CHILD_ERROR);
        RunChild(Arguments);
        return;
    }

    HaveCursor = GetCursorPos(&Cursor);
    Class.lpfnWndProc = ParentProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"ForegroundLockClick";
    RegisterClassW(&Class);
    hWnd = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"ForegroundLockClick", WS_POPUP | WS_VISIBLE,
                           50, 100, 200, 120, NULL, NULL, Class.hInstance, NULL);
    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!hWnd)
        goto Cleanup;
    Control = CreateWindowExW(0, Class.lpszClassName, L"ForegroundLockClick control", WS_CHILD | WS_VISIBLE,
                              10, 10, 60, 40, hWnd, NULL, Class.hInstance, NULL);
    ok(Control != NULL, "CreateWindowExW for the control failed: %lu\n", GetLastError());
    if (!Control)
        goto Cleanup;
    OtherWindow = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"ForegroundLockClick other", WS_POPUP,
                                  270, 100, 130, 120, NULL, NULL, Class.hInstance, NULL);
    ok(OtherWindow != NULL, "CreateWindowExW for the other window failed: %lu\n", GetLastError());
    if (!OtherWindow)
        goto Cleanup;
    ShowWindow(OtherWindow, SW_SHOWNOACTIVATE);
    UpdateWindow(OtherWindow);
    UpdateWindow(hWnd);
    Hook = SetWindowsHookExW(WH_MOUSE_LL, MouseHookProc, Class.hInstance, 0);
    ok(Hook != NULL, "SetWindowsHookExW failed: %lu\n", GetLastError());
    if (!Hook)
        goto Cleanup;
    if (!ClickWindow(hWnd, ParentPoint, &ParentClicked))
        goto Cleanup;
    ok(GetForegroundWindow() == hWnd, "The clicked window %p is not the foreground window %p\n", hWnd,
       GetForegroundWindow());

    Locked = LockSetForegroundWindow(LSFW_LOCK);
    ok(Locked, "LockSetForegroundWindow(LSFW_LOCK) failed: %lu\n", GetLastError());
    if (!Locked)
        goto Cleanup;

    if (!ClickWindow(Control, ControlPoint, &ControlClicked))
        goto Cleanup;
    ok(GetForegroundWindow() == hWnd, "A click on its control changed the foreground window %p to %p\n", hWnd,
       GetForegroundWindow());
    SetLastError(0xdeadbeef);
    Unlocked = LockSetForegroundWindow(LSFW_UNLOCK);
    ok(Unlocked, "The lock was lost on a click inside the foreground window: %lu\n", GetLastError());
    Locked = LockSetForegroundWindow(LSFW_LOCK);
    ok(Locked, "LockSetForegroundWindow(LSFW_LOCK) failed again: %lu\n", GetLastError());
    if (!Locked)
        goto Cleanup;

    VetoHook = SetWindowsHookExW(WH_CBT, VetoHookProc, NULL, GetCurrentThreadId());
    ok(VetoHook != NULL, "SetWindowsHookExW for WH_CBT failed: %lu\n", GetLastError());
    if (!VetoHook)
        goto Cleanup;
    if (!ClickWindow(OtherWindow, OtherPoint, &OtherClicked))
        goto Cleanup;
    UnhookWindowsHookEx(VetoHook);
    VetoHook = NULL;
    ok(ActivationVetoed, "The click on the background window did not try to activate it\n");
    ok(GetForegroundWindow() == hWnd, "A vetoed activation changed the foreground window %p to %p\n", hWnd,
       GetForegroundWindow());
    SetLastError(0xdeadbeef);
    Unlocked = LockSetForegroundWindow(LSFW_UNLOCK);
    ok(Unlocked, "The lock was lost on a click whose activation was vetoed: %lu\n", GetLastError());
    Locked = LockSetForegroundWindow(LSFW_LOCK);
    ok(Locked, "LockSetForegroundWindow(LSFW_LOCK) failed after the vetoed click: %lu\n", GetLastError());
    if (!Locked)
        goto Cleanup;

    VetoHook = SetWindowsHookExW(WH_CBT, VetoHookProc, NULL, GetCurrentThreadId());
    ok(VetoHook != NULL, "SetWindowsHookExW for WH_CBT failed again: %lu\n", GetLastError());
    if (!VetoHook)
        goto Cleanup;
    ActivationVetoed = FALSE;
    OtherClicked = FALSE;
    UnlockInVeto = TRUE;
    if (!ClickWindow(OtherWindow, OtherPoint, &OtherClicked))
        goto Cleanup;
    UnhookWindowsHookEx(VetoHook);
    VetoHook = NULL;
    ok(ActivationVetoed, "The second click on the background window did not try to activate it\n");
    ok(UnlockedInVeto, "The owner could not unlock while it vetoed the activation: %lu\n", UnlockInVetoError);
    SetLastError(0xdeadbeef);
    Unlocked = LockSetForegroundWindow(LSFW_UNLOCK);
    ok(!Unlocked, "The lock came back after the owner unlocked while it vetoed the activation\n");
    Locked = LockSetForegroundWindow(LSFW_LOCK);
    ok(Locked, "LockSetForegroundWindow(LSFW_LOCK) failed after the unlock in the veto: %lu\n", GetLastError());
    if (!Locked)
        goto Cleanup;

    Length = GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    ok(Length != 0 && Length < ARRAYSIZE(Path), "GetModuleFileNameW failed: %lu\n", GetLastError());
    if (Length == 0 || Length >= ARRAYSIZE(Path))
        goto Cleanup;

    Ready = CreateEventW(&Inherit, TRUE, FALSE, NULL);
    Stop = CreateEventW(&Inherit, TRUE, FALSE, NULL);
    ok(Ready != NULL && Stop != NULL, "CreateEventW failed: %lu\n", GetLastError());
    if (!Ready || !Stop)
        goto Cleanup;

    hr = StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\" ForegroundLockClick child %lu %lu", Path,
                          HandleToUlong(Ready), HandleToUlong(Stop));
    ok(SUCCEEDED(hr), "StringCchPrintfW failed: 0x%lx\n", hr);
    if (FAILED(hr))
        goto Cleanup;

    if (!CreateProcessW(Path, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Child))
    {
        ok(FALSE, "CreateProcessW failed: %lu\n", GetLastError());
        goto Cleanup;
    }
    Objects[0] = Ready;
    Objects[1] = Child.hProcess;
    Wait = WaitForMultipleObjects(ARRAYSIZE(Objects), Objects, FALSE, INFINITE);
    ok(Wait == WAIT_OBJECT_0, "The child did not get ready: %lu\n", Wait);

    if (Wait == WAIT_OBJECT_0)
    {
        Center.x = CHILD_X + CHILD_CX / 2;
        Center.y = CHILD_Y + CHILD_CY / 2;
        Target = FindWindowW(L"ForegroundLockClickChild", NULL);
        ok(Target != NULL, "The child window was not found: %lu\n", GetLastError());
        Last.x = Center.x + 10;
        Last.y = Center.y + 10;
        if (Target && TargetReachable(Target, Center, Last))
        {
            MouseInput(&Input[0], MOUSEEVENTF_LEFTDOWN, 0, 0);
            MouseInput(&Input[1], MOUSEEVENTF_LEFTUP, 0, 0);
            MouseInput(&Input[2], MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE, Last.x, Last.y);
            Delivered = SendInput(ARRAYSIZE(Input), Input, sizeof(INPUT)) == ARRAYSIZE(Input);
            ok(Delivered, "SendInput failed: %lu\n", GetLastError());
        }
    }

    if (Delivered)
        Delivered = WaitPumping(Child.hProcess, NULL, TRUE);
    if (!Delivered)
    {
        SetEvent(Stop);
        WaitPumping(Child.hProcess, NULL, FALSE);
    }
    Result = CHILD_ERROR;
    GetExitCodeProcess(Child.hProcess, &Result);
    ok(!(Result & CHILD_ERROR), "The child failed: 0x%lx\n", Result);
    if (Delivered)
    {
        ok(Result & GOT_DOWN, "The click on the child window was swallowed: 0x%lx\n", Result);
        ok(Result & GOT_UP, "The child window did not receive the button release: 0x%lx\n", Result);
        ok(Result & FOREGROUND, "The clicked child window did not become the foreground window: 0x%lx\n", Result);
    }

Cleanup:
    if (Child.hProcess)
    {
        CloseHandle(Child.hProcess);
        CloseHandle(Child.hThread);
    }
    if (Stop)
        CloseHandle(Stop);
    if (Ready)
        CloseHandle(Ready);
    if (Locked)
        LockSetForegroundWindow(LSFW_UNLOCK);
    if (VetoHook)
        UnhookWindowsHookEx(VetoHook);
    if (Hook)
        UnhookWindowsHookEx(Hook);
    if (OtherWindow)
        DestroyWindow(OtherWindow);
    if (hWnd)
        DestroyWindow(hWnd);
    if (HaveCursor)
        SetCursorPos(Cursor.x, Cursor.y);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
