/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for impersonating the client of a port before its connection is accepted
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include "alpc_test_utils.h"

#define ALLOW_IMPERSONATION 0x00010000
#define REQUIRE_LEVEL       0x00000002

typedef struct _CONNECT_MESSAGE
{
    PORT_MESSAGE Header;
    UCHAR Data[64];
} CONNECT_MESSAGE;

typedef enum _ATTRIBUTE_USE
{
    AttributeNone,
    AttributeSent,
    AttributeReceived
} ATTRIBUTE_USE;

typedef struct _CONNECT_REQUEST
{
    UNICODE_STRING Name;
    SECURITY_IMPERSONATION_LEVEL Level;
    BOOLEAN Dynamic;
    ATTRIBUTE_USE Attribute;
    NTSTATUS Status;
} CONNECT_REQUEST;

static VOID FillAttributes(ALPC_PORT_ATTRIBUTES *Attributes, SECURITY_IMPERSONATION_LEVEL Level, BOOLEAN Dynamic)
{
    RtlZeroMemory(Attributes, sizeof(*Attributes));
    Attributes->Flags = ALLOW_IMPERSONATION;
    Attributes->SecurityQos.Length = sizeof(Attributes->SecurityQos);
    Attributes->SecurityQos.ImpersonationLevel = Level;
    Attributes->SecurityQos.ContextTrackingMode = Dynamic ? SECURITY_DYNAMIC_TRACKING : SECURITY_STATIC_TRACKING;
    Attributes->MaxMessageLength = sizeof(CONNECT_MESSAGE);
}

static DWORD WINAPI ConnectThread(PVOID Parameter)
{
    CONNECT_REQUEST *Request = Parameter;
    ALPC_PORT_ATTRIBUTES Attributes;
    union
    {
        ALPC_MESSAGE_ATTRIBUTES Header;
        ULONG64 Buffer[16];
    } Send;
    ALPC_SECURITY_ATTR *Security;
    HANDLE Port = NULL;
    SIZE_T Length;

    FillAttributes(&Attributes, Request->Level, Request->Dynamic);
    ok_ntstatus(AlpcInitializeMessageAttribute(ALPC_MESSAGE_SECURITY_ATTRIBUTE, &Send.Header, sizeof(Send), &Length), STATUS_SUCCESS);
    Security = AlpcGetMessageAttribute(&Send.Header, ALPC_MESSAGE_SECURITY_ATTRIBUTE);
    Security->Flags = 0;
    Security->QoS = &Attributes.SecurityQos;
    Security->ContextHandle = (ALPC_HANDLE)(LONG_PTR)-2;
    Send.Header.ValidAttributes = ALPC_MESSAGE_SECURITY_ATTRIBUTE;
    Request->Status = NtAlpcConnectPort(&Port, &Request->Name, NULL, &Attributes, ALPC_MSGFLG_SYNC_REQUEST, NULL, NULL, NULL,
                                        Request->Attribute == AttributeSent ? &Send.Header : NULL,
                                        Request->Attribute == AttributeReceived ? &Send.Header : NULL, NULL);
    if (Port)
        NtClose(Port);
    return 0;
}

static NTSTATUS Impersonate(HANDLE Port, PORT_MESSAGE *Header, ULONG Flags, SECURITY_IMPERSONATION_LEVEL *Level)
{
    NTSTATUS Status = NtAlpcImpersonateClientOfPort(Port, Header, UlongToPtr(Flags));
    HANDLE Token;
    ULONG Length;

    *Level = (SECURITY_IMPERSONATION_LEVEL)-1;
    if (NT_SUCCESS(Status) && NT_SUCCESS(NtOpenThreadToken(NtCurrentThread(), TOKEN_QUERY, TRUE, &Token)))
    {
        NtQueryInformationToken(Token, TokenImpersonationLevel, Level, sizeof(*Level), &Length);
        NtClose(Token);
    }
    RevertToSelf();
    return Status;
}

static VOID TestConnection(SECURITY_IMPERSONATION_LEVEL Level, BOOLEAN Dynamic, BOOLEAN Accept, ATTRIBUTE_USE Attribute)
{
    ALPC_PORT_ATTRIBUTES Attributes;
    OBJECT_ATTRIBUTES ObjectAttributes;
    CONNECT_REQUEST Request;
    CONNECT_MESSAGE Message, Wrong;
    SECURITY_IMPERSONATION_LEVEL Got;
    WCHAR Name[64];
    HANDLE Port = NULL, Server = NULL, Thread;
    NTSTATUS Status;
    SIZE_T Length;
    int Required;

    _snwprintf(Name, _countof(Name), L"\\RPC Control\\NtdllApitestImpersonate%lu", GetCurrentProcessId());
    RtlInitUnicodeString(&Request.Name, Name);
    Request.Level = Level;
    Request.Dynamic = Dynamic;
    Request.Attribute = Attribute;
    Request.Status = STATUS_PENDING;
    InitializeObjectAttributes(&ObjectAttributes, &Request.Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    FillAttributes(&Attributes, SecurityImpersonation, TRUE);
    Status = NtAlpcCreatePort(&Port, &ObjectAttributes, &Attributes);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Thread = CreateThread(NULL, 0, ConnectThread, &Request, 0, NULL);
    Length = sizeof(Message);
    Status = NtAlpcSendWaitReceivePort(Port, 0, NULL, NULL, &Message.Header, &Length, NULL, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_int(Message.Header.u2.s2.Type & 0xff, LPC_CONNECTION_REQUEST);

    Status = Impersonate(Port, &Message.Header, 0, &Got);
    ok_ntstatus(Status, STATUS_SUCCESS);
    /* Only a security attribute carries the client, the call succeeds without one but changes nothing */
    ok(Got == (Attribute == AttributeSent ? Level : (SECURITY_IMPERSONATION_LEVEL)-1), "impersonates at level %d\n", Got);
    for (Required = SecurityIdentification; Required <= SecurityDelegation; Required++)
    {
        Status = Impersonate(Port, &Message.Header, REQUIRE_LEVEL | (Required << 2), &Got);
        ok(Status == (Attribute == AttributeSent && Required <= (int)Level ? STATUS_SUCCESS : STATUS_ACCESS_DENIED), "required level %d: 0x%08lx\n", Required,
           Status);
    }

    Wrong = Message;
    Wrong.Header.MessageId ^= 0x40000000;
    Status = Impersonate(Port, &Wrong.Header, 0, &Got);
    ok_ntstatus(Status, STATUS_INVALID_MESSAGE);
    Wrong = Message;
    Wrong.Header.ClientId.UniqueThread = UlongToHandle(4);
    Status = Impersonate(Port, &Wrong.Header, 0, &Got);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Got == (Attribute == AttributeSent ? Level : (SECURITY_IMPERSONATION_LEVEL)-1), "impersonates at level %d\n", Got);

    Message.Header.u1.s1.DataLength = 0;
    Message.Header.u1.s1.TotalLength = sizeof(Message.Header);
    Status = NtAlpcAcceptConnectPort(&Server, Port, 0, NULL, &Attributes, NULL, &Message.Header, NULL, Accept);
    ok_ntstatus(Status, STATUS_SUCCESS);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    ok_ntstatus(Request.Status, Accept ? STATUS_SUCCESS : STATUS_PORT_CONNECTION_REFUSED);

    Status = Impersonate(Port, &Message.Header, 0, &Got);
    ok_ntstatus(Status, STATUS_INVALID_MESSAGE);
    if (Server)
        NtClose(Server);
    NtClose(Port);
}

START_TEST(NtAlpcImpersonateConnection)
{
    static const SECURITY_IMPERSONATION_LEVEL Levels[] = { SecurityIdentification, SecurityImpersonation, SecurityDelegation };
    static const char *Uses[] = { "no attribute", "attribute sent", "attribute to receive" };
    UINT Use, i;

    for (Use = 0; Use < _countof(Uses); Use++)
    {
        for (i = 0; i < _countof(Levels) * 4; i++)
        {
            winetest_push_context("level %d, %s, %s, %s", Levels[i / 4], i & 1 ? "dynamic" : "static",
                                  i & 2 ? "refused" : "accepted", Uses[Use]);
            TestConnection(Levels[i / 4], i & 1, !(i & 2), (ATTRIBUTE_USE)Use);
            winetest_pop_context();
        }
    }
}
