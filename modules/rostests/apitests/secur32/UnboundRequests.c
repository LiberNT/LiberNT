/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that LSA refuses logon requests on a connection that registered no logon process
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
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

static
NTSTATUS
ConnectWithoutContext(HANDLE *Port)
{
    UNICODE_STRING PortName = RTL_CONSTANT_STRING(L"\\LsaAuthenticationPort");
    ALPC_PORT_ATTRIBUTES Attributes;
    struct
    {
        PORT_MESSAGE h;
        LSA_CONNECTION_INFO ConnectInfo;
    } Message;
    SIZE_T Length = sizeof(Message);

    ZeroMemory(&Attributes, sizeof(Attributes));
    Attributes.MaxMessageLength = sizeof(LSA_API_MSG);
    Attributes.SecurityQos.Length = sizeof(Attributes.SecurityQos);
    Attributes.SecurityQos.ImpersonationLevel = SecurityIdentification;
    Attributes.SecurityQos.ContextTrackingMode = SECURITY_DYNAMIC_TRACKING;
    Attributes.SecurityQos.EffectiveOnly = TRUE;
    ZeroMemory(&Message, sizeof(Message));
    Message.h.u1.s1.DataLength = sizeof(Message.ConnectInfo);
    Message.h.u1.s1.TotalLength = sizeof(Message.h) + sizeof(Message.ConnectInfo);
    Message.ConnectInfo.CreateContext = FALSE;
    Message.ConnectInfo.TrustedCaller = NO;
    *Port = NULL;
    return NtAlpcConnectPort(Port, &PortName, NULL, &Attributes, ALPC_SYNC_CONNECTION, NULL,
                             &Message.h, &Length, NULL, NULL, NULL);
}

static
NTSTATUS
Send(HANDLE Port, PLSA_API_MSG Message, CSHORT DataLength, NTSTATUS *Reply)
{
    SIZE_T Length = sizeof(*Message);
    NTSTATUS Status;

    ZeroMemory(&Message->h, sizeof(Message->h));
    Message->h.u1.s1.DataLength = DataLength;
    Message->h.u1.s1.TotalLength = DataLength + sizeof(Message->h);
    Message->Status = 0x0BADF00D;
    Status = NtAlpcSendWaitReceivePort(Port, ALPC_MSGFLG_SYNC_REQUEST, &Message->h, NULL,
                                       &Message->h, &Length, NULL, NULL);
    *Reply = Message->Status;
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

START_TEST(UnboundRequests)
{
    BYTE Submit[64];
    LSA_API_MSG Message;
    ULONG Package;
    HANDLE Port;
    NTSTATUS Status, Reply;

    Status = LookupMsv(&Package);
    ok(Status == STATUS_SUCCESS, "lookup returned 0x%08lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;

    Status = ConnectWithoutContext(&Port);
    trace("connect without a context returned 0x%08lx\n", Status);
    if (!NT_SUCCESS(Status))
    {
        CheckLsaStillServes("a refused connection", Package);
        return;
    }

    ZeroMemory(Submit, sizeof(Submit));
    ZeroMemory(&Message, sizeof(Message));
    Message.ApiNumber = LSASS_REQUEST_CALL_AUTHENTICATION_PACKAGE;
    Message.CallAuthenticationPackage.Request.AuthenticationPackage = Package;
    Message.CallAuthenticationPackage.Request.ProtocolSubmitBuffer = (ULONG_PTR)Submit;
    Message.CallAuthenticationPackage.Request.SubmitBufferLength = sizeof(Submit);
    Status = Send(Port, &Message, LSA_PORT_DATA_SIZE(Message.CallAuthenticationPackage), &Reply);
    ok(!NT_SUCCESS(Status) || !NT_SUCCESS(Reply), "call package returned 0x%08lx, reply 0x%08lx\n", Status, Reply);
    CheckLsaStillServes("a package call", Package);

    ZeroMemory(&Message, sizeof(Message));
    Message.ApiNumber = LSASS_REQUEST_LOGON_USER;
    Message.LogonUser.Request.LogonType = Network;
    Message.LogonUser.Request.AuthenticationPackage = Package;
    Status = Send(Port, &Message, LSA_PORT_DATA_SIZE(Message.LogonUser), &Reply);
    ok(!NT_SUCCESS(Status) || !NT_SUCCESS(Reply), "logon returned 0x%08lx, reply 0x%08lx\n", Status, Reply);
    CheckLsaStillServes("a logon", Package);

    ZeroMemory(&Message, sizeof(Message));
    Message.ApiNumber = LSASS_REQUEST_SSPI_NETWORK_LOGON;
    Message.LogonUser.Request.LogonType = Network;
    Message.LogonUser.Request.AuthenticationPackage = Package;
    Status = Send(Port, &Message, LSA_PORT_DATA_SIZE(Message.LogonUser), &Reply);
    ok(!NT_SUCCESS(Status) || !NT_SUCCESS(Reply), "network logon returned 0x%08lx, reply 0x%08lx\n", Status, Reply);
    CheckLsaStillServes("a network logon", Package);

    NtClose(Port);
}
