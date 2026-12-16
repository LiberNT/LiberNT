/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the redirected output of more.com
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <strsafe.h>

#define MORE_OUTPUT_SIZE 4096

static WCHAR MoreFile[MAX_PATH];

static BOOL
RunMore(PCWSTR Arguments, BOOL FromStdin, PSTR Output, DWORD *Length)
{
    WCHAR System[MAX_PATH], Command[MAX_PATH * 3];
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Read, Write, Input = INVALID_HANDLE_VALUE;
    DWORD Chunk, ExitCode = 0xdeadbeef;
    BOOL Created;

    *Length = 0;
    GetSystemDirectoryW(System, _countof(System));
    StringCchPrintfW(Command, _countof(Command), L"\"%s\\more.com\" %s", System, Arguments);
    if (!CreatePipe(&Read, &Write, &Attributes, 0))
        return FALSE;
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
    if (FromStdin)
    {
        Input = CreateFileW(MoreFile, GENERIC_READ, FILE_SHARE_READ, &Attributes, OPEN_EXISTING, 0, NULL);
        ok(Input != INVALID_HANDLE_VALUE, "%ls: %lu\n", MoreFile, GetLastError());
    }

    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = FromStdin ? Input : GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = Write;
    Startup.hStdError = Write;
    Created = CreateProcessW(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process);
    CloseHandle(Write);
    if (Input != INVALID_HANDLE_VALUE)
        CloseHandle(Input);
    if (!Created)
    {
        CloseHandle(Read);
        return FALSE;
    }

    while (*Length < MORE_OUTPUT_SIZE - 1 &&
           ReadFile(Read, Output + *Length, MORE_OUTPUT_SIZE - 1 - *Length, &Chunk, NULL) && Chunk != 0)
    {
        *Length += Chunk;
    }
    Output[*Length] = ANSI_NULL;
    CloseHandle(Read);

    ok(WaitForSingleObject(Process.hProcess, 10000) == WAIT_OBJECT_0, "more.com %ls did not exit\n", Arguments);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok(ExitCode == 0, "more.com %ls exited with %lu\n", Arguments, ExitCode);
    CloseHandle(Process.hProcess);
    CloseHandle(Process.hThread);
    return TRUE;
}

static VOID
ExpectOutput(PCWSTR Arguments, BOOL FromStdin, PCSTR Expected)
{
    CHAR Output[MORE_OUTPUT_SIZE];
    DWORD Length;

    if (!RunMore(Arguments, FromStdin, Output, &Length))
    {
        ok(FALSE, "Cannot run more.com %ls (%lu)\n", Arguments, GetLastError());
        return;
    }
    ok(!strcmp(Output, Expected), "more.com %ls%ls: got %s\n", Arguments, FromStdin ? L" < file" : L"", wine_dbgstr_a(Output));
}

START_TEST(more)
{
    static const CHAR Text[] = "one\r\ntwo\r\nthree\r\nfour\r\nfive\r\n";
    WCHAR Arguments[MAX_PATH + 16];
    HANDLE File;
    DWORD Written;

    GetTempPathW(_countof(MoreFile), MoreFile);
    StringCchCatW(MoreFile, _countof(MoreFile), L"cmd_apitest_more.txt");
    File = CreateFileW(MoreFile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls: %lu\n", MoreFile, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    WriteFile(File, Text, sizeof(Text) - 1, &Written, NULL);
    CloseHandle(File);

    StringCchPrintfW(Arguments, _countof(Arguments), L"\"%s\"", MoreFile);
    ExpectOutput(Arguments, FALSE, Text);
    StringCchPrintfW(Arguments, _countof(Arguments), L"+2 \"%s\"", MoreFile);
    ExpectOutput(Arguments, FALSE, "three\r\nfour\r\nfive\r\n");
    StringCchPrintfW(Arguments, _countof(Arguments), L"/E +2 \"%s\"", MoreFile);
    ExpectOutput(Arguments, FALSE, "three\r\nfour\r\nfive\r\n");
    StringCchPrintfW(Arguments, _countof(Arguments), L"+0 \"%s\"", MoreFile);
    ExpectOutput(Arguments, FALSE, Text);
    StringCchPrintfW(Arguments, _countof(Arguments), L"+9 \"%s\"", MoreFile);
    ExpectOutput(Arguments, FALSE, "");
    ExpectOutput(L"+2", TRUE, "three\r\nfour\r\nfive\r\n");

    File = CreateFileW(MoreFile, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls: %lu\n", MoreFile, GetLastError());
    StringCchPrintfW(Arguments, _countof(Arguments), L"\"%s\"", MoreFile);
    ExpectOutput(Arguments, FALSE, Text);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    DeleteFileW(MoreFile);
}
