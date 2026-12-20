/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Runs a part of a test in a child process that is ended when it hangs
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

static BOOL
RunBoundedChild(PCWSTR Test, PCWSTR Part, DWORD Flags, DWORD Limit, PDWORD ExitCode)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Child;
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 64];
    DWORD Length = GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    BOOL Created, Ended;

    ok(Length && Length < ARRAYSIZE(Path), "The path of the test is not known, error %lu\n", GetLastError());
    if (!Length || Length >= ARRAYSIZE(Path))
        return FALSE;
    wsprintfW(Command, L"\"%s\" %s %s", Path, Test, Part);
    Created = CreateProcessW(Path, Command, NULL, NULL, TRUE, Flags, NULL, NULL, &Startup, &Child);
    ok(Created, "The child process was not created, error %lu\n", GetLastError());
    if (!Created)
        return FALSE;
    Ended = WaitForSingleObject(Child.hProcess, Limit) == WAIT_OBJECT_0;
    if (!Ended)
    {
        TerminateProcess(Child.hProcess, ERROR_TIMEOUT);
        ok(WaitForSingleObject(Child.hProcess, Limit) == WAIT_OBJECT_0, "The child process does not end\n");
    }
    if (!GetExitCodeProcess(Child.hProcess, ExitCode))
        *ExitCode = ERROR_GEN_FAILURE;
    CloseHandle(Child.hThread);
    CloseHandle(Child.hProcess);
    return Ended;
}
