/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test Remote Desktop sign-in to an account without a password
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winreg.h>
#include <lm.h>
#include "rdpclient.h"

#define USER     "rdpblank"
#define LSA_KEY  L"SYSTEM\\CurrentControlSet\\Control\\Lsa"
#define LIMIT    L"LimitBlankPasswordUse"

static BOOL
SetLimit(HKEY Key, DWORD Value)
{
    return RegSetValueExW(Key, LIMIT, 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value)) == ERROR_SUCCESS;
}

static BOOL
BlankPassword(VOID)
{
    USER_INFO_1003 Info;

    Info.usri1003_password = (LPWSTR)L"";
    return NetUserSetInfo(NULL, L"" USER, 1003, (LPBYTE)&Info, NULL) == NERR_Success;
}

START_TEST(BlankPassword)
{
    RDP_TEST_SETUP Setup;
    RDP_CLIENT Client;
    DWORD Original = 1, Size = sizeof(Original), Type;
    BOOL Present;
    HKEY Key;

    if (!RdpTestStart(&Setup))
        return;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, LSA_KEY, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key) != ERROR_SUCCESS)
    {
        skip("Changing %ls needs an administrator\n", LIMIT);
        RdpTestEnd(&Setup);
        return;
    }
    Present = RegQueryValueExW(Key, LIMIT, NULL, &Type, (BYTE *)&Original, &Size) == ERROR_SUCCESS && Type == REG_DWORD;
    if (RdpTestLiberNTServer())
        ok(Present && Original == 0, "the RDP server keeps accounts without a password to the console: %d %lu\n",
           Present, Original);
    if (RdpTestAddUser(L"" USER))
    {
        ok(BlankPassword(), "cannot remove the password of %s\n", USER);

        ok(SetLimit(Key, 1), "cannot limit blank passwords to the console\n");
        RdpClientStartAs(&Client, USER, "");
        ok(!RdpClientWaitConnected(&Client), "an account without a password connected with the limit on\n");
        RdpClientStop(&Client);

        ok(SetLimit(Key, 0), "cannot lift the blank password limit\n");
        RdpClientStartSizedAs(&Client, USER, "", 800, 600);
        ok(RdpClientWaitConnected(&Client), "an account without a password could not connect: 0x%08x\n",
           Client.Error);
        RdpClientAcceptBump(&Client);
        ok(RdpClientCopyFrame(&Client), "an account without a password got no desktop: error info 0x%x\n",
           Client.ErrorInfo);
        RdpClientStop(&Client);
    }
    if (Present)
        SetLimit(Key, Original);
    else
        RegDeleteValueW(Key, LIMIT);
    RegCloseKey(Key);
    NetUserDel(NULL, L"" USER);
    RdpTestEnd(&Setup);
}
