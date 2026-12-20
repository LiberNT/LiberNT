/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that LSA refuses a malformed local group list in a trusted logon request
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <ntsecapi.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <ndk/lpctypes.h>
#include <ndk/lpcfuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>
#include <lsass/lsass.h>

#ifndef NT_SUCCESS
#define NT_SUCCESS(Status) (((NTSTATUS)(Status)) >= 0)
#endif

typedef struct _LOGON_BUFFER
{
    MSV1_0_S4U_LOGON Info;
    WCHAR User[4];
    WCHAR Domain[20];
} LOGON_BUFFER;

typedef struct _GROUPS_BUFFER
{
    TOKEN_GROUPS Groups;
    SID_AND_ATTRIBUTES More[1];
} GROUPS_BUFFER;

typedef struct _SID_BUFFER
{
    SID Sid;
    DWORD SubAuthority[SID_MAX_SUB_AUTHORITIES + 1];
} SID_BUFFER;

static
NTSTATUS
ConnectTrusted(HANDLE *Port, NTSTATUS *ConnectStatus)
{
    UNICODE_STRING PortName = RTL_CONSTANT_STRING(L"\\LsaAuthenticationPort");
    ALPC_PORT_ATTRIBUTES Attributes;
    struct
    {
        PORT_MESSAGE h;
        LSA_CONNECTION_INFO ConnectInfo;
    } Message;
    SIZE_T Length = sizeof(Message);
    NTSTATUS Status;

    ZeroMemory(&Attributes, sizeof(Attributes));
    Attributes.MaxMessageLength = sizeof(LSA_API_MSG);
    Attributes.SecurityQos.Length = sizeof(Attributes.SecurityQos);
    Attributes.SecurityQos.ImpersonationLevel = SecurityIdentification;
    Attributes.SecurityQos.ContextTrackingMode = SECURITY_DYNAMIC_TRACKING;
    Attributes.SecurityQos.EffectiveOnly = TRUE;
    ZeroMemory(&Message, sizeof(Message));
    Message.h.u1.s1.DataLength = sizeof(Message.ConnectInfo);
    Message.h.u1.s1.TotalLength = sizeof(Message.h) + sizeof(Message.ConnectInfo);
    strcpy(Message.ConnectInfo.LogonProcessNameBuffer, "LocGrpBn");
    Message.ConnectInfo.Length = 8;
    Message.ConnectInfo.CreateContext = TRUE;
    Message.ConnectInfo.TrustedCaller = CHECK;
    Message.ConnectInfo.Status = 0x0BADF00D;
    *Port = NULL;
    Status = NtAlpcConnectPort(Port, &PortName, NULL, &Attributes, ALPC_SYNC_CONNECTION, NULL,
                               &Message.h, &Length, NULL, NULL, NULL);
    *ConnectStatus = Message.ConnectInfo.Status;
    return Status;
}

static
NTSTATUS
LookupMsv(ULONG *Package)
{
    LSA_STRING Name;
    HANDLE Lsa;
    NTSTATUS Status;

    *Package = 0;
    Status = LsaConnectUntrusted(&Lsa);
    if (!NT_SUCCESS(Status))
        return Status;
    Name.Buffer = MSV1_0_PACKAGE_NAME;
    Name.Length = Name.MaximumLength = sizeof(MSV1_0_PACKAGE_NAME) - 1;
    Status = LsaLookupAuthenticationPackage(Lsa, &Name, Package);
    LsaDeregisterLogonProcess(Lsa);
    return Status;
}

static
void
CheckLsaStillServes(PCSTR After, ULONG ExpectedPackage)
{
    ULONG Package;
    NTSTATUS Status = LookupMsv(&Package);

    ok(Status == STATUS_SUCCESS, "after %s, lookup returned 0x%08lx\n", After, Status);
    ok(Package == ExpectedPackage, "after %s, package %lu, expected %lu\n", After, Package, ExpectedPackage);
}

static
NTSTATUS
SendLogon(HANDLE Port, ULONG Package, LOGON_BUFFER *Logon, PTOKEN_GROUPS Groups, ULONG GroupsCount,
          NTSTATUS *Reply)
{
    LSA_API_MSG Message;
    SIZE_T Length = sizeof(Message);
    TOKEN_SOURCE Source = {{'L','o','c','G','r','p','B','n'}, {0, 0}};
    NTSTATUS Status;

    ZeroMemory(&Message, sizeof(Message));
    Message.ApiNumber = LSASS_REQUEST_LOGON_USER;
    Message.Status = 0x0BADF00D;
    Message.h.u1.s1.DataLength = LSA_PORT_DATA_SIZE(Message.LogonUser);
    Message.h.u1.s1.TotalLength = Message.h.u1.s1.DataLength + sizeof(Message.h);
    Message.LogonUser.Request.LogonType = Network;
    Message.LogonUser.Request.AuthenticationPackage = Package;
    Message.LogonUser.Request.AuthenticationInformation = &Logon->Info;
    Message.LogonUser.Request.AuthenticationInformationLength = sizeof(*Logon);
    Message.LogonUser.Request.LocalGroups = Groups;
    Message.LogonUser.Request.LocalGroupsCount = GroupsCount;
    Message.LogonUser.Request.SourceContext = Source;
    Status = NtAlpcSendWaitReceivePort(Port, ALPC_MSGFLG_SYNC_REQUEST, &Message.h, NULL,
                                       &Message.h, &Length, NULL, NULL);
    *Reply = Message.Status;
    if (NT_SUCCESS(Status) && NT_SUCCESS(Message.Status))
    {
        ok(FALSE, "the logon returned a token\n");
        NtClose(Message.LogonUser.Reply.Token);
    }
    return Status;
}

static
void
InitWorldSid(SID_BUFFER *Sid, UCHAR SubAuthorityCount)
{
    SID_IDENTIFIER_AUTHORITY World = {SECURITY_WORLD_SID_AUTHORITY};

    ZeroMemory(Sid, sizeof(*Sid));
    Sid->Sid.Revision = SID_REVISION;
    Sid->Sid.SubAuthorityCount = SubAuthorityCount;
    Sid->Sid.IdentifierAuthority = World;
    Sid->Sid.SubAuthority[0] = SECURITY_WORLD_RID;
}

START_TEST(LocalGroupsBounds)
{
    static const WCHAR Domain[] = L"LiberNTNoSuchDomain";
    LOGON_BUFFER Logon;
    GROUPS_BUFFER Groups;
    SID_BUFFER Sid;
    ULONG Package, WrapCount;
    HANDLE Port;
    NTSTATUS Status, ConnectStatus, Reply;
    BOOL Wow64 = FALSE;

    if (IsWow64Process(GetCurrentProcess(), &Wow64) && Wow64)
    {
        skip("the raw LSA messages have the layout of the native LSA\n");
        return;
    }

    Status = LookupMsv(&Package);
    ok(Status == STATUS_SUCCESS, "lookup returned 0x%08lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;

    Status = ConnectTrusted(&Port, &ConnectStatus);
    if (!NT_SUCCESS(Status) || !NT_SUCCESS(ConnectStatus))
    {
        if (NT_SUCCESS(Status))
            NtClose(Port);
        skip("trusted connection returned 0x%08lx, connect status 0x%08lx\n", Status, ConnectStatus);
        CheckLsaStillServes("a trusted connection attempt", Package);
        return;
    }

    ZeroMemory(&Logon, sizeof(Logon));
    Logon.Info.MessageType = MsV1_0S4ULogon;
    Logon.User[0] = L'x';
    Logon.Info.UserPrincipalName.Length = Logon.Info.UserPrincipalName.MaximumLength = sizeof(WCHAR);
    Logon.Info.UserPrincipalName.Buffer = Logon.User;
    memcpy(Logon.Domain, Domain, sizeof(Domain));
    Logon.Info.DomainName.Length = Logon.Info.DomainName.MaximumLength = sizeof(Domain) - sizeof(WCHAR);
    Logon.Info.DomainName.Buffer = Logon.Domain;

    InitWorldSid(&Sid, 1);
    ZeroMemory(&Groups, sizeof(Groups));
    Groups.Groups.GroupCount = 1;
    Groups.Groups.Groups[0].Sid = &Sid.Sid;
    Groups.Groups.Groups[0].Attributes = SE_GROUP_MANDATORY | SE_GROUP_ENABLED_BY_DEFAULT | SE_GROUP_ENABLED;
    Status = SendLogon(Port, Package, &Logon, &Groups.Groups, 1, &Reply);
    ok(Status == STATUS_SUCCESS, "valid group: send returned 0x%08lx\n", Status);
    ok(Reply != STATUS_INVALID_PARAMETER && !NT_SUCCESS(Reply), "valid group: reply 0x%08lx\n", Reply);
    CheckLsaStillServes("a valid group", Package);

    WrapCount = (ULONG)(0x100000000ULL / sizeof(SID_AND_ATTRIBUTES)) + 1;
    ZeroMemory(&Groups, sizeof(Groups));
    Groups.Groups.GroupCount = WrapCount;
    Status = SendLogon(Port, Package, &Logon, &Groups.Groups, WrapCount, &Reply);
    ok(Status == STATUS_SUCCESS, "wrapping count: send returned 0x%08lx\n", Status);
    ok(Reply == STATUS_INVALID_PARAMETER, "wrapping count: reply 0x%08lx\n", Reply);
    CheckLsaStillServes("a wrapping group count", Package);

    ZeroMemory(&Groups, sizeof(Groups));
    Groups.Groups.GroupCount = 2;
    Status = SendLogon(Port, Package, &Logon, &Groups.Groups, 1, &Reply);
    ok(Status == STATUS_SUCCESS, "count mismatch: send returned 0x%08lx\n", Status);
    ok(Reply == STATUS_INVALID_PARAMETER, "count mismatch: reply 0x%08lx\n", Reply);
    CheckLsaStillServes("a group count mismatch", Package);

    InitWorldSid(&Sid, SID_MAX_SUB_AUTHORITIES + 1);
    ZeroMemory(&Groups, sizeof(Groups));
    Groups.Groups.GroupCount = 1;
    Groups.Groups.Groups[0].Sid = &Sid.Sid;
    Groups.Groups.Groups[0].Attributes = SE_GROUP_MANDATORY | SE_GROUP_ENABLED_BY_DEFAULT | SE_GROUP_ENABLED;
    Status = SendLogon(Port, Package, &Logon, &Groups.Groups, 1, &Reply);
    ok(Status == STATUS_SUCCESS, "invalid SID: send returned 0x%08lx\n", Status);
    ok(Reply == STATUS_INVALID_PARAMETER, "invalid SID: reply 0x%08lx\n", Reply);
    CheckLsaStillServes("an invalid group SID", Package);

    NtClose(Port);
}
