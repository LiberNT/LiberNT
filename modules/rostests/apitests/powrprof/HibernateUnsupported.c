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

static DWORD HibernateEnabled(void)
{
    DWORD Value = 0, Size = sizeof(Value);

    if (RegGetValueW(HKEY_LOCAL_MACHINE, PowerKey, L"HibernateEnabled", RRF_RT_REG_DWORD, NULL, &Value, &Size) !=
        ERROR_SUCCESS)
    {
        return MAXDWORD;
    }
    return Value;
}

static BOOLEAN HiberFilePresent(void)
{
    SYSTEM_POWER_CAPABILITIES Capabilities = {0};

    ok(GetPwrCapabilities(&Capabilities), "GetPwrCapabilities failed with %lu\n", GetLastError());
    return Capabilities.HiberFilePresent;
}

static void EnablePrivilege(PCSTR Name)
{
    TOKEN_PRIVILEGES Privileges = {1};
    HANDLE Token;

    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token), "OpenProcessToken failed with %lu\n",
       GetLastError());
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    ok(LookupPrivilegeValueA(NULL, Name, &Privileges.Privileges[0].Luid), "LookupPrivilegeValueA failed with %lu\n",
       GetLastError());
    ok(AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS,
       "enabling %s failed with %lu\n", Name, GetLastError());
    CloseHandle(Token);
}

START_TEST(HibernateUnsupported)
{
    SYSTEM_POWER_CAPABILITIES Capabilities = {0};
    BOOLEAN Reserve;
    DWORD Original;

    ok(GetPwrCapabilities(&Capabilities), "GetPwrCapabilities failed with %lu\n", GetLastError());
    if (Capabilities.SystemS4)
    {
        skip("The system offers S4\n");
        return;
    }

    EnablePrivilege(SE_CREATE_PAGEFILE_NAME);
    EnablePrivilege(SE_SHUTDOWN_NAME);
    ok(!Capabilities.HiberFilePresent, "A hibernation file is present\n");
    ok(!IsPwrHibernateAllowed(), "Hibernation is allowed\n");

    Original = HibernateEnabled();
    Reserve = TRUE;
    ok_ntstatus(CallNtPowerInformation(SystemReserveHiberFile, &Reserve, sizeof(Reserve), NULL, 0), STATUS_NOT_SUPPORTED);
    ok(!HiberFilePresent(), "The refused request created the hibernation file\n");
    ok_long(HibernateEnabled(), 1);

    Reserve = FALSE;
    ok_ntstatus(CallNtPowerInformation(SystemReserveHiberFile, &Reserve, sizeof(Reserve), NULL, 0), STATUS_NOT_SUPPORTED);
    ok(!HiberFilePresent(), "The hibernation file is present after it was turned off\n");
    ok_long(HibernateEnabled(), 0);
    if (Original == MAXDWORD)
        RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, PowerKey, L"HibernateEnabled");
    else
        RegSetKeyValueW(HKEY_LOCAL_MACHINE, PowerKey, L"HibernateEnabled", REG_DWORD, &Original, sizeof(Original));

    SetLastError(0xdeadbeef);
    ok(!SetSuspendState(TRUE, FALSE, FALSE), "The system hibernated\n");
    ok_long(GetLastError(), ERROR_NOT_SUPPORTED);
}
