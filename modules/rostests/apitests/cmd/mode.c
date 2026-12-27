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

static BOOL
ReadModeStream(HANDLE Stream, PSTR Text, PDWORD Length)
{
    DWORD Available, Chunk;

    if (!PeekNamedPipe(Stream, NULL, 0, NULL, &Available, NULL))
        return GetLastError() == ERROR_BROKEN_PIPE;
    if (Available > MODE_OUTPUT_SIZE - 1 - *Length)
        return FALSE;
    if (!Available)
        return TRUE;
    if (!ReadFile(Stream, Text + *Length, Available, &Chunk, NULL))
        return FALSE;
    *Length += Chunk;
    Text[*Length] = ANSI_NULL;
    return TRUE;
}

static BOOL
CaptureModeStreams(HANDLE Process, HANDLE OutRead, HANDLE ErrRead,
                   PSTR Output, PSTR Errors, PDWORD ExitCode)
{
    DWORD OutLength = 0, ErrLength = 0, Wait;
    DWORD Started = GetTickCount();

    do
    {
        if (!ReadModeStream(OutRead, Output, &OutLength) ||
            !ReadModeStream(ErrRead, Errors, &ErrLength))
            break;
        Wait = WaitForSingleObject(Process, 10);
        if (Wait == WAIT_OBJECT_0)
        {
            return ReadModeStream(OutRead, Output, &OutLength) &&
                   ReadModeStream(ErrRead, Errors, &ErrLength) &&
                   GetExitCodeProcess(Process, ExitCode);
        }
    } while (Wait == WAIT_TIMEOUT && GetTickCount() - Started < 15000);

    if (WaitForSingleObject(Process, 0) != WAIT_OBJECT_0)
    {
        TerminateProcess(Process, MAXDWORD);
        Wait = WaitForSingleObject(Process, 5000);
        ok(Wait == WAIT_OBJECT_0, "Cannot reap mode.com, wait result %lu\n", Wait);
    }
    return FALSE;
}

static BOOL
RunModeStatusSwitch(PCWSTR Arguments, PSTR Output, PSTR Errors, PDWORD ExitCode)
{
    WCHAR System[MAX_PATH], Command[MAX_PATH * 2];
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Input, OutRead, OutWrite, ErrRead, ErrWrite;
    BOOL Completed = FALSE;
    UINT SystemLength;

    Output[0] = Errors[0] = ANSI_NULL;
    *ExitCode = 0xdeadbeef;
    SystemLength = GetSystemDirectoryW(System, _countof(System));
    if (!SystemLength || SystemLength >= _countof(System) ||
        FAILED(StringCchPrintfW(Command, _countof(Command), L"\"%s\\mode.com\" %s", System, Arguments)))
        return FALSE;
    if (!CreatePipe(&OutRead, &OutWrite, &Attributes, 0))
        return FALSE;
    if (!CreatePipe(&ErrRead, &ErrWrite, &Attributes, 0))
    {
        CloseHandle(OutRead);
        CloseHandle(OutWrite);
        return FALSE;
    }
    Input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        &Attributes, OPEN_EXISTING, 0, NULL);
    if (Input != INVALID_HANDLE_VALUE &&
        SetHandleInformation(OutRead, HANDLE_FLAG_INHERIT, 0) &&
        SetHandleInformation(ErrRead, HANDLE_FLAG_INHERIT, 0))
    {
        Startup.dwFlags = STARTF_USESTDHANDLES;
        Startup.hStdInput = Input;
        Startup.hStdOutput = OutWrite;
        Startup.hStdError = ErrWrite;
        if (CreateProcessW(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
        {
            CloseHandle(OutWrite);
            CloseHandle(ErrWrite);
            OutWrite = ErrWrite = NULL;
            Completed = CaptureModeStreams(Process.hProcess, OutRead, ErrRead,
                                           Output, Errors, ExitCode);
            CloseHandle(Process.hProcess);
            CloseHandle(Process.hThread);
        }
    }
    if (Input != INVALID_HANDLE_VALUE)
        CloseHandle(Input);
    if (OutWrite)
        CloseHandle(OutWrite);
    if (ErrWrite)
        CloseHandle(ErrWrite);
    CloseHandle(OutRead);
    CloseHandle(ErrRead);
    return Completed;
}

START_TEST(mode_status_switches)
{
    static const struct
    {
        PCWSTR Arguments;
        PCSTR InvalidToken;
        BOOL CodePageOnly;
    } Cases[] =
    {
        { L"con /s", "/s", FALSE },
        { L"con /st", "/st", FALSE },
        { L"con /ST", "/ST", FALSE },
        { L"con /st extra", "/st", FALSE },
        { L"con: /st", "/st", FALSE },
        { L"con/st", "con/st", FALSE },
        { L"con /", "/", FALSE },
        { L"con /other", "/other", FALSE },
        { L"con /other second", "/other", FALSE },
        { L"con cp /s", "/s", FALSE },
        { L"con cp /st", "/st", FALSE },
        { L"con cp /ST", "/ST", FALSE },
        { L"con cp /st extra", "/st", FALSE },
        { L"con:cp/st", "con:cp/st", FALSE },
        { L"con cp /", "/", FALSE },
        { L"con cp /other", "/other", FALSE },
        { L"con cp /other second", "/other", FALSE },
        { L"con codepage /st", "/st", FALSE },
        { L" con  /st", "/st", FALSE },
        { L"con    /st   next", "/st", FALSE },
        { L"con:/st second", "con:/st", FALSE },
        { L"con/st second", "con/st", FALSE },
        { L"con /st  /sta", "/st", FALSE },
        { L"con  cp  /st  extra", "/st", FALSE },
        { L"con:cp/st second", "con:cp/st", FALSE },
        { L"con cp/st second", "cp/st", FALSE },
        { L"con: cp/st second", "cp/st", FALSE },
        { L"con:cp /st extra", "/st", FALSE },
        { L"con codepage/st second", "codepage/st", FALSE },
        { L"  CON: CP /ST  ignored", "/ST", FALSE },
        { L"con /STA  /st", NULL, FALSE },
        { L"con:cp /STA extra", NULL, TRUE },
        { L"con", NULL, FALSE },
        { L"con:", NULL, FALSE },
        { L"CON /STATUS", NULL, FALSE },
        { L"con: /STA", NULL, FALSE },
        { L"con/status", NULL, FALSE },
        { L"con: /sta", NULL, FALSE },
        { L"con /status extra", NULL, FALSE },
        { L"con /station", NULL, FALSE },
        { L"con cp", NULL, TRUE },
        { L"con: cp", NULL, TRUE },
        { L"con cp /status", NULL, TRUE },
        { L"con:cp/sta", NULL, TRUE },
        { L"con codepage", NULL, TRUE },
        { L"con codepage /sta", NULL, TRUE },
        { L"con cp /status extra", NULL, TRUE },
        { L"con cp /station", NULL, TRUE },
    };
    CONSOLE_SCREEN_BUFFER_INFO Info;
    DWORD Rate, Delay, ExitCode;
    HANDLE Console;
    CHAR Output[MODE_OUTPUT_SIZE], Errors[MODE_OUTPUT_SIZE], Expected[MODE_OUTPUT_SIZE];
    CHAR Status[MODE_OUTPUT_SIZE], CodePage[MODE_OUTPUT_SIZE];
    UINT Index, CodePageId = GetConsoleOutputCP();
    BOOL Completed, English = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH;

    Console = CreateFileW(L"CONOUT$", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          NULL, OPEN_EXISTING, 0, NULL);
    if (Console == INVALID_HANDLE_VALUE)
    {
        skip("No console: %lu\n", GetLastError());
        return;
    }
    Completed = GetConsoleScreenBufferInfo(Console, &Info) &&
                SystemParametersInfoW(SPI_GETKEYBOARDSPEED, 0, &Rate, 0) &&
                SystemParametersInfoW(SPI_GETKEYBOARDDELAY, 0, &Delay, 0);
    CloseHandle(Console);
    ok(Completed, "Cannot read console status: %lu\n", GetLastError());
    if (!Completed)
        return;

    StringCchPrintfA(Status, _countof(Status),
                     "\r\nStatus for device CON:\r\n----------------------\r\n"
                     "    Lines:          %d\r\n    Columns:        %d\r\n"
                     "    Keyboard rate:  %lu\r\n    Keyboard delay: %lu\r\n"
                     "    Code page:      %u\r\n\r\n",
                     Info.dwSize.Y, Info.dwSize.X, Rate, Delay, CodePageId);
    StringCchPrintfA(CodePage, _countof(CodePage),
                     "\r\nStatus for device CON:\r\n----------------------\r\n"
                     "    Code page:      %u\r\n\r\n", CodePageId);
    if (!English)
        skip("English MODE message comparisons require an English UI language\n");
    for (Index = 0; Index < _countof(Cases); ++Index)
    {
        PCSTR Text;
        DWORD ExpectedExit;

        if (Cases[Index].InvalidToken)
        {
            StringCchPrintfA(Expected, _countof(Expected), "Invalid parameter - %s\r\n",
                             Cases[Index].InvalidToken);
            Text = Expected;
            ExpectedExit = (DWORD)-1;
        }
        else
        {
            Text = Cases[Index].CodePageOnly ? CodePage : Status;
            ExpectedExit = 0;
        }
        Completed = RunModeStatusSwitch(Cases[Index].Arguments, Output, Errors, &ExitCode);
        ok(Completed, "mode.com case %u did not complete\n", Index);
        if (!Completed)
            continue;
        ok(ExitCode == ExpectedExit, "case %u exited with %lu, expected %lu\n", Index, ExitCode, ExpectedExit);
        if (English)
        {
            ok(!strcmp(Output, Text), "case %u output %s, expected %s\n", Index,
               wine_dbgstr_a(Output), wine_dbgstr_a(Text));
        }
        else
        {
            ok(Output[0] != ANSI_NULL, "case %u has no output\n", Index);
            if (!Cases[Index].InvalidToken)
            {
                ok(HasNumber(Output, CodePageId), "case %u: missing code page %u\n", Index, CodePageId);
                if (!Cases[Index].CodePageOnly)
                {
                    ok(HasNumber(Output, Info.dwSize.Y), "case %u: missing line count\n", Index);
                    ok(HasNumber(Output, Info.dwSize.X), "case %u: missing column count\n", Index);
                    ok(HasNumber(Output, Rate), "case %u: missing keyboard rate\n", Index);
                    ok(HasNumber(Output, Delay), "case %u: missing keyboard delay\n", Index);
                }
            }
        }
        ok(!Errors[0], "case %u error output %s\n", Index, wine_dbgstr_a(Errors));
    }
}
