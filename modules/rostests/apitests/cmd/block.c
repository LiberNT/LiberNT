/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for a batch file block of many lines
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <strsafe.h>

#define BLOCK_LINES 1000

static VOID
WriteText(HANDLE File, PCSTR Text)
{
    DWORD Written;

    ok(WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL), "WriteFile: %lu\n", GetLastError());
}

static DWORD
RunBatch(PCWSTR Batch)
{
    WCHAR System[MAX_PATH], Command[MAX_PATH * 3];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD ExitCode = 0xdeadbeef;

    GetSystemDirectoryW(System, _countof(System));
    StringCchPrintfW(Command, _countof(Command), L"\"%s\\cmd.exe\" /d /c \"%s\"", System, Batch);
    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "CreateProcessW: %lu\n", GetLastError());
        return ExitCode;
    }
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return ExitCode;
}

static VOID
TestLongBlock(PCSTR Prefix, PCSTR Name)
{
    WCHAR Batch[MAX_PATH], Output[MAX_PATH];
    CHAR Line[MAX_PATH + 32];
    DWORD Index, ExitCode, Size, Read = 0, Lines = 0;
    PSTR Text;
    HANDLE File;

    GetTempPathW(_countof(Batch), Batch);
    GetTempPathW(_countof(Output), Output);
    StringCchCatW(Batch, _countof(Batch), L"cmd_apitest_block.cmd");
    StringCchCatW(Output, _countof(Output), L"cmd_apitest_block.txt");
    DeleteFileW(Output);

    File = CreateFileW(Batch, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls: %lu\n", Batch, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    WriteText(File, "@echo off\r\n");
    WriteText(File, Prefix);
    WriteText(File, "(\r\n");
    for (Index = 0; Index < BLOCK_LINES; Index++)
    {
        StringCchPrintfA(Line, _countof(Line), "echo line %lu\r\n", Index);
        WriteText(File, Line);
    }
    StringCchPrintfA(Line, _countof(Line), ") > \"%ls\"\r\nexit /b 7\r\n", Output);
    WriteText(File, Line);
    CloseHandle(File);

    ExitCode = RunBatch(Batch);
    ok(ExitCode == 7, "%s: cmd exited with 0x%lx\n", Name, ExitCode);

    File = CreateFileW(Output, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%s: no output (%lu)\n", Name, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        Size = GetFileSize(File, NULL);
        Text = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size + 1);
        if (Text && ReadFile(File, Text, Size, &Read, NULL))
        {
            for (Index = 0; Index < Read; Index++)
                Lines += Text[Index] == '\n';
        }
        HeapFree(GetProcessHeap(), 0, Text);
        CloseHandle(File);
    }
    ok(Lines == BLOCK_LINES, "%s: %lu of %u lines ran\n", Name, Lines, BLOCK_LINES);
    DeleteFileW(Output);
    DeleteFileW(Batch);
}

START_TEST(block)
{
    TestLongBlock("", "block");
    TestLongBlock("if 1==1 ", "if block");
}
