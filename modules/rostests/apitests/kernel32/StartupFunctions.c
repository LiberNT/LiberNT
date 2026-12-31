/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for startup information, command lines, exit codes and WinExec
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winuser.h>

UINT WINAPI WinExec(LPCSTR lpCmdLine, UINT uCmdShow);

#define KEPT 0xdead
#define UNSET ((HANDLE)(ULONG_PTR)0x5555555555555555ull)
#define TITLE "A title"
#define POSITIONS (STARTF_USEPOSITION | STARTF_USESIZE | STARTF_USECOUNTCHARS | STARTF_USEFILLATTRIBUTE | STARTF_USESHOWWINDOW)

/* The C runtime reads a count of files from the front, and finds none */
static BYTE Blob[] = { 0, 0, 0, 0, 'a', 'b', 'c', 'd' };

static CHAR Self[MAX_PATH];

static void
CheckOwnInfo(DWORD Flags)
{
    STARTUPINFOW Wide, Again;
    STARTUPINFOA Ansi, Second;
    CHAR Text[MAX_PATH];

    memset(&Wide, 0x55, sizeof(Wide));
    memset(&Again, 0x55, sizeof(Again));
    memset(&Ansi, 0x55, sizeof(Ansi));
    memset(&Second, 0x55, sizeof(Second));
    SetLastError(KEPT);
    GetStartupInfoW(&Wide);
    GetStartupInfoW(&Again);
    GetStartupInfoA(&Ansi);
    GetStartupInfoA(&Second);
    ok(GetLastError() == KEPT, "error %lu\n", GetLastError());
    ok(!memcmp(&Wide, &Again, sizeof(Wide)), "two answers\n");
    ok(!memcmp(&Ansi, &Second, sizeof(Ansi)), "two ANSI answers\n");
    ok(Wide.cb == sizeof(Wide) && Ansi.cb == sizeof(Ansi), "sizes %lu %lu\n", Wide.cb, Ansi.cb);
    ok(!Flags || Wide.dwFlags == Flags, "flags %lx, expected %lx\n", Wide.dwFlags, Flags);
    ok(!memcmp(&Wide.dwX, &Ansi.dwX, RTL_SIZEOF_THROUGH_FIELD(STARTUPINFOW, cbReserved2) - FIELD_OFFSET(STARTUPINFOW, dwX)), "values differ\n");
    ok(Wide.lpReserved2 == Ansi.lpReserved2 && !Wide.lpReserved2 == !Wide.cbReserved2, "data %p %p, size %u\n", Wide.lpReserved2, Ansi.lpReserved2, Wide.cbReserved2);
    ok(Wide.lpTitle && Ansi.lpTitle && Wide.lpDesktop && Ansi.lpDesktop && Wide.lpReserved && Ansi.lpReserved, "a string is missing\n");
    WideCharToMultiByte(CP_ACP, 0, Wide.lpTitle, -1, Text, sizeof(Text), NULL, NULL);
    ok(!strcmp(Text, Ansi.lpTitle), "titles '%S' '%s'\n", Wide.lpTitle, Ansi.lpTitle);
    if (!(Wide.dwFlags & (STARTF_USESTDHANDLES | STARTF_USEHOTKEY)))
    {
        ok(Wide.hStdInput == UNSET && Wide.hStdOutput == UNSET && Wide.hStdError == UNSET, "handles were written\n");
        ok(Ansi.hStdInput == INVALID_HANDLE_VALUE && Ansi.hStdOutput == INVALID_HANDLE_VALUE && Ansi.hStdError == INVALID_HANDLE_VALUE,
           "ANSI handles %p %p %p\n", Ansi.hStdInput, Ansi.hStdOutput, Ansi.hStdError);
    }
}

static void
CheckGivenInfo(DWORD Flags)
{
    STARTUPINFOW Info;

    CheckOwnInfo(Flags);
    GetStartupInfoW(&Info);
    ok(!wcscmp(Info.lpTitle, L"" TITLE), "title '%S'\n", Info.lpTitle);
    ok(Info.dwX == 1 && Info.dwY == 2 && Info.dwXSize == 3 && Info.dwYSize == 4 && Info.dwXCountChars == 5 && Info.dwYCountChars == 6 &&
       Info.dwFillAttribute == 7 && Info.wShowWindow == SW_HIDE, "wrong values\n");
    ok(Info.cbReserved2 == sizeof(Blob) && !memcmp(Info.lpReserved2, Blob, sizeof(Blob)), "wrong data, size %u\n", Info.cbReserved2);
}

static void
TestGivenInfo(void)
{
    PROCESS_INFORMATION Process;
    CHAR Command[MAX_PATH + 40];
    WCHAR CommandW[MAX_PATH + 40];
    STARTUPINFOA Ansi = { sizeof(Ansi) };
    STARTUPINFOW Wide = { sizeof(Wide) };

    Ansi.lpTitle = TITLE;
    Ansi.dwX = 1;
    Ansi.dwY = 2;
    Ansi.dwXSize = 3;
    Ansi.dwYSize = 4;
    Ansi.dwXCountChars = 5;
    Ansi.dwYCountChars = 6;
    Ansi.dwFillAttribute = 7;
    Ansi.wShowWindow = SW_HIDE;
    Ansi.cbReserved2 = sizeof(Blob);
    Ansi.lpReserved2 = Blob;
    memcpy(&Wide.dwX, &Ansi.dwX, sizeof(Ansi) - FIELD_OFFSET(STARTUPINFOA, dwX));
    Wide.lpTitle = L"" TITLE;
    Ansi.dwFlags = Wide.dwFlags = POSITIONS;
    sprintf(Command, "\"%s\" StartupFunctions info %u", Self, POSITIONS);
    MultiByteToWideChar(CP_ACP, 0, Command, -1, CommandW, ARRAYSIZE(CommandW));
    ok(CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Ansi, &Process), "error %lu\n", GetLastError());
    winetest_wait_child_process(Process.hProcess);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    ok(CreateProcessW(NULL, CommandW, NULL, NULL, FALSE, 0, NULL, NULL, &Wide, &Process), "error %lu\n", GetLastError());
    winetest_wait_child_process(Process.hProcess);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

static void
TestCommandLine(void)
{
    CHAR Text[1024];

    ok(GetCommandLineW() == GetCommandLineW() && GetCommandLineA() == GetCommandLineA(), "the command line moved\n");
    ok(GetCommandLineW() == NtCurrentPeb()->ProcessParameters->CommandLine.Buffer, "the command line is a copy\n");
    WideCharToMultiByte(CP_ACP, 0, GetCommandLineW(), -1, Text, sizeof(Text), NULL, NULL);
    ok(!strcmp(Text, GetCommandLineA()), "'%S' '%s'\n", GetCommandLineW(), GetCommandLineA());
}

static HANDLE Started;

static DWORD WINAPI
Block(PVOID Unused)
{
    SetEvent(Started);
    return WaitForSingleObject(GetCurrentProcess(), INFINITE);
}

static DWORD
RunChild(const char *Mode, DWORD Value)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    CHAR Command[MAX_PATH + 40];
    DWORD Code = KEPT;

    sprintf(Command, "\"%s\" StartupFunctions %s %lu", Self, Mode, Value);
    if (!CreateProcessA(Self, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
        return KEPT;
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Code;
}

static void
TestExitCodes(void)
{
    static const DWORD Codes[] = { 0, 77, 0xffffffff, 0x12345678, STILL_ACTIVE };
    DWORD Code;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Codes); i++)
    {
        Code = RunChild("exit", Codes[i]);
        ok(Code == Codes[i], "exit %lx: %lx\n", Codes[i], Code);
        Code = RunChild("blocked", Codes[i]);
        ok(Code == Codes[i], "with a blocked thread %lx: %lx\n", Codes[i], Code);
        Code = RunChild("fatal", Codes[i]);
        ok(Code == Codes[i], "FatalExit %lx: %lx\n", Codes[i], Code);
    }
}

static void
CheckWinExec(int Line, LPCSTR Command, UINT Result, DWORD Error)
{
    UINT Got;

    SetLastError(KEPT);
    Got = WinExec(Command, SW_HIDE);
    ok_(__FILE__, Line)(Got == Result, "'%s': %u, expected %u\n", Command, Got, Result);
    if (Error)
        ok_(__FILE__, Line)(GetLastError() == Error, "'%s': error %lu, expected %lu\n", Command, GetLastError(), Error);
}

static void
TestWinExec(void)
{
    CHAR Path[MAX_PATH + 40];

    sprintf(Path, "\"%s\" StartupFunctions exit 0", Self);
    CheckWinExec(__LINE__, Path, 33, 0);
    CheckWinExec(__LINE__, "nosuch.exe", 2, ERROR_FILE_NOT_FOUND);
    CheckWinExec(__LINE__, "", 0, ERROR_INVALID_PARAMETER);
    GetSystemDirectoryA(Path, MAX_PATH);
    CheckWinExec(__LINE__, Path, 0, ERROR_ACCESS_DENIED);
    strcat(Path, "\\kernel32.dll");
    CheckWinExec(__LINE__, Path, ERROR_BAD_FORMAT, ERROR_BAD_EXE_FORMAT);
}

START_TEST(StartupFunctions)
{
    CHAR **Arguments;
    DWORD Value;

    if (winetest_get_mainargs(&Arguments) > 3)
    {
        Value = strtoul(Arguments[3], NULL, 10);
        if (!strcmp(Arguments[2], "info"))
        {
            CheckGivenInfo(Value);
            return;
        }
        if (!strcmp(Arguments[2], "fatal"))
            FatalExit(Value);
        if (!strcmp(Arguments[2], "blocked"))
        {
            Started = CreateEventW(NULL, FALSE, FALSE, NULL);
            CloseHandle(CreateThread(NULL, 0, Block, NULL, 0, NULL));
            WaitForSingleObject(Started, INFINITE);
        }
        ExitProcess(Value);
    }

    GetModuleFileNameA(NULL, Self, ARRAYSIZE(Self));
    CheckOwnInfo(0);
    TestCommandLine();
    TestGivenInfo();
    TestExitCodes();
    TestWinExec();
}
