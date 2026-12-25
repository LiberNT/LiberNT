/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which messages can be called back and who can answer a callback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "alpc_test_utils.h"

#define REQUEST_COOKIE 0x43425251
#define CALLBACK_COOKIE 0x43424342
#define ANSWER_COOKIE 0x43424157
#define REPLY_COOKIE 0x43425250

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

typedef struct _REPLY_TEST
{
    HANDLE ConnectionPort;
    HANDLE ServerPort;
    HANDLE ClientPort;
    HANDLE GotCallback;
    HANDLE Answer;
    BOOLEAN LegacyAnswer;
    NTSTATUS RequestStatus;
    NTSTATUS AnswerStatus;
    NTSTATUS SecondStatus;
    NTSTATUS CallbackStatus;
    NTSTATUS ReplyStatus;
    ALPC_TEST_MESSAGE Callback;
    ALPC_TEST_MESSAGE Answered;
    ALPC_TEST_MESSAGE Second;
} REPLY_TEST, *PREPLY_TEST;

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

static
NTSTATUS
AnswerCallback(
    _In_ PREPLY_TEST Test)
{
    ALPC_TEST_MESSAGE Answer = Test->Callback;

    Answer.Cookie = ANSWER_COOKIE;
    Answer.Header.u2.ZeroInit = 0;
    if (Test->LegacyAnswer)
        return NtReplyPort(Test->ClientPort, &Answer.Header);
    return NtAlpcSendWaitReceivePort(Test->ClientPort, ALPC_MSGFLG_REPLY_MESSAGE, &Answer.Header, NULL, NULL, NULL, NULL, NULL);
}

static
DWORD
WINAPI
RequestThread(
    _In_ PVOID Parameter)
{
    PREPLY_TEST Test = Parameter;
    ALPC_TEST_MESSAGE Request;
    SIZE_T Length = sizeof(Test->Callback);

    AlpcTestInitializeMessage(&Request, REQUEST_COOKIE, 1);
    Test->RequestStatus = NtAlpcSendWaitReceivePort(Test->ClientPort, ALPC_MSGFLG_SYNC_REQUEST, &Request.Header, NULL,
                                                    &Test->Callback.Header, &Length, NULL, NULL);
    SetEvent(Test->GotCallback);
    WaitForSingleObject(Test->Answer, INFINITE);
    Test->AnswerStatus = AnswerCallback(Test);

    AlpcTestInitializeMessage(&Request, REQUEST_COOKIE, 2);
    Length = sizeof(Test->Second);
    Test->SecondStatus = NtAlpcSendWaitReceivePort(Test->ClientPort, ALPC_MSGFLG_SYNC_REQUEST, &Request.Header, NULL,
                                                   &Test->Second.Header, &Length, NULL, NULL);
    return 0;
}

static
DWORD
WINAPI
CallbackServerThread(
    _In_ PVOID Parameter)
{
    PREPLY_TEST Test = Parameter;
    ALPC_TEST_MESSAGE Request, Callback;
    SIZE_T Length = sizeof(Request);
    NTSTATUS Status;

    Status = NtAlpcSendWaitReceivePort(Test->ConnectionPort, 0, NULL, NULL, &Request.Header, &Length, NULL, NULL);
    ok_hex(Status, STATUS_SUCCESS);
    Callback = Request;
    Callback.Cookie = CALLBACK_COOKIE;
    Length = sizeof(Test->Answered);
    Test->CallbackStatus = NtAlpcSendWaitReceivePort(Test->ServerPort, ALPC_MSGFLG_SYNC_REQUEST, &Callback.Header, NULL,
                                                     &Test->Answered.Header, &Length, NULL, NULL);
    Request.Cookie = REPLY_COOKIE;
    Test->ReplyStatus = NtAlpcSendWaitReceivePort(Test->ServerPort, ALPC_MSGFLG_REPLY_MESSAGE, &Request.Header, NULL,
                                                  NULL, NULL, NULL, NULL);

    Length = sizeof(Request);
    Status = NtAlpcSendWaitReceivePort(Test->ConnectionPort, 0, NULL, NULL, &Request.Header, &Length, NULL, NULL);
    ok_hex(Status, STATUS_SUCCESS);
    Request.Cookie = REPLY_COOKIE;
    Status = NtAlpcSendWaitReceivePort(Test->ServerPort, ALPC_MSGFLG_REPLY_MESSAGE, &Request.Header, NULL, NULL, NULL,
                                       NULL, NULL);
    ok_hex(Status, STATUS_SUCCESS);
    return 0;
}

static
VOID
TestCallbackAnswer(
    _In_ BOOLEAN LegacyAnswer,
    _In_ BOOLEAN OtherThread)
{
    static UNICODE_STRING PortName = RTL_CONSTANT_STRING(L"\\RPC Control\\NtdllApitestNtAlpcCallbackAnswer");
    NTSTATUS Status, OtherStatus = STATUS_SUCCESS;
    static REPLY_TEST Test;
    HANDLE Threads[2];

    RtlZeroMemory(&Test, sizeof(Test));
    Test.LegacyAnswer = LegacyAnswer;
    Status = AlpcTestCreateConnectedPorts(&PortName, 0, &Test.ConnectionPort, &Test.ServerPort, &Test.ClientPort);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Test.GotCallback = CreateEventW(NULL, TRUE, FALSE, NULL);
    Test.Answer = CreateEventW(NULL, TRUE, FALSE, NULL);
    Threads[0] = CreateThread(NULL, 0, RequestThread, &Test, 0, NULL);
    Threads[1] = CreateThread(NULL, 0, CallbackServerThread, &Test, 0, NULL);
    WaitForSingleObject(Test.GotCallback, INFINITE);
    if (OtherThread)
        OtherStatus = AnswerCallback(&Test);
    SetEvent(Test.Answer);
    WaitForMultipleObjects(2, Threads, TRUE, INFINITE);

    trace("legacy %u other %u: request 0x%lx cookie 0x%lx; other thread's answer 0x%lx, own answer 0x%lx; "
          "callback 0x%lx cookie 0x%lx; reply to the request 0x%lx; second request 0x%lx cookie 0x%lx\n",
          LegacyAnswer, OtherThread, Test.RequestStatus, Test.Callback.Cookie, OtherStatus, Test.AnswerStatus,
          Test.CallbackStatus, Test.Answered.Cookie, Test.ReplyStatus, Test.SecondStatus, Test.Second.Cookie);
    ok_hex(Test.RequestStatus, STATUS_SUCCESS);
    ok_eq_ulong(Test.Callback.Cookie, CALLBACK_COOKIE);
    ok_hex(Test.CallbackStatus, STATUS_SUCCESS);
    ok_eq_ulong(Test.Answered.Cookie, ANSWER_COOKIE);
    ok_hex(Test.ReplyStatus, STATUS_INVALID_MESSAGE);
    ok_hex(OtherStatus, STATUS_SUCCESS);
    if (!OtherThread)
        ok_hex(Test.AnswerStatus, STATUS_SUCCESS);
    else if (!LegacyAnswer)
        ok_hex(Test.AnswerStatus, STATUS_INVALID_MESSAGE);
    else
        ok(!NT_SUCCESS(Test.AnswerStatus), "a callback was answered twice\n");
    ok_hex(Test.SecondStatus, STATUS_SUCCESS);
    ok_eq_ulong(Test.Second.Cookie, REPLY_COOKIE);

    CloseHandle(Threads[0]);
    CloseHandle(Threads[1]);
    CloseHandle(Test.GotCallback);
    CloseHandle(Test.Answer);
    AlpcTestCloseConnectedPorts(Test.ConnectionPort, Test.ServerPort, Test.ClientPort);
}

START_TEST(NtAlpcCallback)
{
    TestCallbackAnswer(FALSE, FALSE);
    TestCallbackAnswer(TRUE, FALSE);
    TestCallbackAnswer(FALSE, TRUE);
    TestCallbackAnswer(TRUE, TRUE);
    TestConnectionCallback(FALSE);
    TestConnectionCallback(TRUE);
}
