/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A confined pointer is released when the foreground changes, whichever way the program leaves it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

static const POINT Spot = { 500, 300 };

typedef enum _LEAVE
{
    LeaveExit,
    LeaveCrash,
    LeaveKilled,
    LeaveDestroy,
    LeaveHide,
    LeaveMinimize,
    LeaveGive,
    LeaveClicked,
    LeaveSecondWindow,
    LeaveAttachThread,
    LeaveAttachedToThread,
    LeaveDetach,
    LeaveNoWindow,
} LEAVE;

static const struct
{
    LEAVE Leave;
    const char *Name;
    BOOL Acts;
    BOOL ConfinedAfterAct;
    BOOL ConfinedAfterEnd;
} Cases[] =
{
    { LeaveExit, "exit", FALSE, FALSE, FALSE },
    { LeaveCrash, "crash", FALSE, FALSE, FALSE },
    { LeaveKilled, "killed", FALSE, FALSE, FALSE },
    { LeaveDestroy, "window destroyed", TRUE, FALSE, FALSE },
    { LeaveHide, "window hidden", TRUE, FALSE, FALSE },
    { LeaveMinimize, "window minimized", TRUE, FALSE, FALSE },
    { LeaveGive, "foreground given away", TRUE, FALSE, FALSE },
    { LeaveClicked, "other window clicked", TRUE, FALSE, FALSE },
    { LeaveSecondWindow, "second window activated", TRUE, TRUE, FALSE },
    { LeaveAttachThread, "thread attached to it", TRUE, TRUE, FALSE },
    { LeaveAttachedToThread, "attached to a thread", TRUE, TRUE, FALSE },
    { LeaveDetach, "detached from a thread", TRUE, TRUE, FALSE },
    { LeaveNoWindow, "never in the foreground", FALSE, FALSE, TRUE },
};

static void DrainMessages(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static HWND CreateTestWindow(const WCHAR *Name, int Left)
{
    WNDCLASSW Class = { 0 };

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = Name;
    RegisterClassW(&Class);
    return CreateWindowExW(WS_EX_TOPMOST, Name, Name, WS_POPUP | WS_VISIBLE, Left, 250, 100, 100,
                           NULL, NULL, Class.hInstance, NULL);
}

static BOOL ClickWindow(HWND Window)
{
    INPUT Input[2] = { { INPUT_MOUSE }, { INPUT_MOUSE } };
    MSG Msg;

    SetWindowPos(Window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    Input[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    Input[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    if (SendInput(2, Input, sizeof(INPUT)) != 2)
        return FALSE;
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
    {
        DispatchMessageW(&Msg);
        if (Msg.message == WM_LBUTTONUP && Msg.hwnd == Window)
            break;
    }
    return GetForegroundWindow() == Window;
}

static BOOL ActivateByClick(HWND Window)
{
    RECT Rect;

    return GetWindowRect(Window, &Rect) &&
           SetCursorPos((Rect.left + Rect.right) / 2, (Rect.top + Rect.bottom) / 2) &&
           ClickWindow(Window);
}

static DWORD WINAPI AttachingThread(PVOID Parameter)
{
    HANDLE *Events = Parameter;
    MSG Msg;

    PeekMessageW(&Msg, NULL, 0, 0, PM_NOREMOVE);
    SetEvent(Events[0]);
    WaitForSingleObject(Events[1], INFINITE);
    return 0;
}

static int RunChild(LEAVE Leave, HWND ParentWindow, HANDLE Ready, HANDLE Continue)
{
    RECT Clip = { Spot.x, Spot.y, Spot.x + 1, Spot.y + 1 };
    HWND Window = NULL, Second = NULL;
    HANDLE Events[2], Thread = NULL;
    DWORD ThreadId;

    if (Leave == LeaveSecondWindow)
        Second = CreateTestWindow(L"ClipSecond", 700);
    if (Leave != LeaveNoWindow)
    {
        Window = CreateTestWindow(L"ClipChild", 300);
        if (!Window || !ActivateByClick(Window))
            return 1;
    }
    if (!SetCursorPos(Spot.x, Spot.y) || !ClipCursor(&Clip))
        return 2;
    SetEvent(Ready);
    while (MsgWaitForMultipleObjects(1, &Continue, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
        DrainMessages();

    switch (Leave)
    {
        case LeaveCrash:
            SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
            RaiseException(0xE0000001, EXCEPTION_NONCONTINUABLE, 0, NULL);
            break;
        case LeaveDestroy:
            DestroyWindow(Window);
            break;
        case LeaveHide:
            ShowWindow(Window, SW_HIDE);
            break;
        case LeaveMinimize:
            ShowWindow(Window, SW_MINIMIZE);
            break;
        case LeaveGive:
            SetForegroundWindow(ParentWindow);
            break;
        case LeaveSecondWindow:
            SetActiveWindow(Second);
            break;
        case LeaveAttachThread:
        case LeaveAttachedToThread:
        case LeaveDetach:
            Events[0] = CreateEventW(NULL, FALSE, FALSE, NULL);
            Events[1] = CreateEventW(NULL, FALSE, FALSE, NULL);
            Thread = CreateThread(NULL, 0, AttachingThread, Events, 0, &ThreadId);
            WaitForSingleObject(Events[0], INFINITE);
            if (!AttachThreadInput(Leave == LeaveAttachThread ? ThreadId : GetCurrentThreadId(),
                                   Leave == LeaveAttachThread ? GetCurrentThreadId() : ThreadId, TRUE))
                return 3;
            if (Leave == LeaveDetach)
            {
                DrainMessages();
                if (!ClipCursor(&Clip) || !AttachThreadInput(GetCurrentThreadId(), ThreadId, FALSE))
                    return 5;
            }
            break;
        default:
            break;
    }
    DrainMessages();
    SetEvent(Ready);
    while (MsgWaitForMultipleObjects(1, &Continue, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
        DrainMessages();
    if (Thread)
    {
        SetEvent(Events[1]);
        WaitForSingleObject(Thread, INFINITE);
    }
    return 0;
}

static void CheckPointer(const char *Name, const char *When, BOOL Confined)
{
    RECT Clip = { 0 }, Expected;
    POINT Point = { -1, -1 };

    if (Confined)
        SetRect(&Expected, Spot.x, Spot.y, Spot.x + 1, Spot.y + 1);
    else
        SetRect(&Expected, GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
                GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN),
                GetSystemMetrics(SM_YVIRTUALSCREEN) + GetSystemMetrics(SM_CYVIRTUALSCREEN));
    ok(GetClipCursor(&Clip), "%s, %s: GetClipCursor failed, error %lu\n", Name, When, GetLastError());
    ok(EqualRect(&Clip, &Expected), "%s, %s: the pointer is confined to %ld,%ld-%ld,%ld, expected %ld,%ld-%ld,%ld\n",
       Name, When, Clip.left, Clip.top, Clip.right, Clip.bottom,
       Expected.left, Expected.top, Expected.right, Expected.bottom);
    ok(SetCursorPos(Spot.x + 30, Spot.y + 20), "%s, %s: SetCursorPos failed, error %lu\n", Name, When, GetLastError());
    ok(GetCursorPos(&Point), "%s, %s: GetCursorPos failed, error %lu\n", Name, When, GetLastError());
    ok(Point.x == Spot.x + (Confined ? 0 : 30) && Point.y == Spot.y + (Confined ? 0 : 20),
       "%s, %s: the pointer moved to %ld,%ld\n", Name, When, Point.x, Point.y);
}

static BOOL WaitForChild(HANDLE Process, HANDLE Ready)
{
    HANDLE Handles[2] = { Ready, Process };
    DWORD Result;

    while ((Result = MsgWaitForMultipleObjects(2, Handles, FALSE, INFINITE, QS_ALLINPUT)) == WAIT_OBJECT_0 + 2)
        DrainMessages();
    return Result == WAIT_OBJECT_0;
}

static void TestLeave(const char *Program, UINT Index, HWND Window, HANDLE Ready, HANDLE Continue)
{
    const char *Name = Cases[Index].Name;
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    char CommandLine[MAX_PATH + 128];
    DWORD ExitCode = 0;

    ok(ClipCursor(NULL), "%s: ClipCursor failed, error %lu\n", Name, GetLastError());
    ok(ActivateByClick(Window), "%s: the test window is not in the foreground\n", Name);
    sprintf(CommandLine, "\"%s\" ClipCursorForeground child %u %p %p %p", Program, Cases[Index].Leave,
            Window, Ready, Continue);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "%s: CreateProcess failed, error %lu\n", Name, GetLastError());
        return;
    }
    if (!WaitForChild(Process.hProcess, Ready))
    {
        GetExitCodeProcess(Process.hProcess, &ExitCode);
        ok(FALSE, "%s: the program ended early with %lu\n", Name, ExitCode);
        goto Done;
    }
    CheckPointer(Name, "while confined", TRUE);

    if (Cases[Index].Leave == LeaveClicked)
    {
        SetWindowPos(Window, HWND_TOPMOST, Spot.x - 50, Spot.y - 50, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        ok(ClickWindow(Window), "%s: the test window is not in the foreground\n", Name);
        CheckPointer(Name, "after the click", FALSE);
        SetWindowPos(Window, HWND_TOPMOST, 100, 250, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    }
    if (Cases[Index].Leave == LeaveKilled)
        ok(TerminateProcess(Process.hProcess, 0), "%s: TerminateProcess failed, error %lu\n", Name, GetLastError());
    else
        SetEvent(Continue);
    if (WaitForChild(Process.hProcess, Ready))
    {
        if (Cases[Index].Acts)
            CheckPointer(Name, "still running", Cases[Index].ConfinedAfterAct);
        SetEvent(Continue);
        WaitForSingleObject(Process.hProcess, INFINITE);
    }
    else
        ok(Cases[Index].Leave == LeaveCrash || Cases[Index].Leave == LeaveKilled, "%s: the program ended early\n", Name);
    CheckPointer(Name, "after the end", Cases[Index].ConfinedAfterEnd);

Done:
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

START_TEST(ClipCursorForeground)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    char **Arguments;
    int Count = winetest_get_mainargs(&Arguments);
    HANDLE Ready, Continue;
    HWND Window;
    UINT i;

    if (Count >= 7 && !strcmp(Arguments[2], "child"))
    {
        HWND Parent;
        UINT Leave;

        if (sscanf(Arguments[3], "%u", &Leave) != 1 || sscanf(Arguments[4], "%p", &Parent) != 1 ||
            sscanf(Arguments[5], "%p", &Ready) != 1 || sscanf(Arguments[6], "%p", &Continue) != 1)
            ExitProcess(4);
        ExitProcess(RunChild(Leave, Parent, Ready, Continue));
    }

    Ready = CreateEventW(&Inherit, FALSE, FALSE, NULL);
    Continue = CreateEventW(&Inherit, FALSE, FALSE, NULL);
    Window = CreateTestWindow(L"ClipParent", 100);
    ok(Ready && Continue && Window, "the test could not be set up, error %lu\n", GetLastError());
    if (Ready && Continue && Window)
    {
        for (i = 0; i < _countof(Cases); ++i)
            TestLeave(Arguments[0], i, Window, Ready, Continue);
    }
    ClipCursor(NULL);
    DestroyWindow(Window);
    CloseHandle(Ready);
    CloseHandle(Continue);
}
