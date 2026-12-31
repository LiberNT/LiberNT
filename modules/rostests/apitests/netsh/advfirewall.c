/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     netsh advfirewall changes and reports the firewall profiles and rules
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <string.h>

DWORD RunNetsh(PCWSTR Arguments, PCSTR Input, PSTR Output, DWORD OutputSize);

#define PUBLIC_KEY L"SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\Parameters\\FirewallPolicy\\PublicProfile"

static DWORD
PublicValue(PCWSTR Name)
{
    DWORD Value = MAXDWORD, Size = sizeof(Value);

    RegGetValueW(HKEY_LOCAL_MACHINE, PUBLIC_KEY, Name, RRF_RT_REG_DWORD, NULL, &Value, &Size);
    return Value;
}

static void
Run(PCWSTR Arguments, PCSTR Expected)
{
    CHAR Output[4096];

    RunNetsh(Arguments, "", Output, sizeof(Output));
    ok(strstr(Output, Expected) != NULL, "netsh %ls printed: %s\n", Arguments, Output);
}

START_TEST(advfirewall)
{
    static const PCWSTR Names[] = { L"EnableFirewall", L"DefaultInboundAction" };
    DWORD Saved[ARRAYSIZE(Names)];
    UINT32 Index;
    HKEY Key;

    for (Index = 0; Index < ARRAYSIZE(Names); Index++)
        Saved[Index] = PublicValue(Names[Index]);

    Run(L"advfirewall set publicprofile state off", "Ok.");
    ok(PublicValue(L"EnableFirewall") == 0, "EnableFirewall is %lu\n", PublicValue(L"EnableFirewall"));
    Run(L"advfirewall show publicprofile", "OFF");
    Run(L"advfirewall set publicprofile state on", "Ok.");
    ok(PublicValue(L"EnableFirewall") == 1, "EnableFirewall is %lu\n", PublicValue(L"EnableFirewall"));
    Run(L"advfirewall set publicprofile firewallpolicy allowinbound,allowoutbound", "Ok.");
    ok(PublicValue(L"DefaultInboundAction") == 0, "DefaultInboundAction is %lu\n", PublicValue(L"DefaultInboundAction"));
    Run(L"advfirewall set publicprofile firewallpolicy blockinbound,allowoutbound", "Ok.");
    Run(L"advfirewall show publicprofile", "BlockInbound,AllowOutbound");

    Run(L"advfirewall firewall add rule name=LiberNT_netsh_test dir=in action=allow protocol=tcp localport=54321 "
        L"profile=private", "Ok.");
    Run(L"advfirewall firewall show rule name=LiberNT_netsh_test", "54321");
    Run(L"advfirewall firewall delete rule name=LiberNT_netsh_test", "Deleted 1 rule(s).");
    Run(L"advfirewall firewall show rule name=LiberNT_netsh_test", "No rules match");

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, PUBLIC_KEY, 0, KEY_SET_VALUE, &Key) == ERROR_SUCCESS)
    {
        for (Index = 0; Index < ARRAYSIZE(Names); Index++)
        {
            if (Saved[Index] == MAXDWORD)
                RegDeleteValueW(Key, Names[Index]);
            else
                RegSetValueExW(Key, Names[Index], 0, REG_DWORD, (const BYTE *)&Saved[Index], sizeof(Saved[Index]));
        }
        RegCloseKey(Key);
    }
}

#define LOGGING_KEY PUBLIC_KEY L"\\Logging"

static void
TestLoggingValue(PCWSTR Name, DWORD Expected)
{
    DWORD Value = MAXDWORD, Size = sizeof(Value);

    RegGetValueW(HKEY_LOCAL_MACHINE, LOGGING_KEY, Name, RRF_RT_REG_DWORD, NULL, &Value, &Size);
    ok(Value == Expected, "%ls is %lu, expected %lu\n", Name, Value, Expected);
}

START_TEST(advfirewall_logging)
{
    static const PCWSTR Numbers[] = { L"LogDroppedPackets", L"LogSuccessfulConnections", L"LogFileSize" };
    DWORD Saved[ARRAYSIZE(Numbers)], PathSize, PathType, Size, i;
    WCHAR Path[MAX_PATH];
    CHAR Output[1024];
    BOOL HadPath;
    HKEY Key;

    for (i = 0; i < ARRAYSIZE(Numbers); i++)
    {
        Size = sizeof(Saved[i]);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, LOGGING_KEY, Numbers[i], RRF_RT_REG_DWORD, NULL, &Saved[i], &Size))
            Saved[i] = MAXDWORD;
    }
    PathSize = sizeof(Path);
    HadPath = RegGetValueW(HKEY_LOCAL_MACHINE, LOGGING_KEY, L"LogFilePath",
                           RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, &PathType, Path,
                           &PathSize) == ERROR_SUCCESS;

    Run(L"advfirewall set publicprofile logging droppedconnections enable", "Ok.");
    TestLoggingValue(L"LogDroppedPackets", 1);
    Run(L"advfirewall set publicprofile logging allowedconnections enable", "Ok.");
    TestLoggingValue(L"LogSuccessfulConnections", 1);
    Run(L"advfirewall set publicprofile logging maxfilesize 8192", "Ok.");
    TestLoggingValue(L"LogFileSize", 8192);
    Run(L"advfirewall set publicprofile logging filename C:\\LiberNT_netsh_test.log", "Ok.");
    Run(L"advfirewall show publicprofile logging", "C:\\LiberNT_netsh_test.log");
    Run(L"advfirewall show publicprofile logging", "LogDroppedConnections                 Enable");
    Run(L"advfirewall show publicprofile logging", "MaxFileSize                           8192");
    Run(L"advfirewall set publicprofile logging droppedconnections disable", "Ok.");
    TestLoggingValue(L"LogDroppedPackets", 0);
    Run(L"advfirewall show publicprofile logging", "LogDroppedConnections                 Disable");
    RunNetsh(L"advfirewall set publicprofile logging maxfilesize 0", "", Output, sizeof(Output));
    TestLoggingValue(L"LogFileSize", 8192);

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, LOGGING_KEY, 0, KEY_SET_VALUE, &Key) != ERROR_SUCCESS)
        return;
    for (i = 0; i < ARRAYSIZE(Numbers); i++)
    {
        if (Saved[i] == MAXDWORD)
            RegDeleteValueW(Key, Numbers[i]);
        else
            RegSetValueExW(Key, Numbers[i], 0, REG_DWORD, (const BYTE *)&Saved[i], sizeof(Saved[i]));
    }
    if (HadPath)
        RegSetValueExW(Key, L"LogFilePath", 0, PathType == REG_SZ ? REG_SZ : REG_EXPAND_SZ, (const BYTE *)Path, PathSize);
    else
        RegDeleteValueW(Key, L"LogFilePath");
    RegCloseKey(Key);
}

/* Removes every rule of the system, so it is meant for a disposable installation */
START_TEST(advfirewall_reset)
{
    Run(L"advfirewall firewall add rule name=LiberNT_netsh_reset dir=in action=allow protocol=tcp localport=54322", "Ok.");
    Run(L"advfirewall set publicprofile state off", "Ok.");
    Run(L"advfirewall reset", "Ok.");
    ok(PublicValue(L"EnableFirewall") != 0, "EnableFirewall is still off\n");
    Run(L"advfirewall firewall show rule name=LiberNT_netsh_reset", "No rules match");
}
