/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a window hears when it loses the foreground, and what happens to active windows in the background
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"BackgroundActivationTest"
#define WM_TAKE_FOREGROUND (WM_APP + 1)
#define MAXIMUM_ENTRIES 64

typedef enum _KIND
{
    MessageEntry,
    EventEntry
} KIND;

typedef struct _ENTRY
{
    KIND Kind;
    HWND Window;
    UINT Code;
    WPARAM WParam;
} ENTRY;

typedef enum _LOSS
{
    SetsForeground,
    OtherTakesIt,
    Hides,
    Minimizes
} LOSS;

static const char *const s_LossNames[] = { "SetForegroundWindow", "taken by the other thread", "SW_HIDE", "SW_MINIMIZE" };

static ENTRY s_Entries[MAXIMUM_ENTRIES];
static UINT s_Count;
static BOOL s_Recording;
static HWND s_Other;
static HWND s_Menu;
static UINT s_MenuLoss;
static BOOL s_CapturedInMenu;

static void Record(KIND Kind, HWND Window, UINT Code, WPARAM WParam)
{
    if (!s_Recording || s_Count == MAXIMUM_ENTRIES)
        return;
    s_Entries[s_Count].Kind = Kind;
    s_Entries[s_Count].Window = Window;
    s_Entries[s_Count].Code = Code;
    s_Entries[s_Count].WParam = WParam;
    s_Count++;
}

static INT Find(KIND Kind, HWND Window, UINT Code)
{
    UINT i;

    for (i = 0; i < s_Count; i++)
    {
        if (s_Entries[i].Kind == Kind && s_Entries[i].Window == Window && s_Entries[i].Code == Code)
            return i;
    }
    return -1;
}

static UINT Count(KIND Kind, HWND Window, UINT Code)
{
    UINT i, Result = 0;

    for (i = 0; i < s_Count; i++)
        Result += s_Entries[i].Kind == Kind && s_Entries[i].Window == Window && s_Entries[i].Code == Code;
    return Result;
}

static void StartRecording(void)
{
    s_Count = 0;
    s_Recording = TRUE;
}

static void CALLBACK EventProc(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    if (Object == OBJID_WINDOW)
        Record(EventEntry, Window, Event, 0);
}

static LRESULT CALLBACK WindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Window != s_Other)
        Record(MessageEntry, Window, Message, WParam);
    if (Message == WM_ENTERIDLE && Window == s_Menu)
    {
        s_Menu = NULL;
        ok(GetCapture() == Window, "Capture %p, expected %p\n", GetCapture(), Window);
        ShowWindow(Window, s_MenuLoss);
        s_CapturedInMenu = GetCapture() != NULL;
        EndMenu();
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static LRESULT CALLBACK OtherProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_TAKE_FOREGROUND)
        return SetForegroundWindow(Window);
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static HWND CreateTestWindow(INT X)
{
    return CreateWindowExW(0, CLASSNAME, L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, X, 50, 200, 200, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
}

static DWORD WINAPI OtherThread(PVOID Ready)
{
    MSG Message;

    s_Other = CreateTestWindow(500);
    if (s_Other != NULL)
        SetWindowLongPtrW(s_Other, GWLP_WNDPROC, (LONG_PTR)OtherProc);
    SetEvent(Ready);
    while (s_Other != NULL && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    if (s_Other != NULL)
        DestroyWindow(s_Other);
    return 0;
}

static void Drain(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

/* The other thread has the foreground, and the windows of this one have heard of it */
static void GiveForegroundAway(void)
{
    SendMessageW(s_Other, WM_TAKE_FOREGROUND, 0, 0);
    Drain();
    SendMessageW(s_Other, WM_NULL, 0, 0);
    Drain();
}

static BOOL TakeForeground(HWND Window)
{
    INPUT Input[2] = { { INPUT_KEYBOARD } };

    /* Who sends input may set the foreground window */
    Input[0].ki.wVk = VK_F13;
    Input[1] = Input[0];
    Input[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, Input, sizeof(INPUT));
    SetForegroundWindow(Window);
    SetFocus(Window);
    Drain();
    ok(GetForegroundWindow() == Window, "Foreground %p, expected %p\n", GetForegroundWindow(), Window);
    ok(GetActiveWindow() == Window, "Active %p, expected %p\n", GetActiveWindow(), Window);
    return GetForegroundWindow() == Window;
}

static void Lose(HWND Window, LOSS Loss)
{
    if (Loss == SetsForeground)
        SetForegroundWindow(s_Other);
    else if (Loss == OtherTakesIt)
        GiveForegroundAway();
    else
        ShowWindow(Window, Loss == Hides ? SW_HIDE : SW_MINIMIZE);
}

static void Test_CaptureEnds(LOSS Loss)
{
    HWND Window;
    INT Cancel, Changed, Inactive;

    winetest_push_context("%s", s_LossNames[Loss]);
    GiveForegroundAway();
    Window = CreateTestWindow(50);
    if (TakeForeground(Window))
    {
        SetCapture(Window);
        StartRecording();
        Lose(Window, Loss);
        s_Recording = FALSE;
        Cancel = Find(MessageEntry, Window, WM_CANCELMODE);
        Changed = Find(MessageEntry, Window, WM_CAPTURECHANGED);
        Inactive = Find(MessageEntry, Window, WM_NCACTIVATE);
        ok(Cancel >= 0, "No WM_CANCELMODE\n");
        ok(Changed > Cancel, "WM_CAPTURECHANGED at %d, WM_CANCELMODE at %d\n", Changed, Cancel);
        ok(Inactive > Changed, "WM_NCACTIVATE at %d, WM_CAPTURECHANGED at %d\n", Inactive, Changed);
        ok(Count(MessageEntry, Window, WM_CANCELMODE) == 1, "%u WM_CANCELMODE\n",
           Count(MessageEntry, Window, WM_CANCELMODE));
        ok(GetCapture() == NULL, "Capture %p\n", GetCapture());
        ok(GetActiveWindow() == NULL, "Active %p\n", GetActiveWindow());

        ShowWindow(Window, SW_SHOWNORMAL);
        if (TakeForeground(Window))
        {
            StartRecording();
            Lose(Window, Loss);
            s_Recording = FALSE;
            ok(Find(MessageEntry, Window, WM_NCACTIVATE) >= 0, "No WM_NCACTIVATE\n");
            ok(Find(MessageEntry, Window, WM_CANCELMODE) < 0, "WM_CANCELMODE without a capture\n");
        }
    }
    DestroyWindow(Window);
    winetest_pop_context();
}

static void Test_MenuEnds(UINT Command)
{
    HMENU Menu = CreatePopupMenu();
    HWND Window;
    BOOL Result;
    INT Cancel, Exit, Inactive;

    winetest_push_context("menu, command %u", Command);
    AppendMenuW(Menu, MF_STRING, 1, L"one");
    AppendMenuW(Menu, MF_STRING, 2, L"two");
    GiveForegroundAway();
    Window = CreateTestWindow(50);
    if (TakeForeground(Window))
    {
        s_Menu = Window;
        s_MenuLoss = Command;
        s_CapturedInMenu = TRUE;
        StartRecording();
        Result = TrackPopupMenu(Menu, 0, 300, 300, 0, Window, NULL);
        s_Recording = FALSE;
        ok(Result == TRUE, "TrackPopupMenu returned %d\n", Result);
        ok(!s_CapturedInMenu, "The menu kept the capture\n");
        Cancel = Find(MessageEntry, Window, WM_CANCELMODE);
        Exit = Find(MessageEntry, Window, WM_EXITMENULOOP);
        Inactive = Find(MessageEntry, Window, WM_NCACTIVATE);
        ok(Cancel >= 0, "No WM_CANCELMODE\n");
        ok(Exit > Cancel, "WM_EXITMENULOOP at %d, WM_CANCELMODE at %d\n", Exit, Cancel);
        ok(Inactive > Exit, "WM_NCACTIVATE at %d, WM_EXITMENULOOP at %d\n", Inactive, Exit);
        ok(Count(MessageEntry, Window, WM_EXITMENULOOP) == 1, "%u WM_EXITMENULOOP\n",
           Count(MessageEntry, Window, WM_EXITMENULOOP));
        ok(Count(MessageEntry, Window, WM_UNINITMENUPOPUP) == 1, "%u WM_UNINITMENUPOPUP\n",
           Count(MessageEntry, Window, WM_UNINITMENUPOPUP));
        ok(IsMenu(Menu), "The menu was destroyed\n");
    }
    DestroyWindow(Window);
    DestroyMenu(Menu);
    winetest_pop_context();
}

static void Test_Background(BOOL Second)
{
    HWND Window, Next = NULL;

    winetest_push_context(Second ? "two windows" : "one window");
    GiveForegroundAway();
    if (Second)
        Next = CreateTestWindow(250);
    Window = CreateTestWindow(50);
    if (TakeForeground(Window))
    {
        GiveForegroundAway();
        ok(GetForegroundWindow() == s_Other, "Foreground %p, expected %p\n", GetForegroundWindow(), s_Other);
        ok(GetActiveWindow() == NULL, "Active %p\n", GetActiveWindow());

        StartRecording();
        SetActiveWindow(Window);
        s_Recording = FALSE;
        ok(GetForegroundWindow() == s_Other, "Foreground %p, expected %p\n", GetForegroundWindow(), s_Other);
        ok(GetActiveWindow() == Window, "Active %p, expected %p\n", GetActiveWindow(), Window);
        ok(Count(EventEntry, Window, EVENT_SYSTEM_FOREGROUND) == 1, "%u foreground events\n",
           Count(EventEntry, Window, EVENT_SYSTEM_FOREGROUND));
        ok(Find(EventEntry, Window, EVENT_SYSTEM_FOREGROUND) < Find(MessageEntry, Window, WM_NCACTIVATE),
           "The event came after WM_NCACTIVATE\n");

        StartRecording();
        ShowWindow(Window, SW_HIDE);
        s_Recording = FALSE;
        ok(GetActiveWindow() == Window, "Hidden: active %p, expected %p\n", GetActiveWindow(), Window);
        ok(GetFocus() == NULL, "Hidden: focus %p\n", GetFocus());
        ok(Find(MessageEntry, Window, WM_NCACTIVATE) < 0, "Hidden: WM_NCACTIVATE\n");
        ok(Find(MessageEntry, Window, WM_ACTIVATE) < 0, "Hidden: WM_ACTIVATE\n");
        ok(Find(MessageEntry, Window, WM_KILLFOCUS) >= 0, "Hidden: no WM_KILLFOCUS\n");

        ShowWindow(Window, SW_SHOWNA);
        SetFocus(Window);
        StartRecording();
        ShowWindow(Window, SW_MINIMIZE);
        s_Recording = FALSE;
        ok(GetActiveWindow() == Window, "Minimized: active %p, expected %p\n", GetActiveWindow(), Window);
        ok(GetFocus() == NULL, "Minimized: focus %p\n", GetFocus());
        ok(Find(MessageEntry, Window, WM_NCACTIVATE) < 0, "Minimized: WM_NCACTIVATE\n");
        ok(GetForegroundWindow() == s_Other, "Foreground %p, expected %p\n", GetForegroundWindow(), s_Other);
    }
    DestroyWindow(Window);
    if (Next != NULL)
        DestroyWindow(Next);
    winetest_pop_context();
}

static void Test_RestoreInFront(void)
{
    HWND Window;

    winetest_push_context("restore in front");
    GiveForegroundAway();
    Window = CreateTestWindow(50);
    if (TakeForeground(Window))
    {
        ShowWindow(Window, SW_SHOWMINIMIZED);
        ok(GetForegroundWindow() == Window, "Foreground %p, expected %p\n", GetForegroundWindow(), Window);
        StartRecording();
        ShowWindow(Window, SW_RESTORE);
        s_Recording = FALSE;
        ok(Find(MessageEntry, Window, WM_NCACTIVATE) < 0, "WM_NCACTIVATE\n");
        ok(Count(MessageEntry, Window, WM_WINDOWPOSCHANGING) == 1, "%u WM_WINDOWPOSCHANGING\n",
           Count(MessageEntry, Window, WM_WINDOWPOSCHANGING));
        ok(Count(MessageEntry, Window, WM_ACTIVATE) == 1, "%u WM_ACTIVATE\n", Count(MessageEntry, Window, WM_ACTIVATE));
        ok(GetFocus() == Window, "Focus %p, expected %p\n", GetFocus(), Window);
    }
    DestroyWindow(Window);
    winetest_pop_context();
}

static void Test_Switch(BOOL Minimized)
{
    HWND First, Window;

    winetest_push_context("SwitchToThisWindow(FALSE), minimized %d", Minimized);
    GiveForegroundAway();
    Window = CreateTestWindow(50);
    if (Minimized)
        ShowWindow(Window, SW_MINIMIZE);
    First = CreateTestWindow(250);
    if (TakeForeground(First))
    {
        SwitchToThisWindow(Window, FALSE);
        Drain();
        ok(GetForegroundWindow() == Window, "Foreground %p, expected %p\n", GetForegroundWindow(), Window);
        ok(GetActiveWindow() == Window, "Active %p, expected %p\n", GetActiveWindow(), Window);
        ok(GetFocus() == (Minimized ? NULL : Window), "Focus %p\n", GetFocus());
        ok(IsIconic(Window) == Minimized, "Minimized %d\n", IsIconic(Window));
        ok(GetWindow(First, GW_HWNDNEXT) == NULL || !IsWindowVisible(GetWindow(First, GW_HWNDNEXT)) ||
           GetWindow(First, GW_HWNDNEXT) == GetShellWindow(), "The last window in front is not at the bottom, below it %p\n",
           GetWindow(First, GW_HWNDNEXT));
    }
    DestroyWindow(First);
    DestroyWindow(Window);
    winetest_pop_context();
}

START_TEST(BackgroundActivation)
{
    WNDCLASSW Class = { 0 };
    HWINEVENTHOOK Hook;
    HANDLE Ready, Thread;
    DWORD ThreadId;
    LOSS Loss;

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());
    Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, OtherThread, Ready, 0, &ThreadId);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    WaitForSingleObject(Ready, INFINITE);
    ok(s_Other != NULL, "No window in the other thread\n");
    if (s_Other != NULL)
    {
        Hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, GetModuleHandleW(NULL), EventProc, 0,
                               GetCurrentThreadId(), WINEVENT_INCONTEXT);
        ok(Hook != NULL, "SetWinEventHook failed\n");
        for (Loss = SetsForeground; Loss <= Minimizes; Loss++)
            Test_CaptureEnds(Loss);
        Test_MenuEnds(SW_MINIMIZE);
        Test_MenuEnds(SW_HIDE);
        Test_Background(FALSE);
        Test_Background(TRUE);
        Test_RestoreInFront();
        Test_Switch(FALSE);
        Test_Switch(TRUE);
        UnhookWinEvent(Hook);
        PostThreadMessageW(ThreadId, WM_QUIT, 0, 0);
    }
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CloseHandle(Ready);
    UnregisterClassW(CLASSNAME, GetModuleHandleW(NULL));
}
