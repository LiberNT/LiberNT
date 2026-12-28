/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that connections to the LSA leave nothing behind in its process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <winternl.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <tlhelp32.h>
#include <stdio.h>

NTSTATUS NTAPI LsaConnectUntrusted(PHANDLE LsaHandle);
NTSTATUS NTAPI LsaDeregisterLogonProcess(HANDLE LsaHandle);

#define CONNECTIONS 500
#define TOLERANCE 100

static DWORD LsaProcessId(void)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    DWORD Id = 0;
    BOOL More;

    for (More = Process32FirstW(Snapshot, &Entry); More && !Id; More = Process32NextW(Snapshot, &Entry))
    {
        if (!_wcsicmp(Entry.szExeFile, L"lsass.exe"))
            Id = Entry.th32ProcessID;
    }
    CloseHandle(Snapshot);
    return Id;
}

/* The LSA has dealt with everything sent before this connection once it is made */
static ULONG LsaHandleCount(void)
{
    static UCHAR Buffer[0x200000];
    PSYSTEM_PROCESS_INFORMATION Process = (PSYSTEM_PROCESS_INFORMATION)Buffer;
    HANDLE Id = ULongToHandle(LsaProcessId());
    HANDLE Lsa;
    NTSTATUS Status;

    Status = LsaConnectUntrusted(&Lsa);
    ok(Status == STATUS_SUCCESS, "LsaConnectUntrusted returned 0x%lx\n", Status);
    if (Status == STATUS_SUCCESS)
        LsaDeregisterLogonProcess(Lsa);

    Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, sizeof(Buffer), NULL);
    ok(Status == STATUS_SUCCESS, "NtQuerySystemInformation returned 0x%lx\n", Status);
    if (Status != STATUS_SUCCESS)
        return 0;
    for (;;)
    {
        if (Process->UniqueProcessId == Id)
            return Process->HandleCount;
        if (!Process->NextEntryOffset)
            return 0;
        Process = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)Process + Process->NextEntryOffset);
    }
}

static ULONG Connect(BOOL Deregister)
{
    ULONG Index, Failed = 0;
    HANDLE Lsa;

    for (Index = 0; Index < CONNECTIONS; Index++)
    {
        if (LsaConnectUntrusted(&Lsa) != STATUS_SUCCESS)
            Failed++;
        else if (Deregister && LsaDeregisterLogonProcess(Lsa) != STATUS_SUCCESS)
            Failed++;
    }
    return Failed;
}

START_TEST(LsaConnection)
{
    PROCESS_INFORMATION Child;
    STARTUPINFOA Startup = { sizeof(Startup) };
    CHAR CommandLine[MAX_PATH + 40];
    ULONG Before, After;
    DWORD ExitCode = ~0u;
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) > 2)
        ExitProcess(Connect(FALSE));

    Before = LsaHandleCount();
    ok(Before != 0, "lsass.exe was not found\n");
    ok(Connect(TRUE) == 0, "some connections failed\n");
    After = LsaHandleCount();
    ok(After < Before + TOLERANCE, "%u connections closed in order took the LSA from %lu to %lu handles\n", CONNECTIONS,
       Before, After);

    Before = LsaHandleCount();
    sprintf(CommandLine, "\"%s\" LsaConnection child", Arguments[0]);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Child))
    {
        ok(FALSE, "CreateProcessA failed: %lu\n", GetLastError());
        return;
    }
    WaitForSingleObject(Child.hProcess, INFINITE);
    GetExitCodeProcess(Child.hProcess, &ExitCode);
    ok(ExitCode == 0, "%lu connections of the child failed\n", ExitCode);
    CloseHandle(Child.hThread);
    CloseHandle(Child.hProcess);
    After = LsaHandleCount();
    ok(After < Before + TOLERANCE, "%u connections left open by a process took the LSA from %lu to %lu handles\n",
       CONNECTIONS, Before, After);
}
