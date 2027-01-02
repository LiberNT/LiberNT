/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the code page of the redirected output of cmd.exe
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <strsafe.h>

#define OUTPUT_SIZE 8192

/* type reads a UTF-16 file in blocks of this many characters after the byte order mark */
#define TYPE_BLOCK 4096

static void
ExpectOutput(PCWSTR Arguments, UINT CodePage, PCSTR Expected)
{
    WCHAR System[MAX_PATH], Command[MAX_PATH * 3];
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Read, Write;
    CHAR Output[OUTPUT_SIZE];
    DWORD Length = 0, Chunk, ExitCode = 0xdeadbeef;
    BOOL Created;

    ok(SetConsoleOutputCP(CodePage), "SetConsoleOutputCP(%u) failed: %lu\n", CodePage, GetLastError());
    GetSystemDirectoryW(System, _countof(System));
    StringCchPrintfW(Command, _countof(Command), L"\"%s\\cmd.exe\" /d /c %s", System, Arguments);
    if (!CreatePipe(&Read, &Write, &Attributes, 0))
    {
        ok(FALSE, "CreatePipe failed: %lu\n", GetLastError());
        return;
    }
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);

    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = Write;
    Startup.hStdError = Write;
    Created = CreateProcessW(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process);
    CloseHandle(Write);
    ok(Created, "CreateProcessW failed: %lu\n", GetLastError());
    if (!Created)
    {
        CloseHandle(Read);
        return;
    }

    while (Length < OUTPUT_SIZE - 1 && ReadFile(Read, Output + Length, OUTPUT_SIZE - 1 - Length, &Chunk, NULL) && Chunk)
        Length += Chunk;
    Output[Length] = ANSI_NULL;
    CloseHandle(Read);

    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok(ExitCode == 0, "cmd exited with %lu\n", ExitCode);
    CloseHandle(Process.hProcess);
    CloseHandle(Process.hThread);

    ok(!strcmp(Output, Expected), "code page %u, %ls: got %lu bytes, ending %s\n", CodePage, Arguments, Length,
       wine_dbgstr_a(Output + (Length > 16 ? Length - 16 : 0)));
}

START_TEST(codepage)
{
    static const WCHAR Text[] = { 0xfeff, 0x00e9, 0x0416, 0x65e5, '\r', '\n' };
    static const CHAR Utf8[] = "\xc3\xa9\xd0\x96\xe6\x97\xa5\r\n";
    WCHAR Path[MAX_PATH], Arguments[MAX_PATH + 16];
    UINT Old = GetConsoleOutputCP();
    HANDLE File;
    DWORD Written;

    if (!Old)
    {
        skip("No console\n");
        return;
    }

    ExpectOutput(L"echo \x00e9\x0416\x65e5", 65001, Utf8);
    ExpectOutput(L"echo \x0416", 1251, "\xc6\r\n");
    ExpectOutput(L"echo \x00e9", 437, "\x82\r\n");

    GetTempPathW(_countof(Path), Path);
    StringCchCatW(Path, _countof(Path), L"cmd_apitest_codepage.txt");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        WriteFile(File, Text, sizeof(Text), &Written, NULL);
        CloseHandle(File);
        StringCchPrintfW(Arguments, _countof(Arguments), L"type \"%s\"", Path);
        ExpectOutput(Arguments, 65001, Utf8);
    }

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        WCHAR Long[TYPE_BLOCK + 2];
        CHAR Expected[TYPE_BLOCK + 4];
        ULONG i;

        /* The two halves of the last character fall into two blocks */
        Long[0] = 0xfeff;
        for (i = 1; i < TYPE_BLOCK; i++)
            Long[i] = 'a';
        Long[TYPE_BLOCK] = 0xd83d;
        Long[TYPE_BLOCK + 1] = 0xde00;
        memset(Expected, 'a', TYPE_BLOCK - 1);
        strcpy(Expected + TYPE_BLOCK - 1, "\xf0\x9f\x98\x80");
        WriteFile(File, Long, sizeof(Long), &Written, NULL);
        CloseHandle(File);
        ExpectOutput(Arguments, 65001, Expected);
        DeleteFileW(Path);
    }

    SetConsoleOutputCP(Old);
}
