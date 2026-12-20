/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test the Early User Authorization Result of a HYBRID_EX connection
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <lm.h>
#include <freerdp/error.h>
#include "rdpclient.h"

#define USER "rdpeua"

static BOOL
SetRemoteDesktopUser(BOOL Member)
{
    LOCALGROUP_MEMBERS_INFO_3 Info;
    SID_IDENTIFIER_AUTHORITY Nt = { SECURITY_NT_AUTHORITY };
    WCHAR Group[GNLEN + 1], Domain[DNLEN + 1];
    DWORD GroupLength = ARRAYSIZE(Group), DomainLength = ARRAYSIZE(Domain);
    SID_NAME_USE Use;
    PSID GroupSid;
    BOOL Found;

    if (!AllocateAndInitializeSid(&Nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_REMOTE_DESKTOP_USERS,
                                  0, 0, 0, 0, 0, 0, &GroupSid))
        return FALSE;
    Found = LookupAccountSidW(NULL, GroupSid, Group, &GroupLength, Domain, &DomainLength, &Use);
    FreeSid(GroupSid);
    if (!Found)
        return FALSE;
    Info.lgrmi3_domainandname = (LPWSTR)L"" USER;
    if (Member)
        return NetLocalGroupAddMembers(NULL, Group, 3, (LPBYTE)&Info, 1) == NERR_Success;
    return NetLocalGroupDelMembers(NULL, Group, 3, (LPBYTE)&Info, 1) == NERR_Success;
}

START_TEST(EarlyAuthorization)
{
    RDP_TEST_SETUP Setup;
    RDP_CLIENT Client;

    if (!RdpTestStart(&Setup))
        return;
    if (RdpTestAddUser(L"" USER))
    {
        ok(SetRemoteDesktopUser(FALSE), "cannot take %s out of the Remote Desktop Users\n", USER);
        RdpClientStart(&Client, USER, NULL);
        ok(!RdpClientWaitConnected(&Client), "a user without the right to sign in remotely connected\n");
        ok(Client.Error == FREERDP_ERROR_CONNECT_ACCESS_DENIED, "the refused connection ended with 0x%08x\n",
           Client.Error);
        RdpClientStop(&Client);

        ok(SetRemoteDesktopUser(TRUE), "cannot put %s back into the Remote Desktop Users\n", USER);
        RdpClientStart(&Client, USER, NULL);
        ok(RdpClientWaitConnected(&Client), "a Remote Desktop user could not connect: 0x%08x\n", Client.Error);
        RdpClientAcceptBump(&Client);
        RdpClientStop(&Client);
    }
    NetUserDel(NULL, L"" USER);
    RdpTestEnd(&Setup);
}
