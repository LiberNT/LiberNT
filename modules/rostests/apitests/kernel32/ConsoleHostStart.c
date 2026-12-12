/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that AllocConsole fails when the console host ends before it answers
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <ndk/rtlfuncs.h>

static
DWORD
AllocConsoleOnMissingDesktop(VOID)
{
    RtlInitUnicodeString(&NtCurrentPeb()->ProcessParameters->DesktopInfo, L"WinSta0\\ConsoleHostStartMissing");
    return AllocConsole() ? 1 : 0;
}

START_TEST(ConsoleHostStart)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    DWORD Wait, ExitCode = MAXDWORD;
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) >= 3)
        ExitProcess(AllocConsoleOnMissingDesktop());

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" ConsoleHostStart child", Path);
    if (!CreateProcessW(Path, CommandLine, NULL, NULL, FALSE, DETACHED_PROCESS, NULL, NULL, &Startup, &Info))
    {
        skip("CreateProcessW failed, error %lu\n", GetLastError());
        return;
    }
    Wait = WaitForSingleObject(Info.hProcess, 60000);
    ok(Wait == WAIT_OBJECT_0, "AllocConsole still waits for a console host that ended\n");
    if (Wait != WAIT_OBJECT_0)
    {
        TerminateProcess(Info.hProcess, 0);
        WaitForSingleObject(Info.hProcess, INFINITE);
    }
    else
    {
        GetExitCodeProcess(Info.hProcess, &ExitCode);
        ok(ExitCode == 0, "AllocConsole succeeded without a console host, exit code %lu\n", ExitCode);
    }
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}
