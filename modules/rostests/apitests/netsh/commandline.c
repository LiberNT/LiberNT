/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     netsh reports a command it does not know when run from the command line
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <stdio.h>
#include <string.h>

static DWORD RunNetsh(PCWSTR Arguments, PCSTR Input, PSTR Output, DWORD OutputSize)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR CommandLine[MAX_PATH + 64], System[MAX_PATH];
    HANDLE InputRead = NULL, InputWrite = NULL, OutputRead = NULL, OutputWrite = NULL;
    DWORD InputLength = strlen(Input), Length, Available, ExitCode = MAXDWORD;

    Output[0] = 0;
    if (!CreatePipe(&InputRead, &InputWrite, &Security, 0) ||
        !CreatePipe(&OutputRead, &OutputWrite, &Security, OutputSize))
        goto Cleanup;
    if (!SetHandleInformation(InputWrite, HANDLE_FLAG_INHERIT, 0) ||
        !SetHandleInformation(OutputRead, HANDLE_FLAG_INHERIT, 0))
        goto Cleanup;
    if (InputLength && (!WriteFile(InputWrite, Input, InputLength, &Length, NULL) || Length != InputLength))
        goto Cleanup;
    CloseHandle(InputWrite);
    InputWrite = NULL;

    GetSystemDirectoryW(System, ARRAYSIZE(System));
    _snwprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\\netsh.exe\" %ls", System, Arguments);
    CommandLine[ARRAYSIZE(CommandLine) - 1] = 0;
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = InputRead;
    Startup.hStdOutput = Startup.hStdError = OutputWrite;
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
        goto Cleanup;
    CloseHandle(OutputWrite);
    OutputWrite = NULL;

    if (WaitForSingleObject(Process.hProcess, 5000) == WAIT_OBJECT_0)
    {
        GetExitCodeProcess(Process.hProcess, &ExitCode);
        if (PeekNamedPipe(OutputRead, NULL, 0, NULL, &Available, NULL) && Available &&
            ReadFile(OutputRead, Output, min(Available, OutputSize - 1), &Length, NULL))
            Output[Length] = 0;
    }
    else
    {
        TerminateProcess(Process.hProcess, 255);
        WaitForSingleObject(Process.hProcess, 5000);
    }
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);

Cleanup:
    if (InputRead)
        CloseHandle(InputRead);
    if (InputWrite)
        CloseHandle(InputWrite);
    if (OutputRead)
        CloseHandle(OutputRead);
    if (OutputWrite)
        CloseHandle(OutputWrite);
    return ExitCode;
}

START_TEST(commandline)
{
    CHAR Output[4096];
    DWORD ExitCode;

    ExitCode = RunNetsh(L"", "", Output, sizeof(Output));
    ok(ExitCode == 0, "Empty redirected input returned %lu.\n", ExitCode);
    ok(!strcmp(Output, "netsh>"), "Empty redirected input printed \"%s\".\n", Output);

    ExitCode = RunNetsh(L"-c interface", "", Output, sizeof(Output));
    ok(ExitCode == 0, "Empty redirected input in the interface context returned %lu.\n", ExitCode);
    ok(!strcmp(Output, "netsh interface>"), "Interface context printed \"%s\".\n", Output);

    ExitCode = RunNetsh(L"", "\r\n \t\r\n", Output, sizeof(Output));
    ok(ExitCode == 0, "Blank redirected input returned %lu.\n", ExitCode);
    ok(!strcmp(Output, "netsh>netsh>netsh>"), "Blank redirected input printed \"%s\".\n", Output);

    ExitCode = RunNetsh(L"", "exit", Output, sizeof(Output));
    ok(ExitCode == 0, "Unterminated exit command returned %lu.\n", ExitCode);
    ok(!strncmp(Output, "netsh>", 6) && !strstr(Output + 6, "netsh>"),
       "Unterminated exit command printed \"%s\".\n", Output);

    if (PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_ENGLISH)
    {
        skip("The message check needs an English user interface\n");
        return;
    }

    ExitCode = RunNetsh(L"", "lntnosuchcommand", Output, sizeof(Output));
    ok(ExitCode == 1, "Unterminated unknown command returned %lu.\n", ExitCode);
    ok(strstr(Output, "The following command was not found: lntnosuchcommand.") &&
       (!strncmp(Output, "netsh>", 6) && strstr(Output + 6, "netsh>")), "Unterminated unknown command printed \"%s\".\n", Output);

    ExitCode = RunNetsh(L"", "lntnosuchcommand\r\n\r\nexit\r\n", Output, sizeof(Output));
    ok(ExitCode == 1, "Successful exit after an unknown command returned %lu.\n", ExitCode);
    ok(strstr(Output, "The following command was not found: lntnosuchcommand.") && strstr(Output, "netsh>netsh>"),
       "Unknown command followed by blank input and exit printed \"%s\".\n", Output);

    ExitCode = RunNetsh(L"lntnosuchcommand", "", Output, sizeof(Output));
    ok(ExitCode == 1, "exit code %lu\n", ExitCode);
    ok(strstr(Output, "The following command was not found: lntnosuchcommand.") != NULL, "output \"%s\"\n", Output);

    ExitCode = RunNetsh(L"interface lntnosuchcommand", "", Output, sizeof(Output));
    ok(ExitCode == 1, "exit code %lu\n", ExitCode);
    ok(strstr(Output, "The following command was not found: interface lntnosuchcommand.") != NULL, "output \"%s\"\n",
       Output);
}
