/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test SetWindowsHookEx registration and the low-level keyboard and mouse hooks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"LowLevelHooksTest"
#define EXTRA_INFO 0x5a5a1234

typedef struct _HOOK_CALL
{
    HHOOK Hook;
    int Code;
    WPARAM WParam;
    DWORD ThreadId;
    SHORT AsyncState;
    union
    {
        KBDLLHOOKSTRUCT Keyboard;
        MSLLHOOKSTRUCT Mouse;
    };
} HOOK_CALL;

static HOOK_CALL s_Calls[16];
static LONG s_CallCount;
static BOOL s_Block;
static HHOOK s_First, s_Second;
static BOOL s_PassNull;

static void Record(HHOOK Hook, int Code, WPARAM WParam, LPARAM LParam, BOOL Mouse)
{
    HOOK_CALL *Call;

    if (s_CallCount >= (LONG)ARRAYSIZE(s_Calls))
        return;
    Call = &s_Calls[s_CallCount++];
    Call->Hook = Hook;
    Call->Code = Code;
    Call->WParam = WParam;
    Call->ThreadId = GetCurrentThreadId();
    if (Mouse)
    {
        Call->Mouse = *(MSLLHOOKSTRUCT *)LParam;
        Call->AsyncState = GetAsyncKeyState(VK_LBUTTON);
    }
    else
    {
        Call->Keyboard = *(KBDLLHOOKSTRUCT *)LParam;
        Call->AsyncState = GetAsyncKeyState(Call->Keyboard.vkCode);
    }
}

static LRESULT CALLBACK KeyboardProc(int Code, WPARAM WParam, LPARAM LParam)
{
    Record(s_First, Code, WParam, LParam, FALSE);
    if (s_Block)
        return 1;
    return CallNextHookEx(s_First, Code, WParam, LParam);
}

static LRESULT CALLBACK MouseProc(int Code, WPARAM WParam, LPARAM LParam)
{
    Record(s_First, Code, WParam, LParam, TRUE);
    if (s_Block)
        return 1;
    return CallNextHookEx(s_First, Code, WParam, LParam);
}

static LRESULT CALLBACK SecondKeyboardProc(int Code, WPARAM WParam, LPARAM LParam)
{
    Record(s_Second, Code, WParam, LParam, FALSE);
    return CallNextHookEx(s_PassNull ? NULL : s_Second, Code, WParam, LParam);
}

static LRESULT CALLBACK DummyProc(int Code, WPARAM WParam, LPARAM LParam)
{
    return CallNextHookEx(NULL, Code, WParam, LParam);
}

static void Flush(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static UINT CountMessages(UINT Message, WPARAM WParam)
{
    MSG Msg;
    UINT Count = 0;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
    {
        if (Msg.message == Message && Msg.wParam == WParam)
            Count++;
        DispatchMessageW(&Msg);
    }
    return Count;
}

static UINT SendKey(WORD Vk, BOOL Up, DWORD Time)
{
    INPUT Input = { 0 };

    Input.type = INPUT_KEYBOARD;
    Input.ki.wVk = Vk;
    Input.ki.dwFlags = Up ? KEYEVENTF_KEYUP : 0;
    Input.ki.time = Time;
    Input.ki.dwExtraInfo = EXTRA_INFO;
    return SendInput(1, &Input, sizeof(Input));
}

static UINT SendMouse(DWORD Flags, LONG X, LONG Y, DWORD Data)
{
    INPUT Input = { 0 };

    Input.type = INPUT_MOUSE;
    Input.mi.dwFlags = Flags;
    Input.mi.dx = X;
    Input.mi.dy = Y;
    Input.mi.mouseData = Data;
    Input.mi.dwExtraInfo = EXTRA_INFO;
    return SendInput(1, &Input, sizeof(Input));
}

static void ExpectError(HHOOK Hook, DWORD Error, const char *What)
{
    DWORD Last = GetLastError();

    ok(Hook == NULL, "%s: SetWindowsHookEx returned %p\n", What, Hook);
    ok(Last == Error, "%s: error %lu, expected %lu\n", What, Last, Error);
    if (Hook != NULL)
        UnhookWindowsHookEx(Hook);
}

static void Test_Registration(void)
{
    HMODULE Module = GetModuleHandleW(NULL);
    HHOOK Hook;
    BOOL Result;

    SetLastError(0xdeadbeef);
    ExpectError(SetWindowsHookExW(WH_MIN - 1, DummyProc, NULL, GetCurrentThreadId()), ERROR_INVALID_HOOK_FILTER,
                "WH_MIN - 1");
    SetLastError(0xdeadbeef);
    ExpectError(SetWindowsHookExW(WH_MAX + 1, DummyProc, NULL, GetCurrentThreadId()), ERROR_INVALID_HOOK_FILTER,
                "WH_MAX + 1");
    SetLastError(0xdeadbeef);
    ExpectError(SetWindowsHookExW(WH_CBT, NULL, NULL, GetCurrentThreadId()), ERROR_INVALID_FILTER_PROC,
                "a NULL procedure");
    SetLastError(0xdeadbeef);
    ExpectError(SetWindowsHookExW(WH_CBT, DummyProc, NULL, 0), ERROR_HOOK_NEEDS_HMOD, "a global hook without a module");
    SetLastError(0xdeadbeef);
    ExpectError(SetWindowsHookExW(WH_KEYBOARD_LL, DummyProc, Module, GetCurrentThreadId()), ERROR_GLOBAL_ONLY_HOOK,
                "WH_KEYBOARD_LL for a thread");
    SetLastError(0xdeadbeef);
    ExpectError(SetWindowsHookExW(WH_MOUSE_LL, DummyProc, Module, GetCurrentThreadId()), ERROR_GLOBAL_ONLY_HOOK,
                "WH_MOUSE_LL for a thread");
    SetLastError(0xdeadbeef);
    ExpectError(SetWindowsHookExW(WH_CBT, DummyProc, NULL, 2), ERROR_INVALID_PARAMETER, "a thread id that is not used");
    SetLastError(0xdeadbeef);
    ExpectError(SetWindowsHookExW(WH_SYSMSGFILTER, DummyProc, Module, GetCurrentThreadId()), ERROR_GLOBAL_ONLY_HOOK,
                "WH_SYSMSGFILTER for a thread");
    SetLastError(0xdeadbeef);
    ExpectError(SetWindowsHookExW(WH_JOURNALRECORD, DummyProc, Module, GetCurrentThreadId()), ERROR_ACCESS_DENIED,
                "WH_JOURNALRECORD for a thread");
    SetLastError(0xdeadbeef);
    ExpectError(SetWindowsHookExW(WH_JOURNALPLAYBACK, DummyProc, Module, 0), ERROR_ACCESS_DENIED, "WH_JOURNALPLAYBACK");
    SetLastError(0xdeadbeef);
    ExpectError(SetWindowsHookExW(WH_JOURNALRECORD, DummyProc, Module, 0), ERROR_ACCESS_DENIED, "WH_JOURNALRECORD");

    SetLastError(0xdeadbeef);
    Hook = SetWindowsHookExW(WH_KEYBOARD_LL, DummyProc, NULL, 0);
    ok(Hook != NULL, "WH_KEYBOARD_LL without a module failed with %lu\n", GetLastError());
    ok(GetLastError() == 0xdeadbeef, "WH_KEYBOARD_LL without a module: error %lu\n", GetLastError());
    if (Hook != NULL)
        UnhookWindowsHookEx(Hook);

    Hook = SetWindowsHookExW(WH_CBT, DummyProc, NULL, GetCurrentThreadId());
    ok(Hook != NULL, "a thread hook without a module failed with %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Result = UnhookWindowsHookEx(Hook);
    ok(Result, "UnhookWindowsHookEx failed with %lu\n", GetLastError());
    ok(GetLastError() == 0xdeadbeef, "UnhookWindowsHookEx set error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Result = UnhookWindowsHookEx(Hook);
    ok(!Result, "a second UnhookWindowsHookEx succeeded\n");
    ok(GetLastError() == ERROR_INVALID_HOOK_HANDLE, "a second UnhookWindowsHookEx: error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Result = UnhookWindowsHookEx(NULL);
    ok(!Result, "UnhookWindowsHookEx(NULL) succeeded\n");
    ok(GetLastError() == ERROR_INVALID_HOOK_HANDLE, "UnhookWindowsHookEx(NULL): error %lu\n", GetLastError());

    ok(CallNextHookEx(NULL, HC_ACTION, 0, 0) == 0, "CallNextHookEx outside a hook did not return 0\n");
}

static void Test_Keyboard(void)
{
    DWORD Time = GetTickCount() - 5;

    s_CallCount = 0;
    s_Block = FALSE;
    s_First = SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardProc, GetModuleHandleW(NULL), 0);
    ok(s_First != NULL, "SetWindowsHookEx(WH_KEYBOARD_LL) failed with %lu\n", GetLastError());
    if (s_First == NULL)
        return;
    Flush();

    ok(SendKey(VK_F8, FALSE, Time) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(s_CallCount == 1, "the hook ran %ld times during SendInput\n", s_CallCount);
    ok(s_Calls[0].Code == HC_ACTION, "code %d\n", s_Calls[0].Code);
    ok(s_Calls[0].WParam == WM_KEYDOWN, "wParam 0x%Ix\n", s_Calls[0].WParam);
    ok(s_Calls[0].ThreadId == GetCurrentThreadId(), "the hook ran on thread %lu\n", s_Calls[0].ThreadId);
    ok(s_Calls[0].Keyboard.vkCode == VK_F8, "vkCode 0x%lx\n", s_Calls[0].Keyboard.vkCode);
    ok(s_Calls[0].Keyboard.scanCode == 0, "scanCode 0x%lx\n", s_Calls[0].Keyboard.scanCode);
    ok(s_Calls[0].Keyboard.flags == LLKHF_INJECTED, "flags 0x%lx\n", s_Calls[0].Keyboard.flags);
    ok(s_Calls[0].Keyboard.time == Time, "time %lu, expected %lu\n", s_Calls[0].Keyboard.time, Time);
    ok(s_Calls[0].Keyboard.dwExtraInfo == EXTRA_INFO, "dwExtraInfo 0x%Ix\n", (size_t)s_Calls[0].Keyboard.dwExtraInfo);
    ok(!(s_Calls[0].AsyncState & 0x8000), "the key was already down in the hook: 0x%x\n", s_Calls[0].AsyncState);
    ok(CountMessages(WM_KEYDOWN, VK_F8) == 1, "the key down did not reach the queue\n");

    ok(SendKey(VK_F8, TRUE, 0) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(s_CallCount == 2, "the hook ran %ld times\n", s_CallCount);
    ok(s_Calls[1].WParam == WM_KEYUP, "wParam 0x%Ix\n", s_Calls[1].WParam);
    ok(s_Calls[1].Keyboard.flags == (LLKHF_INJECTED | LLKHF_UP), "flags 0x%lx\n", s_Calls[1].Keyboard.flags);
    ok(s_Calls[1].Keyboard.time != 0, "a key without a time got time 0\n");
    ok(s_Calls[1].AsyncState & 0x8000, "the key was already up in the hook: 0x%x\n", s_Calls[1].AsyncState);
    ok(CountMessages(WM_KEYUP, VK_F8) == 1, "the key up did not reach the queue\n");

    s_CallCount = 0;
    ok(SendKey(VK_MENU, FALSE, 0) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(SendKey(VK_F8, FALSE, 0) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(SendKey(VK_F8, TRUE, 0) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(SendKey(VK_MENU, TRUE, 0) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(s_CallCount == 4, "the hook ran %ld times\n", s_CallCount);
    ok(s_Calls[0].WParam == WM_SYSKEYDOWN, "Alt down: wParam 0x%Ix\n", s_Calls[0].WParam);
    ok(s_Calls[0].Keyboard.flags == (LLKHF_INJECTED | LLKHF_ALTDOWN), "Alt down: flags 0x%lx\n", s_Calls[0].Keyboard.flags);
    ok(s_Calls[1].WParam == WM_SYSKEYDOWN, "Alt+F8 down: wParam 0x%Ix\n", s_Calls[1].WParam);
    ok(s_Calls[1].Keyboard.flags == (LLKHF_INJECTED | LLKHF_ALTDOWN), "Alt+F8 down: flags 0x%lx\n",
       s_Calls[1].Keyboard.flags);
    ok(s_Calls[2].WParam == WM_SYSKEYUP, "Alt+F8 up: wParam 0x%Ix\n", s_Calls[2].WParam);
    ok(s_Calls[2].Keyboard.flags == (LLKHF_INJECTED | LLKHF_ALTDOWN | LLKHF_UP), "Alt+F8 up: flags 0x%lx\n",
       s_Calls[2].Keyboard.flags);
    ok(s_Calls[3].WParam == WM_KEYUP, "Alt up: wParam 0x%Ix\n", s_Calls[3].WParam);
    ok(s_Calls[3].Keyboard.flags == (LLKHF_INJECTED | LLKHF_UP), "Alt up: flags 0x%lx\n", s_Calls[3].Keyboard.flags);
    Flush();

    s_CallCount = 0;
    s_Block = TRUE;
    ok(SendKey(VK_F9, FALSE, 0) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(s_CallCount == 1, "the hook ran %ld times\n", s_CallCount);
    ok(!(GetAsyncKeyState(VK_F9) & 0x8000), "a blocked key changed the async key state\n");
    ok(CountMessages(WM_KEYDOWN, VK_F9) == 0, "a blocked key reached the queue\n");
    s_Block = FALSE;

    s_CallCount = 0;
    s_Second = SetWindowsHookExW(WH_KEYBOARD_LL, SecondKeyboardProc, GetModuleHandleW(NULL), 0);
    ok(s_Second != NULL, "a second SetWindowsHookEx failed with %lu\n", GetLastError());
    ok(SendKey(VK_F9, TRUE, 0) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(s_CallCount == 2, "the hooks ran %ld times\n", s_CallCount);
    ok(s_Calls[0].Hook == s_Second, "the hook installed first ran first\n");
    ok(s_Calls[1].Hook == s_First, "CallNextHookEx did not reach the first hook\n");
    s_CallCount = 0;
    s_PassNull = TRUE;
    ok(SendKey(VK_F9, TRUE, 0) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(s_CallCount == 2, "CallNextHookEx(NULL) inside a hook: the hooks ran %ld times\n", s_CallCount);
    s_PassNull = FALSE;
    ok(UnhookWindowsHookEx(s_Second), "UnhookWindowsHookEx failed with %lu\n", GetLastError());
    ok(UnhookWindowsHookEx(s_First), "UnhookWindowsHookEx failed with %lu\n", GetLastError());

    s_CallCount = 0;
    ok(SendKey(VK_F9, TRUE, 0) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(s_CallCount == 0, "a removed hook ran %ld times\n", s_CallCount);
    Flush();
}

static LONG AbsoluteX(LONG X)
{
    return (LONG)(((LONGLONG)X * 65536 + GetSystemMetrics(SM_CXSCREEN) - 1) / GetSystemMetrics(SM_CXSCREEN));
}

static LONG AbsoluteY(LONG Y)
{
    return (LONG)(((LONGLONG)Y * 65536 + GetSystemMetrics(SM_CYSCREEN) - 1) / GetSystemMetrics(SM_CYSCREEN));
}

static void Test_Mouse(HWND Window)
{
    POINT Point;

    s_CallCount = 0;
    s_Block = FALSE;
    s_First = SetWindowsHookExW(WH_MOUSE_LL, MouseProc, GetModuleHandleW(NULL), 0);
    ok(s_First != NULL, "SetWindowsHookEx(WH_MOUSE_LL) failed with %lu\n", GetLastError());
    if (s_First == NULL)
        return;
    Flush();

    ok(SendMouse(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE, AbsoluteX(120), AbsoluteY(110), 0) == 1,
       "SendInput failed with %lu\n", GetLastError());
    ok(s_CallCount == 1, "the hook ran %ld times during SendInput\n", s_CallCount);
    ok(s_Calls[0].Code == HC_ACTION, "code %d\n", s_Calls[0].Code);
    ok(s_Calls[0].WParam == WM_MOUSEMOVE, "wParam 0x%Ix\n", s_Calls[0].WParam);
    ok(s_Calls[0].Mouse.pt.x == 120 && s_Calls[0].Mouse.pt.y == 110, "pt (%ld,%ld)\n", s_Calls[0].Mouse.pt.x,
       s_Calls[0].Mouse.pt.y);
    ok(s_Calls[0].Mouse.flags == LLMHF_INJECTED, "flags 0x%lx\n", s_Calls[0].Mouse.flags);
    ok(s_Calls[0].Mouse.mouseData == 0, "mouseData 0x%lx\n", s_Calls[0].Mouse.mouseData);
    ok(s_Calls[0].Mouse.dwExtraInfo == EXTRA_INFO, "dwExtraInfo 0x%Ix\n", (size_t)s_Calls[0].Mouse.dwExtraInfo);
    ok(GetCursorPos(&Point) && Point.x == 120 && Point.y == 110, "the pointer is at (%ld,%ld)\n", Point.x, Point.y);
    Flush();

    s_CallCount = 0;
    ok(SendMouse(MOUSEEVENTF_WHEEL, 0, 0, WHEEL_DELTA) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(s_CallCount == 1, "the hook ran %ld times\n", s_CallCount);
    ok(s_Calls[0].WParam == WM_MOUSEWHEEL, "wParam 0x%Ix\n", s_Calls[0].WParam);
    ok(s_Calls[0].Mouse.mouseData == (DWORD)WHEEL_DELTA << 16, "mouseData 0x%lx\n", s_Calls[0].Mouse.mouseData);
    ok(s_Calls[0].Mouse.pt.x == 120 && s_Calls[0].Mouse.pt.y == 110, "pt (%ld,%ld)\n", s_Calls[0].Mouse.pt.x,
       s_Calls[0].Mouse.pt.y);
    ok(CountMessages(WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA)) == 1, "the wheel did not reach the window\n");

    s_CallCount = 0;
    s_Block = TRUE;
    ok(SendMouse(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE, AbsoluteX(150), AbsoluteY(140), 0) == 1,
       "SendInput failed with %lu\n", GetLastError());
    ok(s_CallCount == 1, "the hook ran %ld times\n", s_CallCount);
    ok(s_Calls[0].Mouse.pt.x == 150 && s_Calls[0].Mouse.pt.y == 140, "blocked move: pt (%ld,%ld)\n",
       s_Calls[0].Mouse.pt.x, s_Calls[0].Mouse.pt.y);
    ok(GetCursorPos(&Point) && Point.x == 120 && Point.y == 110, "a blocked move put the pointer at (%ld,%ld)\n",
       Point.x, Point.y);
    ok(SendMouse(MOUSEEVENTF_LEFTDOWN, 0, 0, 0) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(SendMouse(MOUSEEVENTF_XDOWN, 0, 0, XBUTTON2) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(SendMouse(MOUSEEVENTF_XUP, 0, 0, XBUTTON2) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(SendMouse(MOUSEEVENTF_LEFTUP, 0, 0, 0) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(s_CallCount == 5, "the hook ran %ld times\n", s_CallCount);
    ok(s_Calls[1].WParam == WM_LBUTTONDOWN, "wParam 0x%Ix\n", s_Calls[1].WParam);
    ok(s_Calls[1].Mouse.mouseData == 0, "mouseData 0x%lx\n", s_Calls[1].Mouse.mouseData);
    ok(s_Calls[2].WParam == WM_XBUTTONDOWN, "wParam 0x%Ix\n", s_Calls[2].WParam);
    ok(s_Calls[2].Mouse.mouseData == (DWORD)XBUTTON2 << 16, "mouseData 0x%lx\n", s_Calls[2].Mouse.mouseData);
    ok(s_Calls[3].WParam == WM_XBUTTONUP, "wParam 0x%Ix\n", s_Calls[3].WParam);
    ok(s_Calls[4].WParam == WM_LBUTTONUP, "wParam 0x%Ix\n", s_Calls[4].WParam);
    ok(!(GetAsyncKeyState(VK_LBUTTON) & 0x8000), "a blocked click changed the async key state\n");
    ok(CountMessages(WM_LBUTTONDOWN, MK_LBUTTON) == 0, "a blocked click reached the window\n");
    s_Block = FALSE;

    ok(UnhookWindowsHookEx(s_First), "UnhookWindowsHookEx failed with %lu\n", GetLastError());
    UNREFERENCED_PARAMETER(Window);
}

static HANDLE s_HookReady;

static DWORD WINAPI HookThread(LPVOID Parameter)
{
    MSG Msg;

    UNREFERENCED_PARAMETER(Parameter);
    PeekMessageW(&Msg, NULL, 0, 0, PM_NOREMOVE);
    s_First = SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardProc, GetModuleHandleW(NULL), 0);
    SetEvent(s_HookReady);
    while (GetMessageW(&Msg, NULL, 0, 0))
        DispatchMessageW(&Msg);
    UnhookWindowsHookEx(s_First);
    return 0;
}

static void Test_OtherThread(void)
{
    HANDLE Thread;
    DWORD ThreadId;

    s_CallCount = 0;
    s_Block = FALSE;
    s_HookReady = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, HookThread, NULL, 0, &ThreadId);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (Thread == NULL)
        return;
    WaitForSingleObject(s_HookReady, INFINITE);
    ok(s_First != NULL, "the other thread could not set its hook\n");

    ok(SendKey(VK_F8, FALSE, 0) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(s_CallCount == 1, "the other thread's hook ran %ld times during SendInput\n", s_CallCount);
    ok(s_Calls[0].ThreadId == ThreadId, "the hook ran on thread %lu, expected %lu\n", s_Calls[0].ThreadId, ThreadId);
    ok(SendKey(VK_F8, TRUE, 0) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(s_CallCount == 2, "the other thread's hook ran %ld times\n", s_CallCount);

    PostThreadMessageW(ThreadId, WM_QUIT, 0, 0);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CloseHandle(s_HookReady);
    Flush();
}

static DWORD WINAPI EndingHookThread(LPVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    s_First = SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardProc, GetModuleHandleW(NULL), 0);
    return 0;
}

static void Test_ThreadEnd(void)
{
    HANDLE Thread;

    s_CallCount = 0;
    s_Block = FALSE;
    s_First = NULL;
    Thread = CreateThread(NULL, 0, EndingHookThread, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (Thread == NULL)
        return;
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    ok(s_First != NULL, "the thread could not set its hook\n");

    SetLastError(0xdeadbeef);
    ok(!UnhookWindowsHookEx(s_First), "the hook of a thread that ended could still be removed\n");
    ok(GetLastError() == ERROR_INVALID_HOOK_HANDLE, "UnhookWindowsHookEx failed with %lu\n", GetLastError());
    ok(SendKey(VK_F8, FALSE, 0) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(SendKey(VK_F8, TRUE, 0) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(s_CallCount == 0, "the hook of a thread that ended ran %ld times\n", s_CallCount);
    Flush();
}

START_TEST(LowLevelHooks)
{
    WNDCLASSW Class = { 0 };
    HWND Window;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASSNAME;
    RegisterClassW(&Class);
    Window = CreateWindowW(CLASSNAME, L"hooks", WS_POPUP | WS_VISIBLE, 0, 0, 400, 300, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindow failed with %lu\n", GetLastError());
    SetForegroundWindow(Window);
    SetFocus(Window);
    Flush();

    Test_Registration();
    Test_Keyboard();
    Test_Mouse(Window);
    Test_OtherThread();
    Test_ThreadEnd();

    DestroyWindow(Window);
    UnregisterClassW(CLASSNAME, Class.hInstance);
}
