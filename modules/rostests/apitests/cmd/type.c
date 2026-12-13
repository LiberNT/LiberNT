/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the redirected output of the TYPE command
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <strsafe.h>

#define TYPE_OUTPUT_SIZE 4096

static BOOL
RunType(PCWSTR Path, PSTR Output, DWORD *Length)
{
    WCHAR System[MAX_PATH], Command[MAX_PATH * 3];
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Read, Write;
    DWORD Chunk, ExitCode = 0xdeadbeef;
    BOOL Created;

    *Length = 0;
    GetSystemDirectoryW(System, _countof(System));
    StringCchPrintfW(Command, _countof(Command), L"\"%s\\cmd.exe\" /c type \"%s\"", System, Path);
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

    while (*Length < TYPE_OUTPUT_SIZE - 1 &&
           ReadFile(Read, Output + *Length, TYPE_OUTPUT_SIZE - 1 - *Length, &Chunk, NULL) && Chunk != 0)
    {
        *Length += Chunk;
    }
    Output[*Length] = ANSI_NULL;
    CloseHandle(Read);

    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok(ExitCode == 0, "type exited with %lu\n", ExitCode);
    CloseHandle(Process.hProcess);
    CloseHandle(Process.hThread);
    return TRUE;
}

static VOID
ExpectType(PCWSTR Path, const VOID *Data, DWORD Size, PCSTR Expected, DWORD ExpectedLength, PCSTR Name)
{
    CHAR Output[TYPE_OUTPUT_SIZE];
    HANDLE File;
    DWORD Written, Length;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls: %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    WriteFile(File, Data, Size, &Written, NULL);
    CloseHandle(File);

    if (!RunType(Path, Output, &Length))
    {
        ok(FALSE, "Cannot run type (%lu)\n", GetLastError());
        return;
    }
    ok(Length == ExpectedLength && !memcmp(Output, Expected, Length), "%s: got %lu bytes %s\n", Name, Length,
       wine_dbgstr_an(Output, Length));
}

START_TEST(type)
{
    static const WCHAR Utf16[] = { 0xfeff, 'o', 'n', 'e', '\r', '\n', 't', 'w', 'o', '\r', '\n' };
    static const CHAR Ansi[] = "one\r\ntwo\r\n";
    WCHAR Path[MAX_PATH];

    GetTempPathW(_countof(Path), Path);
    StringCchCatW(Path, _countof(Path), L"cmd_apitest_type.txt");

    ExpectType(Path, Ansi, sizeof(Ansi) - 1, Ansi, sizeof(Ansi) - 1, "ANSI file");
    ExpectType(Path, Utf16, sizeof(Utf16), Ansi, sizeof(Ansi) - 1, "UTF-16LE file with a BOM");

    DeleteFileW(Path);
}
