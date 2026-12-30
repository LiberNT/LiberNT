/*
 * PROJECT:     NetIO driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NT6 compatible NETIO.SYS driver: A BSD sockets like kernel
 *              internal interface for networking (TCP/IP, UDP/IP).
 * COPYRIGHT:   Copyright 2023-2025 Johannes Khoshnazar-Thoma <johannes@johannesthoma.com>
 */

/*
Copyright © 2025 Johannes Khoshnazar-Thoma <johannes@johannesthoma.com>

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the “Software”), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
*/

/*
 * [NETIO] NETIO.SYS driver
 *
 * This files adds the NETIO.SYS driver to ReactOS. It is not
 * feature complete (meaning some functionality is unimplemented)
 * but does its job quite good for what it originally was written
 * for (which is getting WinDRBD working on ReactOS/Windows 2003 SP2).
 *
 * The driver re-uses parts of the AFD.SYS driver, namely those
 * functions that ease communitating with the transport device
 * interface (TDI). Other than that, following features are implemented
 * and should work:
 *
 *     * TCP/IP networking: connect, listen, accept, read, write
 *     * UDP/IP networking: read, write
 *
 * So in a nutshell TCP/IP support is completed, UDP support is
 * partially complete and ICMP support does not exist yet.
 * In particular the listen/accept mechanism allows one to write
 * kernel side TCP servers that one can connect to via the internet.
 */

#include <ntifs.h>
#include <netiodef.h>
#include <ws2def.h>
#include <wsk.h>
#include <ndis.h>

/* If you want to see the DPRINT() output in your debugger,
 * remove the following line (or comment it out):
 * Note that DPRINT1() is always printed to the debugger. */
#define NDEBUG
#include <libernt/debug.h>

#include <tdi.h>
#include <tcpioctl.h>
#include <tdikrnl.h>
#include <tdiinfo.h>
#include <libernt/drivers/tcplisten.h>
#include <tdi_proto.h>
#include <tdiconn.h>

#include "wskname.h"

#define TAG_NETIO 'OIEN'

#ifndef TAG_AFD_TDI_CONNECTION_INFORMATION
#define TAG_AFD_TDI_CONNECTION_INFORMATION 'cTfA'
#endif

/* AFD Share Flags */
#define AFD_SHARE_UNIQUE    0x0L
#define AFD_SHARE_REUSE     0x1L
#define AFD_SHARE_WILDCARD  0x2L
#define AFD_SHARE_EXCLUSIVE 0x3L

/* Function trace */
// #define FUNCTION_TRACE DPRINT1("%s() ...\n", __FUNCTION__)
#define FUNCTION_TRACE do { } while (0)

typedef struct _DEFERRED_REQUEST
{
    LIST_ENTRY ListEntry;
    VOID (*Routine)(_In_ struct _DEFERRED_REQUEST *Request);
    struct _WSK_SOCKET_INTERNAL *Socket;
    PIRP UserIrp;
    SOCKADDR Address;
    ULONG Flags;
} DEFERRED_REQUEST, *PDEFERRED_REQUEST;

typedef struct _WSK_SOCKET_INTERNAL
{
    WSK_SOCKET Socket;

    ADDRESS_FAMILY family;      /* AF_INET or AF_INET6 */
    USHORT type;                /* SOCK_DGRAM, SOCK_STREAM, ... */
    ULONG proto;                /* IPPROTO_UDP, IPPROTO_TCP */
    ULONG WskFlags;             /* WSK_FLAG_LISTEN_SOCKET, ... */
    PVOID user_context;         /* parameter for callbacks, opaque */
    UNICODE_STRING TdiName;     /* \\Devices\\Tcp, \\Devices\\Udp */

    struct sockaddr LocalAddress;
    PFILE_OBJECT LocalAddressFile;
    HANDLE LocalAddressHandle;

    struct sockaddr RemoteAddress;      /* Remember latest remote connection */
    PFILE_OBJECT RemoteAddressFile;
    HANDLE RemoteAddressHandle;

    /* Those exist for connection oriented (TCP/IP) sockets only */
    PFILE_OBJECT ConnectionFile;        /* Returned by TdiOpenConnectionEndpointFile() */
    HANDLE ConnectionHandle;            /* Returned by TdiOpenConnectionEndpointFile() */
    BOOLEAN ConnectionFileAssociated;

    /* Incoming connection callback function */
    const WSK_CLIENT_LISTEN_DISPATCH *ListenDispatch;
    UINT CallbackMask;

    UINT Flags;                    /* SO_REUSEADDR, ... see ws2def.h */
    LONG RefCount;                 /* See ReferenceSocket/DereferenceSocket */

    struct _LISTEN_CONTEXT *Listen; /* The one that waits for a connection; whoever takes it out owns that reference */
    HANDLE ListenThreadHandle;     /* needed to restart listening */
    PKTHREAD ListenThread;
    KEVENT StartListenEvent;
    volatile BOOLEAN ListenThreadShouldRun;

    /* AcceptSocket's keep a reference on their listen sockets so
     * that the Address file will be closed only if there are no
     * open connections any more.
     */
    struct _WSK_SOCKET_INTERNAL *ListenSocket;
    LONG AddressUsers;             /* The socket until it is closed, and the sockets of its listens */

    /* DereferenceSocket() only works at PASSIVE_LEVEL. If > PASSIVE_LEVEL,
     * it will put the socket on this list and wake the putsockets
     * thread.
     */
    struct _WSK_SOCKET_INTERNAL *NextSocketToDereference;
    ULONG NumSocketDereferences;

    /* Pending receives of a datagram socket, which WskCloseSocket ends */
    LIST_ENTRY Receives;
    KSPIN_LOCK ReceivesLock;

    /* Completes after every packet of the socket: with the last reference of a datagram socket, and with
     * the last packet that the transport had of a stream socket, as accepted sockets keep their listening one.
     * A listen is a packet until its accept callback has returned. */
    PIRP CloseIrp;
    LONG StreamPackets;

    /* Requests that need PASSIVE_LEVEL run one at a time, in the order they were made */
    LIST_ENTRY Requests;
    KSPIN_LOCK RequestsLock;
    BOOLEAN RequestsRunning;
    PKTHREAD RequestsThread;
    WORK_QUEUE_ITEM RequestsWorkItem;
    DEFERRED_REQUEST CloseRequest;
    WORK_QUEUE_ITEM CloseWorkItem;
} WSK_SOCKET_INTERNAL, *PWSK_SOCKET_INTERNAL;

typedef struct _NETIO_CONTEXT
{
    PIRP UserIrp;
    PWSK_SOCKET_INTERNAL socket;
    PTDI_CONNECTION_INFORMATION TargetConnectionInfo;
    PTDI_CONNECTION_INFORMATION PeerAddrRet;
} NETIO_CONTEXT, *PNETIO_CONTEXT;

typedef struct _NETIO_RECEIVE
{
    LIST_ENTRY ListEntry;
    LONG RefCount;
    PWSK_SOCKET_INTERNAL Socket;
    PIRP UserIrp;
    PIRP TdiIrp;
    PTDI_CONNECTION_INFORMATION From;
    PSOCKADDR RemoteAddress;
    PULONG ControlFlags;
} NETIO_RECEIVE, *PNETIO_RECEIVE;

typedef struct _LISTEN_CONTEXT
{
    LONG RefCount;
    PWSK_SOCKET_INTERNAL ListenSocket;
    PWSK_SOCKET_INTERNAL AcceptSocket;
    PIRP TdiIrp;
    PTDI_CONNECTION_INFORMATION RequestConnectionInfo, ReturnConnectionInfo;
    WORK_QUEUE_ITEM WorkItem;
    SOCKADDR_IN LocalAddress;
} LISTEN_CONTEXT, *PLISTEN_CONTEXT;

static void
ReferenceSocket(_In_ PWSK_SOCKET_INTERNAL Socket)
{
    FUNCTION_TRACE;

    InterlockedIncrement(&Socket->RefCount);
}

static void
DereferenceSocket(_In_ PWSK_SOCKET_INTERNAL Socket);

static VOID
DereferenceListen(_In_ PLISTEN_CONTEXT Listen)
{
    LONG RefCount = InterlockedDecrement(&Listen->RefCount);

    ASSERT(RefCount >= 0);
    if (RefCount)
        return;

    if (Listen->TdiIrp)
        IoFreeIrp(Listen->TdiIrp);
    if (Listen->ReturnConnectionInfo)
        ExFreePoolWithTag(Listen->ReturnConnectionInfo, TAG_AFD_TDI_CONNECTION_INFORMATION);
    if (Listen->RequestConnectionInfo)
        ExFreePoolWithTag(Listen->RequestConnectionInfo, TAG_AFD_TDI_CONNECTION_INFORMATION);
    ExFreePoolWithTag(Listen, TAG_NETIO);
}

static VOID
ReleaseAddress(_In_ PWSK_SOCKET_INTERNAL Socket)
{
    LONG Users = InterlockedDecrement(&Socket->AddressUsers);

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Users >= 0);
    if (Users)
        return;

    if (Socket->LocalAddressFile != NULL)
    {
        ObDereferenceObject(Socket->LocalAddressFile);
        Socket->LocalAddressFile = NULL;
    }
    if (Socket->LocalAddressHandle != NULL)
    {
        ZwClose(Socket->LocalAddressHandle);
        Socket->LocalAddressHandle = NULL;
    }
}

/* This function can be called several times on the same socket.
   In particular it will be called by WskClose and later by the
   DereferenceSocket() of the socket.
 */

static
void SocketShutdown(_In_ PWSK_SOCKET_INTERNAL Socket)
{
    PLISTEN_CONTEXT Listen;
    NTSTATUS status;

    FUNCTION_TRACE;

    if (Socket->ListenSocket != NULL)
    {
        ReleaseAddress(Socket->ListenSocket);
        DereferenceSocket(Socket->ListenSocket);
        Socket->ListenSocket = NULL;
    }
    if (Socket->ListenThreadHandle != NULL)
    {
        Socket->ListenThreadShouldRun = FALSE;
        KeSetEvent(&Socket->StartListenEvent, IO_NO_INCREMENT, FALSE);
        status = KeWaitForSingleObject(Socket->ListenThread, Executive, KernelMode, FALSE, (PLARGE_INTEGER)NULL);
        if (!NT_SUCCESS(status))
        {
            DPRINT1("KeWaitForSingleObject failed with status 0x%08x!\n", status);
        }
        ObDereferenceObject(Socket->ListenThread);
        Socket->ListenThread = NULL;
        Socket->ListenThreadHandle = NULL;
    }
    Listen = InterlockedExchangePointer((PVOID *)&Socket->Listen, NULL);
    if (Listen != NULL)
    {
        ASSERT(Listen->TdiIrp != NULL);
        IoCancelIrp(Listen->TdiIrp);
        DereferenceListen(Listen);
    }
    if (Socket->ConnectionFile != NULL)
    {
        if (Socket->ConnectionFileAssociated)
        {
            /* This fails with error STATUS_CONNECTION_ACTIVE on Windows 2003 */
            status = TdiDisassociateAddressFile(Socket->ConnectionFile);
            if (!NT_SUCCESS(status))
            {
                DPRINT1("Warning: TdiDisassociateAddressFile returned status %08x\n", status);
            }
            Socket->ConnectionFileAssociated = FALSE;
        }
        ObDereferenceObject(Socket->ConnectionFile);
        Socket->ConnectionFile = NULL;
    }
    if (Socket->ConnectionHandle != NULL)
    {
        ZwClose(Socket->ConnectionHandle);
        Socket->ConnectionHandle = NULL;
    }
}

static void
SocketDestroy(_In_ PWSK_SOCKET_INTERNAL Socket)
{
    PIRP CloseIrp = Socket->CloseIrp;

    ASSERT(IsListEmpty(&Socket->Receives));
    SocketShutdown(Socket);

    /* Especially listen sockets must keep the LocalAddressFile
     * open when being closed and there are still accepted sockets
     * somewhere. Else the accepted socket I/O will fail with
     * STATUS_INVALID_DEVICE_STATE. So do not close the
     * address file in Shutdown only close it here when all AcceptSockets
     * are gone (AcceptSockets hold a reference to the listen socket).
     */

    if (Socket->AddressUsers != 0)
        ReleaseAddress(Socket);
    ASSERT(Socket->AddressUsers == 0);
    ExFreePoolWithTag(Socket, TAG_NETIO);

    if (CloseIrp)
    {
        CloseIrp->IoStatus.Status = STATUS_SUCCESS;
        IoCompleteRequest(CloseIrp, IO_NETWORK_INCREMENT);
    }
}

static void
DereferenceSocketSynchronous(_In_ PWSK_SOCKET_INTERNAL Socket)
{
    if (InterlockedDecrement(&Socket->RefCount) == 0)
    {
        SocketDestroy(Socket);
    }
}

static PWSK_SOCKET_INTERNAL SocketsToDereference = NULL;
static KSPIN_LOCK SocketsToDereferenceListLock = 0;
static volatile BOOLEAN DereferenceSocketsThreadShouldRun = FALSE;
static KEVENT DereferenceSocketsEvent;
static HANDLE DereferenceSocketsThreadHandle;

static VOID NTAPI DereferenceSocketsThread(_In_opt_ void *p)
{
    NTSTATUS status;
    PWSK_SOCKET_INTERNAL SocketToDereference;
    KIRQL OldIrql;
    ULONG NumSocketDereferences;

    FUNCTION_TRACE;

    while (DereferenceSocketsThreadShouldRun)
    {
        status = KeWaitForSingleObject(&DereferenceSocketsEvent, Executive, KernelMode, FALSE, NULL);
        if (!NT_SUCCESS(status))
        {
            DPRINT1("KeWaitForSingleObject failed with status 0x%08x!\n", status);
        }

        KeAcquireSpinLock(&SocketsToDereferenceListLock, &OldIrql);
        while (SocketsToDereference != NULL)
        {
            SocketToDereference = SocketsToDereference;
            SocketsToDereference = SocketToDereference->NextSocketToDereference;
            NumSocketDereferences = SocketToDereference->NumSocketDereferences;

            while (NumSocketDereferences > 0)
            {
                SocketToDereference->NumSocketDereferences--;
                NumSocketDereferences = SocketToDereference->NumSocketDereferences;

                KeReleaseSpinLock(&SocketsToDereferenceListLock, OldIrql);
                DereferenceSocketSynchronous(SocketToDereference);
                KeAcquireSpinLock(&SocketsToDereferenceListLock, &OldIrql);
            }
        }
        KeReleaseSpinLock(&SocketsToDereferenceListLock, OldIrql);
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

static NTSTATUS StartSocketDereferenceThread(void)
{
    NTSTATUS status;

    KeInitializeSpinLock(&SocketsToDereferenceListLock);
    KeInitializeEvent(&DereferenceSocketsEvent, SynchronizationEvent, FALSE);
    DereferenceSocketsThreadShouldRun = TRUE;

    status = PsCreateSystemThread(&DereferenceSocketsThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, DereferenceSocketsThread, NULL);
    if (!NT_SUCCESS(status))
    {
        DPRINT1("Could not start put sockets thread, status is %x\n", status);
    }
    return status;
}

static void StopSocketDereferenceThread(void)
{
    DereferenceSocketsThreadShouldRun = FALSE;
    KeSetEvent(&DereferenceSocketsEvent, IO_NO_INCREMENT, FALSE);

    /* eventually it will terminate, no need to wait for that. */
}

static void
DereferenceSocket(_In_ PWSK_SOCKET_INTERNAL Socket)
{
    KIRQL OldIrql;

    FUNCTION_TRACE;

    /* We are doing calls like ZwClose, TdiDisassociateAddressFile, ...
       which require IRQL to be PASSIVE_LEVEL. So if we get here
       when IRQL is greater than PASSIVE_LEVEL, defer the DereferenceSocket()
       to a separate thread. */

    if (KeGetCurrentIrql() > PASSIVE_LEVEL)
    {
        KeAcquireSpinLock(&SocketsToDereferenceListLock, &OldIrql);
        if (Socket->NumSocketDereferences == 0)
        {
            Socket->NextSocketToDereference = SocketsToDereference;
            SocketsToDereference = Socket;
            Socket->NumSocketDereferences = 1;
        }
        else
        {
            Socket->NumSocketDereferences++;
        }
        KeReleaseSpinLock(&SocketsToDereferenceListLock, OldIrql);

        KeSetEvent(&DereferenceSocketsEvent, IO_NO_INCREMENT, FALSE);

        return;
    }
    DereferenceSocketSynchronous(Socket);
}

NTSTATUS
WfpCreateDevice(
    _In_ PDRIVER_OBJECT DriverObject);

NTSTATUS NTAPI
DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    NTSTATUS Status;

    FUNCTION_TRACE;

    Status = WfpCreateDevice(DriverObject);
    if (!NT_SUCCESS(Status))
        return Status;

    return WskNameCreateDevice(DriverObject);
}

static NTSTATUS WSKAPI
WskSocket(
    _In_ PWSK_CLIENT Client,
    _In_ ADDRESS_FAMILY AddressFamily,
    _In_ USHORT SocketType,
    _In_ ULONG Protocol,
    _In_ ULONG Flags,
    _In_opt_ PVOID SocketContext,
    _In_opt_ const VOID * Dispatch,
    _In_opt_ PEPROCESS OwningProcess,
    _In_opt_ PETHREAD OwningThread,
    _In_opt_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Inout_ PIRP Irp);

static VOID
BeginStreamPacket(_In_ PWSK_SOCKET_INTERNAL Socket)
{
    LONG Packets = InterlockedIncrement(&Socket->StreamPackets);

    ASSERT(Packets > 1);
    DBG_UNREFERENCED_LOCAL_VARIABLE(Packets);
    ReferenceSocket(Socket);
}

/* The address can be bound again once the close has completed, unless an accepted socket still uses it */
static VOID NTAPI
FinishClose(_In_ PVOID Context)
{
    PWSK_SOCKET_INTERNAL Socket = Context;
    PIRP CloseIrp = Socket->CloseIrp;

    ASSERT(CloseIrp != NULL);
    ASSERT(Socket->StreamPackets == 0);
    Socket->CloseIrp = NULL;
    ReleaseAddress(Socket);
    DereferenceSocket(Socket);

    CloseIrp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(CloseIrp, IO_NETWORK_INCREMENT);
}

/* The close of the socket holds the last packet back */
static VOID
EndStreamPacket(_In_ PWSK_SOCKET_INTERNAL Socket)
{
    LONG Packets = InterlockedDecrement(&Socket->StreamPackets);

    ASSERT(Packets >= 0);
    if (Packets != 0)
        DereferenceSocket(Socket);
    else if (KeGetCurrentIrql() == PASSIVE_LEVEL)
        FinishClose(Socket);
    else
        ExQueueWorkItem(&Socket->CloseWorkItem, DelayedWorkQueue);
}

static VOID NTAPI
RunRequests(_In_ PVOID Context)
{
    PWSK_SOCKET_INTERNAL Socket = Context;
    PDEFERRED_REQUEST Request;
    BOOLEAN Nested;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeAcquireSpinLock(&Socket->RequestsLock, &OldIrql);
    ASSERT(Socket->RequestsRunning);
    Nested = Socket->RequestsThread != NULL;
    ASSERT(!Nested || Socket->RequestsThread == KeGetCurrentThread());
    Socket->RequestsThread = KeGetCurrentThread();
    while (!IsListEmpty(&Socket->Requests))
    {
        Request = CONTAINING_RECORD(RemoveHeadList(&Socket->Requests), DEFERRED_REQUEST, ListEntry);
        KeReleaseSpinLock(&Socket->RequestsLock, OldIrql);

        ASSERT(Request->Socket == Socket);
        Request->Routine(Request);

        KeAcquireSpinLock(&Socket->RequestsLock, &OldIrql);
    }
    if (!Nested)
    {
        Socket->RequestsThread = NULL;
        Socket->RequestsRunning = FALSE;
    }
    KeReleaseSpinLock(&Socket->RequestsLock, OldIrql);
    DereferenceSocket(Socket);
}

static VOID
QueueRequest(_Inout_ PDEFERRED_REQUEST Request)
{
    PWSK_SOCKET_INTERNAL Socket = Request->Socket;
    BOOLEAN Running, Nested;
    KIRQL OldIrql;

    ReferenceSocket(Socket);
    IoMarkIrpPending(Request->UserIrp);

    KeAcquireSpinLock(&Socket->RequestsLock, &OldIrql);
    InsertTailList(&Socket->Requests, &Request->ListEntry);
    Running = Socket->RequestsRunning;
    /* A completion routine of the running request may wait for the one it makes */
    Nested = Socket->RequestsThread == KeGetCurrentThread() && OldIrql == PASSIVE_LEVEL;
    Socket->RequestsRunning = TRUE;
    KeReleaseSpinLock(&Socket->RequestsLock, OldIrql);

    if (Running && !Nested)
        DereferenceSocket(Socket);
    else if (OldIrql == PASSIVE_LEVEL)
        RunRequests(Socket);
    else
        ExQueueWorkItem(&Socket->RequestsWorkItem, DelayedWorkQueue);
}

static BOOLEAN
AreRequestsRunning(_In_ PWSK_SOCKET_INTERNAL Socket)
{
    BOOLEAN Running;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Socket->RequestsLock, &OldIrql);
    Running = Socket->RequestsRunning;
    KeReleaseSpinLock(&Socket->RequestsLock, OldIrql);
    return Running;
}

/* Completes the packet when there is no memory for the request */
static PDEFERRED_REQUEST
AllocateRequest(
    _In_ PWSK_SOCKET_INTERNAL Socket,
    _Inout_ PIRP UserIrp,
    _In_ VOID (*Routine)(_In_ PDEFERRED_REQUEST Request))
{
    PDEFERRED_REQUEST Request = ExAllocatePoolZero(NonPagedPool, sizeof(*Request), TAG_NETIO);

    if (Request != NULL)
    {
        Request->Routine = Routine;
        Request->Socket = Socket;
        Request->UserIrp = UserIrp;
        return Request;
    }

    IoMarkIrpPending(UserIrp);
    UserIrp->IoStatus.Status = STATUS_INSUFFICIENT_RESOURCES;
    IoCompleteRequest(UserIrp, IO_NETWORK_INCREMENT);
    return NULL;
}

static NTSTATUS NTAPI
NetioComplete(_In_ PDEVICE_OBJECT DeviceObject, _In_ PIRP Irp, _In_ PVOID ContextParam)
{
    PNETIO_CONTEXT Context = (PNETIO_CONTEXT)ContextParam;
    PIRP UserIrp = Context->UserIrp;

    FUNCTION_TRACE;

    UserIrp->IoStatus.Status = Irp->IoStatus.Status;
    UserIrp->IoStatus.Information = Irp->IoStatus.Information;

    if (Context->PeerAddrRet != NULL)
    {
        PSOCKADDR RemoteAddress =
            (PSOCKADDR)(&((PTRANSPORT_ADDRESS)Context->PeerAddrRet->RemoteAddress)->Address[0].AddressType);

        memcpy(&Context->socket->RemoteAddress, RemoteAddress, sizeof(Context->socket->RemoteAddress));
    }
    IoCompleteRequest(UserIrp, IO_NETWORK_INCREMENT);

    if (Context->socket->type == SOCK_STREAM)
        EndStreamPacket(Context->socket);
    else
        DereferenceSocket(Context->socket);
    if (Context->TargetConnectionInfo != NULL)
    {
        ExFreePoolWithTag(Context->TargetConnectionInfo, TAG_AFD_TDI_CONNECTION_INFORMATION);
    }
    if (Context->PeerAddrRet != NULL)
    {
        ExFreePoolWithTag(Context->PeerAddrRet, TAG_AFD_TDI_CONNECTION_INFORMATION);
    }
    ExFreePoolWithTag(Context, TAG_NETIO);

    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
CompletionFireEvent(_In_ PDEVICE_OBJECT DeviceObject, _In_ PIRP Irp, _In_ PVOID Context)
{
    PKEVENT Event = (PKEVENT)Context;

    FUNCTION_TRACE;

    KeSetEvent(Event, IO_NO_INCREMENT, FALSE);

    return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS CreateSocket(
    _In_ ADDRESS_FAMILY AddressFamily,
    _In_ USHORT SocketType,
    _In_ ULONG Protocol,
    _In_ ULONG Flags,
    _Outptr_ PWSK_SOCKET_INTERNAL *TheSocket)
{
    PIRP NewSocketIrp;
    KEVENT CompletionEvent;
    NTSTATUS Status;

    FUNCTION_TRACE;

    NewSocketIrp = IoAllocateIrp(1, FALSE);
    if (NewSocketIrp == NULL)
    {
        DPRINT1("Out of memory?\n");
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    KeInitializeEvent(&CompletionEvent, NotificationEvent, FALSE);
    IoSetCompletionRoutine(NewSocketIrp, CompletionFireEvent, &CompletionEvent, TRUE, TRUE, TRUE);
    NewSocketIrp->Tail.Overlay.Thread = PsGetCurrentThread();

    Status = WskSocket(NULL, AddressFamily, SocketType, Protocol, Flags,
        NULL, NULL, NULL, NULL, NULL, NewSocketIrp);

    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&CompletionEvent, Executive, KernelMode, FALSE, NULL);
        Status = NewSocketIrp->IoStatus.Status;
    }

    if (NT_SUCCESS(Status))
    {
        *TheSocket = (PWSK_SOCKET_INTERNAL)NewSocketIrp->IoStatus.Information;
    }

    IoFreeIrp(NewSocketIrp);
    return Status;
}

static void QueueListening(_In_ PWSK_SOCKET_INTERNAL ListenSocket)
{
    FUNCTION_TRACE;

    KeSetEvent(&ListenSocket->StartListenEvent, IO_NO_INCREMENT, FALSE);
}

static NTSTATUS QueryAcceptedLocalAddress(
    _In_ PWSK_SOCKET_INTERNAL AcceptSocket,
    _Out_ PSOCKADDR_IN LocalAddress)
{
    ULONG BufferSize =
        FIELD_OFFSET(TDI_ADDRESS_INFO, Address.Address[0].Address) + sizeof(TDI_ADDRESS_IP);
    PTDI_ADDRESS_INFO AddressInfo;
    PTDI_ADDRESS_IP TdiAddress;
    PMDL Mdl;
    NTSTATUS Status;

    AddressInfo = ExAllocatePoolZero(NonPagedPoolNx, BufferSize, TAG_NETIO);
    if (!AddressInfo)
        return STATUS_INSUFFICIENT_RESOURCES;

    Mdl = IoAllocateMdl(AddressInfo, BufferSize, FALSE, FALSE, NULL);
    if (!Mdl)
    {
        ExFreePoolWithTag(AddressInfo, TAG_NETIO);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Status = STATUS_SUCCESS;
    _SEH2_TRY
    {
        MmProbeAndLockPages(Mdl, KernelMode, IoModifyAccess);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        IoFreeMdl(Mdl);
        ExFreePoolWithTag(AddressInfo, TAG_NETIO);
        return Status;
    }

    Status = TdiQueryInformation(AcceptSocket->ConnectionFile, TDI_QUERY_ADDRESS_INFO, Mdl);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(AddressInfo, TAG_NETIO);
        return Status;
    }

    if (AddressInfo->Address.TAAddressCount != 1 ||
        AddressInfo->Address.Address[0].AddressType != TDI_ADDRESS_TYPE_IP ||
        AddressInfo->Address.Address[0].AddressLength != sizeof(TDI_ADDRESS_IP))
    {
        Status = STATUS_INVALID_ADDRESS;
    }
    else
    {
        TdiAddress = (PTDI_ADDRESS_IP)AddressInfo->Address.Address[0].Address;
        RtlZeroMemory(LocalAddress, sizeof(*LocalAddress));
        LocalAddress->sin_family = AF_INET;
        LocalAddress->sin_port = TdiAddress->sin_port;
        LocalAddress->sin_addr.s_addr = TdiAddress->in_addr;
    }

    ExFreePoolWithTag(AddressInfo, TAG_NETIO);
    return Status;
}

static VOID NTAPI ListenEventWorker(_In_ PVOID Context)
{
    PLISTEN_CONTEXT ListenContext = Context;
    PWSK_SOCKET_INTERNAL ListenSocket = ListenContext->ListenSocket;
    PWSK_SOCKET_INTERNAL AcceptSocket = ListenContext->AcceptSocket;
    PWSK_CLIENT_LISTEN_DISPATCH ListenDispatch =
        (PWSK_CLIENT_LISTEN_DISPATCH)ListenSocket->ListenDispatch;
    PSOCKADDR RemoteAddress;
    PVOID AcceptSocketContext;
    const WSK_CLIENT_CONNECTION_DISPATCH *AcceptSocketDispatch;
    BOOLEAN Requeue = ListenContext->TdiIrp->PendingReturned || NT_SUCCESS(ListenContext->TdiIrp->IoStatus.Status);
    BOOLEAN Accepted = FALSE;
    NTSTATUS Status;

    /* A PTRANSPORT_ADDRESS address field has an additional
     * AddressLength field so the struct sockaddr_in starts
     * at the AddressType (the address family, 2 for AF_INET)
     * field.
     */
    RemoteAddress =
        (PSOCKADDR)(&((PTRANSPORT_ADDRESS)ListenContext->ReturnConnectionInfo->RemoteAddress)->Address[0].AddressType);

    /* The close of the listening socket takes the listen out when it cancels it */
    if (InterlockedCompareExchangePointer((PVOID *)&ListenSocket->Listen, NULL, ListenContext) == ListenContext)
    {
        DereferenceListen(ListenContext);
        if (ListenSocket->CallbackMask & WSK_EVENT_ACCEPT &&
            ListenDispatch->WskAcceptEvent != NULL &&
            NT_SUCCESS(ListenContext->TdiIrp->IoStatus.Status))
        {
            Status = QueryAcceptedLocalAddress(AcceptSocket, &ListenContext->LocalAddress);
            if (!NT_SUCCESS(Status))
            {
                DPRINT1("QueryAcceptedLocalAddress failed with status 0x%08x\n", Status);
            }
            else if (ReadPointerAcquire((PVOID *)&ListenSocket->CloseIrp) != NULL)
            {
                DPRINT("The listening socket is closing\n");
            }
            else
            {
                memcpy(&AcceptSocket->LocalAddress, &ListenContext->LocalAddress, sizeof(AcceptSocket->LocalAddress));
                memcpy(&AcceptSocket->RemoteAddress, RemoteAddress, sizeof(AcceptSocket->RemoteAddress));
                Status = ListenDispatch->WskAcceptEvent(ListenSocket->user_context,
                                                        0,
                                                        (PSOCKADDR)&ListenContext->LocalAddress,
                                                        RemoteAddress,
                                                        &AcceptSocket->Socket,
                                                        &AcceptSocketContext,
                                                        &AcceptSocketDispatch);
                if (NT_SUCCESS(Status))
                    Accepted = TRUE;
                else
                    DPRINT1("ListenDispatch->WskAcceptEvent failed with status 0x%08x\n", Status);
            }
        }
    }

    if (!Accepted)
        DereferenceSocket(AcceptSocket);
    DereferenceSocket(AcceptSocket);

    /* And wait for the next incoming connection.
     * This is done in a separate thread at IRQL = PASSIVE_LEVEL.
     */
    if (Requeue)
        QueueListening(ListenSocket);
    EndStreamPacket(ListenSocket);
    DereferenceListen(ListenContext);
}

static NTSTATUS NTAPI
ListenComplete(_In_ PDEVICE_OBJECT DeviceObject, _In_ PIRP Irp, _In_ PVOID Context)
{
    PLISTEN_CONTEXT ListenContext = Context;

    FUNCTION_TRACE;

    ASSERT(Irp == ListenContext->TdiIrp);
    ExInitializeWorkItem(&ListenContext->WorkItem, ListenEventWorker, ListenContext);
    ExQueueWorkItem(&ListenContext->WorkItem, DelayedWorkQueue);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* Runs only in the thread of the socket */
static NTSTATUS
StartListening(_In_ PWSK_SOCKET_INTERNAL ListenSocket)
{
    NTSTATUS status;
    PLISTEN_CONTEXT lc;
    PWSK_SOCKET_INTERNAL AcceptSocket;

    FUNCTION_TRACE;

    if (ListenSocket->LocalAddressHandle == NULL)
    {
        DPRINT1("LocalAddressHandle is not set, need to bind your socket before listening\n");
        return STATUS_INVALID_PARAMETER;
    }

    /* The event mask can ask for connections again while one listen still waits */
    if (ReadPointerAcquire((PVOID *)&ListenSocket->Listen) != NULL)
        return STATUS_PENDING;

    status = CreateSocket(ListenSocket->family, ListenSocket->type, ListenSocket->proto, WSK_FLAG_CONNECTION_SOCKET, &AcceptSocket);
    if (!NT_SUCCESS(status))
    {
        DPRINT1("Could not create AcceptSocket, status is 0x%08x\n", status);
        return status;
    }
    AcceptSocket->ListenSocket = ListenSocket;
    /* Dereferenced when the AcceptSocket is closed */
    ReferenceSocket(AcceptSocket->ListenSocket);
    InterlockedIncrement(&ListenSocket->AddressUsers);

    status = STATUS_INSUFFICIENT_RESOURCES;
    lc = ExAllocatePoolZero(NonPagedPool, sizeof(*lc), TAG_NETIO);
    if (lc == NULL)
    {
        goto err_out_free_accept_socket;
    }
    lc->RefCount = 1;
    lc->ListenSocket = ListenSocket;
    lc->AcceptSocket = AcceptSocket;

    status = TdiAssociateAddressFile(ListenSocket->LocalAddressHandle, AcceptSocket->ConnectionFile);
    if (!NT_SUCCESS(status))
    {
        goto err_out_free_lc;
    }
    AcceptSocket->ConnectionFileAssociated = TRUE;

    status = STATUS_INSUFFICIENT_RESOURCES;
    TdiBuildNullConnectionInfo(&lc->RequestConnectionInfo, TDI_ADDRESS_TYPE_IP);
    if (lc->RequestConnectionInfo == NULL)
    {
        goto err_out_free_lc;
    }
    lc->RequestConnectionInfo->OptionsLength = 0;

    TdiBuildNullConnectionInfo(&lc->ReturnConnectionInfo, TDI_ADDRESS_TYPE_IP);
    if (lc->ReturnConnectionInfo == NULL)
    {
        goto err_out_free_lc;
    }
    lc->ReturnConnectionInfo->OptionsLength = 0;

    BeginStreamPacket(ListenSocket);
    ReferenceSocket(AcceptSocket);

    /* This function, the listening socket and the transport */
    lc->RefCount = 3;
    WritePointerRelease((PVOID *)&ListenSocket->Listen, lc);

    /* pass the ConnectionFile from accept socket, not from ListenSocket ... */
    TdiListen(&lc->TdiIrp, AcceptSocket->ConnectionFile, &lc->RequestConnectionInfo, &lc->ReturnConnectionInfo, ListenComplete, lc);
    if (lc->TdiIrp == NULL)
    {
        ListenSocket->Listen = NULL;
        lc->RefCount = 1;
        EndStreamPacket(ListenSocket);
        DereferenceSocket(AcceptSocket);
        goto err_out_free_lc;
    }
    DereferenceListen(lc);
    return STATUS_PENDING;

err_out_free_lc:
    DereferenceListen(lc);

err_out_free_accept_socket:
    DereferenceSocket(AcceptSocket);

    return status;
}

static VOID NTAPI RequeueListenThread(_In_ PVOID p)
{
    PWSK_SOCKET_INTERNAL ListenSocket = (PWSK_SOCKET_INTERNAL)p;
    NTSTATUS status;

    FUNCTION_TRACE;

    while (ListenSocket->ListenThreadShouldRun)
    {
        status = KeWaitForSingleObject(&ListenSocket->StartListenEvent, Executive, KernelMode, FALSE, NULL);
        if (!NT_SUCCESS(status))
        {
            DPRINT1("KeWaitForSingleObject failed with status 0x%08x!\n", status);
        }
        if (!ListenSocket->ListenThreadShouldRun)
        {
            break;
        }
        StartListening(ListenSocket);
    }
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static NTSTATUS WSKAPI
WskControlSocket(
    _In_ PWSK_SOCKET SocketParam,
    _In_ WSK_CONTROL_SOCKET_TYPE RequestType,
    _In_ ULONG ControlCode,
    _In_ ULONG Level,
    _In_ SIZE_T InputSize,
    _In_reads_bytes_opt_(InputSize) PVOID InputBuffer,
    _In_ SIZE_T OutputSize,
    _Out_writes_bytes_opt_(OutputSize) PVOID OutputBuffer,
    _Out_opt_ SIZE_T * OutputSizeReturned,
    _Inout_opt_ PIRP Irp)
{
    PWSK_SOCKET_INTERNAL Socket = CONTAINING_RECORD(SocketParam, WSK_SOCKET_INTERNAL, Socket);
    NTSTATUS status = STATUS_NOT_IMPLEMENTED;

    FUNCTION_TRACE;

    if (Socket == NULL)
    {
        status = STATUS_INVALID_PARAMETER;
        goto err_out;
    }
    IoSetNextIrpStackLocation(Irp);

    switch (RequestType)
    {
        case WskSetOption:
            switch (Level)
            {
                case SOL_SOCKET:
                    switch (ControlCode)
                    {
                        case SO_REUSEADDR:     /* add more supported flags here */
                            if (InputBuffer == NULL)
                            {
                                DPRINT1("WskControlSocket: Need an InputBuffer for this operation\n");
                                status = STATUS_INVALID_PARAMETER;
                                break;
                            }
                            if (InputSize < sizeof(UINT))
                            {
                                DPRINT1("WskControlSocket: InputBuffer too small for this operation\n");
                                status = STATUS_INVALID_PARAMETER;
                                break;
                            }
                            UINT enable = *(PUINT)InputBuffer;
                            if (enable != 0)
                            {
                                Socket->Flags |= ControlCode;
                            }
                            else
                            {
                                Socket->Flags &= ~ControlCode;
                            }
                            status = STATUS_SUCCESS;
                            break;

                            /* Windows specific. This sets the mask for callback functions. */
                        case SO_WSK_EVENT_CALLBACK:
                            if (InputBuffer == NULL)
                            {
                                DPRINT1("WskControlSocket: Need an InputBuffer for this operation\n");
                                status = STATUS_INVALID_PARAMETER;
                                break;
                            }
                            if (InputSize < sizeof(WSK_EVENT_CALLBACK_CONTROL))
                            {
                                DPRINT1("WskControlSocket: InputBuffer too small for this operation\n");
                                status = STATUS_INVALID_PARAMETER;
                                break;
                            }
                            PWSK_EVENT_CALLBACK_CONTROL Control = (WSK_EVENT_CALLBACK_CONTROL *)InputBuffer;

                            if (Socket->WskFlags == WSK_FLAG_LISTEN_SOCKET &&
                                (Control->EventMask & WSK_EVENT_ACCEPT) && Socket->LocalAddressHandle == NULL)
                            {
                                status = STATUS_INVALID_DEVICE_STATE;
                                break;
                            }
                            if (((Socket->CallbackMask & WSK_EVENT_ACCEPT) == 0) &&
                                ((Control->EventMask & WSK_EVENT_ACCEPT) == WSK_EVENT_ACCEPT))
                            {
                                Socket->CallbackMask = Control->EventMask;
                                QueueListening(Socket);
                            }
                            else
                            {
                                Socket->CallbackMask = Control->EventMask;
                            }

                            status = STATUS_SUCCESS;
                            break;

                        default:
                            DPRINT1("WskControlSocket: ControlCode %d Not implemented\n", ControlCode);
                    }
                    break;
                default:
                    DPRINT1("WskControlSocket: Level %d Not implemented\n", Level);
            }
            break;

        case WskGetOption:
        case WskIoctl:
        default:
            DPRINT1("WskControlSocket: Option %d Not implemented\n", RequestType);
    }

err_out:
    Irp->IoStatus.Status = status;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);

    return STATUS_PENDING;
}

static
VOID
DereferenceReceive(
    _In_ PNETIO_RECEIVE Receive)
{
    LONG RefCount = InterlockedDecrement(&Receive->RefCount);

    ASSERT(RefCount >= 0);
    if (RefCount)
        return;

    if (Receive->TdiIrp)
        IoFreeIrp(Receive->TdiIrp);
    if (Receive->From)
        ExFreePoolWithTag(Receive->From, TAG_AFD_TDI_CONNECTION_INFORMATION);
    ExFreePoolWithTag(Receive, TAG_NETIO);
}

static
VOID
CancelReceives(
    _In_ PWSK_SOCKET_INTERNAL Socket)
{
    PNETIO_RECEIVE Receive;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Socket->ReceivesLock, &OldIrql);
    while (!IsListEmpty(&Socket->Receives))
    {
        Receive = CONTAINING_RECORD(RemoveHeadList(&Socket->Receives), NETIO_RECEIVE, ListEntry);
        Receive->ListEntry.Flink = NULL;
        InterlockedIncrement(&Receive->RefCount);
        KeReleaseSpinLock(&Socket->ReceivesLock, OldIrql);

        if (Receive->TdiIrp)
            IoCancelIrp(Receive->TdiIrp);
        DereferenceReceive(Receive);

        KeAcquireSpinLock(&Socket->ReceivesLock, &OldIrql);
    }
    KeReleaseSpinLock(&Socket->ReceivesLock, OldIrql);
}

static VOID
CloseStream(_In_ PWSK_SOCKET_INTERNAL Socket, _Inout_ PIRP Irp)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    WritePointerRelease((PVOID *)&Socket->CloseIrp, Irp);
    SocketShutdown(Socket);
    EndStreamPacket(Socket);
}

static VOID
CloseStreamRequest(_In_ PDEFERRED_REQUEST Request)
{
    CloseStream(Request->Socket, Request->UserIrp);
}

static NTSTATUS WSKAPI
WskCloseSocket(_In_ PWSK_SOCKET SocketParam, _Inout_ PIRP Irp)
{
    PWSK_SOCKET_INTERNAL Socket = CONTAINING_RECORD(SocketParam, WSK_SOCKET_INTERNAL, Socket);

    IoSetNextIrpStackLocation(Irp);

    /* There might be a reference from (for example) a pending
     * receive. Shutdown the socket here explicitly. We expect
     * all pending I/O operations to be cancelled, then.
     */

    CancelReceives(Socket);
    ASSERT(Socket->CloseIrp == NULL);
    if (Socket->type == SOCK_DGRAM)
    {
        ASSERT(Socket->ConnectionFile == NULL && Socket->ListenThreadHandle == NULL);
        IoMarkIrpPending(Irp);
        Socket->CloseIrp = Irp;
        DereferenceSocket(Socket);
    }
    else
    {
        Socket->CloseRequest.Routine = CloseStreamRequest;
        Socket->CloseRequest.Socket = Socket;
        Socket->CloseRequest.UserIrp = Irp;
        QueueRequest(&Socket->CloseRequest);
    }

    return STATUS_PENDING;
}

static PTRANSPORT_ADDRESS
TdiTransportAddressFromSocketAddress(_In_ PSOCKADDR SocketAddress)
{
    PTRANSPORT_ADDRESS ta;
    ULONG Size;

    Size = FIELD_OFFSET(TRANSPORT_ADDRESS, Address) +
           FIELD_OFFSET(TA_ADDRESS, Address[sizeof(SocketAddress->sa_data)]);

    ta = ExAllocatePoolUninitialized(NonPagedPool, Size, TAG_NETIO);
    if (ta == NULL)
    {
        DPRINT1("TdiTransportAddressFromSocketAddress: Out of memory\n");
        return NULL;
    }

    ta->TAAddressCount = 1;
    ta->Address[0].AddressLength = sizeof(SocketAddress->sa_data);
    ta->Address[0].AddressType = TDI_ADDRESS_TYPE_IP;	/* AF_INET */

    memcpy(&ta->Address[0].Address[0], &SocketAddress->sa_data, ta->Address[0].AddressLength);

    return ta;
}

static PTDI_CONNECTION_INFORMATION
TdiConnectionInfoFromSocketAddress(_In_ PSOCKADDR SocketAddress)
{
    PTRANSPORT_ADDRESS TargetAddress;
    PTDI_CONNECTION_INFORMATION ConnectionInformation = NULL;
    NTSTATUS status;

    TargetAddress = TdiTransportAddressFromSocketAddress(SocketAddress);
    if (TargetAddress == NULL)
        return NULL;

    status = TdiBuildConnectionInfo(&ConnectionInformation, TargetAddress);
    ExFreePoolWithTag(TargetAddress, TAG_NETIO);

    if (!NT_SUCCESS(status))
    {
        if (ConnectionInformation != NULL)
        {
            ExFreePoolWithTag(ConnectionInformation, TAG_AFD_TDI_CONNECTION_INFORMATION);
        }
        return NULL;
    }
    ConnectionInformation->OptionsLength = 0;
    return ConnectionInformation;
}

static NTSTATUS
BindSocket(_In_ PWSK_SOCKET_INTERNAL Socket, _In_ PSOCKADDR LocalAddress)
{
    PTRANSPORT_ADDRESS ta;
    NTSTATUS status;
    HANDLE AddressHandle;
    PFILE_OBJECT AddressFile;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Socket->LocalAddressHandle != NULL)
        return STATUS_INVALID_PARAMETER;

    ta = TdiTransportAddressFromSocketAddress(LocalAddress);
    if (ta == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    status = TdiOpenAddressFile(&Socket->TdiName,
                                ta, AFD_SHARE_REUSE, &AddressHandle, &AddressFile);

    ExFreePoolWithTag(ta, TAG_NETIO);
    if (NT_SUCCESS(status))
    {
        if (Socket->WskFlags == WSK_FLAG_LISTEN_SOCKET)
        {
            ULONG Reuse = (Socket->Flags & SO_REUSEADDR) != 0;
            status = TdiSetInformationEx(AddressFile, CO_TL_ENTITY, 0, INFO_CLASS_PROTOCOL,
                                         INFO_TYPE_ADDRESS_OBJECT, AO_OPTION_TCP_START_LISTENER, &Reuse, sizeof(Reuse));
            if (!NT_SUCCESS(status))
            {
                ObDereferenceObject(AddressFile);
                ZwClose(AddressHandle);
                return status;
            }
        }
        Socket->LocalAddressHandle = AddressHandle;
        Socket->LocalAddressFile = AddressFile;
        memcpy(&Socket->LocalAddress, LocalAddress, sizeof(Socket->LocalAddress));
    }

    return status;
}

static VOID
BindRequest(_In_ PDEFERRED_REQUEST Request)
{
    PIRP Irp = Request->UserIrp;

    Irp->IoStatus.Status = BindSocket(Request->Socket, &Request->Address);
    ExFreePoolWithTag(Request, TAG_NETIO);
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
}

static NTSTATUS WSKAPI
WskBind(_In_ PWSK_SOCKET SocketParam, _In_ PSOCKADDR LocalAddress, _Reserved_ ULONG Flags, _Inout_ PIRP Irp)
{
    PWSK_SOCKET_INTERNAL Socket = CONTAINING_RECORD(SocketParam, WSK_SOCKET_INTERNAL, Socket);
    PDEFERRED_REQUEST Request;

    FUNCTION_TRACE;
    IoSetNextIrpStackLocation(Irp);

    Request = AllocateRequest(Socket, Irp, BindRequest);
    if (Request != NULL)
    {
        Request->Address = *LocalAddress;
        QueueRequest(Request);
    }

    return STATUS_PENDING;
}

enum direction
{
    DIR_SEND,
    DIR_RECEIVE
};

static NTSTATUS WSKAPI
WskSendTo(
    _In_ PWSK_SOCKET SocketParam,
    _In_ PWSK_BUF Buffer,
    _Reserved_ ULONG Flags,
    _In_opt_ PSOCKADDR RemoteAddress,
    _In_ ULONG ControlInfoLength,
    _In_reads_bytes_opt_(ControlInfoLength) PCMSGHDR ControlInfo,
    _Inout_ PIRP Irp)
{
    PIRP tdiIrp = NULL;
    PWSK_SOCKET_INTERNAL Socket = CONTAINING_RECORD(SocketParam, WSK_SOCKET_INTERNAL, Socket);
    PTDI_CONNECTION_INFORMATION TargetConnectionInfo;
    NTSTATUS status;
    void *BufferData;
    PNETIO_CONTEXT NetioContext;

    FUNCTION_TRACE;

    IoSetNextIrpStackLocation(Irp);

    status = STATUS_INSUFFICIENT_RESOURCES;
    NetioContext = ExAllocatePoolUninitialized(NonPagedPool, sizeof(*NetioContext), TAG_NETIO);
    if (NetioContext == NULL)
    {
        goto err_out;
    }
    NetioContext->socket = Socket;
    NetioContext->UserIrp = Irp;

    TargetConnectionInfo = TdiConnectionInfoFromSocketAddress(RemoteAddress);
    if (TargetConnectionInfo == NULL)
    {
        goto err_out_free_nc;
    }
    NetioContext->TargetConnectionInfo = TargetConnectionInfo;
    NetioContext->PeerAddrRet = NULL;

    BufferData = MmGetSystemAddressForMdlSafe(Buffer->Mdl, NormalPagePriority);
    if (BufferData == NULL)
    {
        DPRINT1("Error mapping MDL\n");
        goto err_out_free_nc_and_tci;
    }

    IoMarkIrpPending(Irp);
    ReferenceSocket(Socket);

    /* This will create a tdiIrp */
    status = TdiSendDatagram(&tdiIrp, Socket->LocalAddressFile, ((char *)BufferData) + Buffer->Offset,
                        Buffer->Length, TargetConnectionInfo, NetioComplete, NetioContext);

    /* If allocating tdiIrp fails we get here.
     * Call the IoCompletion of the application's Irp so this Irp
     * gets freed. A packet the transport refused went through NetioComplete.
     */
    if (!NT_SUCCESS(status) && tdiIrp == NULL)
    {
        DereferenceSocket(Socket);
        goto err_out_free_nc_and_tci;	/* caller has to clean up mdl mapping */
    }
    return STATUS_PENDING;

err_out_free_nc_and_tci:
    ExFreePoolWithTag(TargetConnectionInfo, TAG_AFD_TDI_CONNECTION_INFORMATION);

err_out_free_nc:
    ExFreePoolWithTag(NetioContext, TAG_NETIO);

err_out:
    Irp->IoStatus.Status = status;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);

    return status;
}

static
NTSTATUS
NTAPI
ReceiveFromComplete(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    PNETIO_RECEIVE Receive = Context;
    PWSK_SOCKET_INTERNAL Socket = Receive->Socket;
    PIRP UserIrp = Receive->UserIrp;
    NTSTATUS Status = Irp->IoStatus.Status;
    PTRANSPORT_ADDRESS From;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    /* WskCloseSocket takes the entry off before it cancels */
    KeAcquireSpinLock(&Socket->ReceivesLock, &OldIrql);
    if (Receive->ListEntry.Flink)
        RemoveEntryList(&Receive->ListEntry);
    KeReleaseSpinLock(&Socket->ReceivesLock, OldIrql);

    if (NT_SUCCESS(Status) || Status == STATUS_BUFFER_OVERFLOW)
    {
        if (Receive->RemoteAddress)
        {
            From = Receive->From->RemoteAddress;
            RtlZeroMemory(Receive->RemoteAddress, sizeof(*Receive->RemoteAddress));
            Receive->RemoteAddress->sa_family = AF_INET;
            RtlCopyMemory(Receive->RemoteAddress->sa_data, From->Address[0].Address, TDI_ADDRESS_LENGTH_IP);
        }

        if (Receive->ControlFlags)
            *Receive->ControlFlags = Status == STATUS_BUFFER_OVERFLOW ? MSG_TRUNC : 0;
    }

    UserIrp->IoStatus.Status = Status;
    UserIrp->IoStatus.Information = Irp->IoStatus.Information;
    IoCompleteRequest(UserIrp, IO_NETWORK_INCREMENT);

    DereferenceSocket(Socket);
    DereferenceReceive(Receive);

    /* The packet goes with the last reference, which WskCloseSocket may hold */
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
NTSTATUS
StartReceiveFrom(
    _In_ PWSK_SOCKET_INTERNAL Socket,
    _In_ PWSK_BUF Buffer,
    _Out_opt_ PSOCKADDR RemoteAddress,
    _Out_opt_ PULONG ControlFlags,
    _Inout_ PIRP Irp)
{
    PNETIO_RECEIVE Receive;
    NTSTATUS Status;
    PCHAR Data;
    KIRQL OldIrql;

    /* FIXME: the transport keeps a datagram that arrived while no receive was posted; it should be dropped */
    /* TODO: only the first memory descriptor of a chain is filled */
    Data = MmGetSystemAddressForMdlSafe(Buffer->Mdl, NormalPagePriority);
    if (!Data)
        return STATUS_INSUFFICIENT_RESOURCES;

    Receive = ExAllocatePoolZero(NonPagedPool, sizeof(*Receive), TAG_NETIO);
    if (!Receive)
        return STATUS_INSUFFICIENT_RESOURCES;

    Receive->RefCount = 1;
    Receive->Socket = Socket;
    Receive->UserIrp = Irp;
    Receive->RemoteAddress = RemoteAddress;
    Receive->ControlFlags = ControlFlags;
    Status = TdiBuildNullConnectionInfo(&Receive->From, TDI_ADDRESS_TYPE_IP);
    if (!NT_SUCCESS(Status))
    {
        DereferenceReceive(Receive);
        return Status;
    }
    Receive->From->OptionsLength = 0;

    /* TODO: cancelling the caller's packet does not end the receive; closing the socket does */
    ReferenceSocket(Socket);
    KeAcquireSpinLock(&Socket->ReceivesLock, &OldIrql);
    InsertTailList(&Socket->Receives, &Receive->ListEntry);
    KeReleaseSpinLock(&Socket->ReceivesLock, OldIrql);

    Status = TdiReceiveDatagram(&Receive->TdiIrp, Socket->LocalAddressFile, TDI_RECEIVE_NORMAL,
                                Data + Buffer->Offset, (UINT)Buffer->Length, Receive->From,
                                ReceiveFromComplete, Receive);
    if (Status == STATUS_PENDING)
        return STATUS_PENDING;

    /* The request never reached the transport, so nothing completed it */
    KeAcquireSpinLock(&Socket->ReceivesLock, &OldIrql);
    RemoveEntryList(&Receive->ListEntry);
    KeReleaseSpinLock(&Socket->ReceivesLock, OldIrql);
    DereferenceSocket(Socket);
    DereferenceReceive(Receive);
    return Status;
}

static NTSTATUS WSKAPI
WskReceiveFrom(
    _In_ PWSK_SOCKET SocketParam,
    _In_ PWSK_BUF Buffer,
    _Reserved_ ULONG Flags,
    _Out_opt_ PSOCKADDR RemoteAddress,
    _Inout_ PULONG ControlLength,
    _Out_writes_bytes_opt_(*ControlLength) PCMSGHDR ControlInfo,
    _Out_opt_ PULONG ControlFlags, _Inout_ PIRP Irp)
{
    PWSK_SOCKET_INTERNAL Socket = CONTAINING_RECORD(SocketParam, WSK_SOCKET_INTERNAL, Socket);
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(ControlInfo);

    IoSetNextIrpStackLocation(Irp);
    IoMarkIrpPending(Irp);

    /* TODO: no control information is returned */
    if (ControlLength)
        *ControlLength = 0;

    Status = StartReceiveFrom(Socket, Buffer, RemoteAddress, ControlFlags, Irp);
    if (Status != STATUS_PENDING)
    {
        Irp->IoStatus.Status = Status;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
    }
    return STATUS_PENDING;
}

static NTSTATUS WSKAPI
WskReleaseUdp(_In_ PWSK_SOCKET SocketParam, _In_ PWSK_DATAGRAM_INDICATION DatagramIndication)
{
    FUNCTION_TRACE;

    UNIMPLEMENTED;

    return STATUS_NOT_IMPLEMENTED;
}

static NTSTATUS WSKAPI
WskReleaseTcp(_In_ PWSK_SOCKET SocketParam, _In_ PWSK_DATA_INDICATION DataIndication)
{
    FUNCTION_TRACE;

    UNIMPLEMENTED;

    return STATUS_NOT_IMPLEMENTED;
}

static NTSTATUS WSKAPI
WskGetLocalAddress(_In_ PWSK_SOCKET SocketParam, _Out_ PSOCKADDR LocalAddress, _Inout_ PIRP Irp)
{
    FUNCTION_TRACE;

    UNIMPLEMENTED;
    if (Irp != NULL)
    {
        Irp->IoStatus.Status = STATUS_NOT_IMPLEMENTED;
        IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
    }
    return STATUS_NOT_IMPLEMENTED;
}

static NTSTATUS WSKAPI
WskGetRemoteAddress(_In_ PWSK_SOCKET SocketParam, _Out_ PSOCKADDR RemoteAddress, _Inout_ PIRP Irp)
{
    FUNCTION_TRACE;

    PWSK_SOCKET_INTERNAL Socket = CONTAINING_RECORD(SocketParam, WSK_SOCKET_INTERNAL, Socket);
    NTSTATUS Status = STATUS_INVALID_PARAMETER;

    IoSetNextIrpStackLocation(Irp);
    if (Socket != NULL)
    {
        memcpy(RemoteAddress, &Socket->RemoteAddress, sizeof(*RemoteAddress));
        Status = STATUS_SUCCESS;
    }
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);

    return STATUS_PENDING;  /* Caller has to wait for his completion routine */
}

static NTSTATUS WSKAPI
WskSocketConnect(
    _In_ PWSK_CLIENT Client,
    _In_ USHORT SocketType,
    _In_ ULONG Protocol,
    _In_ PSOCKADDR LocalAddress,
    _In_ PSOCKADDR RemoteAddress,
    _In_ ULONG Flags,
    _In_opt_ PVOID SocketContext,
    _In_opt_ const WSK_CLIENT_CONNECTION_DISPATCH * Dispatch,
    _In_opt_ PEPROCESS OwningProcess,
    _In_opt_ PETHREAD OwningThread,
    _In_opt_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Inout_ PIRP Irp)
{
    FUNCTION_TRACE;

    UNIMPLEMENTED;
    if (Irp != NULL)
    {
        Irp->IoStatus.Status = STATUS_NOT_IMPLEMENTED;
        IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
    }
    return STATUS_NOT_IMPLEMENTED;
}

static NTSTATUS WSKAPI
WskControlClient(
    _In_ PWSK_CLIENT Client,
    _In_ ULONG ControlCode,
    _In_ SIZE_T InputSize,
    _In_reads_bytes_opt_(InputSize) PVOID InputBuffer,
    _In_ SIZE_T OutputSize,
    _Out_writes_bytes_opt_(OutputSize) PVOID OutputBuffer,
    _Out_opt_ SIZE_T * OutputSizeReturned, _Inout_opt_ PIRP Irp)
{
    FUNCTION_TRACE;

    UNIMPLEMENTED;
    if (Irp != NULL)
    {
        Irp->IoStatus.Status = STATUS_NOT_IMPLEMENTED;
        IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
    }
    return STATUS_NOT_IMPLEMENTED;
}

static WSK_PROVIDER_DATAGRAM_DISPATCH UdpDispatch = {
    .WskControlSocket = WskControlSocket,
    .WskCloseSocket = WskCloseSocket,
    .WskBind = WskBind,
    .WskSendTo = WskSendTo,
    .WskReceiveFrom = WskReceiveFrom,
    .WskRelease = WskReleaseUdp,
    .WskGetLocalAddress = WskGetLocalAddress,
};

/* Connection oriented routines (TCP/IP) */

static VOID
ConnectSocket(_In_ PWSK_SOCKET_INTERNAL Socket, _In_ PSOCKADDR RemoteAddress, _Inout_ PIRP Irp)
{
    PTDI_CONNECTION_INFORMATION TargetConnectionInfo, PeerAddrRet;
    PIRP tdiIrp;
    NTSTATUS status, status2;
    PNETIO_CONTEXT NetioContext;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    status = STATUS_INVALID_PARAMETER;
    if (Socket->LocalAddressHandle == NULL)
    {
        DPRINT1("LocalAddressHandle is not set, need to bind your socket before connecting\n");
        goto err_out;
    }

    status = STATUS_INSUFFICIENT_RESOURCES;
    NetioContext = ExAllocatePoolUninitialized(NonPagedPool, sizeof(*NetioContext), TAG_NETIO);
    if (NetioContext == NULL)
    {
        goto err_out;
    }
    NetioContext->socket = Socket;
    NetioContext->UserIrp = Irp;

    tdiIrp = NULL;

    status = TdiAssociateAddressFile(Socket->LocalAddressHandle, Socket->ConnectionFile);
    if (!NT_SUCCESS(status))
    {
        goto err_out_free_nc;
    }
    Socket->ConnectionFileAssociated = TRUE;

    status = STATUS_INSUFFICIENT_RESOURCES;
    TargetConnectionInfo = TdiConnectionInfoFromSocketAddress(RemoteAddress);
    if (TargetConnectionInfo == NULL)
    {
        goto err_out_free_nc_and_disassociate;
    }
    NetioContext->TargetConnectionInfo = TargetConnectionInfo;

    PeerAddrRet = NULL;
    TdiBuildNullConnectionInfo(&PeerAddrRet, TDI_ADDRESS_TYPE_IP);
    if (PeerAddrRet == NULL)
    {
        goto err_out_free_nc_and_tci;
    }
    PeerAddrRet->OptionsLength = 0;
    NetioContext->PeerAddrRet = PeerAddrRet;

    IoMarkIrpPending(Irp);
    BeginStreamPacket(Socket);

    status = TdiConnect(&tdiIrp, Socket->ConnectionFile, TargetConnectionInfo, PeerAddrRet, NetioComplete, NetioContext);

    if (!NT_SUCCESS(status) && tdiIrp == NULL)
    {
        /* If allocating tdiIrp fails we get here.
         * Call the IoCompletion of the application's Irp so this Irp
         * gets freed. A packet the transport refused went through NetioComplete.
         */
        ExFreePoolWithTag(PeerAddrRet, TAG_AFD_TDI_CONNECTION_INFORMATION);
        EndStreamPacket(Socket);
        goto err_out_free_nc_and_tci;
    }
    return;

err_out_free_nc_and_tci:
    ExFreePoolWithTag(TargetConnectionInfo, TAG_AFD_TDI_CONNECTION_INFORMATION);

err_out_free_nc_and_disassociate:
    status2 = TdiDisassociateAddressFile(Socket->ConnectionFile);
    if (!NT_SUCCESS(status2))
    {
        DPRINT1("Warning: TdiDisassociateAddressFile returned status %08x\n", status);
    }
    Socket->ConnectionFileAssociated = FALSE;

err_out_free_nc:
    ExFreePoolWithTag(NetioContext, TAG_NETIO);

err_out:
    Irp->IoStatus.Status = status;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
}

static VOID
ConnectRequest(_In_ PDEFERRED_REQUEST Request)
{
    ConnectSocket(Request->Socket, &Request->Address, Request->UserIrp);
    ExFreePoolWithTag(Request, TAG_NETIO);
}

static NTSTATUS WSKAPI
WskConnect(_In_ PWSK_SOCKET SocketParam, _In_ PSOCKADDR RemoteAddress, _Reserved_ ULONG Flags, _Inout_ PIRP Irp)
{
    PWSK_SOCKET_INTERNAL Socket = CONTAINING_RECORD(SocketParam, WSK_SOCKET_INTERNAL, Socket);
    PDEFERRED_REQUEST Request;

    FUNCTION_TRACE;

    IoSetNextIrpStackLocation(Irp);

    Request = AllocateRequest(Socket, Irp, ConnectRequest);
    if (Request != NULL)
    {
        Request->Address = *RemoteAddress;
        QueueRequest(Request);
    }
    return STATUS_PENDING;
}

static NTSTATUS WSKAPI
WskStreamIo(
    _In_ PWSK_SOCKET SocketParam,
    _In_ PWSK_BUF Buffer,
    _In_ ULONG Flags,
     _Inout_ PIRP Irp,
    _In_ enum direction Direction)
{
    PIRP tdiIrp = NULL;
    PWSK_SOCKET_INTERNAL Socket = CONTAINING_RECORD(SocketParam, WSK_SOCKET_INTERNAL, Socket);
    NTSTATUS status;
    void *BufferData;
    PNETIO_CONTEXT NetioContext;

    FUNCTION_TRACE;

    IoSetNextIrpStackLocation(Irp);
    status = STATUS_INSUFFICIENT_RESOURCES;

    NetioContext = ExAllocatePoolUninitialized(NonPagedPool, sizeof(*NetioContext), TAG_NETIO);
    if (NetioContext == NULL)
    {
        goto err_out;
    }
    NetioContext->socket = Socket;
    NetioContext->UserIrp = Irp;

    NetioContext->TargetConnectionInfo = NULL;
    NetioContext->PeerAddrRet = NULL;

    BufferData = MmGetSystemAddressForMdlSafe(Buffer->Mdl, NormalPagePriority);
    if (BufferData == NULL)
    {
        DPRINT1("Error mapping MDL\n");
        goto err_out_free_nc;
    }

    IoMarkIrpPending(Irp);
    BeginStreamPacket(Socket);

    if (Direction == DIR_SEND)
    {
        /* This will create a tdiIrp */
        status = TdiSend(&tdiIrp, Socket->ConnectionFile, 0, ((char *)BufferData) + Buffer->Offset,
                    Buffer->Length, NetioComplete, NetioContext);
    }
    else
    {
        status = TdiReceive(&tdiIrp, Socket->ConnectionFile, 0, ((char *)BufferData) + Buffer->Offset,
                       Buffer->Length, NetioComplete, NetioContext);
    }

    /* If allocating tdiIrp fails we get here.
     * Call the IoCompletion of the application's Irp so this Irp
     * gets freed. A packet the transport refused went through NetioComplete.
     */
    if (!NT_SUCCESS(status) && tdiIrp == NULL)
    {
        EndStreamPacket(Socket);
        goto err_out_free_nc;	/* caller has to clean up mdl mapping */
    }
    return STATUS_PENDING;

err_out_free_nc:
    ExFreePoolWithTag(NetioContext, TAG_NETIO);

err_out:
    Irp->IoStatus.Status = status;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);

    return status;
}

static NTSTATUS WSKAPI
WskSend(_In_ PWSK_SOCKET SocketParam, _In_ PWSK_BUF Buffer, _In_ ULONG Flags, _Inout_ PIRP Irp)
{
    FUNCTION_TRACE;

    return WskStreamIo(SocketParam, Buffer, Flags, Irp, DIR_SEND);
}

static NTSTATUS WSKAPI
WskReceive(_In_ PWSK_SOCKET SocketParam, _In_ PWSK_BUF Buffer, _In_ ULONG Flags, _Inout_ PIRP Irp)
{
    FUNCTION_TRACE;

    return WskStreamIo(SocketParam, Buffer, Flags, Irp, DIR_RECEIVE);
}

static VOID
DisconnectSocket(_In_ PWSK_SOCKET_INTERNAL Socket, _In_ ULONG Flags, _Inout_ PIRP Irp)
{
    PNETIO_CONTEXT NetioContext = NULL;
    PIRP TdiIrp = NULL;
    NTSTATUS Status = STATUS_FILE_FORCED_CLOSED;

    IoMarkIrpPending(Irp);
    if (Socket->ConnectionFile)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        NetioContext = ExAllocatePoolZero(NonPagedPool, sizeof(*NetioContext), TAG_NETIO);
    }
    if (NetioContext)
    {
        NetioContext->socket = Socket;
        NetioContext->UserIrp = Irp;

        BeginStreamPacket(Socket);
        Status = TdiDisconnect(&TdiIrp, Socket->ConnectionFile, NULL,
                               (Flags & WSK_FLAG_ABORTIVE) ? TDI_DISCONNECT_ABORT : TDI_DISCONNECT_RELEASE,
                               NetioComplete, NetioContext, NULL, NULL);
        /* A packet the transport refused went through NetioComplete */
        if (NT_SUCCESS(Status) || TdiIrp != NULL)
            return;

        EndStreamPacket(Socket);
        ExFreePoolWithTag(NetioContext, TAG_NETIO);
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
}

static VOID
DisconnectRequest(_In_ PDEFERRED_REQUEST Request)
{
    DisconnectSocket(Request->Socket, Request->Flags, Request->UserIrp);
    ExFreePoolWithTag(Request, TAG_NETIO);
}

static NTSTATUS WSKAPI
WskDisconnect(_In_ PWSK_SOCKET SocketParam, _In_opt_ PWSK_BUF Buffer, _In_ ULONG Flags, _Inout_ PIRP Irp)
{
    PWSK_SOCKET_INTERNAL Socket = CONTAINING_RECORD(SocketParam, WSK_SOCKET_INTERNAL, Socket);
    PDEFERRED_REQUEST Request;

    FUNCTION_TRACE;

    IoSetNextIrpStackLocation(Irp);
    if (Buffer || (Flags & ~WSK_FLAG_ABORTIVE))
    {
        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
        return STATUS_INVALID_PARAMETER;
    }

    /* A connect that still waits for its turn has to reach the transport first */
    if (AreRequestsRunning(Socket))
    {
        Request = AllocateRequest(Socket, Irp, DisconnectRequest);
        if (Request != NULL)
        {
            Request->Flags = Flags;
            QueueRequest(Request);
        }
    }
    else
    {
        DisconnectSocket(Socket, Flags, Irp);
    }
    return STATUS_PENDING;
}


static WSK_PROVIDER_CONNECTION_DISPATCH TcpDispatch = {
    .WskControlSocket = WskControlSocket,
    .WskCloseSocket = WskCloseSocket,
    .WskBind = WskBind,
    .WskConnect = WskConnect,
    .WskGetLocalAddress = WskGetLocalAddress,
    .WskGetRemoteAddress = WskGetRemoteAddress,
    .WskSend = WskSend,
    .WskReceive = WskReceive,
    .WskDisconnect = WskDisconnect,
    .WskRelease = WskReleaseTcp,
    /* TODO: WskConnectEx, WskSendEx and WskReceiveEx are not implemented; the entries stay NULL */
};

static NTSTATUS
OpenStream(_In_ PWSK_SOCKET_INTERNAL Socket)
{
    NTSTATUS status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Socket->WskFlags != WSK_FLAG_LISTEN_SOCKET)
    {
        status = TdiOpenConnectionEndpointFile(&Socket->TdiName, &Socket->ConnectionHandle, &Socket->ConnectionFile);
        if (!NT_SUCCESS(status))
            DPRINT1("Could not open TDI handle, status is %x\n", status);
        return status;
    }

    KeInitializeEvent(&Socket->StartListenEvent, SynchronizationEvent, FALSE);
    Socket->ListenThreadShouldRun = TRUE;

    status = PsCreateSystemThread(&Socket->ListenThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, RequeueListenThread, Socket);
    if (!NT_SUCCESS(status))
    {
        DPRINT1("Could not start listen thread, status is %x\n", status);
        return status;
    }
    status = ObReferenceObjectByHandle(Socket->ListenThreadHandle, THREAD_ALL_ACCESS, NULL, KernelMode, (void **)&Socket->ListenThread, NULL);
    if (!NT_SUCCESS(status))
    {
        DPRINT1("Could not get a PKTHREAD object, status is %x\n", status);
        return status;
    }
    ZwClose(Socket->ListenThreadHandle);
    return STATUS_SUCCESS;
}

static VOID
OpenStreamRequest(_In_ PDEFERRED_REQUEST Request)
{
    PWSK_SOCKET_INTERNAL Socket = Request->Socket;
    PIRP Irp = Request->UserIrp;
    NTSTATUS status;

    ExFreePoolWithTag(Request, TAG_NETIO);
    status = OpenStream(Socket);
    if (NT_SUCCESS(status))
        Irp->IoStatus.Information = (ULONG_PTR)Socket;
    else
        DereferenceSocket(Socket);

    Irp->IoStatus.Status = status;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
}

static NTSTATUS WSKAPI
WskSocket(
    _In_ PWSK_CLIENT Client,
    _In_ ADDRESS_FAMILY AddressFamily,
    _In_ USHORT SocketType,
    _In_ ULONG Protocol,
    _In_ ULONG Flags,
    _In_opt_ PVOID SocketContext,
    _In_opt_ const VOID * Dispatch,
    _In_opt_ PEPROCESS OwningProcess,
    _In_opt_ PETHREAD OwningThread,
    _In_opt_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Inout_ PIRP Irp)
{
    PWSK_SOCKET_INTERNAL Socket;
    NTSTATUS status;

    FUNCTION_TRACE;

    IoSetNextIrpStackLocation(Irp);

    if (AddressFamily != AF_INET)
    {
        DPRINT1("Address family %d not supported\n", AddressFamily);
        status = STATUS_NOT_SUPPORTED;
        goto err_out;
    }
    switch (SocketType)
    {
        case SOCK_DGRAM:
            if (Protocol != IPPROTO_UDP)
            {
                DPRINT1("SOCK_DGRAM only supports IPPROTO_UDP\n");
                status = STATUS_INVALID_PARAMETER;
                goto err_out;
            }
            if (Flags != WSK_FLAG_DATAGRAM_SOCKET)
            {
                DPRINT1("SOCK_DGRAM flags must be WSK_FLAG_DATAGRAM_SOCKET\n");
                status = STATUS_INVALID_PARAMETER;
                goto err_out;
            }
            break;

        case SOCK_STREAM:
            if (Protocol != IPPROTO_TCP)
            {
                DPRINT1("SOCK_STREAM only supports IPPROTO_TCP\n");
                status = STATUS_INVALID_PARAMETER;
                goto err_out;
            }
            if ((Flags != WSK_FLAG_CONNECTION_SOCKET) && (Flags != WSK_FLAG_LISTEN_SOCKET))
            {
                DPRINT1("SOCK_STREAM flags must be either WSK_FLAG_CONNECTION_SOCKET or WSK_FLAG_LISTEN_SOCKET\n");
                status = STATUS_INVALID_PARAMETER;
                goto err_out;
            }
            break;

        case SOCK_RAW:
            DPRINT1("SOCK_RAW not supported\n");
            status = STATUS_NOT_SUPPORTED;
            goto err_out;

        default:
            status = STATUS_INVALID_PARAMETER;
            goto err_out;
    }

    Socket = ExAllocatePoolZero(NonPagedPool, sizeof(*Socket), TAG_NETIO);
    if (Socket == NULL)
    {
        DPRINT1("WskSocket: Out of memory\n");
        status = STATUS_INSUFFICIENT_RESOURCES;
        goto err_out;
    }
    Socket->family = AddressFamily;
    Socket->type = SocketType;
    Socket->proto = Protocol;
    Socket->WskFlags = Flags;
    Socket->user_context = SocketContext;
    Socket->ListenDispatch = Dispatch;
    Socket->RefCount = 1;            /* DereferenceSocket() is in WskCloseSocket */
    Socket->StreamPackets = 1;
    Socket->AddressUsers = 1;
    InitializeListHead(&Socket->Receives);
    KeInitializeSpinLock(&Socket->ReceivesLock);
    InitializeListHead(&Socket->Requests);
    KeInitializeSpinLock(&Socket->RequestsLock);
    ExInitializeWorkItem(&Socket->RequestsWorkItem, RunRequests, Socket);
    ExInitializeWorkItem(&Socket->CloseWorkItem, FinishClose, Socket);

    switch (SocketType)
    {
        case SOCK_DGRAM:
            Socket->Socket.Dispatch = &UdpDispatch;
            RtlInitUnicodeString(&Socket->TdiName, L"\\Device\\Udp");
            break;
        case SOCK_STREAM:
            Socket->Socket.Dispatch = &TcpDispatch;
            RtlInitUnicodeString(&Socket->TdiName, L"\\Device\\Tcp");

            if (Flags == WSK_FLAG_LISTEN_SOCKET && Socket->ListenDispatch == NULL)
            {
                DPRINT1("Warning: no callbacks given for listen socket\n");
            }
            break;

        default:
            DPRINT1("Socket type not yet supported\n");
            status = STATUS_NOT_SUPPORTED;
            goto err_out;
    }

    if (SocketType == SOCK_STREAM)
    {
        PDEFERRED_REQUEST Request = AllocateRequest(Socket, Irp, OpenStreamRequest);

        if (Request != NULL)
            QueueRequest(Request);
        else
            ExFreePoolWithTag(Socket, TAG_NETIO);
        return STATUS_PENDING;
    }

    Irp->IoStatus.Information = (ULONG_PTR)Socket;
    status = STATUS_SUCCESS;

err_out:
    Irp->IoStatus.Status = status;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);

    return STATUS_PENDING;
}

static WSK_PROVIDER_DISPATCH provider_dispatch = {
    .Version = 0,
    .Reserved = 0,
    .WskSocket = WskSocket,
    .WskSocketConnect = WskSocketConnect,
    .WskControlClient = WskControlClient,
    .WskGetAddressInfo = WskGetAddressInfo,
    .WskFreeAddressInfo = WskFreeAddressInfo,
    .WskGetNameInfo = WskGetNameInfo
};

NTSTATUS WSKAPI
WskRegister(_In_ PWSK_CLIENT_NPI client_npi, _Out_ PWSK_REGISTRATION reg)
{
    FUNCTION_TRACE;

    reg->ReservedRegistrationState = 0;
    reg->ReservedRegistrationContext = NULL;
    KeInitializeSpinLock(&reg->ReservedRegistrationLock);

    return STATUS_SUCCESS;
}

NTSTATUS WSKAPI
WskCaptureProviderNPI(_In_ PWSK_REGISTRATION reg, _In_ ULONG wait, _Out_ PWSK_PROVIDER_NPI npi)
{
    FUNCTION_TRACE;

    npi->Client = NULL;
    npi->Dispatch = &provider_dispatch;

    return StartSocketDereferenceThread();
}

VOID WSKAPI
WskReleaseProviderNPI(_In_ PWSK_REGISTRATION reg)
{
    FUNCTION_TRACE;

    StopSocketDereferenceThread();
}

VOID WSKAPI
WskDeregister(_In_ PWSK_REGISTRATION reg)
{
    FUNCTION_TRACE;

    reg->ReservedRegistrationState = 0;
    reg->ReservedRegistrationContext = NULL;
}

NTSTATUS
NTAPI
NetioSetTriageBlock(VOID)
{
    UNIMPLEMENTED;
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
NsiEnumerateObjectsAllParametersEx(VOID)
{
    UNIMPLEMENTED;
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
NsiRegisterChangeNotificationEx(VOID)
{
    UNIMPLEMENTED;
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
NsiSetAllParametersEx(VOID)
{
    UNIMPLEMENTED;
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
NsiSetObjectSecurity(VOID)
{
    UNIMPLEMENTED;
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
NsiSetParameterEx(VOID)
{
    UNIMPLEMENTED;
    return STATUS_NOT_IMPLEMENTED;
}
