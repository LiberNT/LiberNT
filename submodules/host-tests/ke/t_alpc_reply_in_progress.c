/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An ALPC message whose reply is being written is left to its replier, which alone frees it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/alpc/alpcinit.c"
#include "ntos/alpc/alpcsend.c"
#include <hostrt.h>
#include <stdlib.h>

static ALPC_PORT_DOMAIN Domain;
static ALPC_PORT ServerPort;
static KALPC_MESSAGE Request, Parent;
static NTSTATUS WaitResult;
static int RequestFrees;

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    return WaitResult;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object,
                                         POBJECT_HANDLE_INFORMATION HandleInformation)
{
    *Object = &ServerPort;
    return STATUS_SUCCESS;
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    if (P == &Request)
        RequestFrees++;
    else if (P != &Parent)
        free(P);
}

VOID NTAPI AlpcpReleaseMessageAttributes(PKALPC_MESSAGE Message)
{
}

static VOID InitMessage(PKALPC_MESSAGE Message)
{
    RtlZeroMemory(Message, sizeof(*Message));
    InitializeListHead(&Message->Entry);
    InitializeListHead(&Message->CanceledEntry);
    InitializeListHead(&Message->DeferredFreeEntry);
    Message->AllocatedLength = ALPC_SMALL_MESSAGE_SIZE + 1;
    Message->Domain = &Domain;
}

/* The server's request is pending, or its reply has taken it off the queue and is being written with the port lock dropped */
static VOID Setup(BOOLEAN ReplyInProgress)
{
    PETHREAD Waiter = PsGetCurrentThread();

    RtlZeroMemory(&Domain, sizeof(Domain));
    KeInitializeGuardedMutex(&Domain.Lock);
    InitializeListHead(&Domain.DeferredFreeList);
    InitializeListHead(&Domain.DeferredCommunicationList);
    Domain.ReferenceCount = 100;
    RtlZeroMemory(&ServerPort, sizeof(ServerPort));
    ServerPort.Flags = ALPC_PORT_TYPE_SERVER;
    ServerPort.Domain = &Domain;
    InitializeListHead(&ServerPort.MainQueue);
    InitializeListHead(&ServerPort.PendingQueue);
    InitializeListHead(&ServerPort.CanceledQueue);
    InitMessage(&Request);
    Request.QueuePort = &ServerPort;
    Request.PortMessage.MessageId = 0x40;
    Request.Attributes.ServerContext = (PVOID)0x1111;
    Request.WaitingThread = Waiter;
    KeInitializeSemaphore(&Waiter->AlpcWaitSemaphore, 0, 1);
    Waiter->AlpcMessage = &Request;
    if (ReplyInProgress)
    {
        Request.State = ALPC_MSG_STATE_REPLY_IN_PROGRESS;
    }
    else
    {
        Request.State = ALPC_MSG_STATE_PENDING;
        InsertTailList(&ServerPort.PendingQueue, &Request.Entry);
        ServerPort.PendingQueueLength = 1;
    }
    RequestFrees = 0;
}

/* What AlpcpReplyToMessage does once it holds the port lock again */
static VOID ReplierFinishes(VOID)
{
    Request.State &= ~ALPC_MSG_STATE_REPLY_IN_PROGRESS;
    if (Request.State & ALPC_MSG_STATE_CANCELED)
        AlpcpCompleteWithStatus(&Request, ALPC_MSG_STATE_CANCELED | ALPC_MSG_STATE_DISCONNECTED, STATUS_MESSAGE_LOST);
}

static NTSTATUS ClientGivesUp(VOID)
{
    WaitResult = STATUS_TIMEOUT;
    return AlpcpWaitForReply(&Request, KernelMode, FALSE, NULL, NULL);
}

static VOID ParentCompletes(BOOLEAN ReplyInProgress)
{
    Setup(ReplyInProgress);
    InitMessage(&Parent);
    Parent.ActiveCallback = &Request;
    Request.CallbackParent = &Parent;
    AlpcpCompleteWithStatus(&Parent, ALPC_MSG_STATE_CANCELED, STATUS_MESSAGE_LOST);
}

static NTSTATUS Cancel(VOID)
{
    ALPC_CONTEXT_ATTR Context = { 0 };

    Context.MessageId = 0x40;
    Context.MessageContext = (PVOID)0x2222;
    return NtAlpcCancelMessage(NULL, ALPC_CANCELFLG_NO_CONTEXT_CHECK, &Context);
}

int main(void)
{
    NTSTATUS Status;
    int During;

    ExInitializePagedLookasideList(&AlpcpSmallMessageLookaside, NULL, NULL, 0,
                                   FIELD_OFFSET(KALPC_MESSAGE, PortMessage) + ALPC_SMALL_MESSAGE_SIZE, 'McpA', 0);
    Setup(FALSE);
    Status = ClientGivesUp();
    AlpcpCompleteWithStatus(&Request, ALPC_MSG_STATE_CANCELED | ALPC_MSG_STATE_DISCONNECTED, STATUS_PORT_DISCONNECTED);
    HOST_CHECK_MSG(Status == STATUS_TIMEOUT && RequestFrees == 1 && IsListEmpty(&ServerPort.CanceledQueue) && !Domain.Lock.Owner,
                   "the rundown of a pending request its client gave up on did not free it");

    Setup(TRUE);
    Status = ClientGivesUp();
    AlpcpCompleteWithStatus(&Request, ALPC_MSG_STATE_CANCELED | ALPC_MSG_STATE_DISCONNECTED, STATUS_PORT_DISCONNECTED);
    During = RequestFrees;
    ReplierFinishes();
    HOST_CHECK_MSG(Status == STATUS_TIMEOUT && During == 0 && RequestFrees == 1 && IsListEmpty(&ServerPort.CanceledQueue),
                   "the port rundown freed a request whose reply was being written, and the replier freed it again");

    ParentCompletes(FALSE);
    WaitResult = STATUS_SUCCESS;
    Status = AlpcpWaitForReply(&Request, KernelMode, FALSE, NULL, NULL);
    HOST_CHECK_MSG(Status == STATUS_MESSAGE_LOST && RequestFrees == 1 && !Request.WaitingThread &&
                   !PsGetCurrentThread()->AlpcMessage && !Domain.Lock.Owner,
                   "the waiter of a callback canceled with its parent did not free it");

    ParentCompletes(TRUE);
    WaitResult = STATUS_SUCCESS;
    Status = AlpcpWaitForReply(&Request, KernelMode, FALSE, NULL, NULL);
    During = RequestFrees;
    ReplierFinishes();
    HOST_CHECK_MSG(Status == STATUS_MESSAGE_LOST && During == 0 && RequestFrees == 1,
                   "the waiter freed a callback whose reply was being written, and the replier freed it again");

    Setup(FALSE);
    ClientGivesUp();
    Status = Cancel();
    HOST_CHECK_MSG(Status == STATUS_CONTEXT_MISMATCH && !Domain.Lock.Owner,
                   "the cancel of a canceled request with another context did not report the mismatch");

    Setup(TRUE);
    ClientGivesUp();
    Status = Cancel();
    HOST_CHECK_MSG(Status == STATUS_REQUEST_CANCELED && RequestFrees == 0 && !Domain.Lock.Owner,
                   "the cancel of a request whose reply was being written was answered from the attributes the reply replaces");
    return HOST_CHECK_DONE();
}
