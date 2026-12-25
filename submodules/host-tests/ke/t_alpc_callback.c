/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An ALPC callback goes to a request only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/alpc/alpcinit.c"
#include "ntos/alpc/alpcsend.c"
#include "ntos/alpc/alpclpc.c"
#include <hostrt.h>

#define MESSAGE_SIZE (ALPC_SMALL_MESSAGE_SIZE + 0x100)

static ALPC_PORT_DOMAIN Domain;
static ALPC_COMMUNICATION_INFO Info;
static ALPC_PORT ConnectionPort, ServerPort, ClientPort;
static EPROCESS Process;
static ETHREAD ServerThread, ClientThread;
static PKALPC_MESSAGE Request, Callback;

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
}

VOID NTAPI AlpcpReleaseMessageAttributes(PKALPC_MESSAGE Message)
{
}

static VOID RunAs(PETHREAD Thread)
{
    KeGetCurrentPrcb()->CurrentThread = &Thread->Tcb;
}

static VOID InitThread(PETHREAD Thread, ULONG_PTR Id)
{
    RtlZeroMemory(Thread, sizeof(*Thread));
    Thread->Cid.UniqueProcess = (HANDLE)4;
    Thread->Cid.UniqueThread = (HANDLE)Id;
    KeInitializeSemaphore(&Thread->AlpcWaitSemaphore, 0, 1);
    InitializeListHead(&Thread->AlpcWaitListEntry);
}

static VOID InitPort(PALPC_PORT Port, ULONG Type)
{
    RtlZeroMemory(Port, sizeof(*Port));
    Port->Flags = Type;
    Port->Domain = &Domain;
    Port->OwnerProcess = &Process;
    Port->MaxMessageLength = MESSAGE_SIZE;
    Port->CommunicationInfo = Type == ALPC_PORT_TYPE_CONNECTION ? NULL : &Info;
    InitializeListHead(&Port->MainQueue);
    InitializeListHead(&Port->PendingQueue);
    InitializeListHead(&Port->CanceledQueue);
    InitializeListHead(&Port->Waiters);
}

static VOID Setup(VOID)
{
    RtlZeroMemory(&Domain, sizeof(Domain));
    KeInitializeGuardedMutex(&Domain.Lock);
    InitializeListHead(&Domain.DeferredFreeList);
    InitializeListHead(&Domain.DeferredCommunicationList);
    Domain.ReferenceCount = 100;
    InitPort(&ConnectionPort, ALPC_PORT_TYPE_CONNECTION);
    InitPort(&ServerPort, ALPC_PORT_TYPE_SERVER);
    InitPort(&ClientPort, ALPC_PORT_TYPE_CLIENT);
    Info.ConnectionPort = &ConnectionPort;
    Info.ServerCommunicationPort = &ServerPort;
    Info.ClientCommunicationPort = &ClientPort;
    InitThread(&ServerThread, 8);
    InitThread(&ClientThread, 12);
    Request = Callback = NULL;
}

static VOID TestConnection(ULONG State)
{
    PORT_MESSAGE Header;
    NTSTATUS Status;

    Setup();
    Request = AlpcpAllocateMessage(MESSAGE_SIZE, &ConnectionPort);
    AlpcpSetMessageSenderPort(Request, &ClientPort);
    Request->PortMessage.MessageId = 0x40;
    Request->State = State | ALPC_MSG_STATE_CONNECTION | ALPC_MSG_STATE_SYNC;
    Request->OwnerPort = &ConnectionPort;
    Request->WaitingThread = &ClientThread;
    Request->ServerThread = &ServerThread;
    ClientThread.AlpcMessage = Request;
    AlpcpMakePending(&ConnectionPort, Request);
    Callback = AlpcpAllocateMessage(MESSAGE_SIZE, &ConnectionPort);
    Header = Request->PortMessage;
    RunAs(&ServerThread);
    Status = AlpcpDeliverCallbackMessage(&ConnectionPort, Callback, &Header, STATUS_INVALID_MESSAGE);
    HOST_CHECK_MSG(Status == STATUS_INVALID_MESSAGE, "a connection request was called back: 0x%x", (unsigned)Status);
    HOST_CHECK_MSG(ClientThread.AlpcMessage == Request && !KeReadStateSemaphore(&ClientThread.AlpcWaitSemaphore),
                   "the thread that connects was woken by a callback");
    HOST_CHECK_MSG(!Request->ActiveCallback && ConnectionPort.PendingQueueLength == 1 && ClientPort.PendingQueueLength == 0,
                   "the callback of a connection request was queued");
}

int main(void)
{
    ExInitializePagedLookasideList(&AlpcpSmallMessageLookaside, NULL, NULL, 0,
                                   FIELD_OFFSET(KALPC_MESSAGE, PortMessage) + ALPC_SMALL_MESSAGE_SIZE, 'McpA', 0);
    TestConnection(0);
    TestConnection(ALPC_MSG_STATE_LPC_MODE);
    return HOST_CHECK_DONE();
}
