/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for the port attributes that creating, connecting and accepting take
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define MESSAGE_LENGTH 512

typedef enum _ATTRIBUTE_USER
{
    UserCreate,
    UserConnect,
    UserAccept,
    UserRefuse
} ATTRIBUTE_USER;

typedef struct _CONNECT_REQUEST
{
    UNICODE_STRING Name;
    ALPC_PORT_ATTRIBUTES Attributes;
    NTSTATUS Status;
} CONNECT_REQUEST;

typedef struct _ATTRIBUTE_CASE
{
    const char *Name;
    SECURITY_QUALITY_OF_SERVICE Qos;
    SIZE_T MaxMessageLength;
    NTSTATUS Status;
} ATTRIBUTE_CASE;

#define GOOD_QOS { sizeof(SECURITY_QUALITY_OF_SERVICE), SecurityImpersonation, SECURITY_DYNAMIC_TRACKING, FALSE }

static const ATTRIBUTE_CASE Cases[] =
{
    { "valid", GOOD_QOS, MESSAGE_LENGTH, STATUS_SUCCESS },
    { "zero security", { 0 }, MESSAGE_LENGTH, STATUS_SUCCESS },
    { "length 0", { 0, SecurityImpersonation, SECURITY_DYNAMIC_TRACKING, FALSE }, MESSAGE_LENGTH, STATUS_SUCCESS },
    { "length 11", { 11, SecurityImpersonation, SECURITY_DYNAMIC_TRACKING, FALSE }, MESSAGE_LENGTH, STATUS_SUCCESS },
    { "length 16", { 16, SecurityImpersonation, SECURITY_DYNAMIC_TRACKING, FALSE }, MESSAGE_LENGTH, STATUS_SUCCESS },
    { "effective only 2", { 12, SecurityImpersonation, SECURITY_DYNAMIC_TRACKING, 2 }, MESSAGE_LENGTH, STATUS_SUCCESS },
    { "level 4", { 12, 4, SECURITY_DYNAMIC_TRACKING, FALSE }, MESSAGE_LENGTH, STATUS_BAD_IMPERSONATION_LEVEL },
    { "level -1", { 12, -1, SECURITY_DYNAMIC_TRACKING, FALSE }, MESSAGE_LENGTH, STATUS_BAD_IMPERSONATION_LEVEL },
    { "tracking 2", { 12, SecurityImpersonation, 2, FALSE }, MESSAGE_LENGTH, STATUS_INVALID_PARAMETER },
    { "tracking 2 and level 4", { 12, 4, 2, FALSE }, MESSAGE_LENGTH, STATUS_INVALID_PARAMETER },
    { "no message", GOOD_QOS, 0, STATUS_INVALID_PARAMETER },
    { "header - 1", GOOD_QOS, sizeof(PORT_MESSAGE) - 1, STATUS_INVALID_PARAMETER },
    { "header", GOOD_QOS, sizeof(PORT_MESSAGE), STATUS_SUCCESS },
    { "largest", GOOD_QOS, 0xffff, STATUS_SUCCESS },
    { "largest + 1", GOOD_QOS, 0x10000, STATUS_INVALID_PARAMETER }
};

static DWORD WINAPI ConnectThread(PVOID Parameter)
{
    CONNECT_REQUEST *Request = Parameter;
    HANDLE Port = NULL;

    Request->Status = NtAlpcConnectPort(&Port, &Request->Name, NULL, &Request->Attributes, ALPC_MSGFLG_SYNC_REQUEST, NULL, NULL,
                                        NULL, NULL, NULL, NULL);
    if (Port)
        NtClose(Port);
    return 0;
}

static VOID TestCase(const ATTRIBUTE_CASE *Case, ATTRIBUTE_USER User)
{
    const ALPC_PORT_ATTRIBUTES Good = { .Flags = ALPC_PORTFLG_ALLOWIMPERSONATION, .SecurityQos = GOOD_QOS,
                                        .MaxMessageLength = MESSAGE_LENGTH };
    ALPC_PORT_ATTRIBUTES Tested = Good;
    OBJECT_ATTRIBUTES ObjectAttributes;
    CONNECT_REQUEST Request;
    union
    {
        PORT_MESSAGE Header;
        UCHAR Buffer[MESSAGE_LENGTH];
    } Message;
    HANDLE Port = NULL, Server = NULL, Thread;
    SIZE_T Length = sizeof(Message);
    WCHAR Name[64];
    NTSTATUS Status;

    Tested.SecurityQos = Case->Qos;
    Tested.MaxMessageLength = Case->MaxMessageLength;
    _snwprintf(Name, _countof(Name), L"\\RPC Control\\NtdllApitestPortAttributes%lu", GetCurrentProcessId());
    RtlInitUnicodeString(&Request.Name, Name);
    InitializeObjectAttributes(&ObjectAttributes, &Request.Name, OBJ_CASE_INSENSITIVE, NULL, NULL);

    Status = NtAlpcCreatePort(&Port, &ObjectAttributes, User == UserCreate ? &Tested : (PALPC_PORT_ATTRIBUTES)&Good);
    ok_ntstatus(Status, User == UserCreate ? Case->Status : STATUS_SUCCESS);
    if (User == UserCreate || !NT_SUCCESS(Status))
    {
        if (Port)
            NtClose(Port);
        return;
    }

    Request.Attributes = User == UserConnect ? Tested : Good;
    if (User == UserConnect && !NT_SUCCESS(Case->Status))
    {
        ConnectThread(&Request);
        ok_ntstatus(Request.Status, Case->Status);
        NtClose(Port);
        return;
    }

    Thread = CreateThread(NULL, 0, ConnectThread, &Request, 0, NULL);
    Status = NtAlpcSendWaitReceivePort(Port, 0, NULL, NULL, &Message.Header, &Length, NULL, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    Message.Header.u1.s1.DataLength = 0;
    Message.Header.u1.s1.TotalLength = sizeof(Message.Header);
    if (User == UserAccept && !NT_SUCCESS(Case->Status))
    {
        Status = NtAlpcAcceptConnectPort(&Server, Port, 0, NULL, &Tested, NULL, &Message.Header, NULL, TRUE);
        ok_ntstatus(Status, Case->Status);
        Tested = Good;
    }
    Status = NtAlpcAcceptConnectPort(&Server, Port, 0, NULL, &Tested, NULL, &Message.Header, NULL, User != UserRefuse);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        NtClose(Port);
        Port = NULL;
    }
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    ok_ntstatus(Request.Status, User == UserRefuse ? STATUS_PORT_CONNECTION_REFUSED : STATUS_SUCCESS);
    if (Server)
        NtClose(Server);
    if (Port)
        NtClose(Port);
}

START_TEST(NtAlpcPortAttributes)
{
    static const char *Users[] = { "create", "connect", "accept", "refuse" };
    UINT User, i;

    for (User = 0; User < _countof(Users); User++)
    {
        for (i = 0; i < _countof(Cases); i++)
        {
            winetest_push_context("%s, %s", Users[User], Cases[i].Name);
            TestCase(&Cases[i], (ATTRIBUTE_USER)User);
            winetest_pop_context();
        }
    }
}
