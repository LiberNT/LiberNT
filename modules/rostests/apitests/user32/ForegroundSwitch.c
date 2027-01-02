/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test SetForegroundWindow moving the foreground between the input queues of two threads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"ForegroundSwitchTest"
#define MAX_LOG 64
#define WM_SET_FOREGROUND (WM_APP + 1)
#define WM_QUERY_STATE (WM_APP + 2)

typedef struct _LOG_ENTRY
{
    HWND Window;
    UINT Message;
    WPARAM WParam;
    LPARAM LParam;
} LOG_ENTRY;

static CRITICAL_SECTION s_LogLock;
static LOG_ENTRY s_Log[MAX_LOG];
static UINT s_LogCount;
static volatile LONG s_Logging;
static HWND s_Main;
static HWND s_Other;
static HANDLE s_MainActive;
static HANDLE s_OtherActive;
static HANDLE s_OtherReady;
static HANDLE s_OtherDone;
static HWND s_OtherState[2];

static LRESULT CALLBACK LogProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
        case WM_ACTIVATEAPP:
        case WM_NCACTIVATE:
        case WM_ACTIVATE:
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            if (s_Logging)
            {
                EnterCriticalSection(&s_LogLock);
                if (s_LogCount < MAX_LOG)
                {
                    s_Log[s_LogCount].Window = Window;
                    s_Log[s_LogCount].Message = Message;
                    s_Log[s_LogCount].WParam = WParam;
                    s_Log[s_LogCount].LParam = LParam;
                    s_LogCount++;
                }
                LeaveCriticalSection(&s_LogLock);
            }
            if (Message == WM_SETFOCUS)
                SetEvent(Window == s_Other ? s_OtherActive : s_MainActive);
            break;

        case WM_SET_FOREGROUND:
            return SetForegroundWindow((HWND)LParam);

        case WM_QUERY_STATE:
            s_OtherState[0] = GetActiveWindow();
            s_OtherState[1] = GetFocus();
            return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static const char *MessageName(UINT Message)
{
    switch (Message)
    {
        case WM_ACTIVATEAPP: return "WM_ACTIVATEAPP";
        case WM_NCACTIVATE: return "WM_NCACTIVATE";
        case WM_ACTIVATE: return "WM_ACTIVATE";
        case WM_SETFOCUS: return "WM_SETFOCUS";
        case WM_KILLFOCUS: return "WM_KILLFOCUS";
    }
    return "?";
}

static void Pump(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static BOOL PumpUntil(HANDLE Event)
{
    DWORD Wait;

    for (;;)
    {
        Wait = MsgWaitForMultipleObjects(1, &Event, FALSE, 10000, QS_ALLINPUT);
        if (Wait == WAIT_OBJECT_0)
            return TRUE;
        if (Wait != WAIT_OBJECT_0 + 1)
            return FALSE;
        Pump();
    }
}

static void StartLog(void)
{
    Pump();
    EnterCriticalSection(&s_LogLock);
    s_LogCount = 0;
    LeaveCriticalSection(&s_LogLock);
    InterlockedExchange(&s_Logging, TRUE);
}

static void StopLog(void)
{
    SendMessageW(s_Other, WM_NULL, 0, 0);
    Pump();
    InterlockedExchange(&s_Logging, FALSE);
}

/* the messages of one window, in their order; wparam and lparam are compared only when given as other than -1 */
static void CheckWindowLog(const char *What, HWND Window, const LOG_ENTRY *Expected, UINT Count)
{
    UINT Index;
    UINT Seen = 0;

    for (Index = 0; Index < s_LogCount; Index++)
    {
        const LOG_ENTRY *Entry = &s_Log[Index];

        if (Entry->Window != Window)
            continue;
        if (Seen >= Count)
        {
            ok(0, "%s: extra message %u: %s %Ix %Ix\n", What, Seen, MessageName(Entry->Message), Entry->WParam,
               (size_t)Entry->LParam);
            Seen++;
            continue;
        }
        ok(Entry->Message == Expected[Seen].Message, "%s: message %u is %s %Ix %Ix, expected %s\n", What, Seen,
           MessageName(Entry->Message), Entry->WParam, (size_t)Entry->LParam, MessageName(Expected[Seen].Message));
        if (Entry->Message == Expected[Seen].Message && Expected[Seen].WParam != (WPARAM)-1)
            ok(Entry->WParam == Expected[Seen].WParam, "%s: message %u %s wparam %Ix, expected %Ix\n", What, Seen,
               MessageName(Entry->Message), Entry->WParam, Expected[Seen].WParam);
        if (Entry->Message == Expected[Seen].Message && Expected[Seen].LParam != (LPARAM)-1)
            ok(Entry->LParam == Expected[Seen].LParam, "%s: message %u %s lparam %Ix, expected %Ix\n", What, Seen,
               MessageName(Entry->Message), (size_t)Entry->LParam, (size_t)Expected[Seen].LParam);
        Seen++;
    }
    ok(Seen == Count, "%s: %u messages, expected %u\n", What, Seen, Count);
}

static DWORD WINAPI OtherThread(LPVOID Parameter)
{
    s_Other = CreateWindowExW(0, CLASSNAME, L"other", WS_POPUP, 300, 100, 100, 100, NULL, NULL,
                              GetModuleHandleW(NULL), NULL);
    SetWindowPos(s_Other, NULL, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
    SetEvent(s_OtherReady);
    PumpUntil(s_OtherDone);
    DestroyWindow(s_Other);
    return 0;
}

static void Test_Switch(DWORD MainId, DWORD OtherId)
{
    GUITHREADINFO Info;
    LRESULT Result;
    LOG_ENTRY MainOut[] =
    {
        { s_Main, WM_NCACTIVATE, FALSE, -1 },
        { s_Main, WM_ACTIVATE, WA_INACTIVE, 0 },
        { s_Main, WM_ACTIVATEAPP, FALSE, (LPARAM)OtherId },
        { s_Main, WM_KILLFOCUS, 0, -1 },
    };
    LOG_ENTRY OtherIn[] =
    {
        { s_Other, WM_ACTIVATEAPP, TRUE, (LPARAM)MainId },
        { s_Other, WM_NCACTIVATE, TRUE, -1 },
        { s_Other, WM_ACTIVATE, WA_ACTIVE, 0 },
        { s_Other, WM_SETFOCUS, 0, -1 },
    };
    LOG_ENTRY OtherOut[] =
    {
        { s_Other, WM_NCACTIVATE, FALSE, -1 },
        { s_Other, WM_ACTIVATE, WA_INACTIVE, 0 },
        { s_Other, WM_ACTIVATEAPP, FALSE, (LPARAM)MainId },
        { s_Other, WM_KILLFOCUS, 0, -1 },
    };
    LOG_ENTRY MainIn[] =
    {
        { s_Main, WM_ACTIVATEAPP, TRUE, (LPARAM)OtherId },
        { s_Main, WM_NCACTIVATE, TRUE, -1 },
        { s_Main, WM_ACTIVATE, WA_ACTIVE, 0 },
        { s_Main, WM_SETFOCUS, 0, -1 },
    };

    ok(GetForegroundWindow() == s_Main, "foreground %p before the switch, expected %p\n", GetForegroundWindow(),
       s_Main);
    ok(GetActiveWindow() == s_Main, "active %p before the switch\n", GetActiveWindow());

    ResetEvent(s_OtherActive);
    StartLog();
    ok(SetForegroundWindow(s_Other), "SetForegroundWindow of the other thread's window failed: %lu\n",
       GetLastError());
    ok(PumpUntil(s_OtherActive), "the other thread's window did not take the focus\n");
    StopLog();
    CheckWindowLog("losing window", s_Main, MainOut, ARRAYSIZE(MainOut));
    CheckWindowLog("gaining window", s_Other, OtherIn, ARRAYSIZE(OtherIn));
    ok(GetForegroundWindow() == s_Other, "foreground %p, expected %p\n", GetForegroundWindow(), s_Other);
    ok(GetActiveWindow() == NULL, "active %p after losing the foreground\n", GetActiveWindow());
    ok(GetFocus() == NULL, "focus %p after losing the foreground\n", GetFocus());
    SendMessageW(s_Other, WM_QUERY_STATE, 0, 0);
    ok(s_OtherState[0] == s_Other, "the other thread's active %p\n", s_OtherState[0]);
    ok(s_OtherState[1] == s_Other, "the other thread's focus %p\n", s_OtherState[1]);
    Info.cbSize = sizeof(Info);
    ok(GetGUIThreadInfo(0, &Info), "GetGUIThreadInfo(0) failed: %lu\n", GetLastError());
    ok(Info.hwndActive == s_Other, "GetGUIThreadInfo(0) active %p\n", Info.hwndActive);
    ok(Info.hwndFocus == s_Other, "GetGUIThreadInfo(0) focus %p\n", Info.hwndFocus);

    ResetEvent(s_MainActive);
    StartLog();
    Result = SendMessageW(s_Other, WM_SET_FOREGROUND, 0, (LPARAM)s_Main);
    ok(Result != 0, "SetForegroundWindow back from the other thread failed\n");
    ok(PumpUntil(s_MainActive), "the window did not take the focus back\n");
    StopLog();
    CheckWindowLog("window losing it back", s_Other, OtherOut, ARRAYSIZE(OtherOut));
    CheckWindowLog("window taking it back", s_Main, MainIn, ARRAYSIZE(MainIn));
    ok(GetForegroundWindow() == s_Main, "foreground %p after the switch back, expected %p\n", GetForegroundWindow(),
       s_Main);
    ok(GetActiveWindow() == s_Main, "active %p after the switch back\n", GetActiveWindow());
    ok(GetFocus() == s_Main, "focus %p after the switch back\n", GetFocus());
    SendMessageW(s_Other, WM_QUERY_STATE, 0, 0);
    ok(s_OtherState[0] == NULL, "the other thread's active %p after the switch back\n", s_OtherState[0]);
    ok(s_OtherState[1] == NULL, "the other thread's focus %p after the switch back\n", s_OtherState[1]);
}

START_TEST(ForegroundSwitch)
{
    WNDCLASSW Class = { 0 };
    HANDLE Thread;
    DWORD OtherId;

    InitializeCriticalSection(&s_LogLock);
    Class.lpfnWndProc = LogProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed: %lu\n", GetLastError());

    s_MainActive = CreateEventW(NULL, TRUE, FALSE, NULL);
    s_OtherActive = CreateEventW(NULL, TRUE, FALSE, NULL);
    s_OtherReady = CreateEventW(NULL, TRUE, FALSE, NULL);
    s_OtherDone = CreateEventW(NULL, TRUE, FALSE, NULL);

    s_Main = CreateWindowExW(0, CLASSNAME, L"main", WS_POPUP | WS_VISIBLE, 100, 100, 100, 100, NULL, NULL,
                             GetModuleHandleW(NULL), NULL);
    ok(s_Main != NULL, "CreateWindow failed: %lu\n", GetLastError());
    SetForegroundWindow(s_Main);
    Pump();
    ok(GetForegroundWindow() == s_Main, "the test window is not in the foreground: %p\n", GetForegroundWindow());

    Thread = CreateThread(NULL, 0, OtherThread, NULL, 0, &OtherId);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread != NULL && PumpUntil(s_OtherReady))
    {
        Test_Switch(GetCurrentThreadId(), OtherId);
        SetEvent(s_OtherDone);
        while (MsgWaitForMultipleObjects(1, &Thread, FALSE, 10000, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
            Pump();
    }
    if (Thread != NULL)
        CloseHandle(Thread);
    DestroyWindow(s_Main);
    UnregisterClassW(CLASSNAME, GetModuleHandleW(NULL));
    CloseHandle(s_OtherDone);
    CloseHandle(s_OtherReady);
    CloseHandle(s_OtherActive);
    CloseHandle(s_MainActive);
    DeleteCriticalSection(&s_LogLock);
}
