/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that creating local accounts leaves no handles open in lsass
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <tlhelp32.h>
#include <lmcons.h>
#include <lmaccess.h>
#include <lmapibuf.h>
#include <lmerr.h>

#define WARMUP_ACCOUNTS 5
#define MEASURED_ACCOUNTS 40
/* Counts are compared only between runs with the same privileges: SYSTEM on Windows 11, the console administrator on LiberNT */
#define HANDLE_TOLERANCE 20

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

static BOOL AddAndDeleteAccount(ULONG Index)
{
    WCHAR Name[32];
    WCHAR Password[] = L"Lnt-Sam-7391!x";
    USER_INFO_1 Info;
    NET_API_STATUS Status;
    DWORD ParmErr = 0;

    swprintf(Name, ARRAYSIZE(Name), L"lntsamh%lu", Index);
    ZeroMemory(&Info, sizeof(Info));
    Info.usri1_name = Name;
    Info.usri1_password = Password;
    Info.usri1_priv = USER_PRIV_USER;
    Info.usri1_flags = UF_SCRIPT | UF_ACCOUNTDISABLE;

    Status = NetUserAdd(NULL, 1, (LPBYTE)&Info, &ParmErr);
    ok(Status == NERR_Success, "NetUserAdd(%ls) returned %lu, parm %lu\n", Name, Status, ParmErr);
    if (Status != NERR_Success)
        return FALSE;

    Status = NetUserDel(NULL, Name);
    ok(Status == NERR_Success, "NetUserDel(%ls) returned %lu\n", Name, Status);
    return Status == NERR_Success;
}

START_TEST(NetUserAddHandles)
{
    HANDLE Lsass;
    DWORD ProcessId;
    DWORD Before = 0;
    DWORD After = 0;
    ULONG Index;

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

    for (Index = 0; Index < WARMUP_ACCOUNTS; Index++)
    {
        if (!AddAndDeleteAccount(Index))
            goto Cleanup;
    }

    Sleep(500);
    ok(GetProcessHandleCount(Lsass, &Before), "GetProcessHandleCount failed with %lu\n", GetLastError());
    for (Index = WARMUP_ACCOUNTS; Index < WARMUP_ACCOUNTS + MEASURED_ACCOUNTS; Index++)
    {
        if (!AddAndDeleteAccount(Index))
            goto Cleanup;
    }

    Sleep(500);
    ok(GetProcessHandleCount(Lsass, &After), "GetProcessHandleCount failed with %lu\n", GetLastError());
    trace("lsass handles before=%lu after=%lu accounts=%u\n", Before, After, MEASURED_ACCOUNTS);
    ok((LONG)(After - Before) < HANDLE_TOLERANCE, "lsass gained %ld handles over %u account creations\n", (LONG)(After - Before), MEASURED_ACCOUNTS);

Cleanup:
    CloseHandle(Lsass);
}
