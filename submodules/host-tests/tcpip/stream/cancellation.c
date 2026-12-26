/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deterministic TCP request cancellation and completion interleavings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "test.h"

static PIO_WORKITEM Work;
static PIRP Marked;

static void IoMarkIrpPending(PIRP Irp)
{
    ASSERT(Level == DISPATCH_LEVEL);
    ASSERT(!Marked);
    Marked = Irp;
}
typedef struct { BOOLEAN CancelIrps; } TRANSPORT_CONTEXT, *PTRANSPORT_CONTEXT;
typedef struct { PTRANSPORT_CONTEXT FsContext; } TEST_FILE;
static TRANSPORT_CONTEXT Transport;
static TEST_FILE File = {&Transport};
static struct { TEST_FILE *FileObject; } Stack = {&File};
#define IoGetCurrentIrpStackLocation(irp) (&Stack)

static PDRIVER_CANCEL IoSetCancelRoutine(PIRP Irp, PDRIVER_CANCEL Routine)
{
    PDRIVER_CANCEL Previous = Irp->CancelRoutine;

    ASSERT(Level == DISPATCH_LEVEL);
    Irp->CancelRoutine = Routine;
    return Previous;
}

static void Complete(PVOID Context, NTSTATUS Status, ULONG Count)
{
    PIRP Irp = Context;

    ASSERT(Level == PASSIVE_LEVEL);
    ASSERT(!Irp->Completions);
    ASSERT(!Irp->CancelRoutine);
    Irp->Status = Status;
    Irp->Bytes = Count;
    ++Irp->Completions;
}

static int tcpip_try_callback(void (*Callback)(PVOID), PVOID Context)
{
    Callback(Context);
    return ERR_OK;
}

#include "requests.c"

static void Cancel(PIRP Irp)
{
    PDRIVER_CANCEL Callback;

    Level = DISPATCH_LEVEL;
    Irp->Cancel = TRUE;
    Irp->CancelIrql = Level;
    Callback = IoSetCancelRoutine(Irp, NULL);
    ASSERT(Callback);
    Callback(NULL, Irp);
    ASSERT(Level == DISPATCH_LEVEL);
    Level = PASSIVE_LEVEL;
}

static void RunWorker(void)
{
    PIO_WORKITEM Item = Work;

    ASSERT(Item);
    Work = NULL;
    Item->Callback(NULL, Item->Context);
    ASSERT(!Work);
}

static PSTREAM_REQUEST Post(PCONNECTION_ENDPOINT Owner, PCONNECTION_ENDPOINT Endpoint, PLIST_ENTRY Head, PIRP Irp)
{
    PSTREAM_REQUEST Request = StreamRequest(Owner, Complete, Irp);
    NTSTATUS Status;

    ASSERT(Request);
    LockObject(Endpoint);
    Status = StreamQueue(Endpoint, Head, Request);
    UnlockObject(Endpoint);
    if (Status == STATUS_CANCELLED)
    {
        ASSERT(!Marked);
        StreamDiscard(Request);
        return NULL;
    }
    ASSERT(Status == STATUS_PENDING);
    ASSERT(Marked == Irp);
    Marked = NULL;
    return Request;
}

int main(void)
{
    CONNECTION_ENDPOINT Socket = {0}, Listener = {0};
    IRP Closing = {0};
    IRP A = {0}, B = {0}, C = {0}, D = {0}, E = {0};
    PSTREAM_REQUEST First, Request;

    InitializeListHead(&Socket.ReceiveRequest);
    InitializeListHead(&Listener.ListenRequest);
    InitializeListHead(&Socket.ConnectRequest);
    InitializeListHead(&Socket.ShutdownRequest);
    A.Tail.Overlay.DriverContext[0] = &A;
    First = Post(&Socket, &Listener, &Listener.ListenRequest, &A);
    Post(&Socket, &Listener, &Listener.ListenRequest, &B);
    Cancel(&B);
    ASSERT(!B.Completions);
    RunWorker();
    ASSERT(B.Status == STATUS_CANCELLED && B.Completions == 1);
    ASSERT(Listener.ListenRequest.Flink == &First->Link);
    ASSERT(Listener.ListenRequest.Blink == &First->Link);
    ASSERT(!A.Completions);
    LockObject(&Listener);
    StreamFlush(&Listener.ListenRequest, STATUS_SUCCESS);
    UnlockObject(&Listener);
    RunWorker();
    ASSERT(A.Completions == 1 && A.Status == STATUS_SUCCESS);
    ASSERT(A.Tail.Overlay.DriverContext[0] == &A);

    InitializeListHead(&Socket.ListenRequest);
    Post(&Socket, &Listener, &Listener.ListenRequest, &Closing);
    StreamCancelListens(&Listener, &Socket);
    LockObject(&Socket);
    StreamFlush(&Socket.ListenRequest, STATUS_CANCELLED);
    UnlockObject(&Socket);
    ASSERT(IsListEmpty(&Listener.ListenRequest));
    RunWorker();
    ASSERT(Closing.Completions == 1 && Closing.Status == STATUS_CANCELLED);

    Post(&Socket, &Socket, &Socket.ReceiveRequest, &C);
    Cancel(&C);
    RunWorker();
    ASSERT(C.Status == STATUS_CANCELLED && C.Completions == 1);
    ASSERT(IsListEmpty(&Socket.ReceiveRequest));

    Request = Post(&Socket, &Socket, &Socket.ReceiveRequest, &D);
    Cancel(&D);
    LockObject(&Socket);
    RemoveEntryList(&Request->Link);
    StreamFinish(Request, STATUS_SUCCESS, 17);
    UnlockObject(&Socket);
    RunWorker();
    ASSERT(D.Status == STATUS_SUCCESS && D.Bytes == 17 && D.Completions == 1);
    ASSERT(IsListEmpty(&Socket.ReceiveRequest));

    Transport.CancelIrps = TRUE;
    Request = Post(&Socket, &Socket, &Socket.ReceiveRequest, &E);
    ASSERT(!Request && !E.CancelRoutine && IsListEmpty(&Socket.ReceiveRequest));
    Transport.CancelIrps = FALSE;
    E.Cancel = TRUE;
    Request = Post(&Socket, &Socket, &Socket.ConnectRequest, &E);
    ASSERT(!Request && !E.CancelRoutine && IsListEmpty(&Socket.ConnectRequest));
    Request = Post(&Socket, &Socket, &Socket.ShutdownRequest, &E);
    ASSERT(!Request && !E.CancelRoutine && IsListEmpty(&Socket.ShutdownRequest));
    ASSERT(!Work && !Listener.Refs && !Socket.Refs);
    return 0;
}
