/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deterministic TCP request cancellation and completion interleavings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/tcpip/ip/stream/requests.c"
#include <hostrt.h>

typedef struct
{
    PIRP Irp;
    ULONG Completions, Bytes;
    NTSTATUS Status;
} CALL;

PDEVICE_OBJECT TCPDeviceObject;
static CALL Calls[6];
static TRANSPORT_CONTEXT Transport;
static FILE_OBJECT File = {.FsContext = &Transport};

BOOLEAN LibTCPCoreHeld(void) { return TRUE; }

err_t tcpip_try_callback(tcpip_callback_fn Callback, void *Context)
{
    Callback(Context);
    return ERR_OK;
}

static VOID Complete(PVOID Context, NTSTATUS Status, ULONG Count)
{
    PIRP Irp = Context;
    CALL *Call = Calls;

    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    while (Call->Irp != Irp)
        ++Call;
    HOST_CHECK(!Call->Completions);
    HOST_CHECK(!Irp->CancelRoutine);
    Call->Status = Status;
    Call->Bytes = Count;
    ++Call->Completions;
}

static VOID LastReference(PVOID Object) { HostFail("the last reference of endpoint %p is gone", Object); }

static VOID Open(PCONNECTION_ENDPOINT Endpoint)
{
    Endpoint->RefCount = 1;
    Endpoint->Free = LastReference;
    ExInitializeResourceLite(&Endpoint->Resource);
    InitializeListHead(&Endpoint->ReceiveRequest);
    InitializeListHead(&Endpoint->ListenRequest);
    InitializeListHead(&Endpoint->ConnectRequest);
    InitializeListHead(&Endpoint->ShutdownRequest);
}

static void Cancel(CALL *Call)
{
    HOST_CHECK(IoCancelIrp(Call->Irp));
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
}

static void RunWorker(void)
{
    HOST_CHECK(HostRunWorkItems() == 1);
    HOST_CHECK(!HostQueuedWorkItems());
}

static PSTREAM_REQUEST Post(PCONNECTION_ENDPOINT Owner, PCONNECTION_ENDPOINT Endpoint, PLIST_ENTRY Head, CALL *Call)
{
    PSTREAM_REQUEST Request = StreamRequest(Owner, Complete, Call->Irp);
    NTSTATUS Status;

    HOST_CHECK(Request);
    LockObject(Endpoint);
    Status = StreamQueue(Endpoint, Head, Request);
    UnlockObject(Endpoint);
    if (Status == STATUS_CANCELLED)
    {
        HOST_CHECK(!(IoGetCurrentIrpStackLocation(Call->Irp)->Control & SL_PENDING_RETURNED));
        StreamDiscard(Request);
        return NULL;
    }
    HOST_CHECK(Status == STATUS_PENDING);
    HOST_CHECK(IoGetCurrentIrpStackLocation(Call->Irp)->Control & SL_PENDING_RETURNED);
    return Request;
}

int main(void)
{
    static CONNECTION_ENDPOINT Socket, Listener;
    CALL *A = &Calls[0], *B = &Calls[1], *C = &Calls[2], *D = &Calls[3], *E = &Calls[4], *Closing = &Calls[5];
    PSTREAM_REQUEST First, Request;

    Open(&Socket);
    Open(&Listener);
    for (unsigned i = 0; i < RTL_NUMBER_OF(Calls); ++i)
    {
        Calls[i].Irp = HostAllocateIrp(1);
        IoGetCurrentIrpStackLocation(Calls[i].Irp)->FileObject = &File;
    }
    A->Irp->Tail.Overlay.DriverContext[0] = A;
    First = Post(&Socket, &Listener, &Listener.ListenRequest, A);
    Post(&Socket, &Listener, &Listener.ListenRequest, B);
    Cancel(B);
    HOST_CHECK(!B->Completions);
    RunWorker();
    HOST_CHECK(B->Status == STATUS_CANCELLED && B->Completions == 1);
    HOST_CHECK(Listener.ListenRequest.Flink == &First->Link);
    HOST_CHECK(Listener.ListenRequest.Blink == &First->Link);
    HOST_CHECK(!A->Completions);
    LockObject(&Listener);
    StreamFlush(&Listener.ListenRequest, STATUS_SUCCESS);
    UnlockObject(&Listener);
    RunWorker();
    HOST_CHECK(A->Completions == 1 && A->Status == STATUS_SUCCESS);
    HOST_CHECK(A->Irp->Tail.Overlay.DriverContext[0] == A);

    InitializeListHead(&Socket.ListenRequest);
    Post(&Socket, &Listener, &Listener.ListenRequest, Closing);
    StreamCancelListens(&Listener, &Socket);
    LockObject(&Socket);
    StreamFlush(&Socket.ListenRequest, STATUS_CANCELLED);
    UnlockObject(&Socket);
    HOST_CHECK(IsListEmpty(&Listener.ListenRequest));
    RunWorker();
    HOST_CHECK(Closing->Completions == 1 && Closing->Status == STATUS_CANCELLED);

    Post(&Socket, &Socket, &Socket.ReceiveRequest, C);
    Cancel(C);
    RunWorker();
    HOST_CHECK(C->Status == STATUS_CANCELLED && C->Completions == 1);
    HOST_CHECK(IsListEmpty(&Socket.ReceiveRequest));

    Request = Post(&Socket, &Socket, &Socket.ReceiveRequest, D);
    Cancel(D);
    LockObject(&Socket);
    RemoveEntryList(&Request->Link);
    StreamFinish(Request, STATUS_SUCCESS, 17);
    UnlockObject(&Socket);
    RunWorker();
    HOST_CHECK(D->Status == STATUS_SUCCESS && D->Bytes == 17 && D->Completions == 1);
    HOST_CHECK(IsListEmpty(&Socket.ReceiveRequest));

    Transport.CancelIrps = TRUE;
    Request = Post(&Socket, &Socket, &Socket.ReceiveRequest, E);
    HOST_CHECK(!Request && !E->Irp->CancelRoutine && IsListEmpty(&Socket.ReceiveRequest));
    Transport.CancelIrps = FALSE;
    E->Irp->Cancel = TRUE;
    Request = Post(&Socket, &Socket, &Socket.ConnectRequest, E);
    HOST_CHECK(!Request && !E->Irp->CancelRoutine && IsListEmpty(&Socket.ConnectRequest));
    Request = Post(&Socket, &Socket, &Socket.ShutdownRequest, E);
    HOST_CHECK(!Request && !E->Irp->CancelRoutine && IsListEmpty(&Socket.ShutdownRequest));
    HOST_CHECK(!HostQueuedWorkItems() && Listener.RefCount == 1 && Socket.RefCount == 1);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
