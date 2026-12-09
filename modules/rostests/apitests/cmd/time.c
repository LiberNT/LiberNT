/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for setting the time with the time command of cmd.exe
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <strsafe.h>

static DWORD
RunTime(HANDLE Token, PCSTR Arguments, PSTR Output, DWORD cbOutput)
{
    CHAR CommandLine[MAX_PATH];
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Read, Write;
    DWORD Length = 0, Chunk, ExitCode = 0xdeadbeef;

    Output[0] = ANSI_NULL;
    StringCchPrintfA(CommandLine, _countof(CommandLine), "cmd.exe /c time %s", Arguments);
    if (!CreatePipe(&Read, &Write, &Attributes, 0))
        return ExitCode;
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &Attributes, OPEN_EXISTING, 0, NULL);
    Startup.hStdOutput = Write;
    Startup.hStdError = Write;
    if (!(Token ? CreateProcessAsUserA(Token, NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process)
               : CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process)))
    {
        ok(FALSE, "CreateProcessA failed with %lu\n", GetLastError());
        CloseHandle(Startup.hStdInput);
        CloseHandle(Write);
        CloseHandle(Read);
        return ExitCode;
    }
    CloseHandle(Write);
    CloseHandle(Startup.hStdInput);
    while (Length < cbOutput - 1 && ReadFile(Read, Output + Length, cbOutput - 1 - Length, &Chunk, NULL) && Chunk)
        Length += Chunk;
    Output[Length] = ANSI_NULL;
    CloseHandle(Read);
    ok(WaitForSingleObject(Process.hProcess, 10000) == WAIT_OBJECT_0, "time %s did not exit\n", Arguments);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    CloseHandle(Process.hProcess);
    CloseHandle(Process.hThread);
    return ExitCode;
}

static BOOL
CanSetTime(VOID)
{
    HANDLE Token;
    TOKEN_PRIVILEGES Privileges = { 1 };
    BOOL Result;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return FALSE;
    LookupPrivilegeValueW(NULL, L"SeSystemtimePrivilege", &Privileges.Privileges[0].Luid);
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    Result = AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
    CloseHandle(Token);
    return Result;
}

static VOID
CheckSet(PCSTR Arguments, WORD Hour, WORD Minute, WORD Second)
{
    CHAR Output[512];
    SYSTEMTIME Now;
    DWORD ExitCode;

    ExitCode = RunTime(NULL, Arguments, Output, sizeof(Output));
    GetLocalTime(&Now);
    ok(ExitCode == 0, "time %s: exit code %lu, output '%s'\n", Arguments, ExitCode, Output);
    ok(!Output[0], "time %s: output '%s'\n", Arguments, Output);
    ok(Now.wHour == Hour && Now.wMinute == Minute && Now.wSecond >= Second && Now.wSecond <= Second + 3,
       "time %s: now %02u:%02u:%02u\n", Arguments, Now.wHour, Now.wMinute, Now.wSecond);
}

static VOID
CheckRejected(HANDLE Token, PCSTR Arguments)
{
    CHAR Output[512];
    SYSTEMTIME Before, After;
    DWORD ExitCode;

    GetLocalTime(&Before);
    ExitCode = RunTime(Token, Arguments, Output, sizeof(Output));
    GetLocalTime(&After);
    ok(ExitCode == 1, "time %s: exit code %lu\n", Arguments, ExitCode);
    ok(Output[0] != ANSI_NULL, "time %s: no output\n", Arguments);
    ok(After.wHour == Before.wHour || After.wMinute == 0, "time %s changed the hour to %u\n", Arguments, After.wHour);
}

static VOID
TestShowTime(WORD Hour, WORD Minute, PCSTR Clock24, PCSTR Clock12)
{
    CHAR Output[512];
    SYSTEMTIME Now;
    DWORD ExitCode;
    size_t Length;

    GetLocalTime(&Now);
    Now.wHour = Hour;
    Now.wMinute = Minute;
    Now.wSecond = 30;
    ok(SetLocalTime(&Now), "SetLocalTime failed with %lu\n", GetLastError());
    ExitCode = RunTime(NULL, "/t", Output, sizeof(Output));
    Length = strlen(Output);
    ok(ExitCode == 0, "time /t: exit code %lu\n", ExitCode);
    ok(strstr(Output, Clock24) || strstr(Output, Clock12), "time /t at %s: '%s'\n", Clock24, Output);
    ok(Length >= 7 && Length <= 16 && !strcmp(Output + Length - 2, "\r\n"), "time /t at %s: '%s'\n", Clock24, Output);
    ok(!strstr(Output, ":30"), "time /t at %s shows the seconds: '%s'\n", Clock24, Output);
}

START_TEST(time)
{
    SYSTEMTIME Saved, Now;
    ULONGLONG Start;


    if (!CanSetTime())
    {
        skip("The system time privilege is not held\n");
        return;
    }

    GetLocalTime(&Saved);
    Start = GetTickCount64();

    TestShowTime(9, 5, "09:05", "09:05");
    TestShowTime(21, 7, "21:07", "09:07");
    CheckSet("03:04:05", 3, 4, 5);
    CheckSet("13:14", 13, 14, 0);
    CheckSet("7", 7, 0, 0);
    CheckSet("21:22:23.45", 21, 22, 23);
    CheckSet("6:07:08", 6, 7, 8);
    CheckRejected(NULL, "25:00:00");
    CheckRejected(NULL, "12:61");
    CheckRejected(NULL, "abc");
    CheckRejected(NULL, "2:20a");
    CheckSet("12:30 pm", 12, 30, 0);
    CheckSet("1:15 pm", 13, 15, 0);
    CheckSet("12:10 am", 0, 10, 0);

    {
        HANDLE Token, Restricted = NULL;

        if (OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ASSIGN_PRIMARY, &Token))
        {
            CreateRestrictedToken(Token, DISABLE_MAX_PRIVILEGE, 0, NULL, 0, NULL, 0, NULL, &Restricted);
            CloseHandle(Token);
        }
        ok(Restricted != NULL, "CreateRestrictedToken failed with %lu\n", GetLastError());
        if (Restricted)
        {
            CheckRejected(Restricted, "03:04:05");
            CloseHandle(Restricted);
        }
    }

    {
        FILETIME File;
        ULARGE_INTEGER Value;

        SystemTimeToFileTime(&Saved, &File);
        Value.LowPart = File.dwLowDateTime;
        Value.HighPart = File.dwHighDateTime;
        Value.QuadPart += (GetTickCount64() - Start) * 10000;
        File.dwLowDateTime = Value.LowPart;
        File.dwHighDateTime = Value.HighPart;
        FileTimeToSystemTime(&File, &Now);
        ok(SetLocalTime(&Now), "SetLocalTime failed with %lu\n", GetLastError());
    }
}
