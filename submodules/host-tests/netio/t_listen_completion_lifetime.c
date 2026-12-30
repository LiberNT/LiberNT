/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ListenComplete must not touch the listen socket after dropping its last reference
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * StartListening pins the listen socket with one reference for the listen IRP.
 * When the completion cannot forward the connection to the accept-event path
 * (cancellation during WskCloseSocket is the field case), ListenComplete drops
 * that reference. The requeue for the next incoming connection writes the
 * start-listen event inside the socket, so it must happen while the IRP
 * reference is still held: afterwards the object may be destroyed and the
 * write is a use-after-free. This fixture drops the final reference for real;
 * the unfixed ordering is caught by AddressSanitizer as a heap-use-after-free
 * on every run.
 */

#include <ntifs.h>
#include <netiodef.h>
#include <ws2def.h>
#include <wsk.h>
#include <ndis.h>
#include <tdi.h>
#include <tcpioctl.h>
#include <tdikrnl.h>
#include <tdiinfo.h>
#include <tdi_proto.h>
#include <tdiconn.h>

#define TAG_NETIO 'OIEN'
#ifndef TAG_AFD_TDI_CONNECTION_INFORMATION
#define TAG_AFD_TDI_CONNECTION_INFORMATION 'cTfA'
#endif
#define AFD_SHARE_UNIQUE    0x0L
#define AFD_SHARE_REUSE     0x1L
#define AFD_SHARE_WILDCARD  0x2L
#define AFD_SHARE_EXCLUSIVE 0x3L
#define FUNCTION_TRACE do { } while (0)

/* Forward declarations the extraction normally carries inside netio.c */
typedef struct _WSK_SOCKET_INTERNAL WSK_SOCKET_INTERNAL, *PWSK_SOCKET_INTERNAL;
VOID DereferenceSocket(PWSK_SOCKET_INTERNAL Socket);
VOID EndStreamPacket(PWSK_SOCKET_INTERNAL Socket);
static VOID NTAPI ListenEventWorker(_In_ PVOID Context);

#include "netio_listen_code.h"
#include <hostrt.h>

/* Path A is never exercised here, but the extracted completion names the worker */
static VOID NTAPI ListenEventWorker(_In_ PVOID Context)
{
    (void)Context;
    HostFail("ListenEventWorker must not run in the teardown path");
}

/* The extracted code closes the sockets through the driver-internal helper;
 * the fixture models the reference destruction the helper performs on the
 * final drop. */
/* KeSetEvent is overridden here, not for its behavior but so the write it
 * performs is compiled in this instrumented translation unit: the host
 * runtime objects are built without AddressSanitizer, so a use-after-free
 * write inside the library KeSetEvent would go undetected. Same semantics. */
LONG NTAPI KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    (void)Increment;
    (void)Wait;
    return __atomic_exchange_n(&Event->Header.SignalState, 1, __ATOMIC_SEQ_CST);
}

VOID DereferenceSocket(PWSK_SOCKET_INTERNAL Socket)
{
    HOST_CHECK(Socket->RefCount > 0);
    if (InterlockedDecrement(&Socket->RefCount) == 0)
        ExFreePoolWithTag(Socket, TAG_NETIO);
}

VOID EndStreamPacket(PWSK_SOCKET_INTERNAL Socket)
{
    DereferenceSocket(Socket);
}

VOID ReferenceSocket(PWSK_SOCKET_INTERNAL Socket)
{
    InterlockedIncrement(&Socket->RefCount);
}

static PWSK_SOCKET_INTERNAL NewSocket(void)
{
    PWSK_SOCKET_INTERNAL Socket = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Socket), TAG_NETIO);
    HOST_CHECK(Socket != NULL);
    return Socket;
}

int main(void)
{
    PWSK_SOCKET_INTERNAL ListenSocket = NewSocket();
    PWSK_SOCKET_INTERNAL AcceptSocket = NewSocket();
    PLISTEN_CONTEXT ListenContext = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*ListenContext), TAG_NETIO);
    PIRP Irp = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Irp), TAG_NETIO);

    HOST_CHECK(ListenContext != NULL && Irp != NULL);

    /* The connection-information blocks the completion frees */
    ListenContext->RequestConnectionInfo = ExAllocatePoolZero(NonPagedPoolNx, 64, TAG_AFD_TDI_CONNECTION_INFORMATION);
    ListenContext->ReturnConnectionInfo = ExAllocatePoolZero(NonPagedPoolNx, 64, TAG_AFD_TDI_CONNECTION_INFORMATION);
    ListenContext->ListenSocket = ListenSocket;
    ListenContext->AcceptSocket = AcceptSocket;

    /* No accept-event consumer: CallbackMask without WSK_EVENT_ACCEPT forces
     * the completion into the teardown path, as during close/cancellation. */
    ListenSocket->CallbackMask = 0;
    ListenSocket->ListenIrp = Irp;
    ListenSocket->RefCount = 1;  /* the IRP reference is the last one */
    AcceptSocket->RefCount = 2;  /* creation reference and IRP reference */

    /* Cancellation completion still requeues because PendingReturned is set */
    Irp->PendingReturned = TRUE;
    Irp->IoStatus.Status = STATUS_CANCELLED;

    unsigned FreesBefore = HostPoolFrees;
    ListenComplete(NULL, Irp, ListenContext);

    /* The completion frees both sockets once each, the context and the two
     * connection-information blocks: five releases, no leaks, no double free
     * (the host runtime raises on a double free through the allocator). */
    HOST_CHECK(HostPoolFrees - FreesBefore == 5);
    return HOST_CHECK_DONE();
}
