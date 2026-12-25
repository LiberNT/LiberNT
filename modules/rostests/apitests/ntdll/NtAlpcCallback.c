/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the callback of a connection request
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "alpc_test_utils.h"

#define REQUEST_COOKIE 0x43425251
#define CALLBACK_COOKIE 0x43424342
#define ANSWER_COOKIE 0x43424157

typedef struct _CONNECT_TEST
{
    PUNICODE_STRING PortName;
    BOOLEAN LegacyCallback;
    HANDLE ConnectionPort;
    HANDLE ClientPort;
    NTSTATUS CallbackStatus;
    NTSTATUS AcceptStatus;
    NTSTATUS ConnectStatus;
    volatile LONG CallbackDone;
    LONG CallbackDoneAtReturn;
} CONNECT_TEST, *PCONNECT_TEST;

static
DWORD
WINAPI
ConnectServerThread(
    _In_ PVOID Parameter)
{
    PCONNECT_TEST Test = Parameter;
    ALPC_TEST_MESSAGE Request, Callback, Answer;
    ALPC_PORT_ATTRIBUTES Attributes;
    SIZE_T Length = sizeof(Request);
    HANDLE ServerPort = NULL;
    NTSTATUS Status;

    Status = NtAlpcSendWaitReceivePort(Test->ConnectionPort, 0, NULL, NULL, &Request.Header, &Length, NULL, NULL);
    ok_hex(Status, STATUS_SUCCESS);

    Callback = Request;
    Callback.Header.u1.s1.DataLength = sizeof(Callback) - sizeof(Callback.Header);
    Callback.Header.u1.s1.TotalLength = sizeof(Callback);
    Callback.Header.u2.ZeroInit = 0;
    Callback.Cookie = CALLBACK_COOKIE;
    if (Test->LegacyCallback)
    {
        Callback.Header.u2.s2.Type = LPC_REQUEST;
        Test->CallbackStatus = NtRequestWaitReplyPort(Test->ConnectionPort, &Callback.Header, &Answer.Header);
    }
    else
    {
        Length = sizeof(Answer);
        Test->CallbackStatus = NtAlpcSendWaitReceivePort(Test->ConnectionPort, ALPC_MSGFLG_SYNC_REQUEST, &Callback.Header,
                                                         NULL, &Answer.Header, &Length, NULL, NULL);
    }

    InterlockedExchange(&Test->CallbackDone, 1);
    AlpcTestInitializePortAttributes(&Attributes, 0);
    Test->AcceptStatus = NtAlpcAcceptConnectPort(&ServerPort, Test->ConnectionPort, 0, NULL, &Attributes, NULL,
                                                 &Request.Header, NULL, TRUE);
    if (NT_SUCCESS(Test->AcceptStatus))
        NtClose(ServerPort);
    return 0;
}

static
DWORD
WINAPI
ConnectClientThread(
    _In_ PVOID Parameter)
{
    PCONNECT_TEST Test = Parameter;
    ALPC_PORT_ATTRIBUTES Attributes;
    ALPC_TEST_MESSAGE Message;
    SIZE_T Length = sizeof(Message);

    AlpcTestInitializePortAttributes(&Attributes, 0);
    AlpcTestInitializeMessage(&Message, REQUEST_COOKIE, 1);
    Test->ConnectStatus = NtAlpcConnectPort(&Test->ClientPort, Test->PortName, NULL, &Attributes, ALPC_SYNC_CONNECTION,
                                            NULL, &Message.Header, &Length, NULL, NULL, NULL);
    Test->CallbackDoneAtReturn = Test->CallbackDone;
    return 0;
}

static
VOID
TestConnectionCallback(
    _In_ BOOLEAN LegacyCallback)
{
    static UNICODE_STRING PortName = RTL_CONSTANT_STRING(L"\\RPC Control\\NtdllApitestNtAlpcConnectCallback");
    static CONNECT_TEST Test;
    ALPC_PORT_ATTRIBUTES Attributes;
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Threads[2];
    NTSTATUS Status;

    RtlZeroMemory(&Test, sizeof(Test));
    Test.PortName = &PortName;
    Test.LegacyCallback = LegacyCallback;
    InitializeObjectAttributes(&ObjectAttributes, &PortName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    AlpcTestInitializePortAttributes(&Attributes, 0);
    Status = NtAlpcCreatePort(&Test.ConnectionPort, &ObjectAttributes, &Attributes);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Threads[0] = CreateThread(NULL, 0, ConnectClientThread, &Test, 0, NULL);
    Threads[1] = CreateThread(NULL, 0, ConnectServerThread, &Test, 0, NULL);
    WaitForSingleObject(Threads[0], INFINITE);
    trace("legacy %u: the connect returned %s\n", LegacyCallback,
          Test.CallbackDoneAtReturn ? "after the server accepted it" : "the callback");
    if (!Test.CallbackDoneAtReturn)
    {
        if (NT_SUCCESS(Test.ConnectStatus))
            NtClose(Test.ClientPort);
        NtClose(Test.ConnectionPort);
    }
    WaitForSingleObject(Threads[1], INFINITE);
    ok_hex(Test.ConnectStatus, STATUS_SUCCESS);
    if (Test.CallbackDoneAtReturn)
    {
        ok_hex(Test.AcceptStatus, STATUS_SUCCESS);
        if (NT_SUCCESS(Test.ConnectStatus))
            NtClose(Test.ClientPort);
        NtClose(Test.ConnectionPort);
    }
    CloseHandle(Threads[0]);
    CloseHandle(Threads[1]);
}

START_TEST(NtAlpcCallback)
{
    TestConnectionCallback(FALSE);
    TestConnectionCallback(TRUE);
}
