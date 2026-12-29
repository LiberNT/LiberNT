/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An ALPC callback goes to a request only, and nobody answers it before its receiver has it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/alpc/alpcinit.c"
#include "ntos/alpc/alpcsend.c"
#include "ntos/alpc/alpclpc.c"
#include <hostrt.h>
#include <stdlib.h>

#define MESSAGE_SIZE (ALPC_SMALL_MESSAGE_SIZE + 0x100)

static ALPC_PORT_DOMAIN Domain;
static ALPC_COMMUNICATION_INFO Info;
static ALPC_PORT ConnectionPort, ServerPort, ClientPort;
static EPROCESS Process;
static ETHREAD ServerThread, ClientThread, OtherThread;
static PKALPC_MESSAGE Request, Callback;
static PVOID Freed[8];
static int FreeCount;
static VOID (*WhileWaiting)(VOID);
static VOID (*WhileCopying)(VOID);
static NTSTATUS CallbackStatus, EarlyStatus, CopyStatus;
static BOOLEAN LegacyAnswer;

VOID FASTCALL KiSignalAlpcMessage(PETHREAD Receiver)
{
    HOST_CHECK(Receiver == &ClientThread || Receiver == &ServerThread);
    HOST_CHECK(KeReadStateSemaphore(&Receiver->AlpcWaitSemaphore) == 0);
    KeReleaseSemaphore(&Receiver->AlpcWaitSemaphore, SEMAPHORE_INCREMENT, 1, FALSE);
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    if (Tag == 'McpA' && FreeCount < 8)
        Freed[FreeCount++] = P;
}

VOID NTAPI AlpcpReleaseMessageAttributes(PKALPC_MESSAGE Message)
{
}

NTSTATUS NTAPI AlpcpCaptureAttributes(PALPC_MESSAGE_ATTRIBUTES Attributes, KPROCESSOR_MODE PreviousMode,
                                      PALPC_MESSAGE_ATTRIBUTES *Captured)
{
    *Captured = Attributes;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI AlpcpCaptureSendAttributes(PALPC_PORT Port, PKALPC_MESSAGE Message, PALPC_MESSAGE_ATTRIBUTES SendAttributes,
                                          KPROCESSOR_MODE PreviousMode)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI AlpcpExposeReceiveAttributes(PALPC_PORT Port, PKALPC_MESSAGE Message, PALPC_MESSAGE_ATTRIBUTES Attributes,
                                            PALPC_MESSAGE_ATTRIBUTES UserAttributes, KPROCESSOR_MODE PreviousMode)
{
    if (WhileCopying)
        WhileCopying();
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI AlpcpQueueCompletionListMessage(PALPC_PORT Port, PKALPC_MESSAGE Message)
{
    return FALSE;
}

static BOOLEAN IsFreed(PVOID Message)
{
    int i;

    for (i = 0; i < FreeCount; i++)
    {
        if (Freed[i] == Message)
            return TRUE;
    }
    return FALSE;
}

static VOID RunAs(PETHREAD Thread)
{
    KeGetCurrentPrcb()->CurrentThread = &Thread->Tcb;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    VOID (*Meanwhile)(VOID) = WhileWaiting;

    WhileWaiting = NULL;
    if (!Meanwhile)
    {
        HOST_CHECK_MSG(FALSE, "the client waits for a request that was %s", IsFreed(Request) ? "freed" : "called back");
        exit(HOST_CHECK_DONE());
    }
    Meanwhile();
    RunAs(&ClientThread);
    return STATUS_SUCCESS;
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

static VOID ReleaseMessages(VOID)
{
    if (Request)
        ExFreePool(Request);
    if (Callback)
        ExFreePool(Callback);
    Request = Callback = NULL;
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
    InitThread(&OtherThread, 16);
    FreeCount = 0;
    WhileWaiting = WhileCopying = NULL;
}

static NTSTATUS Answer(PETHREAD Thread)
{
    PETHREAD Previous = PsGetCurrentThread();
    PORT_MESSAGE Header = Callback->PortMessage;
    NTSTATUS Status;

    RunAs(Thread);
    Header.u1.s1.DataLength = 0;
    Header.u1.s1.TotalLength = sizeof(Header);
    Header.u2.ZeroInit = 0;
    if (LegacyAnswer)
        Status = NtReplyPort(&ClientPort, &Header);
    else
        Status = AlpcpReplyToMessage(&ClientPort, &Header, &Header + 1, NULL, KernelMode, TRUE, NULL);
    RunAs(Previous);
    return Status;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object,
                                         POBJECT_HANDLE_INFORMATION HandleInformation)
{
    *Object = Handle;
    return STATUS_SUCCESS;
}

/* The server receives the message and calls the client back; another thread of the client answers before the client runs */
static VOID ServerCallsBack(VOID)
{
    PORT_MESSAGE Header;

    RunAs(&ServerThread);
    CallbackStatus = AlpcpWaitForMessage(&ConnectionPort, KernelMode, FALSE, NULL, &Request);
    AlpcpAcquirePortLock(&ConnectionPort);
    AlpcpMakePending(&ConnectionPort, Request);
    Request->ServerThread = &ServerThread;
    AlpcpReleasePortLock(&ConnectionPort);
    Header = Request->PortMessage;
    Callback = AlpcpAllocateMessage(MESSAGE_SIZE, &ServerPort);
    Callback->PortMessage.u1.s1.TotalLength = sizeof(PORT_MESSAGE);
    AlpcpSetMessageSenderPort(Callback, &ServerPort);
    CallbackStatus = AlpcpDeliverCallbackMessage(&ServerPort, Callback, &Header, STATUS_INVALID_MESSAGE);
    EarlyStatus = Answer(&OtherThread);
}

static VOID AnswerDuringCopy(VOID)
{
    CopyStatus = Answer(&OtherThread);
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

static VOID TestAnswer(BOOLEAN LegacyRequest, BOOLEAN Legacy, PETHREAD Answerer)
{
    NTSTATUS Status, Mismatch = Legacy ? STATUS_REPLY_MESSAGE_MISMATCH : STATUS_INVALID_MESSAGE;
    ALPC_MESSAGE_ATTRIBUTES Attributes = { 0 };
    UCHAR Buffer[MESSAGE_SIZE] = { 0 };
    PORT_MESSAGE Header = { 0 };
    SIZE_T Length = sizeof(Buffer);

    Setup();
    LegacyAnswer = Legacy;
    WhileWaiting = ServerCallsBack;
    CopyStatus = Mismatch;
    Header.u1.s1.TotalLength = sizeof(Header);
    RunAs(&ClientThread);
    if (LegacyRequest)
    {
        Status = AlpcpLegacyRequestWaitReply(&ClientPort, &Header, (PPORT_MESSAGE)Buffer, KernelMode, KernelMode);
    }
    else
    {
        WhileCopying = AnswerDuringCopy;
        Status = AlpcpSendWaitReceivePort(&ClientPort, ALPC_MSGFLG_SYNC_REQUEST, &Header, NULL, (PPORT_MESSAGE)Buffer, &Length,
                                          &Attributes, NULL, KernelMode);
    }
    HOST_CHECK_MSG(CallbackStatus == STATUS_SUCCESS, "the callback was not delivered: 0x%x", (unsigned)CallbackStatus);
    HOST_CHECK_MSG(EarlyStatus == Mismatch && CopyStatus == Mismatch,
                   "request %d answer %d: a callback was answered before the client had it: 0x%x, 0x%x", LegacyRequest, Legacy,
                   (unsigned)EarlyStatus, (unsigned)CopyStatus);
    if (EarlyStatus != Mismatch || CopyStatus != Mismatch)
        return;
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && ((PPORT_MESSAGE)Buffer)->CallbackId == Callback->PortMessage.CallbackId,
                   "request %d: the client did not get the callback: 0x%x", LegacyRequest, (unsigned)Status);

    Status = Answer(Answerer);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && (Callback->State & ALPC_MSG_STATE_REPLIED) &&
                   KeReadStateSemaphore(&ServerThread.AlpcWaitSemaphore) == 1,
                   "request %d answer %d: the callback was not answered: 0x%x", LegacyRequest, Legacy, (unsigned)Status);
    HOST_CHECK_MSG(!ClientThread.AlpcMessage,
                   "request %d answer %d: the client still refers to a message that others free", LegacyRequest, Legacy);
    HOST_CHECK_MSG(IsFreed(Request) && !IsFreed(Callback) && !ConnectionPort.PendingQueueLength,
                   "request %d answer %d: the request the client no longer waits for was kept", LegacyRequest, Legacy);
}

static VOID ServerAnswersRequest(VOID)
{
    PORT_MESSAGE Header = Request->PortMessage;

    RunAs(&ServerThread);
    Header.u1.s1.DataLength = 0;
    Header.u1.s1.TotalLength = sizeof(Header);
    CallbackStatus = AlpcpReplyToMessage(&ServerPort, &Header, &Header + 1, NULL, KernelMode, TRUE, NULL);
}

/* The client answers the callback and goes on waiting for the reply to its request in one call */
static VOID TestAnswerAndWait(VOID)
{
    UCHAR Buffer[MESSAGE_SIZE] = { 0 };
    PORT_MESSAGE Header = { 0 };
    PORT_MESSAGE *Reply = (PPORT_MESSAGE)Buffer;
    NTSTATUS Status;

    Setup();
    LegacyAnswer = TRUE;
    WhileWaiting = ServerCallsBack;
    Header.u1.s1.TotalLength = sizeof(Header);
    RunAs(&ClientThread);
    Status = AlpcpLegacyRequestWaitReply(&ClientPort, &Header, Reply, KernelMode, KernelMode);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Reply->CallbackId == Callback->PortMessage.CallbackId,
                   "the client did not get the callback: 0x%x", (unsigned)Status);
    Reply->u2.ZeroInit = 0;
    WhileWaiting = ServerAnswersRequest;
    Status = NtReplyWaitReplyPort(&ClientPort, Reply);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && CallbackStatus == STATUS_SUCCESS && Reply->u2.s2.Type == LPC_REPLY &&
                   !Reply->CallbackId, "the client did not get the reply to its request: 0x%x, 0x%x", (unsigned)Status,
                   (unsigned)CallbackStatus);
    HOST_CHECK_MSG(IsFreed(Request) && !IsFreed(Callback) && !ClientThread.AlpcMessage,
                   "the request was kept or the client still refers to it");
}

int main(void)
{
    int Case;

    ExInitializePagedLookasideList(&AlpcpSmallMessageLookaside, NULL, NULL, 0,
                                   FIELD_OFFSET(KALPC_MESSAGE, PortMessage) + ALPC_SMALL_MESSAGE_SIZE, 'McpA', 0);
    TestConnection(0);
    ReleaseMessages();
    TestConnection(ALPC_MSG_STATE_LPC_MODE);
    ReleaseMessages();
    for (Case = 0; Case < 8; Case++)
    {
        TestAnswer(Case & 1, (Case >> 1) & 1, (Case & 4) ? &OtherThread : &ClientThread);
        ReleaseMessages();
    }
    TestAnswerAndWait();
    ReleaseMessages();
    return HOST_CHECK_DONE();
}
