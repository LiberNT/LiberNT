/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for NetGetAadJoinInformation on a device without a joined account
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <lmcons.h>
#include <lmjoin.h>

static void
TestTenant(PCWSTR TenantId, PCSTR Name)
{
    PDSREG_JOIN_INFO JoinInfo = (PDSREG_JOIN_INFO)(ULONG_PTR)0x1234;
    HRESULT Hr;

    Hr = NetGetAadJoinInformation(TenantId, &JoinInfo);
    ok(Hr == S_OK, "%s tenant: NetGetAadJoinInformation returned 0x%lx\n", Name, Hr);
    ok(JoinInfo == NULL, "%s tenant: join information %p on a device without a joined account\n", Name, JoinInfo);
    if (JoinInfo != NULL && JoinInfo != (PDSREG_JOIN_INFO)(ULONG_PTR)0x1234)
        NetFreeAadJoinInformation(JoinInfo);
}

START_TEST(NetGetAadJoinInformation)
{
    TestTenant(NULL, "NULL");
    TestTenant(L"", "empty");
    TestTenant(L"72f988bf-86f1-41af-91ab-2d7cd011db47", "unknown");
    NetFreeAadJoinInformation(NULL);
}
