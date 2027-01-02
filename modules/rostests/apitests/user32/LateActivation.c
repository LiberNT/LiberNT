/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What happens to a window created while another thread has not handled its activation yet
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

typedef struct _OTHER
{
    HANDLE Ready, Pump, Pumped, Stopped, Resume;
    HWND Window;
    HWND Active;
    LONG Activated, Deactivated;
    HWND Front;
    BOOL Stop, Quit;
} OTHER;

static OTHER Other;

static LRESULT CALLBACK OtherProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ACTIVATE)
    {
        if (LOWORD(wParam) != WA_INACTIVE)
            Other.Activated++;
        else
            Other.Deactivated++;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

/* The thread stops in the middle of its activation */
static LRESULT CALLBACK StopHook(int Code, WPARAM wParam, LPARAM lParam)
{
    if (Code == HCBT_ACTIVATE && (HWND)wParam == Other.Window && Other.Stop)
    {
        Other.Stop = FALSE;
        SetEvent(Other.Stopped);
        WaitForSingleObject(Other.Resume, INFINITE);
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static DWORD WINAPI OtherThread(PVOID Parameter)
{
    HHOOK Hook = SetWindowsHookExW(WH_CBT, StopHook, NULL, GetCurrentThreadId());
    MSG Message;

    Other.Window = CreateWindowW(L"LateActivation", L"other", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 130, 130, 300, 200, NULL, NULL,
                                 GetModuleHandleW(NULL), NULL);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    SetEvent(Other.Ready);
    for (;;)
    {
        WaitForSingleObject(Other.Pump, INFINITE);
        if (Other.Quit)
            break;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        if (Other.Front != NULL)
            SetForegroundWindow(Other.Front);
        Other.Active = GetActiveWindow();
        SetEvent(Other.Pumped);
    }
    DestroyWindow(Other.Window);
    UnhookWindowsHookEx(Hook);
    return 0;
}

static void PumpOther(void)
{
    SetEvent(Other.Pump);
    WaitForSingleObject(Other.Pumped, INFINITE);
}

static BOOL IsAbove(HWND Upper, HWND Lower)
{
    while (Lower != NULL && Lower != Upper)
        Lower = GetWindow(Lower, GW_HWNDPREV);
    return Lower == Upper;
}

static HWND Create(const WCHAR *Title)
{
    return CreateWindowW(L"static", Title, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 300, 200, NULL, NULL, NULL, NULL);
}

enum { Destroy, Hide, GiveAway, Minimize };

/* The foreground goes to the other thread, which does not handle it before the next window is there */
static void TestLate(const char *Case, int Leave, BOOL Stop, BOOL Keeps, BOOL AboveAtFirst)
{
    HANDLE Events[] = { Other.Stopped, Other.Pumped };
    BOOL Stopped = FALSE;
    HWND First, Second;

    First = Create(L"first");
    SetForegroundWindow(First);
    PumpOther();
    Other.Activated = Other.Deactivated = 0;
    ok(GetForegroundWindow() == First, "%s: the foreground window is %p, not %p\n", Case, GetForegroundWindow(), First);

    if (Leave == Destroy)
        DestroyWindow(First);
    else if (Leave == Hide)
        ShowWindow(First, SW_HIDE);
    else if (Leave == GiveAway)
        SetForegroundWindow(Other.Window);
    else
        ShowWindow(First, SW_MINIMIZE);
    ok(GetForegroundWindow() == NULL, "%s: foreground window %p before the other thread runs\n", Case, GetForegroundWindow());
    ok(GetActiveWindow() == NULL, "%s: active window %p\n", Case, GetActiveWindow());
    if (Stop)
    {
        Other.Stop = TRUE;
        SetEvent(Other.Pump);
        Stopped = WaitForMultipleObjects(ARRAYSIZE(Events), Events, FALSE, INFINITE) == WAIT_OBJECT_0;
        ok(Stopped, "%s: the other thread was not activated\n", Case);
        Other.Stop = FALSE;
        ok(GetForegroundWindow() == NULL, "%s: foreground window %p while the other thread stops\n", Case, GetForegroundWindow());
    }

    Second = Create(L"second");
    ok(GetForegroundWindow() == (Keeps ? Second : NULL), "%s: foreground window %p after %p was created\n", Case,
       GetForegroundWindow(), Second);
    ok(GetActiveWindow() == Second, "%s: active window %p, not %p\n", Case, GetActiveWindow(), Second);
    ok(IsAbove(Second, Other.Window) == AboveAtFirst, "%s: the new window is %s the other one\n", Case,
       AboveAtFirst ? "below" : "above");
    ok(Other.Activated == 0, "%s: %ld activations of the other window too early\n", Case, Other.Activated);

    if (Stopped)
    {
        SetEvent(Other.Resume);
        WaitForSingleObject(Other.Pumped, INFINITE);
    }
    else
    {
        PumpOther();
    }
    ok(GetForegroundWindow() == (Keeps ? Second : Other.Window), "%s: foreground window %p in the end\n", Case,
       GetForegroundWindow());
    ok(GetActiveWindow() == Second, "%s: active window %p in the end, not %p\n", Case, GetActiveWindow(), Second);
    ok(IsAbove(Second, Other.Window) == Keeps, "%s: the new window ends %s the other one\n", Case, Keeps ? "below" : "above");
    ok(Other.Activated == 1, "%s: %ld activations of the other window\n", Case, Other.Activated);
    ok(Other.Deactivated == (Keeps ? 1 : 0), "%s: %ld deactivations of the other window\n", Case, Other.Deactivated);
    ok(Other.Active == (Keeps ? NULL : Other.Window), "%s: the other thread has the active window %p\n", Case, Other.Active);

    SetForegroundWindow(Second);
    PumpOther();
    ok(IsAbove(Second, Other.Window), "%s: SetForegroundWindow left the window below\n", Case);
    DestroyWindow(Second);
    DestroyWindow(First);
    PumpOther();
}

static char Log[400];

static LRESULT CALLBACK LogProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    const char *Name = Message == WM_NCACTIVATE ? "NCACTIVATE" : Message == WM_ACTIVATE ? "ACTIVATE" :
                       Message == WM_ACTIVATEAPP ? "ACTIVATEAPP" : Message == WM_SETFOCUS ? "SETFOCUS" :
                       Message == WM_KILLFOCUS ? "KILLFOCUS" : Message == WM_WINDOWPOSCHANGING ? "CHANGING" :
                       Message == WM_WINDOWPOSCHANGED ? "CHANGED" : NULL;

    if (Name != NULL && strlen(Log) < sizeof(Log) - 40)
        sprintf(Log + strlen(Log), "%s%s %x", Log[0] ? ", " : "", Name,
                Message == WM_WINDOWPOSCHANGING || Message == WM_WINDOWPOSCHANGED ? ((WINDOWPOS *)lParam)->flags : LOWORD(wParam));
    return DefWindowProcW(Window, Message, wParam, lParam);
}

/* A window that is active in a thread in the background comes to the front */
static void TestReturn(BOOL ByOther)
{
    const char *Case = ByOther ? "returned by another thread" : "returned by its own thread", *Expected;
    int Again;
    WNDCLASSW Class = { 0 };
    HWND Window;
    MSG Message;

    Class.lpfnWndProc = LogProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LateActivationLog";
    RegisterClassW(&Class);
    Window = CreateWindowW(L"LateActivationLog", L"return", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 300, 200, NULL, NULL, NULL, NULL);
    SetForegroundWindow(Other.Window);
    PumpOther();
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    SetActiveWindow(Window);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    ok(GetActiveWindow() == Window, "%s: active window %p, not %p\n", Case, GetActiveWindow(), Window);
    ok(GetForegroundWindow() == Other.Window, "%s: foreground window %p, not %p\n", Case, GetForegroundWindow(), Other.Window);
    ok(!IsAbove(Window, Other.Window), "%s: the window in the background is above\n", Case);
    for (Again = 0; Again < 2; Again++)
    {
        Log[0] = 0;
        if (ByOther)
        {
            Other.Front = Window;
            PumpOther();
            Other.Front = NULL;
            ok(Log[0] == 0, "%s: messages before the thread runs: %s\n", Case, Log);
        }
        else
        {
            SetForegroundWindow(Window);
        }
        ok(GetForegroundWindow() == Window, "%s: foreground window %p, not %p\n", Case, GetForegroundWindow(), Window);
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        Expected = Again ? "" : "NCACTIVATE 1, CHANGING 3, CHANGED 1803";
        ok(!strcmp(Log, Expected), "%s: %s: messages %s, expected %s\n", Case, Again ? "again" : "first", Log, Expected);
        ok(IsAbove(Window, Other.Window), "%s: the window did not come to the top\n", Case);
        ok(GetFocus() == Window, "%s: focus %p, not %p\n", Case, GetFocus(), Window);
    }
    PumpOther();
    DestroyWindow(Window);
    PumpOther();
}

START_TEST(LateActivation)
{
    WNDCLASSW Class = { 0 };
    HANDLE Thread;

    Class.lpfnWndProc = OtherProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LateActivation";
    RegisterClassW(&Class);
    Other.Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Other.Pump = CreateEventW(NULL, FALSE, FALSE, NULL);
    Other.Pumped = CreateEventW(NULL, FALSE, FALSE, NULL);
    Other.Stopped = CreateEventW(NULL, FALSE, FALSE, NULL);
    Other.Resume = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, OtherThread, NULL, 0, NULL);
    WaitForSingleObject(Other.Ready, INFINITE);

    TestLate("destroy", Destroy, FALSE, TRUE, TRUE);
    TestLate("hide", Hide, FALSE, TRUE, TRUE);
    TestLate("give away", GiveAway, FALSE, FALSE, TRUE);
    TestLate("minimize", Minimize, FALSE, FALSE, FALSE);
    TestLate("destroy, stopped", Destroy, TRUE, TRUE, TRUE);
    TestLate("hide, stopped", Hide, TRUE, TRUE, TRUE);
    TestLate("give away, stopped", GiveAway, TRUE, FALSE, TRUE);
    TestLate("minimize, stopped", Minimize, TRUE, FALSE, FALSE);

    TestReturn(FALSE);
    TestReturn(TRUE);

    Other.Quit = TRUE;
    SetEvent(Other.Pump);
    WaitForSingleObject(Thread, INFINITE);
}
