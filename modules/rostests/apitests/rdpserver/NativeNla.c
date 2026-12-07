/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test a Remote Desktop client whose CredSSP uses the system's Negotiate package
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <lm.h>
#include "rdpclient.h"

#define USER "rdpsspi"

START_TEST(NativeNla)
{
    RDP_TEST_SETUP Setup;
    RDP_CLIENT Client;

    if (!RdpTestStart(&Setup))
        return;
    if (RdpTestAddUser(L"" USER))
    {
        SetEnvironmentVariableA("WINPR_NATIVE_SSPI", "1");
        RdpClientStart(&Client, USER, NULL);
        ok(RdpClientWaitConnected(&Client), "%s could not connect through the system's Negotiate: 0x%08x\n", USER,
           Client.Error);
        RdpClientAcceptBump(&Client);
        RdpClientStop(&Client);
    }
    NetUserDel(NULL, L"" USER);
    RdpTestEnd(&Setup);
}
