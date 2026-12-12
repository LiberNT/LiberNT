/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the redirected output of mode.com
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <strsafe.h>

#define MODE_OUTPUT_SIZE 4096

static BOOL
RunMode(PCWSTR Arguments, PSTR Output, DWORD *Length)
{
    WCHAR System[MAX_PATH], Command[MAX_PATH * 2];
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Read, Write;
    DWORD Chunk, ExitCode = 0xdeadbeef;
    BOOL Created;

    *Length = 0;
    GetSystemDirectoryW(System, _countof(System));
    StringCchPrintfW(Command, _countof(Command), L"\"%s\\mode.com\" %s", System, Arguments);
    if (!CreatePipe(&Read, &Write, &Attributes, 0))
        return FALSE;
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);

    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = Write;
    Startup.hStdError = Write;
    Created = CreateProcessW(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process);
    CloseHandle(Write);
    if (!Created)
    {
        CloseHandle(Read);
        return FALSE;
    }

    while (*Length < MODE_OUTPUT_SIZE - 1 &&
           ReadFile(Read, Output + *Length, MODE_OUTPUT_SIZE - 1 - *Length, &Chunk, NULL) && Chunk != 0)
    {
        *Length += Chunk;
    }
    Output[*Length] = ANSI_NULL;
    CloseHandle(Read);

    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok(ExitCode == 0, "mode.com %ls exited with %lu\n", Arguments, ExitCode);
    CloseHandle(Process.hProcess);
    CloseHandle(Process.hThread);
    return TRUE;
}

static BOOL
HasNumber(PCSTR Output, ULONG Number)
{
    PCSTR Cursor = Output;

    while (*Cursor)
    {
        if (*Cursor >= '0' && *Cursor <= '9')
        {
            ULONG Value = 0;

            while (*Cursor >= '0' && *Cursor <= '9')
                Value = Value * 10 + (*Cursor++ - '0');
            if (Value == Number)
                return TRUE;
            continue;
        }
        Cursor++;
    }
    return FALSE;
}

START_TEST(mode)
{
    CONSOLE_SCREEN_BUFFER_INFO Saved, Info;
    CHAR Output[MODE_OUTPUT_SIZE];
    HANDLE Console;
    COORD Size;
    DWORD Length;

    Console = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          NULL, OPEN_EXISTING, 0, NULL);
    if (Console == INVALID_HANDLE_VALUE)
    {
        skip("No console: %lu\n", GetLastError());
        return;
    }
    ok(GetConsoleScreenBufferInfo(Console, &Saved), "GetConsoleScreenBufferInfo failed: %lu\n", GetLastError());
    Size.X = Saved.srWindow.Right - Saved.srWindow.Left + 1 + 17;
    Size.Y = 4321;
    ok(SetConsoleScreenBufferSize(Console, Size), "SetConsoleScreenBufferSize failed: %lu\n", GetLastError());
    ok(GetConsoleScreenBufferInfo(Console, &Info), "GetConsoleScreenBufferInfo failed: %lu\n", GetLastError());
    ok(Info.dwSize.X == Size.X && Info.dwSize.Y == Size.Y, "Buffer is %dx%d\n", Info.dwSize.X, Info.dwSize.Y);

    if (!RunMode(L"con", Output, &Length))
    {
        ok(FALSE, "Cannot run mode.com con (%lu)\n", GetLastError());
    }
    else
    {
        ok(HasNumber(Output, Size.Y), "The line count %d is missing from %s\n", Size.Y, wine_dbgstr_a(Output));
        ok(HasNumber(Output, Size.X), "The column count %d is missing from %s\n", Size.X, wine_dbgstr_a(Output));
    }

    SetConsoleScreenBufferSize(Console, Saved.dwSize);
    CloseHandle(Console);
}
