/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The requests of a socket reach the transport in the order they were made
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/netio/netio.c"
#undef DPRINT1
#include <hostrt.h>

#define ADDRESS_HANDLE    ((HANDLE)0x100)
#define CONNECTION_HANDLE ((HANDLE)0x200)
#define THREAD_HANDLE     ((HANDLE)0x300)
#define MAX_WORK          8

static DRIVER_OBJECT Driver;
static DEVICE_OBJECT Device;
static FILE_OBJECT AddressFile, ConnectionFile;
static POBJECT_TYPE FileType;
POBJECT_TYPE *IoFileObjectType = &FileType;
static NTSTATUS ConnectAnswer, DisconnectAnswer, ListenAnswer;
static PIRP Pending[4], Late[4], PendingListen;
static UCHAR Data[16];
static MDL DataMdl;
static BOOLEAN AnswerLate, AnswerListen;
static PWORK_QUEUE_ITEM Work[MAX_WORK];
static ULONG WorkCount;
static CHAR Log[64];

typedef struct _PACKET
{
    PIRP Irp;
    CHAR Name;
    ULONG Completions;
    NTSTATUS Status;
    BOOLEAN PendingReturned;
} PACKET, *PPACKET;

static PACKET Bind = { NULL, 'B' }, Connect = { NULL, 'C' }, Disconnect = { NULL, 'X' }, Close = { NULL, 'Q' },
              Receive = { NULL, 'R' }, Open = { NULL, 'O' }, Send = { NULL, 'S' };

static void Note(CHAR Event)
{
    size_t Length = strlen(Log);

    HOST_CHECK(Length + 1 < sizeof(Log));
    Log[Length] = Event;
    Log[Length + 1] = 0;
}

NTSTATUS WskNameCreateDevice(PDRIVER_OBJECT DriverObject) { return STATUS_SUCCESS; }
PDEVICE_OBJECT NTAPI IoGetRelatedDeviceObject(PFILE_OBJECT FileObject) { return FileObject->DeviceObject; }

/* The newest work item runs first, the order that two worker threads can always produce */
VOID NTAPI ExQueueWorkItem(PWORK_QUEUE_ITEM WorkItem, WORK_QUEUE_TYPE QueueType)
{
    HOST_CHECK(WorkCount < MAX_WORK);
    Work[WorkCount++] = WorkItem;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    if (Object == &DereferenceSocketsEvent)
        DereferenceSocketsThreadShouldRun = FALSE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PsTerminateSystemThread(NTSTATUS Status) { return Status; }

/* A transport that cancels its packets after the connection has been closed */
static void CompleteLate(void)
{
    KIRQL OldIrql;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Late); i++)
    {
        PIRP Irp = Late[i];

        if (!Irp)
            continue;
        Late[i] = NULL;
        HOST_CHECK_MSG(Close.Completions == 0, "the close completed before packet %u", i);
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        KeLowerIrql(OldIrql);
    }
}

static void RunWork(void)
{
    ULONG i;

    for (i = 0; i < 2; i++)
    {
        while (WorkCount)
        {
            PWORK_QUEUE_ITEM WorkItem = Work[--WorkCount];
            WorkItem->WorkerRoutine(WorkItem->Parameter);
        }
        CompleteLate();
    }

    /* The thread that drops references for callers above PASSIVE_LEVEL, one round */
    DereferenceSocketsThreadShouldRun = TRUE;
    DereferenceSocketsThread(NULL);
}

NTSTATUS NTAPI ZwCreateFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                            PIO_STATUS_BLOCK IoStatusBlock, PLARGE_INTEGER AllocationSize, ULONG FileAttributes,
                            ULONG ShareAccess, ULONG CreateDisposition, ULONG CreateOptions, PVOID EaBuffer, ULONG EaLength)
{
    PFILE_FULL_EA_INFORMATION Ea = EaBuffer;
    BOOLEAN Address = Ea->EaNameLength == TDI_TRANSPORT_ADDRESS_LENGTH && !memcmp(Ea->EaName, TdiTransportAddress, Ea->EaNameLength);

    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Note(Address ? 'b' : 'o');
    *FileHandle = Address ? ADDRESS_HANDLE : CONNECTION_HANDLE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object, POBJECT_HANDLE_INFORMATION Information)
{
    *Object = Handle == ADDRESS_HANDLE ? &AddressFile : &ConnectionFile;
    return STATUS_SUCCESS;
}

/* The tests call StartListening where the thread would */
NTSTATUS NTAPI PsCreateSystemThread(PHANDLE ThreadHandle, ULONG DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes, HANDLE ProcessHandle,
                                    PCLIENT_ID ClientId, PKSTART_ROUTINE StartRoutine, PVOID StartContext)
{
    *ThreadHandle = THREAD_HANDLE;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object) { return 1; }

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    ULONG i;

    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Handle == THREAD_HANDLE)
        return STATUS_SUCCESS;
    Note(Handle == ADDRESS_HANDLE ? 'e' : 'q');
    for (i = 0; Handle == CONNECTION_HANDLE && i < RTL_NUMBER_OF(Pending); i++)
    {
        PIRP Irp = Pending[i];

        if (!Irp)
            continue;
        Pending[i] = NULL;
        Irp->IoStatus.Status = STATUS_CANCELLED;
        Irp->IoStatus.Information = 0;
        if (AnswerLate)
            Late[i] = Irp;
        else
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI SynchronousCompleted(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    *(PIO_STATUS_BLOCK)Context = Irp->IoStatus;
    if (Irp->MdlAddress)
        IoFreeMdl(Irp->MdlAddress);
    IoFreeIrp(Irp);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer, ULONG InputBufferLength,
                                         PVOID OutputBuffer, ULONG OutputBufferLength, BOOLEAN InternalDeviceIoControl,
                                         PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    PIRP Irp = IoAllocateIrp(DeviceObject->StackSize + 1, FALSE);

    if (Irp)
    {
        IoSetCompletionRoutine(Irp, SynchronousCompleted, IoStatusBlock, TRUE, TRUE, TRUE);
        IoSetNextIrpStackLocation(Irp);
    }
    return Irp;
}

static NTSTATUS Wait(PIRP Irp, ULONG Slot)
{
    HOST_CHECK(Pending[Slot] == NULL);
    IoMarkIrpPending(Irp);
    Pending[Slot] = Irp;
    return STATUS_PENDING;
}

static VOID NTAPI CancelListen(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    HOST_CHECK(PendingListen == Irp);
    if (AnswerLate)
        return;
    PendingListen = NULL;
    Irp->IoStatus.Status = STATUS_CANCELLED;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static NTSTATUS NTAPI Transport(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    NTSTATUS Status = STATUS_SUCCESS;

    switch (IoGetCurrentIrpStackLocation(Irp)->MinorFunction)
    {
        case TDI_ASSOCIATE_ADDRESS:
            Note('a');
            break;
        case TDI_DISASSOCIATE_ADDRESS:
            Note('d');
            if (Pending[0])
                Status = STATUS_CONNECTION_ACTIVE;
            break;
        case TDI_CONNECT:
            Note('c');
            Status = ConnectAnswer;
            if (Status == STATUS_PENDING)
                return Wait(Irp, 0);
            break;
        case TDI_RECEIVE:
            Note('r');
            return Wait(Irp, 1);
        case TDI_SEND:
            Note('s');
            return Wait(Irp, 3);
        case TDI_LISTEN:
            Note('l');
            HOST_CHECK(PendingListen == NULL);
            Status = ListenAnswer;
            if (NT_SUCCESS(Status))
                IoMarkIrpPending(Irp);
            if (AnswerListen)
                break;
            PendingListen = Irp;
            IoSetCancelRoutine(Irp, CancelListen);
            return STATUS_PENDING;
        case TDI_QUERY_INFORMATION:
        {
            PTDI_ADDRESS_INFO Info = MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority);

            Info->Address.TAAddressCount = 1;
            Info->Address.Address[0].AddressType = TDI_ADDRESS_TYPE_IP;
            Info->Address.Address[0].AddressLength = sizeof(TDI_ADDRESS_IP);
            break;
        }
        case TDI_DISCONNECT:
            Note('x');
            Status = DisconnectAnswer;
            if (Status == STATUS_PENDING)
                return Wait(Irp, 2);
            break;
        default:
            HostFail("transport request %u", IoGetCurrentIrpStackLocation(Irp)->MinorFunction);
    }
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static NTSTATUS NTAPI Completed(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    PPACKET Packet = Context;

    Packet->Completions++;
    Packet->Status = Irp->IoStatus.Status;
    Packet->PendingReturned = Irp->PendingReturned;
    Note(Packet->Name);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static PIRP Prepare(PPACKET Packet)
{
    if (!Packet->Irp)
        Packet->Irp = IoAllocateIrp(1, FALSE);
    Packet->Completions = 0;
    Packet->Status = STATUS_UNSUCCESSFUL;
    IoReuseIrp(Packet->Irp, STATUS_UNSUCCESSFUL);
    IoSetCompletionRoutine(Packet->Irp, Completed, Packet, TRUE, TRUE, TRUE);
    return Packet->Irp;
}

#define USE_BIND       1
#define USE_CONNECT    2
#define USE_DISCONNECT 4
#define USE_RECEIVE    8
#define ACCEPTED       16
#define USE_SEND       32

typedef struct _CASE
{
    PCSTR Name;
    USHORT Type;
    BOOLEAN Bound;
    BOOLEAN CloseAtPassive;
    ULONG Requests;
    NTSTATUS ConnectAnswer;
    PCSTR Log;
    NTSTATUS ConnectStatus;
    NTSTATUS DisconnectAnswer;
} CASE;

static const CASE Cases[] =
{
    { "datagram: bind, close",            SOCK_DGRAM,  FALSE, FALSE, USE_BIND, 0, "bBeQ" },
    { "datagram: bind, close at passive", SOCK_DGRAM,  FALSE, TRUE,  USE_BIND, 0, "bBeQ" },
    { "stream: bind, close",              SOCK_STREAM, FALSE, FALSE, USE_BIND, 0, "bBqeQ" },
    { "stream: bind, close at passive",   SOCK_STREAM, FALSE, TRUE,  USE_BIND, 0, "bBqeQ" },
    { "connect, close",                   SOCK_STREAM, TRUE,  FALSE, USE_CONNECT, STATUS_PENDING, "acdqCeQ", STATUS_CANCELLED },
    { "connect, close at passive",        SOCK_STREAM, TRUE,  TRUE,  USE_CONNECT, STATUS_PENDING, "acdqCeQ", STATUS_CANCELLED },
    { "bind, connect, close",             SOCK_STREAM, FALSE, FALSE, USE_BIND | USE_CONNECT, STATUS_PENDING, "bBacdqCeQ", STATUS_CANCELLED },
    { "connect, disconnect, close",       SOCK_STREAM, TRUE,  FALSE, USE_CONNECT | USE_DISCONNECT, STATUS_PENDING, "acxXdqCeQ", STATUS_CANCELLED },
    { "refused connect, close",           SOCK_STREAM, TRUE,  FALSE, USE_CONNECT, STATUS_CONNECTION_REFUSED, "acCdqeQ", STATUS_CONNECTION_REFUSED },
    { "accepted, receive, close",         SOCK_STREAM, FALSE, FALSE, ACCEPTED | USE_RECEIVE, 0, "rqRQ" },
    { "accepted, receive, close at passive", SOCK_STREAM, FALSE, TRUE, ACCEPTED | USE_RECEIVE, 0, "rqRQ" },
    { "accepted, receive, disconnect, close", SOCK_STREAM, FALSE, FALSE, ACCEPTED | USE_RECEIVE | USE_DISCONNECT, 0, "rxqRXQ", 0, STATUS_PENDING },
    { "accepted, send, receive, close",   SOCK_STREAM, FALSE, FALSE, ACCEPTED | USE_RECEIVE | USE_SEND, 0, "rsqRSQ" },
};

/* The transport answers before the call returns, which completes the packet; nobody may complete it again */
static void RefusedAtOnce(PSOCKADDR Address)
{
    PWSK_SOCKET_INTERNAL Socket;
    const WSK_PROVIDER_CONNECTION_DISPATCH *Dispatch;
    ULONG Before = HostPoolAllocations - HostPoolFrees, i;

    ConnectAnswer = STATUS_CONNECTION_REFUSED;
    DisconnectAnswer = STATUS_CONNECTION_INVALID;
    HOST_CHECK(NT_SUCCESS(CreateSocket(AF_INET, SOCK_STREAM, IPPROTO_TCP, WSK_FLAG_CONNECTION_SOCKET, &Socket)));
    Dispatch = Socket->Socket.Dispatch;
    Dispatch->WskBind(&Socket->Socket, Address, 0, Prepare(&Bind));
    for (i = 0; i < 2; i++)
    {
        PPACKET Packet = i ? &Disconnect : &Connect;

        if (i)
            Dispatch->WskDisconnect(&Socket->Socket, NULL, 0, Prepare(Packet));
        else
            Dispatch->WskConnect(&Socket->Socket, Address, 0, Prepare(Packet));
        HOST_CHECK_MSG(Packet->Completions == 1, "a refused %s completed its packet %u times", i ? "disconnect" : "connect", Packet->Completions);
        HOST_CHECK(Packet->Status == (i ? DisconnectAnswer : ConnectAnswer) && Socket->RefCount == 1);
    }
    Dispatch->WskCloseSocket(&Socket->Socket, Prepare(&Close));
    HOST_CHECK(Close.Completions == 1 && HostPoolAllocations - HostPoolFrees == Before);
    DisconnectAnswer = STATUS_SUCCESS;
}

/* Every packet is completed once, whichever allocation fails */
static void OutOfMemory(PSOCKADDR Address)
{
    PWSK_SOCKET_INTERNAL Socket;
    const WSK_PROVIDER_CONNECTION_DISPATCH *Dispatch;
    ULONG Before = HostPoolAllocations - HostPoolFrees, i;

    ConnectAnswer = STATUS_SUCCESS;
    for (i = 0; i < 12; i++)
    {
        Log[0] = 0;
        HOST_CHECK(NT_SUCCESS(CreateSocket(AF_INET, SOCK_STREAM, IPPROTO_TCP, WSK_FLAG_CONNECTION_SOCKET, &Socket)));
        Dispatch = Socket->Socket.Dispatch;
        HostPoolFailAfter = i;
        HOST_CHECK(Dispatch->WskBind(&Socket->Socket, Address, 0, Prepare(&Bind)) == STATUS_PENDING);
        HOST_CHECK(Dispatch->WskConnect(&Socket->Socket, Address, 0, Prepare(&Connect)) == STATUS_PENDING);
        HOST_CHECK(Dispatch->WskDisconnect(&Socket->Socket, NULL, 0, Prepare(&Disconnect)) == STATUS_PENDING);
        HOST_CHECK_MSG(Bind.PendingReturned && Connect.PendingReturned && Disconnect.PendingReturned,
                       "allocation %u failed: pending marks %u, %u and %u", i,
                       Bind.PendingReturned, Connect.PendingReturned, Disconnect.PendingReturned);
        HostPoolFailAfter = -1;
        Dispatch->WskCloseSocket(&Socket->Socket, Prepare(&Close));
        HOST_CHECK_MSG(Bind.Completions == 1 && Connect.Completions == 1 && Disconnect.Completions == 1 && Close.Completions == 1,
                       "allocation %u failed: completed %u, %u, %u and %u times", i,
                       Bind.Completions, Connect.Completions, Disconnect.Completions, Close.Completions);
        HOST_CHECK_MSG(NT_SUCCESS(Connect.Status) == (strchr(Log, 'c') != NULL), "allocation %u failed: connect ended with %x, %s",
                       i, (unsigned)Connect.Status, Log);
        HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Before, "allocation %u failed: memory left", i);
    }
}

static NTSTATUS NTAPI NextRequest(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    static SOCKADDR_IN Address = { AF_INET };
    static PWSK_SOCKET Socket;
    const WSK_PROVIDER_CONNECTION_DISPATCH *Dispatch;
    PPACKET Packet = Context, Next = Packet == &Open ? &Bind : Packet == &Bind ? &Connect : &Close;
    PIRP NextIrp;

    Completed(DeviceObject, Irp, Context);
    if (Packet == &Close)
        return STATUS_MORE_PROCESSING_REQUIRED;
    if (Packet == &Open)
        Socket = (PWSK_SOCKET)Irp->IoStatus.Information;
    Dispatch = Socket->Dispatch;
    NextIrp = Prepare(Next);
    IoSetCompletionRoutine(NextIrp, NextRequest, Next, TRUE, TRUE, TRUE);
    if (Next == &Bind)
        Dispatch->WskBind(Socket, (PSOCKADDR)&Address, 0, NextIrp);
    else if (Next == &Connect)
        Dispatch->WskConnect(Socket, (PSOCKADDR)&Address, 0, NextIrp);
    else
        Dispatch->WskCloseSocket(Socket, NextIrp);

    /* The connect still holds its packet while its completion routine runs, so only the close comes later */
    HOST_CHECK_MSG(Next->Completions == (Next != &Close), "request %c in the completion of %c completed %u times",
                   Next->Name, Packet->Name, Next->Completions);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* A request made in the completion routine of the one before it is not held up by that one */
static void InCompletion(void)
{
    ULONG Before = HostPoolAllocations - HostPoolFrees;
    PIRP Irp = Prepare(&Open);

    Log[0] = 0;
    ConnectAnswer = STATUS_SUCCESS;
    IoSetCompletionRoutine(Irp, NextRequest, &Open, TRUE, TRUE, TRUE);
    WskSocket(NULL, AF_INET, SOCK_STREAM, IPPROTO_TCP, WSK_FLAG_CONNECTION_SOCKET, NULL, NULL, NULL, NULL, NULL, Irp);
    HOST_CHECK_MSG(!strcmp(Log, "oObBacCdqeQ"), "requests in completions: %s", Log);
    HOST_CHECK(Close.Completions == 1 && HostPoolAllocations - HostPoolFrees == Before);
}

static ULONG Accepts;
static PWSK_SOCKET Accepted, ListeningSocket;
static BOOLEAN Accept, CloseInCallback;

static NTSTATUS WSKAPI AcceptEvent(PVOID SocketContext, ULONG Flags, PSOCKADDR LocalAddress, PSOCKADDR RemoteAddress,
                                   PWSK_SOCKET AcceptSocket, PVOID *AcceptSocketContext,
                                   const WSK_CLIENT_CONNECTION_DISPATCH **AcceptSocketDispatch)
{
    Accepts++;
    HOST_CHECK_MSG(Close.Completions == 0, "accept callback after the close completed");
    if (CloseInCallback)
        ((const WSK_PROVIDER_LISTEN_DISPATCH *)ListeningSocket->Dispatch)->WskCloseSocket(ListeningSocket, Prepare(&Close));
    HOST_CHECK_MSG(Close.Completions == 0, "the close completed inside the accept callback");
    if (!Accept)
        return STATUS_REQUEST_NOT_ACCEPTED;
    Accepted = AcceptSocket;
    return STATUS_SUCCESS;
}

static void SetMask(ULONG Mask)
{
    WSK_EVENT_CALLBACK_CONTROL Control = { NULL, Mask };

    ((const WSK_PROVIDER_LISTEN_DISPATCH *)ListeningSocket->Dispatch)->WskControlSocket(
        ListeningSocket, WskSetOption, SO_WSK_EVENT_CALLBACK, SOL_SOCKET, sizeof(Control), &Control, 0, NULL, NULL, Prepare(&Open));
}

/* The address file of a closed socket is gone before the close completes */
static void CheckClosed(PCSTR Name)
{
    PCSTR Address = strchr(Log, 'e'), Closed = strchr(Log, 'Q');

    HOST_CHECK_MSG(Close.Completions == 1 && Close.Status == STATUS_SUCCESS, "%s: the close completed %u times", Name, Close.Completions);
    HOST_CHECK_MSG(Address && Closed && Address < Closed, "%s: the address file was open when the close completed: %s", Name, Log);
}

static PWSK_SOCKET_INTERNAL OpenListener(void)
{
    static WSK_CLIENT_LISTEN_DISPATCH Callbacks = { .WskAcceptEvent = AcceptEvent };
    SOCKADDR_IN Address = { AF_INET };
    const WSK_PROVIDER_LISTEN_DISPATCH *Dispatch;

    Accepts = 0;
    Log[0] = 0;
    Prepare(&Close);
    WskSocket(NULL, AF_INET, SOCK_STREAM, IPPROTO_TCP, WSK_FLAG_LISTEN_SOCKET, NULL, &Callbacks, NULL, NULL, NULL, Prepare(&Open));
    HOST_CHECK(Open.Completions == 1 && Open.Status == STATUS_SUCCESS);
    ListeningSocket = (PWSK_SOCKET)Open.Irp->IoStatus.Information;
    Dispatch = ListeningSocket->Dispatch;
    Dispatch->WskBind(ListeningSocket, (PSOCKADDR)&Address, 0, Prepare(&Bind));
    HOST_CHECK(Bind.Completions == 1 && Bind.Status == STATUS_SUCCESS);
    SetMask(WSK_EVENT_ACCEPT);
    return CONTAINING_RECORD(ListeningSocket, WSK_SOCKET_INTERNAL, Socket);
}

static void EndListen(NTSTATUS Status)
{
    PIRP Irp = PendingListen;
    KIRQL OldIrql;

    HOST_CHECK(Irp != NULL);
    PendingListen = NULL;
    IoSetCancelRoutine(Irp, NULL);
    Irp->IoStatus.Status = Status;
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    KeLowerIrql(OldIrql);
}

/* A connection that waits for its accept callback when the listening socket is closed gets none, and the close
 * completes after the last callback */
static void Listening(void)
{
    ULONG Before = HostPoolAllocations - HostPoolFrees, i;
    const WSK_PROVIDER_LISTEN_DISPATCH *Dispatch;
    PWSK_SOCKET_INTERNAL Socket;

    /* The transport accepted a connection, and the close starts before the callback */
    for (Accept = FALSE; Accept <= TRUE; Accept++)
    {
        Socket = OpenListener();
        Dispatch = ListeningSocket->Dispatch;
        HOST_CHECK(StartListening(Socket) == STATUS_PENDING);
        EndListen(STATUS_SUCCESS);
        Dispatch->WskCloseSocket(ListeningSocket, Prepare(&Close));
        HOST_CHECK_MSG(Close.Completions == 0, "the close completed before the accept callback was done");
        RunWork();
        HOST_CHECK_MSG(Accepts == 0, "%u accept callbacks after the close had started", Accepts);
        CheckClosed("close before the callback");
        HOST_CHECK(HostPoolAllocations - HostPoolFrees == Before);
    }

    /* The callback closes the listening socket, and refuses or keeps the connection */
    CloseInCallback = TRUE;
    for (Accept = FALSE; Accept <= TRUE; Accept++)
    {
        HOST_CHECK(StartListening(OpenListener()) == STATUS_PENDING);
        EndListen(STATUS_SUCCESS);
        RunWork();
        HOST_CHECK(Accepts == 1 && Close.Completions == 1 && Close.Status == STATUS_SUCCESS);
        /* The accepted socket keeps the address */
        HOST_CHECK_MSG((strchr(Log, 'e') == NULL) == Accept, "close in the callback, accepted %u: %s", Accept, Log);
        if (Accept)
        {
            Dispatch = Accepted->Dispatch;
            Dispatch->WskCloseSocket(Accepted, Prepare(&Close));
            HOST_CHECK(Close.Completions == 1 && strchr(Log, 'e') != NULL);
        }
        HOST_CHECK(HostPoolAllocations - HostPoolFrees == Before);
    }
    CloseInCallback = FALSE;

    /* The listen still waits for a connection at the close, and the transport gives it back at once or later */
    for (AnswerLate = FALSE; AnswerLate <= TRUE; AnswerLate++)
    {
        Socket = OpenListener();
        Dispatch = ListeningSocket->Dispatch;
        HOST_CHECK(StartListening(Socket) == STATUS_PENDING);
        Dispatch->WskCloseSocket(ListeningSocket, Prepare(&Close));
        HOST_CHECK_MSG(Close.Completions == 0, "the close completed before the listen, late answer %u", AnswerLate);
        if (AnswerLate)
            EndListen(STATUS_CANCELLED);
        RunWork();
        CheckClosed("close of a listen");
        HOST_CHECK(Accepts == 0 && HostPoolAllocations - HostPoolFrees == Before);
    }
    AnswerLate = FALSE;

    /* The program asks for connections again while the listen still waits */
    Accept = FALSE;
    Socket = OpenListener();
    HOST_CHECK(StartListening(Socket) == STATUS_PENDING);
    SetMask(0);
    SetMask(WSK_EVENT_ACCEPT);
    HOST_CHECK(StartListening(Socket) == STATUS_PENDING);
    HOST_CHECK_MSG(strchr(Log, 'l') == strrchr(Log, 'l'), "two listens at once: %s", Log);
    EndListen(STATUS_SUCCESS);
    RunWork();
    HOST_CHECK_MSG(Accepts == 1, "%u accept callbacks after the mask changed", Accepts);
    HOST_CHECK(StartListening(Socket) == STATUS_PENDING);
    ((const WSK_PROVIDER_LISTEN_DISPATCH *)ListeningSocket->Dispatch)->WskCloseSocket(ListeningSocket, Prepare(&Close));
    RunWork();
    CheckClosed("close after the mask changed");

    /* The transport has a connection before the listen returns */
    Socket = OpenListener();
    AnswerListen = TRUE;
    HOST_CHECK(StartListening(Socket) == STATUS_PENDING);
    AnswerListen = FALSE;
    RunWork();
    HOST_CHECK_MSG(Accepts == 1, "%u accept callbacks for a connection that waited", Accepts);
    ((const WSK_PROVIDER_LISTEN_DISPATCH *)ListeningSocket->Dispatch)->WskCloseSocket(ListeningSocket, Prepare(&Close));
    RunWork();
    CheckClosed("close after a connection that waited");
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Before);

    /* The transport refuses the listen, at once or later */
    for (i = 0; i <= 1; i++)
    {
        Socket = OpenListener();
        if (i == 0)
        {
            AnswerListen = TRUE;
            ListenAnswer = STATUS_ACCESS_DENIED;
        }
        StartListening(Socket);
        AnswerListen = FALSE;
        ListenAnswer = STATUS_SUCCESS;
        if (i == 1)
            EndListen(STATUS_ACCESS_DENIED);
        RunWork();
        HOST_CHECK_MSG(Accepts == 0, "%u accept callbacks for a refused listen, late %u", Accepts, i);
        ((const WSK_PROVIDER_LISTEN_DISPATCH *)ListeningSocket->Dispatch)->WskCloseSocket(ListeningSocket, Prepare(&Close));
        RunWork();
        CheckClosed("close after a refused listen");
        HOST_CHECK(HostPoolAllocations - HostPoolFrees == Before);
    }

    /* Whichever allocation of the listen fails */
    for (i = 0; i < 12; i++)
    {
        Socket = OpenListener();
        Dispatch = ListeningSocket->Dispatch;
        HostPoolFailAfter = i;
        StartListening(Socket);
        HostPoolFailAfter = -1;
        Dispatch->WskCloseSocket(ListeningSocket, Prepare(&Close));
        RunWork();
        HOST_CHECK_MSG(Close.Completions == 1 && HostPoolAllocations - HostPoolFrees == Before, "listen, allocation %u failed: %u closes", i, Close.Completions);
    }
}

int main(void)
{
    SOCKADDR_IN Address = { AF_INET };
    PWSK_SOCKET_INTERNAL Socket, Listener = NULL;
    WSK_BUF Buffer = { &DataMdl, 0, sizeof(Data) };
    ULONG Before, i;
    KIRQL OldIrql;

    Driver.MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = Transport;
    Device.DriverObject = &Driver;
    Device.StackSize = 1;
    AddressFile.DeviceObject = ConnectionFile.DeviceObject = &Device;
    Prepare(&Bind);
    Prepare(&Connect);
    Prepare(&Disconnect);
    Prepare(&Close);
    Prepare(&Receive);
    Prepare(&Open);
    Prepare(&Send);
    MmInitializeMdl(&DataMdl, Data, sizeof(Data));
    MmBuildMdlForNonPagedPool(&DataMdl);
    Before = HostPoolAllocations - HostPoolFrees;

    for (i = 0; i < 2 * RTL_NUMBER_OF(Cases); i++)
    {
        const CASE *Case = &Cases[i % RTL_NUMBER_OF(Cases)];
        BOOLEAN Stream = Case->Type == SOCK_STREAM;
        const WSK_PROVIDER_CONNECTION_DISPATCH *Dispatch;

        AnswerLate = i >= RTL_NUMBER_OF(Cases);
        ConnectAnswer = Case->ConnectAnswer;
        DisconnectAnswer = Case->DisconnectAnswer;
        HOST_CHECK(NT_SUCCESS(CreateSocket(AF_INET, Case->Type, Stream ? IPPROTO_TCP : IPPROTO_UDP,
                                           Stream ? WSK_FLAG_CONNECTION_SOCKET : WSK_FLAG_DATAGRAM_SOCKET, &Socket)));
        Dispatch = Socket->Socket.Dispatch;
        if (Case->Requests & ACCEPTED)
        {
            HOST_CHECK(NT_SUCCESS(CreateSocket(AF_INET, SOCK_STREAM, IPPROTO_TCP, WSK_FLAG_CONNECTION_SOCKET, &Listener)));
            ReferenceSocket(Listener);
            InterlockedIncrement(&Listener->AddressUsers);
            Socket->ListenSocket = Listener;
        }
        if (Case->Bound)
        {
            Dispatch->WskBind(&Socket->Socket, (PSOCKADDR)&Address, 0, Prepare(&Bind));
            HOST_CHECK(Bind.Completions == 1 && Bind.Status == STATUS_SUCCESS);
        }
        Log[0] = 0;

        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        if (Case->Requests & USE_RECEIVE)
            HOST_CHECK(Dispatch->WskReceive(&Socket->Socket, &Buffer, 0, Prepare(&Receive)) == STATUS_PENDING);
        if (Case->Requests & USE_SEND)
            HOST_CHECK(Dispatch->WskSend(&Socket->Socket, &Buffer, 0, Prepare(&Send)) == STATUS_PENDING);
        if (Case->Requests & USE_BIND)
            Dispatch->WskBind(&Socket->Socket, (PSOCKADDR)&Address, 0, Prepare(&Bind));
        if (Case->Requests & USE_CONNECT)
            Dispatch->WskConnect(&Socket->Socket, (PSOCKADDR)&Address, 0, Prepare(&Connect));
        if (Case->Requests & USE_DISCONNECT)
            Dispatch->WskDisconnect(&Socket->Socket, NULL, WSK_FLAG_ABORTIVE, Prepare(&Disconnect));
        if (Case->CloseAtPassive)
            KeLowerIrql(OldIrql);
        Dispatch->WskCloseSocket(&Socket->Socket, Prepare(&Close));
        if (!Case->CloseAtPassive)
            KeLowerIrql(OldIrql);
        RunWork();

        HOST_CHECK_MSG(!strcmp(Log, Case->Log), "%s%s: %s, expected %s", Case->Name, AnswerLate ? ", late answer" : "", Log, Case->Log);
        HOST_CHECK_MSG(Close.Completions == 1 && Close.Status == STATUS_SUCCESS, "%s: close completed %u times", Case->Name, Close.Completions);
        if (Case->Requests & USE_BIND)
            HOST_CHECK_MSG(Bind.Completions == 1 && Bind.Status == STATUS_SUCCESS, "%s: bind completed %u times", Case->Name, Bind.Completions);
        if (Case->Requests & USE_CONNECT)
            HOST_CHECK_MSG(Connect.Completions == 1 && Connect.Status == Case->ConnectStatus, "%s: connect completed %u times with %x",
                           Case->Name, Connect.Completions, (unsigned)Connect.Status);
        if (Case->Requests & USE_DISCONNECT)
            HOST_CHECK_MSG(Disconnect.Completions == 1, "%s: disconnect completed %u times", Case->Name, Disconnect.Completions);
        if (Case->Requests & USE_RECEIVE)
            HOST_CHECK_MSG(Receive.Completions == 1 && Receive.Status == STATUS_CANCELLED, "%s: receive completed %u times with %x",
                           Case->Name, Receive.Completions, (unsigned)Receive.Status);
        if (Case->Requests & USE_SEND)
            HOST_CHECK_MSG(Send.Completions == 1 && Send.Status == STATUS_CANCELLED, "%s: send completed %u times with %x",
                           Case->Name, Send.Completions, (unsigned)Send.Status);
        if (Case->Requests & ACCEPTED)
        {
            HOST_CHECK(Listener->RefCount == 1);
            ((const WSK_PROVIDER_CONNECTION_DISPATCH *)Listener->Socket.Dispatch)->WskCloseSocket(&Listener->Socket, Prepare(&Close));
            HOST_CHECK(Close.Completions == 1);
        }
        HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Before, "%s: memory left", Case->Name);
    }
    DisconnectAnswer = STATUS_SUCCESS;
    Log[0] = 0;
    RefusedAtOnce((PSOCKADDR)&Address);
    OutOfMemory((PSOCKADDR)&Address);
    InCompletion();
    Listening();
    return HOST_CHECK_DONE();
}
