/*
 * PROJECT:     LiberNT powrprof API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Hibernation cannot be turned on or entered on a system that does not offer S4
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <windows.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <powrprof.h>

static const WCHAR PowerKey[] = L"SYSTEM\\CurrentControlSet\\Control\\Power";

static LSTATUS QueryHibernateEnabled(DWORD *Value)
{
    DWORD Size = sizeof(*Value);

    *Value = MAXDWORD;
    return RegGetValueW(HKEY_LOCAL_MACHINE, PowerKey, L"HibernateEnabled", RRF_RT_REG_DWORD, NULL, Value, &Size);
}

static void CheckHibernateEnabled(DWORD Expected)
{
    DWORD Value;

    ok_long(QueryHibernateEnabled(&Value), ERROR_SUCCESS);
    ok_long(Value, Expected);
}

static void CheckNoHibernationFile(PCSTR When)
{
    SYSTEM_POWER_CAPABILITIES Capabilities = {0};
    WCHAR Path[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    ok(GetPwrCapabilities(&Capabilities), "GetPwrCapabilities failed with %lu\n", GetLastError());
    ok(!Capabilities.HiberFilePresent, "A hibernation file is reported %s\n", When);

    ok(GetWindowsDirectoryW(Path, RTL_NUMBER_OF(Path)) > 3, "GetWindowsDirectoryW failed with %lu\n", GetLastError());
    lstrcpyW(Path + 3, L"hiberfil.sys");
    SetLastError(0xdeadbeef);
    Find = FindFirstFileW(Path, &Data);
    ok(Find == INVALID_HANDLE_VALUE, "%ls exists %s\n", Path, When);
    ok_long(GetLastError(), ERROR_FILE_NOT_FOUND);
    if (Find != INVALID_HANDLE_VALUE)
        FindClose(Find);
}

static BOOL EnablePrivilege(PCSTR Name)
{
    TOKEN_PRIVILEGES Privileges = {1};
    BOOL Enabled;
    HANDLE Token;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return FALSE;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    Enabled = LookupPrivilegeValueA(NULL, Name, &Privileges.Privileges[0].Luid) &&
              AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
    CloseHandle(Token);
    return Enabled;
}

/* Windows PE refuses every change of the hibernation file */
static BOOL IsWindowsPE(void)
{
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\MiniNT", 0, KEY_QUERY_VALUE, &Key) !=
        ERROR_SUCCESS)
    {
        return FALSE;
    }
    RegCloseKey(Key);
    return TRUE;
}

START_TEST(HibernateUnsupported)
{
    SYSTEM_POWER_CAPABILITIES Capabilities = {0};
    LSTATUS OriginalStatus;
    BOOLEAN Reserve;
    BOOL Success;
    DWORD Original, Value;

    Success = GetPwrCapabilities(&Capabilities);
    ok(Success, "GetPwrCapabilities failed with %lu\n", GetLastError());
    if (!Success)
        return;
    if (Capabilities.SystemS4)
    {
        skip("The system offers S4\n");
        return;
    }

    CheckNoHibernationFile("after the start of the system");
    ok(!IsPwrHibernateAllowed(), "Hibernation is allowed\n");

    OriginalStatus = QueryHibernateEnabled(&Original);
    ok(OriginalStatus == ERROR_SUCCESS || OriginalStatus == ERROR_FILE_NOT_FOUND,
       "Reading HibernateEnabled failed with %ld\n", OriginalStatus);
    Success = EnablePrivilege(SE_CREATE_PAGEFILE_NAME) && EnablePrivilege(SE_SHUTDOWN_NAME);
    ok(Success, "The privileges could not be enabled: %lu\n", GetLastError());
    if (!Success || (OriginalStatus != ERROR_SUCCESS && OriginalStatus != ERROR_FILE_NOT_FOUND))
        return;

    Reserve = TRUE;
    ok_ntstatus(CallNtPowerInformation(SystemReserveHiberFile, &Reserve, sizeof(Reserve), NULL, 0), STATUS_NOT_SUPPORTED);
    CheckNoHibernationFile("after the refused request");
    CheckHibernateEnabled(1);

    Reserve = FALSE;
    ok_ntstatus(CallNtPowerInformation(SystemReserveHiberFile, &Reserve, sizeof(Reserve), NULL, 0),
                IsWindowsPE() ? STATUS_NOT_SUPPORTED : STATUS_SUCCESS);
    CheckNoHibernationFile("after it was turned off");
    CheckHibernateEnabled(0);

    if (OriginalStatus == ERROR_SUCCESS)
        ok_long(RegSetKeyValueW(HKEY_LOCAL_MACHINE, PowerKey, L"HibernateEnabled", REG_DWORD, &Original, sizeof(Original)),
                ERROR_SUCCESS);
    else
        ok_long(RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, PowerKey, L"HibernateEnabled"), ERROR_SUCCESS);
    ok_long(QueryHibernateEnabled(&Value), OriginalStatus);
    ok_long(Value, Original);

    SetLastError(0xdeadbeef);
    ok(!SetSuspendState(TRUE, FALSE, FALSE), "The system hibernated\n");
    ok_long(GetLastError(), ERROR_NOT_SUPPORTED);
}
