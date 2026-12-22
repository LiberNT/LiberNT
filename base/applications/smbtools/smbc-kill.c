/*
 * PROJECT:     LiberNT SMB tools
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Terminate the SMB client engine (smbc.exe, a SYSTEM service) by image name
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * taskkill on this image cannot end the engine (M1a-2 INFO 16): the engine is a SYSTEM
 * service, and the logon user's OpenProcess(PROCESS_TERMINATE) is denied. ReactOS grants
 * the desired access to a caller whose SeDebugPrivilege is enabled (pssecurity.c:938), so
 * this tool enables every privilege the token holds and lists them, then opens the process
 * with PROCESS_TERMINATE and calls TerminateProcess. It finds the process the way tasklist
 * does, NtQuerySystemInformation(SystemProcessInformation) (tasklist.c:330-397), by the base
 * name, case-insensitively. With --list it only prints every process whose name contains the
 * argument in both views (the system information's ImageName and the toolhelp snapshot's
 * szExeFile). Design: M1a-channel-design.md, section 27.
 */
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#define WIN32_NO_STATUS
#include <windows.h>
#include <tlhelp32.h>
#include <ndk/exfuncs.h>

static LPCWSTR
BaseName(LPCWSTR Path)
{
    LPCWSTR Slash = wcsrchr(Path, L'\\');

    return Slash != NULL ? Slash + 1 : Path;
}

/* the first position of Sub in Text, ignoring case, or NULL (no shlwapi needed) */
static PCWSTR
FindI(PCWSTR Text, PCWSTR Sub)
{
    SIZE_T Length = wcslen(Sub);

    while (*Text != 0)
    {
        if (_wcsnicmp(Text, Sub, Length) == 0)
            return Text;
        Text++;
    }
    return NULL;
}

static VOID
EnableTokenPrivileges(VOID)
{
    HANDLE Token;
    PTOKEN_PRIVILEGES TP;
    DWORD Length = 0, i, NameLength;
    WCHAR Name[128];

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_ADJUST_PRIVILEGES, &Token))
    {
        printf("smbc-kill: OpenProcessToken failed with error %lu\n", GetLastError());
        return;
    }
    GetTokenInformation(Token, TokenPrivileges, NULL, 0, &Length);
    TP = malloc(Length + sizeof(TOKEN_PRIVILEGES));
    if (TP != NULL && GetTokenInformation(Token, TokenPrivileges, TP, Length, &Length))
    {
        for (i = 0; i < TP->PrivilegeCount; i++)
        {
            NameLength = 128;
            Name[0] = 0;
            LookupPrivilegeNameW(NULL, &TP->Privileges[i].Luid, Name, &NameLength);
            printf("smbc-kill: token privilege %S attributes 0x%lX\n", Name, TP->Privileges[i].Attributes);
            TP->Privileges[i].Attributes = SE_PRIVILEGE_ENABLED;
        }
        AdjustTokenPrivileges(Token, FALSE, TP, 0, NULL, NULL);
        printf("smbc-kill: AdjustTokenPrivileges: %lu privilege(s), error %lu\n", TP->PrivilegeCount, GetLastError());
    }
    free(TP);
    CloseHandle(Token);
}

static HANDLE
OpenProcessByName(PCWSTR Match, PDWORD Pid)
{
    ULONG Length = 0;
    PBYTE Buffer;
    PSYSTEM_PROCESS_INFORMATION Spi;
    NTSTATUS Status;
    HANDLE Process = NULL;

    *Pid = 0;
    for (;;)
    {
        Status = NtQuerySystemInformation(SystemProcessInformation, NULL, 0, &Length);
        if (Status != STATUS_INFO_LENGTH_MISMATCH && Status != STATUS_SUCCESS)
            return NULL;
        Buffer = malloc(Length + 4096);
        if (Buffer == NULL)
            return NULL;
        Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Length + 4096, &Length);
        if (Status != STATUS_INFO_LENGTH_MISMATCH)
            break;
        free(Buffer);
    }
    if (Status != STATUS_SUCCESS)
    {
        free(Buffer);
        return NULL;
    }

    Spi = (PSYSTEM_PROCESS_INFORMATION)Buffer;
    for (;;)
    {
        if (Spi->UniqueProcessId != NULL && Spi->ImageName.Buffer != NULL &&
            _wcsicmp(BaseName(Spi->ImageName.Buffer), Match) == 0)
        {
            *Pid = (DWORD)(ULONG_PTR)Spi->UniqueProcessId;
            printf("smbc-kill: %S pid %lu session %lu image '%S'\n", Match, *Pid, Spi->SessionId,
                   Spi->ImageName.Buffer);
            /* SYNCHRONIZE: the wait for the exit is the measurement */
            Process = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_INFORMATION | SYNCHRONIZE, FALSE, *Pid);
            break;
        }
        if (Spi->NextEntryOffset == 0)
            break;
        Spi = (PSYSTEM_PROCESS_INFORMATION)((PBYTE)Spi + Spi->NextEntryOffset);
    }
    free(Buffer);
    return Process;
}

static VOID
ListProcesses(PCWSTR Match)
{
    ULONG Length = 0;
    PBYTE Buffer;
    PSYSTEM_PROCESS_INFORMATION Spi;
    NTSTATUS Status;
    HANDLE Snapshot;
    PROCESSENTRY32W Entry;

    /* the sizing call only fills Length */
    (VOID)NtQuerySystemInformation(SystemProcessInformation, NULL, 0, &Length);
    Buffer = malloc(Length + 4096);
    if (Buffer != NULL)
    {
        Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Length + 4096, &Length);
        if (Status == STATUS_SUCCESS)
        {
            Spi = (PSYSTEM_PROCESS_INFORMATION)Buffer;
            for (;;)
            {
                if (Spi->UniqueProcessId != NULL && Spi->ImageName.Buffer != NULL &&
                    FindI(Spi->ImageName.Buffer, Match) != NULL)
                {
                    printf("smbc-kill: system information: pid %lu session %lu image '%S'\n",
                           (DWORD)(ULONG_PTR)Spi->UniqueProcessId, Spi->SessionId, Spi->ImageName.Buffer);
                }
                if (Spi->NextEntryOffset == 0)
                    break;
                Spi = (PSYSTEM_PROCESS_INFORMATION)((PBYTE)Spi + Spi->NextEntryOffset);
            }
        }
        free(Buffer);
    }

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (Snapshot == INVALID_HANDLE_VALUE)
    {
        printf("smbc-kill: CreateToolhelp32Snapshot failed with error %lu\n", GetLastError());
        return;
    }
    Entry.dwSize = sizeof(Entry);
    if (Process32FirstW(Snapshot, &Entry))
    {
        do
        {
            if (FindI(Entry.szExeFile, Match) != NULL)
                printf("smbc-kill: toolhelp snapshot: pid %lu exe '%S'\n", Entry.th32ProcessID, Entry.szExeFile);
            Entry.dwSize = sizeof(Entry);
        } while (Process32NextW(Snapshot, &Entry));
    }
    CloseHandle(Snapshot);
}

int wmain(int argc, wchar_t **argv)
{
    PCWSTR Match = L"smbc.exe";
    DWORD Pid, ExitCode = (DWORD)-1, Wait, Ticks, Elapsed;
    HANDLE Process;
    int i;

    for (i = 1; i < argc; i++)
    {
        if (wcscmp(argv[i], L"--list") == 0)
        {
            ListProcesses(argc > i + 1 ? argv[i + 1] : Match);
            return 0;
        }
        else if (wcscmp(argv[i], L"-h") == 0 || wcscmp(argv[i], L"--help") == 0)
        {
            /* the kill is always abrupt: TerminateProcess, no stop request to the service */
            printf("usage: smbc-kill [--list [name]] [/f] [name]   (/f: abrupt kill, the default)\n");
            return 0;
        }
        else if (wcscmp(argv[i], L"/f") == 0 || wcscmp(argv[i], L"-f") == 0)
            continue;
        else
            Match = argv[i];
    }

    EnableTokenPrivileges();
    Process = OpenProcessByName(Match, &Pid);
    if (Process == NULL)
    {
        if (Pid != 0)
            printf("smbc-kill: OpenProcess(pid %lu) failed with error %lu\n", Pid, GetLastError());
        else
            printf("smbc-kill: no process named '%S'\n", Match);
        return 1;
    }
    if (!TerminateProcess(Process, 1))
    {
        printf("smbc-kill: TerminateProcess(pid %lu) failed with error %lu\n", Pid, GetLastError());
        CloseHandle(Process);
        return 1;
    }
    Ticks = GetTickCount();
    Wait = WaitForSingleObject(Process, 10000);
    Elapsed = GetTickCount() - Ticks;
    if (Wait != WAIT_OBJECT_0)
        printf("smbc-kill: pid %lu still running after %lu ms (wait %lu)\n", Pid, Elapsed, Wait);
    else if (GetExitCodeProcess(Process, &ExitCode))
        printf("smbc-kill: pid %lu terminated, exit code %lu, %lu ms after TerminateProcess\n", Pid, ExitCode, Elapsed);
    else
        printf("smbc-kill: pid %lu terminated after %lu ms (exit code not read: error %lu)\n", Pid, Elapsed, GetLastError());
    CloseHandle(Process);
    return 0;
}
