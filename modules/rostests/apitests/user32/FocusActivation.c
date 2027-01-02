/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the active, focus and capture windows of an input queue and the messages that change them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"FocusActivationTest"
#define MAX_LOG 64

typedef struct _LOG_ENTRY
{
    HWND Window;
    UINT Message;
    WPARAM WParam;
    LPARAM LParam;
} LOG_ENTRY;

static LOG_ENTRY s_Log[MAX_LOG];
static UINT s_LogCount;
static BOOL s_Logging;
static HWND s_OtherResults[5];

static LRESULT CALLBACK LogProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
        case WM_ACTIVATEAPP:
        case WM_NCACTIVATE:
        case WM_ACTIVATE:
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_CAPTURECHANGED:
        case WM_CHILDACTIVATE:
            if (s_Logging && s_LogCount < MAX_LOG)
            {
                s_Log[s_LogCount].Window = Window;
                s_Log[s_LogCount].Message = Message;
                s_Log[s_LogCount].WParam = WParam;
                s_Log[s_LogCount].LParam = LParam;
                s_LogCount++;
            }
            break;

        case WM_APP:
            s_OtherResults[0] = SetActiveWindow(Window);
            s_OtherResults[1] = GetActiveWindow();
            s_OtherResults[2] = SetActiveWindow(NULL);
            s_OtherResults[3] = GetActiveWindow();
            s_OtherResults[4] = GetFocus();
            return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static void StartLog(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
    s_LogCount = 0;
    s_Logging = TRUE;
}

static void StopLog(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
    s_Logging = FALSE;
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
        case WM_CAPTURECHANGED: return "WM_CAPTURECHANGED";
        case WM_CHILDACTIVATE: return "WM_CHILDACTIVATE";
    }
    return "?";
}

/* wparam and lparam are compared only when the expectation gives them as other than -1 */
static void CheckLog(const char *What, const LOG_ENTRY *Expected, UINT Count)
{
    UINT Index;

    ok(s_LogCount == Count, "%s: %u messages, expected %u\n", What, s_LogCount, Count);
    for (Index = 0; Index < s_LogCount; Index++)
    {
        if (Index >= Count)
        {
            ok(0, "%s: extra message %u: %p %s %Ix %Ix\n", What, Index, s_Log[Index].Window,
               MessageName(s_Log[Index].Message), s_Log[Index].WParam, (size_t)s_Log[Index].LParam);
            continue;
        }
        ok(s_Log[Index].Window == Expected[Index].Window && s_Log[Index].Message == Expected[Index].Message,
           "%s: message %u is %p %s, expected %p %s\n", What, Index, s_Log[Index].Window,
           MessageName(s_Log[Index].Message), Expected[Index].Window, MessageName(Expected[Index].Message));
        if (Expected[Index].WParam != (WPARAM)-1)
            ok(s_Log[Index].WParam == Expected[Index].WParam, "%s: message %u %s wparam %Ix, expected %Ix\n", What,
               Index, MessageName(s_Log[Index].Message), s_Log[Index].WParam, Expected[Index].WParam);
        if (Expected[Index].LParam != (LPARAM)-1)
            ok(s_Log[Index].LParam == Expected[Index].LParam, "%s: message %u %s lparam %Ix, expected %Ix\n", What,
               Index, MessageName(s_Log[Index].Message), (size_t)s_Log[Index].LParam, (size_t)Expected[Index].LParam);
    }
}

typedef struct _OTHER_THREAD
{
    HWND Window;
    HANDLE Ready;
    HANDLE Done;
} OTHER_THREAD;

static DWORD WINAPI OtherThread(LPVOID Parameter)
{
    OTHER_THREAD *Other = Parameter;
    MSG Msg;

    Other->Window = CreateWindowExW(0, CLASSNAME, L"other", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL,
                                    GetModuleHandleW(NULL), NULL);
    SetEvent(Other->Ready);
    while (MsgWaitForMultipleObjects(1, &Other->Done, FALSE, 5000, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
    }
    DestroyWindow(Other->Window);
    return 0;
}

static void CheckState(const char *What, HWND Active, HWND Focus, HWND Capture)
{
    GUITHREADINFO Info = { sizeof(Info) };

    ok(GetActiveWindow() == Active, "%s: active window %p, expected %p\n", What, GetActiveWindow(), Active);
    ok(GetFocus() == Focus, "%s: focus window %p, expected %p\n", What, GetFocus(), Focus);
    ok(GetCapture() == Capture, "%s: capture window %p, expected %p\n", What, GetCapture(), Capture);
    ok(GetGUIThreadInfo(GetCurrentThreadId(), &Info), "%s: GetGUIThreadInfo failed: %lu\n", What, GetLastError());
    ok(Info.hwndActive == Active && Info.hwndFocus == Focus && Info.hwndCapture == Capture,
       "%s: GetGUIThreadInfo reports active %p focus %p capture %p\n", What, Info.hwndActive, Info.hwndFocus,
       Info.hwndCapture);
}

static void Test_Focus(HWND Parent, HWND Child, HWND Foreign)
{
    HWND Previous;

    SetFocus(NULL);
    SetActiveWindow(NULL);
    CheckState("cleared", NULL, NULL, NULL);

    StartLog();
    Previous = SetFocus(Child);
    StopLog();
    ok(Previous == Parent, "SetFocus of a child of an inactive window returned %p, expected %p\n", Previous, Parent);
    CheckState("child focused", Parent, Child, NULL);
    ok(GetForegroundWindow() == Parent, "the foreground window is %p, expected %p\n", GetForegroundWindow(), Parent);
    {
        const LOG_ENTRY Expected[] = {
            { Parent, WM_ACTIVATEAPP, TRUE, -1 },
            { Parent, WM_NCACTIVATE, TRUE, -1 },
            { Parent, WM_ACTIVATE, WA_ACTIVE, 0 },
            { Parent, WM_SETFOCUS, 0, -1 },
            { Parent, WM_KILLFOCUS, (WPARAM)Child, -1 },
            { Child, WM_SETFOCUS, (WPARAM)Parent, -1 },
        };
        CheckLog("SetFocus of a child", Expected, ARRAYSIZE(Expected));
    }

    StartLog();
    Previous = SetFocus(Parent);
    StopLog();
    ok(Previous == Child, "SetFocus of the parent returned %p, expected %p\n", Previous, Child);
    CheckState("parent focused", Parent, Parent, NULL);
    {
        const LOG_ENTRY Expected[] = {
            { Child, WM_KILLFOCUS, (WPARAM)Parent, -1 },
            { Parent, WM_SETFOCUS, (WPARAM)Child, -1 },
        };
        CheckLog("SetFocus of the parent", Expected, ARRAYSIZE(Expected));
    }

    StartLog();
    Previous = SetFocus(Parent);
    StopLog();
    ok(Previous == Parent, "SetFocus of the focus window returned %p\n", Previous);
    CheckLog("SetFocus of the focus window", NULL, 0);

    SetLastError(0xdeadbeef);
    StartLog();
    Previous = SetFocus((HWND)(ULONG_PTR)0xdeadbeef);
    StopLog();
    ok(Previous == NULL, "SetFocus of an invalid window returned %p\n", Previous);
    ok(GetLastError() == ERROR_INVALID_WINDOW_HANDLE, "SetFocus of an invalid window set error %lu\n",
       GetLastError());
    CheckLog("SetFocus of an invalid window", NULL, 0);

    SetLastError(0xdeadbeef);
    Previous = SetFocus(GetDesktopWindow());
    ok(Previous == NULL, "SetFocus of the desktop window returned %p\n", Previous);
    ok(GetLastError() == ERROR_ACCESS_DENIED, "SetFocus of the desktop window set error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Previous = SetFocus(Foreign);
    ok(Previous == NULL, "SetFocus of another thread's window returned %p\n", Previous);
    ok(GetLastError() == ERROR_ACCESS_DENIED, "SetFocus of another thread's window set error %lu\n",
       GetLastError());

    SetLastError(0xdeadbeef);
    Previous = SetActiveWindow((HWND)(ULONG_PTR)0xdeadbeef);
    ok(Previous == NULL, "SetActiveWindow of an invalid window returned %p\n", Previous);
    ok(GetLastError() == ERROR_INVALID_WINDOW_HANDLE, "SetActiveWindow of an invalid window set error %lu\n",
       GetLastError());

    SetLastError(0xdeadbeef);
    Previous = SetActiveWindow(Foreign);
    ok(Previous == NULL, "SetActiveWindow of another thread's window returned %p\n", Previous);
    ok(GetLastError() == 0xdeadbeef, "SetActiveWindow of another thread's window set error %lu\n", GetLastError());
    CheckState("after refused calls", Parent, Parent, NULL);

    StartLog();
    Previous = SetFocus(NULL);
    StopLog();
    ok(Previous == Parent, "SetFocus(NULL) returned %p\n", Previous);
    CheckState("focus cleared", Parent, NULL, NULL);
    {
        const LOG_ENTRY Expected[] = {
            { Parent, WM_KILLFOCUS, 0, -1 },
        };
        CheckLog("SetFocus(NULL)", Expected, ARRAYSIZE(Expected));
    }

    StartLog();
    Previous = SetActiveWindow(NULL);
    StopLog();
    ok(Previous == NULL, "SetActiveWindow(NULL) returned %p\n", Previous);
    CheckState("SetActiveWindow(NULL)", Parent, NULL, NULL);
    CheckLog("SetActiveWindow(NULL)", NULL, 0);

    StartLog();
    Previous = SetActiveWindow(Parent);
    StopLog();
    ok(Previous == Parent, "SetActiveWindow of the active window returned %p\n", Previous);
    CheckState("SetActiveWindow of the active window", Parent, NULL, NULL);
    CheckLog("SetActiveWindow of the active window", NULL, 0);

    StartLog();
    Previous = SetFocus(Parent);
    StopLog();
    ok(Previous == NULL, "SetFocus without a focus window returned %p\n", Previous);
    CheckState("focus restored", Parent, Parent, NULL);
    {
        const LOG_ENTRY Expected[] = {
            { Parent, WM_SETFOCUS, 0, -1 },
        };
        CheckLog("SetFocus without a focus window", Expected, ARRAYSIZE(Expected));
    }
}

static void Test_ThreadInfo(HWND Parent, HWND Foreign, DWORD ForeignThread)
{
    GUITHREADINFO Info;

    SetLastError(0xdeadbeef);
    ok(!GetGUIThreadInfo(GetCurrentThreadId(), NULL), "GetGUIThreadInfo(NULL) succeeded\n");
    ok(GetLastError() == ERROR_NOACCESS, "GetGUIThreadInfo(NULL) set error %lu\n", GetLastError());

    memset(&Info, 0xcc, sizeof(Info));
    Info.cbSize = sizeof(Info) + 1;
    SetLastError(0xdeadbeef);
    ok(!GetGUIThreadInfo(GetCurrentThreadId(), &Info), "GetGUIThreadInfo with a wrong size succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "GetGUIThreadInfo with a wrong size set error %lu\n",
       GetLastError());

    memset(&Info, 0xcc, sizeof(Info));
    Info.cbSize = sizeof(Info);
    SetLastError(0xdeadbeef);
    ok(GetGUIThreadInfo(0, &Info), "GetGUIThreadInfo(0) failed: %lu\n", GetLastError());
    ok(GetLastError() == 0xdeadbeef, "GetGUIThreadInfo(0) set error %lu\n", GetLastError());
    ok(Info.cbSize == sizeof(Info), "GetGUIThreadInfo(0) wrote cbSize %lu\n", Info.cbSize);
    ok(Info.flags == 0, "GetGUIThreadInfo(0) flags %lx\n", Info.flags);
    ok(Info.hwndActive == Parent, "GetGUIThreadInfo(0) active %p, expected %p\n", Info.hwndActive, Parent);
    ok(Info.hwndFocus == Parent, "GetGUIThreadInfo(0) focus %p, expected %p\n", Info.hwndFocus, Parent);
    ok(Info.hwndCapture == NULL, "GetGUIThreadInfo(0) capture %p\n", Info.hwndCapture);
    ok(Info.hwndMenuOwner == NULL && Info.hwndMoveSize == NULL && Info.hwndCaret == NULL,
       "GetGUIThreadInfo(0) menu owner %p move size %p caret %p\n", Info.hwndMenuOwner, Info.hwndMoveSize,
       Info.hwndCaret);
    ok(IsRectEmpty(&Info.rcCaret), "GetGUIThreadInfo(0) caret rectangle %ld,%ld-%ld,%ld\n", Info.rcCaret.left,
       Info.rcCaret.top, Info.rcCaret.right, Info.rcCaret.bottom);

    SendMessageW(Foreign, WM_APP, 0, 0);
    ok(s_OtherResults[0] == NULL, "the other thread's SetActiveWindow returned %p\n", s_OtherResults[0]);
    ok(s_OtherResults[1] == Foreign, "the other thread's active window is %p, expected %p\n", s_OtherResults[1],
       Foreign);
    ok(s_OtherResults[2] == NULL, "the other thread's SetActiveWindow(NULL) returned %p\n", s_OtherResults[2]);
    ok(s_OtherResults[3] == Foreign, "after SetActiveWindow(NULL) the other thread's active window is %p\n",
       s_OtherResults[3]);
    ok(s_OtherResults[4] == Foreign, "the other thread's focus window is %p\n", s_OtherResults[4]);
    ok(GetForegroundWindow() == Parent, "after the other thread's activation the foreground window is %p\n",
       GetForegroundWindow());

    memset(&Info, 0xcc, sizeof(Info));
    Info.cbSize = sizeof(Info);
    ok(GetGUIThreadInfo(ForeignThread, &Info), "GetGUIThreadInfo of the other thread failed: %lu\n",
       GetLastError());
    ok(Info.hwndActive == s_OtherResults[3], "the other thread's GetGUIThreadInfo active %p, expected %p\n",
       Info.hwndActive, s_OtherResults[3]);
    ok(Info.hwndFocus == s_OtherResults[4], "the other thread's GetGUIThreadInfo focus %p\n", Info.hwndFocus);
    CheckState("after the other thread's activation", Parent, Parent, NULL);
}

static DWORD WINAPI IdleThread(LPVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    return 0;
}

static void Test_Capture(HWND Parent, HWND Child, HWND Foreign)
{
    GUITHREADINFO Info = { sizeof(Info) };
    HANDLE Idle;
    DWORD IdleId = 0;
    HWND Previous;
    BOOL Result;

    Idle = CreateThread(NULL, 0, IdleThread, NULL, CREATE_SUSPENDED, &IdleId);
    ok(Idle != NULL, "CreateThread failed: %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    ok(!GetGUIThreadInfo(IdleId, &Info), "GetGUIThreadInfo of a thread without a message queue succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER,
       "GetGUIThreadInfo of a thread without a message queue set error %lu\n", GetLastError());
    if (Idle != NULL)
    {
        ResumeThread(Idle);
        WaitForSingleObject(Idle, 5000);
        CloseHandle(Idle);
    }

    SetLastError(0xdeadbeef);
    StartLog();
    Previous = SetCapture(Foreign);
    StopLog();
    ok(Previous == NULL, "SetCapture of another thread's window returned %p\n", Previous);
    ok(GetLastError() == 0xdeadbeef, "SetCapture of another thread's window set error %lu\n", GetLastError());
    ok(GetCapture() == NULL, "SetCapture of another thread's window captured %p\n", GetCapture());
    CheckLog("SetCapture of another thread's window", NULL, 0);

    StartLog();
    Previous = SetCapture(Parent);
    StopLog();
    ok(Previous == NULL, "SetCapture returned %p\n", Previous);
    CheckState("captured", Parent, Parent, Parent);
    CheckLog("SetCapture", NULL, 0);

    StartLog();
    Previous = SetCapture(Child);
    StopLog();
    ok(Previous == Parent, "SetCapture of the child returned %p\n", Previous);
    CheckState("child captured", Parent, Parent, Child);
    {
        const LOG_ENTRY Expected[] = {
            { Parent, WM_CAPTURECHANGED, 0, (LPARAM)Child },
        };
        CheckLog("SetCapture of the child", Expected, ARRAYSIZE(Expected));
    }

    SetLastError(0xdeadbeef);
    StartLog();
    Result = ReleaseCapture();
    StopLog();
    ok(Result, "ReleaseCapture failed: %lu\n", GetLastError());
    ok(GetLastError() == 0xdeadbeef, "ReleaseCapture set error %lu\n", GetLastError());
    CheckState("released", Parent, Parent, NULL);
    {
        const LOG_ENTRY Expected[] = {
            { Child, WM_CAPTURECHANGED, 0, 0 },
        };
        CheckLog("ReleaseCapture", Expected, ARRAYSIZE(Expected));
    }

    SetLastError(0xdeadbeef);
    StartLog();
    Result = ReleaseCapture();
    StopLog();
    ok(Result, "ReleaseCapture without a capture failed: %lu\n", GetLastError());
    CheckLog("ReleaseCapture without a capture", NULL, 0);

    SetCapture(Parent);
    SetLastError(0xdeadbeef);
    StartLog();
    Previous = SetCapture(NULL);
    StopLog();
    ok(Previous == Parent, "SetCapture(NULL) returned %p\n", Previous);
    ok(GetLastError() == 0xdeadbeef, "SetCapture(NULL) set error %lu\n", GetLastError());
    ok(GetCapture() == NULL, "SetCapture(NULL) left the capture on %p\n", GetCapture());
    {
        const LOG_ENTRY Expected[] = {
            { Parent, WM_CAPTURECHANGED, 0, 0 },
        };
        CheckLog("SetCapture(NULL)", Expected, ARRAYSIZE(Expected));
    }

    SetLastError(0xdeadbeef);
    Previous = SetCapture((HWND)(ULONG_PTR)0xdeadbeef);
    ok(Previous == NULL, "SetCapture of an invalid window returned %p\n", Previous);
    ok(GetLastError() == ERROR_INVALID_WINDOW_HANDLE, "SetCapture of an invalid window set error %lu\n",
       GetLastError());
    ok(GetCapture() == NULL, "SetCapture of an invalid window captured %p\n", GetCapture());
}

static void Test_Destroy(HWND Parent)
{
    HWND Child, Top, Previous;

    Child = CreateWindowExW(0, CLASSNAME, L"child2", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, Parent, NULL,
                            GetModuleHandleW(NULL), NULL);
    ok(Child != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    SetFocus(Child);
    SetCapture(Child);
    CheckState("before destroying the focus child", Parent, Child, Child);
    StartLog();
    DestroyWindow(Child);
    StopLog();
    CheckState("after destroying the focus child", Parent, Parent, NULL);

    Top = CreateWindowExW(0, CLASSNAME, L"top", WS_OVERLAPPEDWINDOW, 50, 50, 100, 100, NULL, NULL,
                          GetModuleHandleW(NULL), NULL);
    ok(Top != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    CheckState("after creating a hidden window", Parent, Parent, NULL);
    StartLog();
    ShowWindow(Top, SW_SHOW);
    StopLog();
    CheckState("after showing a window", Top, Top, NULL);
    {
        const LOG_ENTRY Expected[] = {
            { Parent, WM_NCACTIVATE, FALSE, -1 },
            { Parent, WM_ACTIVATE, WA_INACTIVE, (LPARAM)Top },
            { Top, WM_NCACTIVATE, TRUE, -1 },
            { Top, WM_ACTIVATE, WA_ACTIVE, (LPARAM)Parent },
            { Parent, WM_KILLFOCUS, (WPARAM)Top, -1 },
            { Top, WM_SETFOCUS, (WPARAM)Parent, -1 },
        };
        CheckLog("ShowWindow of a new window", Expected, ARRAYSIZE(Expected));
    }
    ok(GetForegroundWindow() == Top, "after showing a window the foreground window is %p\n", GetForegroundWindow());

    StartLog();
    Previous = SetActiveWindow(NULL);
    StopLog();
    ok(Previous == NULL, "SetActiveWindow(NULL) of a visible active window returned %p\n", Previous);
    CheckState("SetActiveWindow(NULL) of a visible active window", Top, Top, NULL);
    CheckLog("SetActiveWindow(NULL) of a visible active window", NULL, 0);

    StartLog();
    DestroyWindow(Top);
    StopLog();
    CheckState("after destroying the active window with no other visible window", NULL, NULL, NULL);
}

START_TEST(FocusActivation)
{
    WNDCLASSW Class = { 0 };
    OTHER_THREAD Other = { 0 };
    DWORD OtherThreadId = 0;
    HANDLE Thread;
    HWND Parent, Child;

    Class.lpfnWndProc = LogProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    Other.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Other.Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, OtherThread, &Other, 0, &OtherThreadId);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    ok(WaitForSingleObject(Other.Ready, 5000) == WAIT_OBJECT_0, "the other thread did not create its window\n");
    ok(Other.Window != NULL, "the other thread has no window\n");

    Parent = CreateWindowExW(0, CLASSNAME, L"parent", WS_OVERLAPPEDWINDOW, 0, 0, 200, 200, NULL, NULL,
                             GetModuleHandleW(NULL), NULL);
    Child = CreateWindowExW(0, CLASSNAME, L"child", WS_CHILD | WS_VISIBLE, 0, 0, 50, 50, Parent, NULL,
                            GetModuleHandleW(NULL), NULL);
    ok(Parent != NULL && Child != NULL, "CreateWindowExW failed: %lu\n", GetLastError());

    Test_Focus(Parent, Child, Other.Window);
    Test_ThreadInfo(Parent, Other.Window, OtherThreadId);
    Test_Capture(Parent, Child, Other.Window);
    Test_Destroy(Parent);

    DestroyWindow(Parent);
    SetEvent(Other.Done);
    if (Thread != NULL)
    {
        ok(WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0, "the other thread did not finish\n");
        CloseHandle(Thread);
    }
    CloseHandle(Other.Ready);
    CloseHandle(Other.Done);
    UnregisterClassW(CLASSNAME, GetModuleHandleW(NULL));
}
