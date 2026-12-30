/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Messages for the desktop window do not turn other windows into one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../win32nt.h"

#include <sddl.h>

#define CLASSNAME L"DesktopWindowCalls"

static void
CheckClass(HWND Window, PCSTR When)
{
    WCHAR Name[64] = L"";

    RealGetWindowClassW(Window, Name, _countof(Name));
    ok(!wcscmp(Name, CLASSNAME), "%s: the class is %ls\n", When, Name);
}

static void
CheckRefused(HWND Window, PCSTR When)
{
    SetLastError(0xdeadbeef);
    ok(!PostMessageW(Window, WM_USER + 5, 0, 0), "%s: the message was posted\n", When);
    ok(GetLastError() == ERROR_ACCESS_DENIED, "%s: error %lu\n", When, GetLastError());
}

START_TEST(DesktopWindowCallsChild)
{
    WCHAR Value[32];
    HWND Window;

    if (!GetEnvironmentVariableW(L"LNT_DESKTOP_WINDOW", Value, _countof(Value)))
    {
        skip("Run only by DesktopWindowCalls\n");
        return;
    }
    Window = (HWND)(ULONG_PTR)wcstoul(Value, NULL, 16);
    CheckRefused(Window, "first");
    ok(NtUserMessageCall(Window, WM_NCCREATE, 0, 0, 0, FNID_DESKTOP, FALSE) == 0, "the window was created again\n");
    CheckClass(Window, "from another process");
    CheckRefused(Window, "second");
}

static void
RunLowChild(HWND Window)
{
    TOKEN_MANDATORY_LABEL Label = { { 0 } };
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 64], Value[32];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Token, LowToken;
    DWORD ExitCode = 1;
    PSID LowSid;
    BOOL Ret;

    swprintf(Value, _countof(Value), L"%lx", HandleToUlong(Window));
    SetEnvironmentVariableW(L"LNT_DESKTOP_WINDOW", Value);
    Ret = OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ADJUST_DEFAULT | TOKEN_ASSIGN_PRIMARY, &Token);
    ok(Ret, "OpenProcessToken failed with error %lu\n", GetLastError());
    Ret = DuplicateTokenEx(Token, MAXIMUM_ALLOWED, NULL, SecurityImpersonation, TokenPrimary, &LowToken);
    ok(Ret, "DuplicateTokenEx failed with error %lu\n", GetLastError());
    Ret = ConvertStringSidToSidW(L"S-1-16-4096", &LowSid);
    ok(Ret, "ConvertStringSidToSid failed with error %lu\n", GetLastError());
    Label.Label.Attributes = SE_GROUP_INTEGRITY;
    Label.Label.Sid = LowSid;
    Ret = SetTokenInformation(LowToken, TokenIntegrityLevel, &Label, sizeof(Label) + GetLengthSid(LowSid));
    ok(Ret, "SetTokenInformation failed with error %lu\n", GetLastError());
    LocalFree(LowSid);

    GetModuleFileNameW(NULL, Path, _countof(Path));
    swprintf(Command, _countof(Command), L"\"%ls\" DesktopWindowCallsChild", Path);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    Startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    fflush(stdout);
    Ret = CreateProcessAsUserW(LowToken, NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process);
    ok(Ret, "CreateProcessAsUser failed with error %lu\n", GetLastError());
    CloseHandle(LowToken);
    CloseHandle(Token);
    if (!Ret)
        return;
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok(ExitCode == 0, "the child reported %lu failures\n", ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

START_TEST(DesktopWindowCalls)
{
    WNDCLASSW Class = { 0 };
    HWND Window;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed with error %lu\n", GetLastError());

    Window = CreateWindowExW(0, CLASSNAME, L"", WS_POPUP, 0, 0, 50, 50, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "no window, error %lu\n", GetLastError());
    RunLowChild(Window);
    CheckClass(Window, "after the other process");

    ok(NtUserMessageCall(Window, WM_NCCREATE, 0, 0, 0, FNID_MESSAGEWND, FALSE) == 0, "a message window was created again\n");
    CheckClass(Window, "message window");
    ok(NtUserMessageCall(Window, WM_NCCREATE, 0, 0, 0, FNID_DESKTOP, FALSE) == 0, "a desktop window was created again\n");
    CheckClass(Window, "desktop window");
    DestroyWindow(Window);
}
