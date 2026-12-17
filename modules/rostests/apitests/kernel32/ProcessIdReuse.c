/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the identifier of a deleted process is not handed out again at once
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static DWORD RunAndDeleteChild(VOID)
{
    WCHAR CommandLine[MAX_PATH + 32];
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    UINT Length;
    DWORD ProcessId;

    Length = GetSystemDirectoryW(CommandLine, MAX_PATH);
    ok(Length != 0 && Length < MAX_PATH, "GetSystemDirectoryW returned %u\n", Length);
    if (Length == 0 || Length >= MAX_PATH)
        return 0;
    wcscat(CommandLine, L"\\cmd.exe /c exit 0");

    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        ok(0, "CreateProcessW failed %lu\n", GetLastError());
        return 0;
    }
    ok(WaitForSingleObject(ProcessInfo.hProcess, INFINITE) == WAIT_OBJECT_0, "wait failed %lu\n", GetLastError());
    ProcessId = ProcessInfo.dwProcessId;
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
    return ProcessId;
}

START_TEST(ProcessIdReuse)
{
    DWORD ProcessIds[4];
    ULONG i, j;

    for (i = 0; i < RTL_NUMBER_OF(ProcessIds); i++)
        ProcessIds[i] = RunAndDeleteChild();

    for (i = 0; i < RTL_NUMBER_OF(ProcessIds); i++)
    {
        ok(ProcessIds[i] != 0, "child %lu was not created\n", i);
        for (j = 0; j < i; j++)
            ok(ProcessIds[i] != ProcessIds[j], "child %lu reused identifier %lu of child %lu\n", i, ProcessIds[i], j);
    }
}
