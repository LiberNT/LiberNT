/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the console title cmd.exe keeps around commands
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <strsafe.h>

static WCHAR OutputFile[MAX_PATH];

static VOID
RunInNewConsole(PCWSTR Commands, BOOL Interactive, PSTR Output, DWORD cbOutput)
{
    WCHAR System[MAX_PATH], CommandLine[MAX_PATH * 4];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE File;
    DWORD Read = 0;

    Output[0] = ANSI_NULL;
    DeleteFileW(OutputFile);
    GetSystemDirectoryW(System, _countof(System));
    Startup.dwFlags = STARTF_USESHOWWINDOW;
    Startup.wShowWindow = SW_SHOWMINNOACTIVE;
    if (Interactive)
    {
        WCHAR Script[MAX_PATH];
        HANDLE ScriptFile;
        CHAR Text[MAX_PATH * 4];
        DWORD Written;
        SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };

        StringCchCopyW(Script, _countof(Script), OutputFile);
        StringCchCatW(Script, _countof(Script), L".in");
        ScriptFile = CreateFileW(Script, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        WideCharToMultiByte(CP_ACP, 0, Commands, -1, Text, sizeof(Text), NULL, NULL);
        StringCchCatA(Text, _countof(Text), "\r\nexit\r\n");
        WriteFile(ScriptFile, Text, (DWORD)strlen(Text), &Written, NULL);
        CloseHandle(ScriptFile);
        Startup.hStdInput = CreateFileW(Script, GENERIC_READ, FILE_SHARE_READ, &Attributes, OPEN_EXISTING, 0, NULL);
        Startup.dwFlags |= STARTF_USESTDHANDLES;
        StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\\cmd.exe\" /q /k", System);
    }
    else
    {
        StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\\cmd.exe\" /c \"%s\"", System, Commands);
    }
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, Interactive, CREATE_NEW_CONSOLE, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "CreateProcessW failed with %lu\n", GetLastError());
        return;
    }
    ok(WaitForSingleObject(Process.hProcess, 30000) == WAIT_OBJECT_0, "cmd.exe did not exit\n");
    CloseHandle(Process.hProcess);
    CloseHandle(Process.hThread);
    if (Interactive)
        CloseHandle(Startup.hStdInput);

    File = CreateFileW(OutputFile, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls: %lu\n", OutputFile, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ReadFile(File, Output, cbOutput - 1, &Read, NULL);
    Output[Read] = ANSI_NULL;
    CloseHandle(File);
    DeleteFileW(OutputFile);
}

START_TEST(title)
{
    char **argv;
    int argc = winetest_get_mainargs(&argv);
    WCHAR Self[MAX_PATH], Commands[MAX_PATH * 3];
    CHAR Output[1024], Expected[1024];

    if (argc >= 4 && !strcmp(argv[2], "set"))
    {
        SetConsoleTitleA(argv[3]);
        return;
    }
    if (argc >= 3 && !strcmp(argv[2], "get"))
    {
        CHAR Title[512];
        DWORD Written;
        HANDLE File;

        Title[0] = ANSI_NULL;
        GetConsoleTitleA(Title, _countof(Title));
        File = CreateFileA(argv[3], GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (File != INVALID_HANDLE_VALUE)
        {
            WriteFile(File, Title, (DWORD)strlen(Title), &Written, NULL);
            CloseHandle(File);
        }
        return;
    }

    GetModuleFileNameW(NULL, Self, _countof(Self));
    GetTempPathW(_countof(OutputFile), OutputFile);
    StringCchCatW(OutputFile, _countof(OutputFile), L"cmd_apitest_title.txt");

    StringCchPrintfW(Commands, _countof(Commands), L"title Base& \"%s\" title set Child& \"%s\" title get \"%s\"",
                     Self, Self, OutputFile);
    RunInNewConsole(Commands, FALSE, Output, sizeof(Output));
    ok(!strcmp(Output, "Child"), "cmd /c after a title change: '%s'\n", Output);

    StringCchPrintfW(Commands, _countof(Commands), L"title Base& \"%s\" title get \"%s\"", Self, OutputFile);
    RunInNewConsole(Commands, FALSE, Output, sizeof(Output));
    ok(!strcmp(Output, "Base"), "cmd /c: '%s'\n", Output);

    StringCchPrintfA(Expected, _countof(Expected), "Base - \"%S\"  title get \"%S\"", Self, OutputFile);

    StringCchPrintfW(Commands, _countof(Commands), L"title Base& \"%s\" title get \"%s\"", Self, OutputFile);
    RunInNewConsole(Commands, TRUE, Output, sizeof(Output));
    ok(!strcmp(Output, Expected), "prompt: '%s'\n", Output);

    StringCchPrintfW(Commands, _countof(Commands), L"title Base& \"%s\" title set Child& \"%s\" title get \"%s\"",
                     Self, Self, OutputFile);
    RunInNewConsole(Commands, TRUE, Output, sizeof(Output));
    ok(!strcmp(Output, Expected), "prompt after a title change on the same line: '%s'\n", Output);

    StringCchPrintfW(Commands, _countof(Commands), L"title Base\r\n\"%s\" title set Child\r\n\"%s\" title get \"%s\"",
                     Self, Self, OutputFile);
    RunInNewConsole(Commands, TRUE, Output, sizeof(Output));
    ok(!strcmp(Output, Expected), "prompt after a title change on the previous line: '%s'\n", Output);
}
