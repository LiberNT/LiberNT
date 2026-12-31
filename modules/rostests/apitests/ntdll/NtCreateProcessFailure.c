/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test a fork that fails after the new process has its address space
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static
HANDLE
RunToExit(VOID)
{
    WCHAR Command[] = L"cmd.exe /c exit 0";
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;

    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "CreateProcessW failed: %lu\n", GetLastError());
        return NULL;
    }
    ok(WaitForSingleObject(Process.hProcess, INFINITE) == WAIT_OBJECT_0, "wait failed\n");
    CloseHandle(Process.hThread);
    return Process.hProcess;
}

START_TEST(NtCreateProcessFailure)
{
    HANDLE Exited, Child, Again;
    NTSTATUS Status;
    ULONG i;

    Exited = RunToExit();
    if (!Exited)
        return;

    for (i = 0; i < 8; i++)
    {
        Child = NULL;
        Status = NtCreateProcessEx(&Child, PROCESS_ALL_ACCESS, NULL, Exited, 0, NULL, NULL, NULL, FALSE);
        ok_ntstatus(Status, STATUS_PROCESS_IS_TERMINATING);
        if (NT_SUCCESS(Status))
        {
            NtTerminateProcess(Child, STATUS_SUCCESS);
            NtClose(Child);
        }
    }

    /* Every process created now walks the list the failed ones were in */
    Again = RunToExit();
    if (Again)
        CloseHandle(Again);
    CloseHandle(Exited);
}
