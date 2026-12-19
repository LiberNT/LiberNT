/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for a batch file block of many lines
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <strsafe.h>

#define BLOCK_LINES 1000

/* Named from the directory of the child: cmd would expand percent signs of a full path */
#define BLOCK_BATCH L"block.cmd"
#define BLOCK_OUTPUT L"block.txt"

static VOID
WriteText(HANDLE File, PCSTR Text)
{
    DWORD Length = (DWORD)strlen(Text), Written = 0;

    ok(WriteFile(File, Text, Length, &Written, NULL), "WriteFile: %lu\n", GetLastError());
    ok(Written == Length, "%lu of %lu bytes written\n", Written, Length);
}

/* A directory that no other run uses: GetTempFileNameW creates a file of a new name, which makes room for it */
static BOOL
CreateOwnDirectory(PWSTR Directory)
{
    WCHAR Temp[MAX_PATH];
    DWORD Length = GetTempPathW(_countof(Temp), Temp);

    ok(Length != 0 && Length < _countof(Temp), "GetTempPathW: %lu (%lu)\n", Length, GetLastError());
    if (Length == 0 || Length >= _countof(Temp))
        return FALSE;
    if (!GetTempFileNameW(Temp, L"cmd", 0, Directory))
    {
        ok(FALSE, "GetTempFileNameW: %lu\n", GetLastError());
        return FALSE;
    }
    if (!DeleteFileW(Directory) || !CreateDirectoryW(Directory, NULL))
    {
        ok(FALSE, "%ls: %lu\n", Directory, GetLastError());
        return FALSE;
    }
    return TRUE;
}

static DWORD
RunBatch(PCWSTR Directory)
{
    WCHAR System[MAX_PATH], Command[MAX_PATH * 3];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD ExitCode = 0xdeadbeef;

    GetSystemDirectoryW(System, _countof(System));
    StringCchPrintfW(Command, _countof(Command), L"\"%s\\cmd.exe\" /d /c " BLOCK_BATCH, System);
    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, Directory, &Startup, &Process))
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
TestLongBlock(PCWSTR Directory, PCSTR Prefix, PCSTR Name)
{
    WCHAR Batch[MAX_PATH], Output[MAX_PATH];
    CHAR Line[MAX_PATH + 32];
    DWORD Index, ExitCode, Size, Read = 0, Lines = 0;
    PSTR Text;
    HANDLE File;

    if (FAILED(StringCchPrintfW(Batch, _countof(Batch), L"%s\\" BLOCK_BATCH, Directory)) ||
        FAILED(StringCchPrintfW(Output, _countof(Output), L"%s\\" BLOCK_OUTPUT, Directory)))
    {
        ok(FALSE, "%ls is too long\n", Directory);
        return;
    }

    File = CreateFileW(Batch, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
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
    StringCchPrintfA(Line, _countof(Line), ") > %ls\r\nexit /b 7\r\n", BLOCK_OUTPUT);
    WriteText(File, Line);
    CloseHandle(File);

    ExitCode = RunBatch(Directory);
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
    ok(DeleteFileW(Output), "%ls: %lu\n", Output, GetLastError());
    ok(DeleteFileW(Batch), "%ls: %lu\n", Batch, GetLastError());
}

START_TEST(block)
{
    WCHAR Directory[MAX_PATH];

    if (!CreateOwnDirectory(Directory))
        return;
    TestLongBlock(Directory, "", "block");
    TestLongBlock(Directory, "if 1==1 ", "if block");
    ok(RemoveDirectoryW(Directory), "%ls: %lu\n", Directory, GetLastError());
}
