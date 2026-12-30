/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a session keeps its volume across runs only without AUDCLNT_STREAMFLAGS_NOPERSIST
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include "sessionharness.h"

#include <strsafe.h>

static DWORD RunPersistChild(DWORD Flags, UINT Percent)
{
    PROCESS_INFORMATION ProcessInformation;
    STARTUPINFOW StartupInfo;
    WCHAR ChildPath[MAX_PATH], CommandLine[MAX_PATH * 2], *Separator;
    DWORD Length, ExitCode = 0xffffffff;

    Length = GetModuleFileNameW(NULL, ChildPath, ARRAYSIZE(ChildPath));
    if (!Length || Length >= ARRAYSIZE(ChildPath) || !(Separator = wcsrchr(ChildPath, L'\\')) ||
        FAILED(StringCchCopyW(Separator + 1, ARRAYSIZE(ChildPath) - (Separator + 1 - ChildPath), L"mmdevapi_child.exe")))
        return ExitCode;
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" persist %lx %u", ChildPath, Flags, Percent);
    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    if (!CreateProcessW(ChildPath, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInformation))
    {
        ok(0, "CreateProcessW failed: %lu\n", GetLastError());
        return ExitCode;
    }
    CloseHandle(ProcessInformation.hThread);
    ok(WaitForSingleObject(ProcessInformation.hProcess, INFINITE) == WAIT_OBJECT_0, "child did not end\n");
    GetExitCodeProcess(ProcessInformation.hProcess, &ExitCode);
    CloseHandle(ProcessInformation.hProcess);
    return ExitCode;
}

START_TEST(sessionpersist)
{
    DWORD Level;

    Level = RunPersistChild(0, 100);
    if (Level == 1000)
    {
        skip("No render endpoint can play a shared stream\n");
        return;
    }
    ok(Level <= 100, "first run returned %lu\n", Level);

    Level = RunPersistChild(AUDCLNT_STREAMFLAGS_NOPERSIST, 25);
    ok(Level == 100, "a run after a persisted 100%% found %lu%%\n", Level);
    Level = RunPersistChild(0, 40);
    ok(Level == 100, "a run after a NOPERSIST 25%% found %lu%%, expected the last persisted 100%%\n", Level);
    Level = RunPersistChild(AUDCLNT_STREAMFLAGS_NOPERSIST, 101);
    ok(Level == 100, "a NOPERSIST run after a persisted 40%% found %lu%%, expected 100%%\n", Level);
    Level = RunPersistChild(0, 100);
    ok(Level == 40, "a run without changes after a persisted 40%% found %lu%%\n", Level);
    Level = RunPersistChild(0, 101);
    ok(Level == 100, "the restored level is %lu%%\n", Level);
}
