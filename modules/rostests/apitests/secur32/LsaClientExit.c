/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that lsass releases the connection of an LSA client that exits without deregistering
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <apitest.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <ntsecapi.h>
#include <tlhelp32.h>
#include <stdio.h>

#define WARMUP_CLIENTS 3
#define MEASURED_CLIENTS 30
/* Counts are compared only between runs with the same privileges: SYSTEM on Windows 11, the console administrator on LiberNT */
#define HANDLE_TOLERANCE 15

static DWORD FindProcessId(PCWSTR Name)
{
    PROCESSENTRY32W Entry;
    HANDLE Snapshot;
    DWORD ProcessId = 0;

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;
    Entry.dwSize = sizeof(Entry);
    if (Process32FirstW(Snapshot, &Entry))
    {
        do
        {
            if (!_wcsicmp(Entry.szExeFile, Name))
            {
                ProcessId = Entry.th32ProcessID;
                break;
            }
        } while (Process32NextW(Snapshot, &Entry));
    }
    CloseHandle(Snapshot);
    return ProcessId;
}

static BOOL EnableDebugPrivilege(VOID)
{
    TOKEN_PRIVILEGES Privileges;
    HANDLE Token;
    BOOL Enabled;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return FALSE;
    Privileges.PrivilegeCount = 1;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    Enabled = LookupPrivilegeValueW(NULL, L"SeDebugPrivilege", &Privileges.Privileges[0].Luid) &&
              AdjustTokenPrivileges(Token, FALSE, &Privileges, sizeof(Privileges), NULL, NULL) &&
              GetLastError() == ERROR_SUCCESS;
    CloseHandle(Token);
    return Enabled;
}

static BOOL RunClient(VOID)
{
    WCHAR Path[MAX_PATH];
    WCHAR CommandLine[MAX_PATH + 64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD ExitCode = 0;
    DWORD Wait;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    swprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" LsaClientExit client", Path);
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "CreateProcess failed with %lu\n", GetLastError());
        return FALSE;
    }

    Wait = WaitForSingleObject(Process.hProcess, 10000);
    ok(Wait == WAIT_OBJECT_0, "Client wait returned %lu\n", Wait);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok(ExitCode == 0, "Client exited with 0x%lx\n", ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Wait == WAIT_OBJECT_0 && ExitCode == 0;
}

static VOID ClientMain(VOID)
{
    HANDLE LsaHandle = NULL;
    NTSTATUS Status;

    Status = LsaConnectUntrusted(&LsaHandle);
    ExitProcess(Status >= 0 && LsaHandle != NULL ? 0 : (UINT)Status | 1);
}

START_TEST(LsaClientExit)
{
    HANDLE Lsass;
    DWORD ProcessId;
    DWORD Before = 0;
    DWORD After = 0;
    ULONG Index;
    char **Argv;

    if (winetest_get_mainargs(&Argv) >= 3 && !strcmp(Argv[2], "client"))
        ClientMain();

    ProcessId = FindProcessId(L"lsass.exe");
    ok(ProcessId != 0, "lsass.exe not found\n");
    if (!ProcessId)
        return;

    if (!EnableDebugPrivilege())
    {
        skip("The caller cannot enable SeDebugPrivilege to query lsass\n");
        return;
    }
    Lsass = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, ProcessId);
    ok(Lsass != NULL, "OpenProcess(lsass) failed with %lu\n", GetLastError());
    if (!Lsass)
        return;

    for (Index = 0; Index < WARMUP_CLIENTS; Index++)
    {
        if (!RunClient())
            goto Cleanup;
    }

    Sleep(500);
    ok(GetProcessHandleCount(Lsass, &Before), "GetProcessHandleCount failed with %lu\n", GetLastError());
    for (Index = 0; Index < MEASURED_CLIENTS; Index++)
    {
        if (!RunClient())
            goto Cleanup;
    }

    Sleep(1000);
    ok(GetProcessHandleCount(Lsass, &After), "GetProcessHandleCount failed with %lu\n", GetLastError());
    trace("lsass handles before=%lu after=%lu clients=%u\n", Before, After, MEASURED_CLIENTS);
    ok((LONG)(After - Before) < HANDLE_TOLERANCE, "lsass gained %ld handles over %u exited clients\n", (LONG)(After - Before), MEASURED_CLIENTS);

Cleanup:
    CloseHandle(Lsass);
}
