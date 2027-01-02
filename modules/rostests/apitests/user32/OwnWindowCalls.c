/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test messages a thread sends to and dispatches for its own windows, and their default procedure
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define TEST_MESSAGE (WM_APP + 0x21)
#define TEST_ERROR 0xBEEF

static const WCHAR ClassNameW[] = L"OwnWindowCallsW";
static const CHAR ClassNameA[] = "OwnWindowCallsA";

static UINT ProcCalls, HookCalls, HookReturns, HookOrder, ProcOrder;
static HWND ProcWindow;
static WNDPROC PreviousProc;
static WCHAR TextW[32];
static CHAR TextA[32];
static BOOL CreateChanged, CreateChecked;
static LRESULT CreateResult;
static DWORD CreateError;

static LRESULT CALLBACK ProcW(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    CREATESTRUCTW Before;

    switch (Message)
    {
        case TEST_MESSAGE:
            ProcCalls++;
            ProcWindow = Window;
            ProcOrder = HookOrder;
            return WParam + LParam;

        case WM_SETTEXT:
            lstrcpynW(TextW, (LPCWSTR)LParam, ARRAYSIZE(TextW));
            return 77;

        case WM_GETMINMAXINFO:
            ProcCalls++;
            return 5;

        case WM_CREATE:
            Before = *(CREATESTRUCTW *)LParam;
            SetLastError(TEST_ERROR);
            CreateResult = DefWindowProcW(Window, Message, WParam, LParam);
            CreateError = GetLastError();
            CreateChanged = memcmp(&Before, (void *)LParam, sizeof(Before)) != 0;
            CreateChecked = TRUE;
            return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static LRESULT CALLBACK ProcA(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == TEST_MESSAGE)
    {
        ProcCalls++;
        ProcWindow = Window;
        return WParam + LParam;
    }
    if (Message == WM_SETTEXT)
    {
        lstrcpynA(TextA, (LPCSTR)LParam, ARRAYSIZE(TextA));
        return 78;
    }
    return DefWindowProcA(Window, Message, WParam, LParam);
}

static LRESULT CALLBACK SubclassW(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_SETTEXT)
        lstrcpynW(TextW, (LPCWSTR)LParam, ARRAYSIZE(TextW));
    return CallWindowProcW(PreviousProc, Window, Message, WParam, LParam);
}

static LRESULT CALLBACK SubclassA(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_SETTEXT)
        lstrcpynA(TextA, (LPCSTR)LParam, ARRAYSIZE(TextA));
    return CallWindowProcA(PreviousProc, Window, Message, WParam, LParam);
}

static LRESULT CALLBACK CallHook(INT Code, WPARAM WParam, LPARAM LParam)
{
    if (Code == HC_ACTION && ((CWPSTRUCT *)LParam)->message == TEST_MESSAGE)
    {
        HookCalls++;
        HookOrder = HookCalls;
    }
    return CallNextHookEx(NULL, Code, WParam, LParam);
}

static LRESULT CALLBACK ReturnHook(INT Code, WPARAM WParam, LPARAM LParam)
{
    if (Code == HC_ACTION && ((CWPRETSTRUCT *)LParam)->message == TEST_MESSAGE)
        HookReturns++;
    return CallNextHookEx(NULL, Code, WParam, LParam);
}

static void Reset(void)
{
    ProcCalls = HookCalls = HookReturns = HookOrder = ProcOrder = 0;
    ProcWindow = NULL;
    TextW[0] = 0;
    TextA[0] = 0;
}

static void CheckSend(HWND Window, UINT Calls, UINT Returns, const char *Step)
{
    LRESULT Result;

    Reset();
    Result = SendMessageW(Window, TEST_MESSAGE, 40, 2);
    ok(Result == 42, "%s: result %Id\n", Step, (INT_PTR)Result);
    ok(ProcCalls == 1, "%s: %u calls\n", Step, ProcCalls);
    ok(HookCalls == Calls, "%s: %u hook calls, expected %u\n", Step, HookCalls, Calls);
    ok(HookReturns == Returns, "%s: %u return hook calls, expected %u\n", Step, HookReturns, Returns);
    ok(ProcOrder == Calls, "%s: the hook ran after the procedure\n", Step);
}

static void TestHooks(HWND Window)
{
    HHOOK Call, Return, Second;

    CheckSend(Window, 0, 0, "no hook");
    Call = SetWindowsHookExW(WH_CALLWNDPROC, CallHook, NULL, GetCurrentThreadId());
    ok(Call != NULL, "SetWindowsHookEx failed: %lu\n", GetLastError());
    CheckSend(Window, 1, 0, "call hook");
    Return = SetWindowsHookExW(WH_CALLWNDPROCRET, ReturnHook, NULL, GetCurrentThreadId());
    ok(Return != NULL, "SetWindowsHookEx failed: %lu\n", GetLastError());
    CheckSend(Window, 1, 1, "both hooks");
    Second = SetWindowsHookExW(WH_CALLWNDPROC, CallHook, NULL, GetCurrentThreadId());
    ok(Second != NULL, "SetWindowsHookEx failed: %lu\n", GetLastError());
    CheckSend(Window, 2, 1, "three hooks");
    ok(UnhookWindowsHookEx(Call), "UnhookWindowsHookEx failed: %lu\n", GetLastError());
    CheckSend(Window, 1, 1, "first call hook gone");
    ok(UnhookWindowsHookEx(Second), "UnhookWindowsHookEx failed: %lu\n", GetLastError());
    CheckSend(Window, 0, 1, "return hook");
    ok(UnhookWindowsHookEx(Return), "UnhookWindowsHookEx failed: %lu\n", GetLastError());
    CheckSend(Window, 0, 0, "no hook left");
}

static void TestSend(HWND Window, HWND AnsiWindow)
{
    LRESULT Result;
    DWORD Error;

    Reset();
    SetLastError(TEST_ERROR);
    Result = SendMessageW(Window, 0x20000, 1, 2);
    Error = GetLastError();
    ok(Result == 0, "result %Id\n", (INT_PTR)Result);
    ok(Error == ERROR_INVALID_PARAMETER, "error %lu\n", Error);

    Reset();
    Result = SendMessageW(Window, WM_GETMINMAXINFO, 0, 0);
    ok(Result == 5 && ProcCalls == 1, "WM_GETMINMAXINFO: result %Id, %u calls\n", (INT_PTR)Result, ProcCalls);

    Reset();
    Result = SendMessageA(Window, WM_SETTEXT, 0, (LPARAM)"from ansi");
    ok(Result == 77, "result %Id\n", (INT_PTR)Result);
    ok(!lstrcmpW(TextW, L"from ansi"), "text %s\n", wine_dbgstr_w(TextW));
    Result = SendMessageW(AnsiWindow, WM_SETTEXT, 0, (LPARAM)L"from unicode");
    ok(Result == 78, "result %Id\n", (INT_PTR)Result);
    ok(!lstrcmpA(TextA, "from unicode"), "text %s\n", TextA);

    Reset();
    SetLastError(TEST_ERROR);
    Result = SendMessageW((HWND)(ULONG_PTR)0xDEAD1234, TEST_MESSAGE, 1, 2);
    Error = GetLastError();
    ok(Result == 0, "result %Id\n", (INT_PTR)Result);
    ok(Error == ERROR_INVALID_WINDOW_HANDLE, "error %lu\n", Error);
    ok(ProcCalls == 0, "%u calls\n", ProcCalls);
}

static void CheckHandle(HWND Window, HWND Handle, BOOL Accepted, BOOL HasThread, const char *Name)
{
    HWND Expected = Accepted ? Window : NULL;
    DWORD Wanted = Accepted ? TEST_ERROR : ERROR_INVALID_WINDOW_HANDLE;
    WCHAR Class[32];
    DWORD Error, Thread;
    LRESULT Result;
    MSG Msg = {0};
    RECT Rect;
    BOOL Done;

    ok(IsWindow(Handle) == Accepted, "%s: IsWindow gave %d\n", Name, !Accepted);

    Reset();
    SetLastError(TEST_ERROR);
    Result = SendMessageW(Handle, TEST_MESSAGE, 1, 2);
    Error = GetLastError();
    ok(Result == (Accepted ? 3 : 0), "%s: SendMessage gave %Id\n", Name, (INT_PTR)Result);
    ok(Error == Wanted, "%s: SendMessage error %lu\n", Name, Error);
    ok(ProcWindow == Expected, "%s: SendMessage called %p, expected %p\n", Name, ProcWindow, Expected);

    Reset();
    Msg.hwnd = Handle;
    Msg.message = TEST_MESSAGE;
    Msg.wParam = 5;
    SetLastError(TEST_ERROR);
    Result = DispatchMessageW(&Msg);
    Error = GetLastError();
    ok(Result == (Accepted ? 5 : 0), "%s: DispatchMessage gave %Id\n", Name, (INT_PTR)Result);
    ok(Error == Wanted, "%s: DispatchMessage error %lu\n", Name, Error);
    ok(ProcWindow == Expected, "%s: DispatchMessage called %p, expected %p\n", Name, ProcWindow, Expected);

    SetLastError(TEST_ERROR);
    Done = PostMessageW(Handle, WM_NULL, 0, 0);
    Error = GetLastError();
    ok(Done == Accepted, "%s: PostMessage gave %d\n", Name, Done);
    ok(Error == Wanted, "%s: PostMessage error %lu\n", Name, Error);

    SetLastError(TEST_ERROR);
    Done = GetClassNameW(Handle, Class, ARRAYSIZE(Class)) != 0;
    Error = GetLastError();
    ok(Done == Accepted, "%s: GetClassName gave %d\n", Name, Done);
    ok(Error == Wanted, "%s: GetClassName error %lu\n", Name, Error);

    SetLastError(TEST_ERROR);
    Done = GetWindowRect(Handle, &Rect);
    Error = GetLastError();
    ok(Done == Accepted, "%s: GetWindowRect gave %d\n", Name, Done);
    ok(Error == Wanted, "%s: GetWindowRect error %lu\n", Name, Error);

    ok(GetAncestor(Handle, GA_ROOT) == Expected, "%s: GetAncestor gave another window\n", Name);

    SetLastError(TEST_ERROR);
    Thread = GetWindowThreadProcessId(Handle, NULL);
    Error = GetLastError();
    ok(Thread == (HasThread ? GetCurrentThreadId() : 0), "%s: GetWindowThreadProcessId gave %lx\n", Name, Thread);
    ok(Error == (HasThread ? TEST_ERROR : ERROR_INVALID_WINDOW_HANDLE), "%s: GetWindowThreadProcessId error %lu\n",
       Name, Error);
}

static void TestHandles(HWND Window)
{
    ULONG_PTR Low = LOWORD(Window);

    CheckHandle(Window, Window, TRUE, TRUE, "full handle");
    CheckHandle(Window, (HWND)(Low | 0xFFFF0000UL), TRUE, FALSE, "high word FFFF");
    CheckHandle(Window, (HWND)Low, sizeof(PVOID) == sizeof(ULONG), FALSE, "high word 0");
    CheckHandle(Window, (HWND)((ULONG_PTR)Window ^ 0x10000), FALSE, FALSE, "other high word");
#ifdef _WIN64
    CheckHandle(Window, (HWND)((ULONG_PTR)Window | 0xFFFFFFFF00000000ULL), TRUE, TRUE, "upper half set");
    CheckHandle(Window, (HWND)((ULONG_PTR)Window | 0x1234567800000000ULL), TRUE, TRUE, "upper half of another kind");
    CheckHandle(Window, (HWND)(Low | 0x12345678FFFF0000ULL), TRUE, FALSE, "upper half and FFFF");
#endif
}

static void TestSubclass(HWND Window)
{
    LRESULT Result;

    PreviousProc = (WNDPROC)SetWindowLongPtrA(Window, GWLP_WNDPROC, (LONG_PTR)SubclassA);
    ok(PreviousProc != NULL, "no previous procedure\n");
    ok(!IsWindowUnicode(Window), "the window is still Unicode\n");
    Reset();
    Result = SendMessageW(Window, WM_SETTEXT, 0, (LPARAM)L"both ways");
    ok(Result == 77, "result %Id\n", (INT_PTR)Result);
    ok(!lstrcmpA(TextA, "both ways"), "subclass text %s\n", TextA);
    ok(!lstrcmpW(TextW, L"both ways"), "procedure text %s\n", wine_dbgstr_w(TextW));
    SetWindowLongPtrA(Window, GWLP_WNDPROC, (LONG_PTR)PreviousProc);
    ok(IsWindowUnicode(Window), "the window is not Unicode again\n");
    Reset();
    Result = SendMessageW(Window, WM_SETTEXT, 0, (LPARAM)L"restored");
    ok(Result == 77, "result %Id\n", (INT_PTR)Result);
    ok(TextA[0] == 0, "subclass text %s\n", TextA);
    ok(!lstrcmpW(TextW, L"restored"), "procedure text %s\n", wine_dbgstr_w(TextW));
}

static void TestControl(HWND Parent)
{
    WCHAR Text[16];
    HWND List = CreateWindowW(L"listbox", NULL, WS_CHILD, 0, 0, 50, 50, Parent, NULL, GetModuleHandleW(NULL), NULL);
    LRESULT Result;

    ok(List != NULL, "CreateWindow failed: %lu\n", GetLastError());
    Result = SendMessageA(List, LB_ADDSTRING, 0, (LPARAM)"first");
    ok(Result == 0, "result %Id\n", (INT_PTR)Result);
    Result = SendMessageW(List, LB_ADDSTRING, 0, (LPARAM)L"second");
    ok(Result == 1, "result %Id\n", (INT_PTR)Result);
    Result = SendMessageW(List, LB_GETCOUNT, 0, 0);
    ok(Result == 2, "result %Id\n", (INT_PTR)Result);
    Text[0] = 0;
    Result = SendMessageW(List, LB_GETTEXT, 0, (LPARAM)Text);
    ok(Result == 5, "result %Id\n", (INT_PTR)Result);
    ok(!lstrcmpW(Text, L"first"), "text %s\n", wine_dbgstr_w(Text));

    PreviousProc = (WNDPROC)SetWindowLongPtrW(List, GWLP_WNDPROC, (LONG_PTR)SubclassW);
    Result = SendMessageA(List, LB_ADDSTRING, 0, (LPARAM)"third");
    ok(Result == 2, "result %Id\n", (INT_PTR)Result);
    Text[0] = 0;
    Result = SendMessageW(List, LB_GETTEXT, 2, (LPARAM)Text);
    ok(Result == 5, "result %Id\n", (INT_PTR)Result);
    ok(!lstrcmpW(Text, L"third"), "text %s\n", wine_dbgstr_w(Text));
    DestroyWindow(List);

    SetLastError(TEST_ERROR);
    Result = SendMessageW(List, LB_GETCOUNT, 0, 0);
    ok(Result == 0, "result %Id\n", (INT_PTR)Result);
    ok(GetLastError() == ERROR_INVALID_WINDOW_HANDLE, "error %lu\n", GetLastError());
}

static void TestDefault(HWND Window)
{
    static const UINT Ends[] = { WM_CREATE, WM_DESTROY, WM_NCDESTROY };
    TITLEBARINFOEX Info, Before;
    LRESULT Result;
    HWND Created;
    DWORD Error;
    UINT i;

    CreateChecked = FALSE;
    Created = CreateWindowW(ClassNameW, L"created", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL,
                            GetModuleHandleW(NULL), (PVOID)sizeof(TITLEBARINFOEX));
    ok(Created != NULL, "CreateWindow failed: %lu\n", GetLastError());
    ok(CreateChecked, "no WM_CREATE\n");
    ok(CreateResult == 0, "WM_CREATE: result %Id\n", (INT_PTR)CreateResult);
    ok(CreateError == TEST_ERROR, "WM_CREATE: error %lu\n", CreateError);
    ok(!CreateChanged, "WM_CREATE: the default procedure changed the structure\n");
    DestroyWindow(Created);

    for (i = 0; i < ARRAYSIZE(Ends); i++)
    {
        memset(&Info, 0x5A, sizeof(Info));
        Info.cbSize = sizeof(Info);
        Before = Info;
        SetLastError(TEST_ERROR);
        Result = DefWindowProcW(Window, Ends[i], 0, (LPARAM)&Info);
        Error = GetLastError();
        ok(Result == 0, "message %x: result %Id\n", Ends[i], (INT_PTR)Result);
        ok(Error == TEST_ERROR, "message %x: error %lu\n", Ends[i], Error);
        ok(!memcmp(&Info, &Before, sizeof(Info)), "message %x: the structure changed\n", Ends[i]);
    }

    SetLastError(TEST_ERROR);
    Result = DefWindowProcW(Window, WM_USER + 1, 1, 2);
    Error = GetLastError();
    ok(Result == 0, "result %Id\n", (INT_PTR)Result);
    ok(Error == TEST_ERROR, "error %lu\n", Error);
    SetLastError(TEST_ERROR);
    Result = DefWindowProcW((HWND)(ULONG_PTR)0xDEAD1234, WM_USER + 1, 1, 2);
    Error = GetLastError();
    ok(Result == 0, "result %Id\n", (INT_PTR)Result);
    ok(Error == ERROR_INVALID_WINDOW_HANDLE, "error %lu\n", Error);
}

START_TEST(OwnWindowCalls)
{
    WNDCLASSW ClassW = {0};
    WNDCLASSA ClassA = {0};
    HWND Window, AnsiWindow;
    HICON Icon;

    ClassW.lpfnWndProc = ProcW;
    ClassW.hInstance = GetModuleHandleW(NULL);
    ClassW.lpszClassName = ClassNameW;
    ok(RegisterClassW(&ClassW) != 0, "RegisterClass failed: %lu\n", GetLastError());
    ClassA.lpfnWndProc = ProcA;
    ClassA.hInstance = GetModuleHandleW(NULL);
    ClassA.lpszClassName = ClassNameA;
    ok(RegisterClassA(&ClassA) != 0, "RegisterClass failed: %lu\n", GetLastError());
    Window = CreateWindowW(ClassNameW, L"own", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, ClassW.hInstance, NULL);
    AnsiWindow = CreateWindowA(ClassNameA, "own", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, ClassA.hInstance, NULL);
    ok(Window != NULL && AnsiWindow != NULL, "CreateWindow failed: %lu\n", GetLastError());

    TestHandles(Window);
    TestSend(Window, AnsiWindow);
    TestHooks(Window);
    TestSubclass(Window);
    TestControl(Window);
    TestDefault(Window);

    Icon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    ok(Icon != NULL, "LoadIcon failed: %lu\n", GetLastError());
    SetLastError(TEST_ERROR);
    ok(LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION) == Icon, "a shared icon got another handle\n");
    ok(GetLastError() == TEST_ERROR, "error %lu\n", GetLastError());

    DestroyWindow(AnsiWindow);
    DestroyWindow(Window);
    UnregisterClassA(ClassNameA, ClassA.hInstance);
    UnregisterClassW(ClassNameW, ClassW.hInstance);
}
