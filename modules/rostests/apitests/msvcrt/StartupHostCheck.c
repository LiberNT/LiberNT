/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the module the CRT startup host check reads
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#define __libernt_host_check HostCheckUnderTest
#include "hostcheck.c"

static
const BYTE *
RealNtdllBase(void)
{
    MEMORY_BASIC_INFORMATION Info;

    if (!VirtualQuery((PVOID)NtQueryInformationProcess, &Info, sizeof(Info)))
        return NULL;
    return Info.AllocationBase;
}

START_TEST(StartupHostCheck)
{
    char **argv;
    int argc = winetest_get_mainargs(&argv);
    const BYTE *Ntdll = RealNtdllBase();
    WCHAR Self[MAX_PATH], Dir[MAX_PATH], Copy[MAX_PATH + 16], CommandLine[MAX_PATH + 48];
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo = { 0 };

    ok(Ntdll != NULL, "VirtualQuery failed: %lu\n", GetLastError());
    ok(HostCheckNtdllBase() == Ntdll, "Host check reads %p, ntdll is at %p\n", HostCheckNtdllBase(), Ntdll);
    if (argc >= 3 && !strcmp(argv[2], "child"))
        return;

    ok(GetModuleFileNameW(NULL, Self, ARRAYSIZE(Self)) != 0, "GetModuleFileNameW failed: %lu\n", GetLastError());
    ok(GetTempPathW(ARRAYSIZE(Dir), Dir) != 0, "GetTempPathW failed: %lu\n", GetLastError());
    wcscat(Dir, L"hostcheck_apitest");
    CreateDirectoryW(Dir, NULL);
    wcscpy(Copy, Dir);
    wcscat(Copy, L"\\ntdll.dll");
    ok(CopyFileW(Self, Copy, FALSE), "CopyFileW failed: %lu\n", GetLastError());
    wcscpy(CommandLine, L"\"");
    wcscat(CommandLine, Copy);
    wcscat(CommandLine, L"\" StartupHostCheck child");
    ok(CreateProcessW(Copy, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo),
       "CreateProcessW failed: %lu\n", GetLastError());
    if (ProcessInfo.hProcess)
    {
        winetest_wait_child_process(ProcessInfo.hProcess);
        CloseHandle(ProcessInfo.hProcess);
        CloseHandle(ProcessInfo.hThread);
    }
    DeleteFileW(Copy);
    RemoveDirectoryW(Dir);
}
