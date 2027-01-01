/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which hooks of a process of lower integrity see the input and events of a higher one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <sddl.h>

#define CHILD_VALID 0x40000000
#define CHILD_KEYBOARD_LL 0x1
#define CHILD_MOUSE_LL 0x2
#define CHILD_KEYBOARD 0x4
#define CHILD_WINEVENT 0x8
#define CHILD_KEYBOARD_LL_OWN 0x10
#define CHILD_MOUSE_LL_OWN 0x20
#define CHILD_KEYBOARD_OWN 0x40
#define CHILD_FAILED_SHIFT 8

#define PARENT_CLICK 0x3333
#define CHILD_TARGET_CLICK 0x4444

typedef LONG (WINAPI *PCALLS)(BOOL Child);

static LONG KeyboardLL, MouseLL, KeyboardLLOwn, MouseLLOwn, WinEvents, F22, Clicks, F24, OwnClicks;
static HWND ParentWindow;
static HANDLE Received, Activated;

static LRESULT CALLBACK ParentProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_KEYDOWN && wParam == VK_F22)
        F22++;
    else if (Message == WM_LBUTTONDOWN && GetMessageExtraInfo() == PARENT_CLICK)
        Clicks++;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static LRESULT CALLBACK ChildProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_KEYDOWN && wParam == VK_F24)
        F24++;
    else if (Message == WM_LBUTTONDOWN && GetMessageExtraInfo() == CHILD_TARGET_CLICK)
        OwnClicks++;
    if (Message == WM_ACTIVATE && LOWORD(wParam) != WA_INACTIVE)
        SetEvent(Activated);
    if (F24 && OwnClicks)
        SetEvent(Received);
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static LRESULT CALLBACK KeyboardLLProc(int Code, WPARAM wParam, LPARAM lParam)
{
    KBDLLHOOKSTRUCT *Data = (KBDLLHOOKSTRUCT *)lParam;

    if (Code == HC_ACTION && Data->vkCode == VK_F22)
        KeyboardLL++;
    else if (Code == HC_ACTION && Data->vkCode == VK_F24)
        KeyboardLLOwn++;
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static LRESULT CALLBACK MouseLLProc(int Code, WPARAM wParam, LPARAM lParam)
{
    MSLLHOOKSTRUCT *Data = (MSLLHOOKSTRUCT *)lParam;

    if (Code == HC_ACTION && Data->dwExtraInfo == PARENT_CLICK)
        MouseLL++;
    else if (Code == HC_ACTION && Data->dwExtraInfo == CHILD_TARGET_CLICK)
        MouseLLOwn++;
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static void CALLBACK WinEventProc(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread,
                                  DWORD Time)
{
    if (Event == EVENT_OBJECT_NAMECHANGE && Window == ParentWindow && Object == OBJID_WINDOW)
        WinEvents++;
}

static void Pump(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

static HMODULE LoadHookDll(void)
{
    WCHAR Path[MAX_PATH];
    PWSTR Name;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    Name = wcsrchr(Path, L'\\');
    if (!Name)
        return NULL;
    wcscpy(Name + 1, L"user32_apitest_uipihook.dll");
    return LoadLibraryW(Path);
}

static void SendKeyAndClick(HWND Window, WORD Vk, ULONG_PTR Extra)
{
    INPUT Input[5];
    RECT Rect;

    GetWindowRect(Window, &Rect);
    ZeroMemory(Input, sizeof(Input));
    Input[0].type = Input[1].type = INPUT_KEYBOARD;
    Input[0].ki.wVk = Input[1].ki.wVk = Vk;
    Input[1].ki.dwFlags = KEYEVENTF_KEYUP;
    Input[2].type = Input[3].type = Input[4].type = INPUT_MOUSE;
    Input[2].mi.dx = MulDiv((Rect.left + Rect.right) / 2, 65535, GetSystemMetrics(SM_CXSCREEN) - 1);
    Input[2].mi.dy = MulDiv((Rect.top + Rect.bottom) / 2, 65535, GetSystemMetrics(SM_CYSCREEN) - 1);
    Input[2].mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
    Input[3].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    Input[4].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    Input[2].mi.dwExtraInfo = Input[3].mi.dwExtraInfo = Input[4].mi.dwExtraInfo = Extra;
    SendInput(ARRAYSIZE(Input), Input, sizeof(INPUT));
}

static DWORD Child(HWND Window, DWORD ParentProcess, HANDLE Ready, HANDLE Done, HANDLE Got, HANDLE Active)
{
    DWORD Result = CHILD_VALID;
    WNDCLASSW Class = { 0 };
    HWND Own;
    HMODULE Dll = LoadHookDll();
    HHOOK Keyboard = NULL, KeyboardLow, MouseLow;
    HWINEVENTHOOK Event;
    PCALLS Calls = NULL;

    ParentWindow = Window;
    Received = Got;
    Activated = Active;
    Class.lpfnWndProc = ChildProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"UipiHooksChild";
    RegisterClassW(&Class);
    Own = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"UIPI child", WS_OVERLAPPEDWINDOW, 300, 0, 200, 100,
                          NULL, NULL, Class.hInstance, NULL);
    if (Own)
        ShowWindow(Own, SW_SHOWNOACTIVATE);
    Pump();
    if (Dll)
    {
        Calls = (PCALLS)GetProcAddress(Dll, "UipiKeyboardCalls");
        Keyboard = SetWindowsHookExW(WH_KEYBOARD, (HOOKPROC)GetProcAddress(Dll, "UipiKeyboardProc"), Dll, 0);
    }
    if (!Keyboard)
        Result |= CHILD_KEYBOARD << CHILD_FAILED_SHIFT;
    KeyboardLow = SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardLLProc, GetModuleHandleW(NULL), 0);
    if (!KeyboardLow)
        Result |= CHILD_KEYBOARD_LL << CHILD_FAILED_SHIFT;
    MouseLow = SetWindowsHookExW(WH_MOUSE_LL, MouseLLProc, GetModuleHandleW(NULL), 0);
    if (!MouseLow)
        Result |= CHILD_MOUSE_LL << CHILD_FAILED_SHIFT;
    Event = SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, NULL, WinEventProc, ParentProcess, 0,
                            WINEVENT_OUTOFCONTEXT);
    if (!Event)
        Result |= CHILD_WINEVENT << CHILD_FAILED_SHIFT;

    SetEvent(Ready);
    while (MsgWaitForMultipleObjects(1, &Done, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
        Pump();
    Pump();

    if (KeyboardLL)
        Result |= CHILD_KEYBOARD_LL;
    if (MouseLL)
        Result |= CHILD_MOUSE_LL;
    if (KeyboardLLOwn)
        Result |= CHILD_KEYBOARD_LL_OWN;
    if (MouseLLOwn)
        Result |= CHILD_MOUSE_LL_OWN;
    if (Calls && Calls(FALSE))
        Result |= CHILD_KEYBOARD;
    if (Calls && Calls(TRUE))
        Result |= CHILD_KEYBOARD_OWN;
    if (WinEvents)
        Result |= CHILD_WINEVENT;
    if (Event)
        UnhookWinEvent(Event);
    if (MouseLow)
        UnhookWindowsHookEx(MouseLow);
    if (KeyboardLow)
        UnhookWindowsHookEx(KeyboardLow);
    if (Keyboard)
        UnhookWindowsHookEx(Keyboard);
    if (Own)
        DestroyWindow(Own);
    return Result;
}

static void RunChild(PCSTR Mode, HANDLE Token, HWND Window, PCALLS ParentCalls, BOOL Lower)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 128];
    HANDLE Events[4];
    HWND Own;
    DWORD Code = 0;
    LONG Before, Injected;
    BOOL Foreground, OwnForeground = FALSE;

    F22 = Clicks = 0;
    Before = ParentCalls ? ParentCalls(FALSE) : 0;
    Events[0] = CreateEventW(&Inherit, TRUE, FALSE, NULL);
    Events[1] = CreateEventW(&Inherit, TRUE, FALSE, NULL);
    Events[2] = CreateEventW(&Inherit, TRUE, FALSE, NULL);
    Events[3] = CreateEventW(&Inherit, TRUE, FALSE, NULL);
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    _snwprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" UipiHooks %Iu %lu %Iu %Iu %Iu %Iu", Path, (ULONG_PTR)Window,
               GetCurrentProcessId(), (ULONG_PTR)Events[0], (ULONG_PTR)Events[1], (ULONG_PTR)Events[2],
               (ULONG_PTR)Events[3]);
    if (!CreateProcessAsUserW(Token, NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(0, "%s: CreateProcessAsUser failed: %lu\n", Mode, GetLastError());
        CloseHandle(Events[3]);
        CloseHandle(Events[2]);
        CloseHandle(Events[1]);
        CloseHandle(Events[0]);
        return;
    }
    ok(WaitForSingleObject(Events[0], INFINITE) == WAIT_OBJECT_0, "%s: the child did not set its hooks\n", Mode);

    SetForegroundWindow(Window);
    Foreground = GetForegroundWindow() == Window;
    if (Foreground)
    {
        SendKeyAndClick(Window, VK_F22, PARENT_CLICK);
        while (!F22 || !Clicks)
        {
            WaitMessage();
            Pump();
        }
    }
    SetWindowTextW(Window, Lower ? L"UIPI low" : L"UIPI same");
    Injected = (ParentCalls ? ParentCalls(FALSE) : 0) - Before;
    Own = FindWindowW(L"UipiHooksChild", NULL);
    if (Foreground && Own && SetForegroundWindow(Own))
    {
        while (MsgWaitForMultipleObjects(1, &Events[3], FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
            Pump();
        OwnForeground = GetForegroundWindow() == Own;
    }
    if (OwnForeground)
    {
        SendKeyAndClick(Own, VK_F24, CHILD_TARGET_CLICK);
        while (MsgWaitForMultipleObjects(1, &Events[2], FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
            Pump();
    }
    SetEvent(Events[1]);
    while (MsgWaitForMultipleObjects(1, &Process.hProcess, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
        Pump();
    GetExitCodeProcess(Process.hProcess, &Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    CloseHandle(Events[3]);
    CloseHandle(Events[2]);
    CloseHandle(Events[1]);
    CloseHandle(Events[0]);
    SetForegroundWindow(Window);

    trace("%s: child %#lx, keyboard hook in the parent %ld, foreground %d %d\n", Mode, Code, Injected, Foreground,
          OwnForeground);
    ok(Code & CHILD_VALID, "%s: the child returned %#lx\n", Mode, Code);
    if (!(Code & CHILD_VALID))
        return;
    ok(!(Code & (0xff << CHILD_FAILED_SHIFT)), "%s: hooks that could not be set: %#lx\n", Mode,
       (Code >> CHILD_FAILED_SHIFT) & 0xff);
    if (!Foreground)
    {
        skip("%s: the window could not take the foreground\n", Mode);
        return;
    }
    ok(!!(Code & CHILD_KEYBOARD_LL) == !Lower, "%s: WH_KEYBOARD_LL saw the key: %d\n", Mode, !!(Code & CHILD_KEYBOARD_LL));
    ok(!!(Code & CHILD_MOUSE_LL) == !Lower, "%s: WH_MOUSE_LL saw the click: %d\n", Mode, !!(Code & CHILD_MOUSE_LL));
    todo_ros_if(!Lower)
    ok(!!(Code & CHILD_KEYBOARD) == FALSE, "%s: WH_KEYBOARD was called in the child\n", Mode);
    todo_ros_if(!Lower)
    ok((Injected != 0) == !Lower, "%s: WH_KEYBOARD was called %ld times in the parent\n", Mode, Injected);
    ok(Code & CHILD_WINEVENT, "%s: the WinEvent hook did not see the name change\n", Mode);
    if (!OwnForeground)
    {
        skip("%s: the window of the child could not take the foreground\n", Mode);
        return;
    }
    ok(Code & CHILD_KEYBOARD_LL_OWN, "%s: WH_KEYBOARD_LL did not see the key sent to the child\n", Mode);
    ok(Code & CHILD_MOUSE_LL_OWN, "%s: WH_MOUSE_LL did not see the click on the child\n", Mode);
    ok(Code & CHILD_KEYBOARD_OWN, "%s: WH_KEYBOARD was not called in the child for its own key\n", Mode);
}

static void SetIntegrity(HANDLE Token, PCWSTR Sid)
{
    TOKEN_MANDATORY_LABEL Label = { { NULL, SE_GROUP_INTEGRITY } };
    PSID Level = NULL;

    ok(ConvertStringSidToSidW(Sid, &Level), "ConvertStringSidToSid failed: %lu\n", GetLastError());
    Label.Label.Sid = Level;
    ok(SetTokenInformation(Token, TokenIntegrityLevel, &Label, sizeof(Label) + GetLengthSid(Level)),
       "SetTokenInformation(TokenIntegrityLevel) failed: %lu\n", GetLastError());
    LocalFree(Level);
}

START_TEST(UipiHooks)
{
    WNDCLASSW Class = { 0 };
    HANDLE Token, Same, Low;
    HMODULE Dll;
    HWND Window;
    PCALLS Calls;
    char **Argv;

    if (winetest_get_mainargs(&Argv) >= 8)
        ExitProcess(Child((HWND)(ULONG_PTR)_strtoui64(Argv[2], NULL, 10), strtoul(Argv[3], NULL, 10),
                          (HANDLE)(ULONG_PTR)_strtoui64(Argv[4], NULL, 10),
                          (HANDLE)(ULONG_PTR)_strtoui64(Argv[5], NULL, 10),
                          (HANDLE)(ULONG_PTR)_strtoui64(Argv[6], NULL, 10),
                          (HANDLE)(ULONG_PTR)_strtoui64(Argv[7], NULL, 10)));

    Dll = LoadHookDll();
    ok(Dll != NULL, "LoadLibrary of the hook DLL failed: %lu\n", GetLastError());
    if (!Dll)
        return;
    Calls = (PCALLS)GetProcAddress(Dll, "UipiKeyboardCalls");
    Class.lpfnWndProc = ParentProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"UipiHooks";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"UIPI", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200,
                             100, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowEx failed: %lu\n", GetLastError());
    if (!Window)
        return;
    Pump();
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &Token))
    {
        skip("OpenProcessToken failed: %lu\n", GetLastError());
        DestroyWindow(Window);
        return;
    }
    ok(DuplicateTokenEx(Token, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenPrimary, &Same),
       "DuplicateTokenEx failed: %lu\n", GetLastError());
    ok(DuplicateTokenEx(Token, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenPrimary, &Low),
       "DuplicateTokenEx failed: %lu\n", GetLastError());
    SetIntegrity(Low, L"S-1-16-4096");
    RunChild("same integrity", Same, Window, Calls, FALSE);
    RunChild("low integrity", Low, Window, Calls, TRUE);
    CloseHandle(Low);
    CloseHandle(Same);
    CloseHandle(Token);
    DestroyWindow(Window);
}
