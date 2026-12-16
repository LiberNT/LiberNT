/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what a process of lower integrity can do to the windows and threads of a higher one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <sddl.h>

#define CHILD_VALID 0x40000000
#define CHILD_ATTACHED 0x1
#define CHILD_INPUT 0x4

static UINT NotifyMessage, TimeoutMessage, PostedMessage, SystemMessage;
static LONG Notified, TimedOut, Posted, System, F23, F21, ChildClicks, OwnClicks;

#define CHILD_CLICK 0x1111
#define OWN_CLICK 0x2222

static LRESULT CALLBACK ParentProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == NotifyMessage)
        Notified++;
    else if (Message == TimeoutMessage)
        TimedOut++;
    else if (Message == PostedMessage)
        Posted++;
    else if (Message == SystemMessage)
        System++;
    else if (Message == WM_KEYDOWN && wParam == VK_F23)
        F23++;
    else if (Message == WM_KEYDOWN && wParam == VK_F21)
        F21++;
    else if (Message == WM_LBUTTONDOWN && GetMessageExtraInfo() == CHILD_CLICK)
        ChildClicks++;
    else if (Message == WM_LBUTTONDOWN && GetMessageExtraInfo() == OWN_CLICK)
        OwnClicks++;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void RegisterMessages(void)
{
    NotifyMessage = RegisterWindowMessageW(L"LiberNT UIPI notify");
    TimeoutMessage = RegisterWindowMessageW(L"LiberNT UIPI timeout");
    PostedMessage = RegisterWindowMessageW(L"LiberNT UIPI posted");
    SystemMessage = RegisterWindowMessageW(L"LiberNT UIPI system");
}

static void Key(WORD Vk)
{
    INPUT Input[2];

    ZeroMemory(Input, sizeof(Input));
    Input[0].type = Input[1].type = INPUT_KEYBOARD;
    Input[0].ki.wVk = Input[1].ki.wVk = Vk;
    Input[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, Input, sizeof(INPUT));
}

static void Click(LONG X, LONG Y, ULONG_PTR Extra)
{
    INPUT Input[3];

    ZeroMemory(Input, sizeof(Input));
    Input[0].type = Input[1].type = Input[2].type = INPUT_MOUSE;
    Input[0].mi.dx = X;
    Input[0].mi.dy = Y;
    Input[0].mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
    Input[1].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    Input[2].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    Input[0].mi.dwExtraInfo = Input[1].mi.dwExtraInfo = Input[2].mi.dwExtraInfo = Extra;
    SendInput(3, Input, sizeof(INPUT));
}

static DWORD Child(DWORD ParentThread, HANDLE Phase, LONG X, LONG Y)
{
    DWORD Result = CHILD_VALID, Error;
    DWORD_PTR Answer;
    DWORD Recipients;
    INPUT Input[2];

    RegisterMessages();
    SetLastError(0xdeadbeef);
    if (AttachThreadInput(GetCurrentThreadId(), ParentThread, TRUE))
    {
        Result |= CHILD_ATTACHED;
        AttachThreadInput(GetCurrentThreadId(), ParentThread, FALSE);
    }
    else
    {
        Error = GetLastError();
        Result |= (Error & 0xff) << 8;
    }
    SetEvent(Phase);

    SendNotifyMessageW(HWND_BROADCAST, NotifyMessage, 0, 0);
    SendMessageTimeoutW(HWND_BROADCAST, TimeoutMessage, 0, 0, SMTO_ABORTIFHUNG, 10000, &Answer);
    PostMessageW(HWND_BROADCAST, PostedMessage, 0, 0);
    Recipients = BSM_APPLICATIONS;
    BroadcastSystemMessageW(BSF_FORCEIFHUNG, &Recipients, SystemMessage, 0, 0);
    ZeroMemory(Input, sizeof(Input));
    Input[0].type = Input[1].type = INPUT_KEYBOARD;
    Input[0].ki.wVk = Input[1].ki.wVk = VK_F23;
    Input[1].ki.dwFlags = KEYEVENTF_KEYUP;
    if (SendInput(2, Input, sizeof(INPUT)) == 2)
        Result |= CHILD_INPUT;
    Click(X, Y, CHILD_CLICK);
    return Result;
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

static void RunChild(PCSTR Mode, HANDLE Token, HWND Window, BOOL Lower)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 128];
    RECT Rect;
    LONG X, Y;
    HANDLE Phase;
    DWORD Code = 0;
    BOOL Foreground;

    Notified = TimedOut = Posted = System = F23 = F21 = ChildClicks = OwnClicks = 0;
    GetWindowRect(Window, &Rect);
    X = MulDiv((Rect.left + Rect.right) / 2, 65535, GetSystemMetrics(SM_CXSCREEN) - 1);
    Y = MulDiv((Rect.top + Rect.bottom) / 2, 65535, GetSystemMetrics(SM_CYSCREEN) - 1);
    Phase = CreateEventW(&Inherit, TRUE, FALSE, NULL);
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    _snwprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" UipiLowIntegrity %lu %Iu %ld %ld", Path, GetCurrentThreadId(),
               (ULONG_PTR)Phase, X, Y);
    if (!CreateProcessAsUserW(Token, NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(0, "%s: CreateProcessAsUser failed: %lu\n", Mode, GetLastError());
        CloseHandle(Phase);
        return;
    }
    ok(WaitForSingleObject(Phase, INFINITE) == WAIT_OBJECT_0, "%s: the child did not reach its second phase\n", Mode);
    SetForegroundWindow(Window);
    Foreground = GetForegroundWindow() == Window;
    while (MsgWaitForMultipleObjects(1, &Process.hProcess, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
        Pump();
    GetExitCodeProcess(Process.hProcess, &Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    CloseHandle(Phase);
    Pump();
    if (Foreground)
    {
        Key(VK_F21);
        Click(X, Y, OWN_CLICK);
        while (!F21 || !OwnClicks)
        {
            WaitMessage();
            Pump();
        }
    }

    trace("%s: child %#lx, notify %ld, timeout %ld, posted %ld, system %ld, F23 %ld, clicks %ld, foreground %d\n", Mode,
          Code, Notified, TimedOut, Posted, System, F23, ChildClicks, Foreground);
    ok(Code & CHILD_VALID, "%s: the child returned %#lx\n", Mode, Code);
    if (!(Code & CHILD_VALID))
        return;
    ok(!!(Code & CHILD_ATTACHED) == !Lower, "%s: AttachThreadInput %s, error %lu\n", Mode,
       (Code & CHILD_ATTACHED) ? "succeeded" : "failed", (Code >> 8) & 0xff);

    if (Lower)
        ok(((Code >> 8) & 0xff) == ERROR_ACCESS_DENIED, "%s: AttachThreadInput failed with %lu\n", Mode, (Code >> 8) & 0xff);
    ok((Notified != 0) == !Lower, "%s: the broadcast SendNotifyMessage reached the window %ld times\n", Mode, Notified);
    ok((TimedOut != 0) == !Lower, "%s: the broadcast SendMessageTimeout reached the window %ld times\n", Mode, TimedOut);
    ok((Posted != 0) == !Lower, "%s: the broadcast PostMessage reached the window %ld times\n", Mode, Posted);
    ok((System != 0) == !Lower, "%s: BroadcastSystemMessage reached the window %ld times\n", Mode, System);
    ok(Code & CHILD_INPUT, "%s: SendInput did not report its events\n", Mode);
    if (Foreground)
    {
        ok((F23 != 0) == !Lower, "%s: the input of the child reached the window %ld times\n", Mode, F23);
        ok((ChildClicks != 0) == !Lower, "%s: the click of the child reached the window %ld times\n", Mode, ChildClicks);
    }
    else
        skip("%s: the window could not take the foreground\n", Mode);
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

START_TEST(UipiLowIntegrity)
{
    WNDCLASSW Class = { 0 };
    HANDLE Token, Same, Low;
    HWND Window;
    char **Argv;

    if (winetest_get_mainargs(&Argv) >= 6)
        ExitProcess(Child(strtoul(Argv[2], NULL, 10), (HANDLE)(ULONG_PTR)_strtoui64(Argv[3], NULL, 10),
                          strtol(Argv[4], NULL, 10), strtol(Argv[5], NULL, 10)));

    RegisterMessages();
    Class.lpfnWndProc = ParentProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"UipiLowIntegrity";
    RegisterClassW(&Class);
    Window = CreateWindowExW(0, Class.lpszClassName, L"UIPI", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 100,
                             NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowEx failed: %lu\n", GetLastError());
    if (!Window)
        return;
    SetWindowPos(Window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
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
    RunChild("same integrity", Same, Window, FALSE);
    RunChild("low integrity", Low, Window, TRUE);
    CloseHandle(Low);
    CloseHandle(Same);
    CloseHandle(Token);
    DestroyWindow(Window);
}
