/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Run commands and search paths longer than a path can be
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static DWORD Run(PCWSTR Command)
{
    static WCHAR CommandLine[8000];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD ExitCode = 0xdeadbeef;

    swprintf(CommandLine, _countof(CommandLine), L"cmd /d /c %ls", Command);
    ok(CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process),
       "CreateProcessW failed with %lu\n", GetLastError());
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return ExitCode;
}

START_TEST(longcommand)
{
    static const UINT Lengths[] = { 100, 259, 260, 261, 300, 1000, 4000 };
    static WCHAR Command[8000], Path[8000], Saved[8000];
    DWORD ExitCode, Length;
    UINT Index;

    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    GetEnvironmentVariableW(L"PATH", Saved, _countof(Saved));
    for (Index = 0; Index < _countof(Lengths); Index++)
    {
        for (Length = 0; Length < Lengths[Index]; Length++)
            Command[Length] = 'a';
        Command[Length] = 0;
        ExitCode = Run(Command);
        ok(ExitCode < 0xC0000000, "Command of %u characters: exit code 0x%lx\n", Lengths[Index], ExitCode);
        trace("Command of %u characters: exit code %lu\n", Lengths[Index], ExitCode);
        memmove(Command + 1, Command, (Length + 1) * sizeof(WCHAR));
        Command[0] = Command[Length + 1] = '"';
        Command[Length + 2] = 0;
        ExitCode = Run(Command);
        ok(ExitCode < 0xC0000000, "Quoted command of %u characters: exit code 0x%lx\n", Lengths[Index], ExitCode);

        for (Length = 0; Length < Lengths[Index]; Length++)
            Path[Length] = 'p';
        swprintf(Path + Length, _countof(Path) - Length, L";%ls", Saved);
        SetEnvironmentVariableW(L"PATH", Path);
        ExitCode = Run(L"whoami.exe");
        ok(ExitCode == 0, "Path element of %u characters: exit code 0x%lx\n", Lengths[Index], ExitCode);
        SetEnvironmentVariableW(L"PATH", Saved);
    }
}
