/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that secur32 loads next to application DLLs named like libraries Windows does not ship
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <stdio.h>

#define CHILD_EXIT_CODE 0x5ec32

static const PCWSTR AppDllNames[] =
{
    L"mbedtls.dll",
};

static BOOL
CopyDecoy(PCWSTR Directory, PCWSTR Name, PCWSTR Source)
{
    WCHAR Path[MAX_PATH];

    _snwprintf(Path, ARRAYSIZE(Path), L"%s\\%s", Directory, Name);
    Path[ARRAYSIZE(Path) - 1] = UNICODE_NULL;
    return CopyFileW(Source, Path, FALSE);
}

static void
RemoveTestDirectory(PCWSTR Directory, PCWSTR ChildPath)
{
    WCHAR Path[MAX_PATH];
    ULONG i;

    DeleteFileW(ChildPath);
    for (i = 0; i < ARRAYSIZE(AppDllNames); i++)
    {
        _snwprintf(Path, ARRAYSIZE(Path), L"%s\\%s", Directory, AppDllNames[i]);
        Path[ARRAYSIZE(Path) - 1] = UNICODE_NULL;
        DeleteFileW(Path);
    }
    RemoveDirectoryW(Directory);
}

START_TEST(AppDllNames)
{
    WCHAR Directory[MAX_PATH], ChildPath[MAX_PATH], SelfPath[MAX_PATH], DecoySource[MAX_PATH], CommandLine[MAX_PATH * 2];
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    DWORD ExitCode = 0;
    char **Argv;
    ULONG i;
    int Argc;

    Argc = winetest_get_mainargs(&Argv);
    if (Argc >= 3 && !strcmp(Argv[2], "child"))
        ExitProcess(CHILD_EXIT_CODE);

    ok(GetModuleFileNameW(NULL, SelfPath, ARRAYSIZE(SelfPath)) != 0, "GetModuleFileNameW failed, error %lu\n", GetLastError());
    ok(GetSystemDirectoryW(DecoySource, ARRAYSIZE(DecoySource) - 16) != 0, "GetSystemDirectoryW failed, error %lu\n", GetLastError());
    wcscat(DecoySource, L"\\version.dll");

    ok(GetTempPathW(ARRAYSIZE(Directory) - 40, Directory) != 0, "GetTempPathW failed, error %lu\n", GetLastError());
    _snwprintf(Directory + wcslen(Directory), 40, L"secur32appdll%08lx", GetCurrentProcessId());
    if (!CreateDirectoryW(Directory, NULL))
    {
        ok(0, "CreateDirectoryW failed, error %lu\n", GetLastError());
        return;
    }

    _snwprintf(ChildPath, ARRAYSIZE(ChildPath), L"%s\\child.exe", Directory);
    ChildPath[ARRAYSIZE(ChildPath) - 1] = UNICODE_NULL;
    ok(CopyFileW(SelfPath, ChildPath, FALSE), "CopyFileW of the test failed, error %lu\n", GetLastError());
    for (i = 0; i < ARRAYSIZE(AppDllNames); i++)
    {
        ok(CopyDecoy(Directory, AppDllNames[i], DecoySource), "CopyFileW of %ls failed, error %lu\n", AppDllNames[i], GetLastError());
    }

    _snwprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" AppDllNames child", ChildPath);
    CommandLine[ARRAYSIZE(CommandLine) - 1] = UNICODE_NULL;
    if (!CreateProcessW(ChildPath, CommandLine, NULL, NULL, FALSE, 0, NULL, Directory, &StartupInfo, &ProcessInfo))
    {
        ok(0, "CreateProcessW failed, error %lu\n", GetLastError());
        RemoveTestDirectory(Directory, ChildPath);
        return;
    }

    ok(WaitForSingleObject(ProcessInfo.hProcess, INFINITE) == WAIT_OBJECT_0, "WaitForSingleObject failed, error %lu\n", GetLastError());
    ok(GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode), "GetExitCodeProcess failed, error %lu\n", GetLastError());
    ok(ExitCode == CHILD_EXIT_CODE, "a process with application DLLs named like LiberNT libraries did not start: exit code 0x%lx\n", ExitCode);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);

    RemoveTestDirectory(Directory, ChildPath);
}
