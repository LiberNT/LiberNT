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
#define MAX_WORK          8

static DRIVER_OBJECT Driver;
static DEVICE_OBJECT Device;
static FILE_OBJECT AddressFile, ConnectionFile;
static POBJECT_TYPE FileType;
POBJECT_TYPE *IoFileObjectType = &FileType;
static NTSTATUS ConnectAnswer, DisconnectAnswer;
static PIRP PendingConnect, LateConnect;
static BOOLEAN AnswerLate;
static PWORK_QUEUE_ITEM Work[MAX_WORK];
static ULONG WorkCount;
static CHAR Log[64];

typedef struct _PACKET
{
    PIRP Irp;
    CHAR Name;
    ULONG Completions;
    NTSTATUS Status;
} PACKET, *PPACKET;

static PACKET Bind = { NULL, 'B' }, Connect = { NULL, 'C' }, Disconnect = { NULL, 'X' }, Close = { NULL, 'Q' };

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

/* A transport that cancels a connect after the connection has been closed */
static void CompleteLateConnect(void)
{
    PIRP Irp = LateConnect;
    KIRQL OldIrql;

    if (!Irp)
        return;
    LateConnect = NULL;
    HOST_CHECK_MSG(Close.Completions == 0, "the close completed before the connect");
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    KeLowerIrql(OldIrql);
}

static void RunWork(void)
{
    while (WorkCount)
    {
        PWORK_QUEUE_ITEM WorkItem = Work[--WorkCount];
        WorkItem->WorkerRoutine(WorkItem->Parameter);
    }
    CompleteLateConnect();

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

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object) { return 1; }

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    PIRP Irp = PendingConnect;

    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Note(Handle == ADDRESS_HANDLE ? 'e' : 'q');
    if (Handle == CONNECTION_HANDLE && Irp)
    {
        PendingConnect = NULL;
        Irp->IoStatus.Status = STATUS_CANCELLED;
        Irp->IoStatus.Information = 0;
        if (AnswerLate)
            LateConnect = Irp;
        else
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI SynchronousCompleted(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    *(PIO_STATUS_BLOCK)Context = Irp->IoStatus;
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
            if (PendingConnect)
                Status = STATUS_CONNECTION_ACTIVE;
            break;
        case TDI_CONNECT:
            Note('c');
            Status = ConnectAnswer;
            if (Status == STATUS_PENDING)
            {
                IoMarkIrpPending(Irp);
                PendingConnect = Irp;
                return STATUS_PENDING;
            }
            break;
        case TDI_DISCONNECT:
            Note('x');
            Status = DisconnectAnswer;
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
} CASE;

static const CASE Cases[] =
{
    { "datagram: bind, close",            SOCK_DGRAM,  FALSE, FALSE, USE_BIND, 0, "bBeQ" },
    { "datagram: bind, close at passive", SOCK_DGRAM,  FALSE, TRUE,  USE_BIND, 0, "bBeQ" },
    { "stream: bind, close",              SOCK_STREAM, FALSE, FALSE, USE_BIND, 0, "bBqQe" },
    { "stream: bind, close at passive",   SOCK_STREAM, FALSE, TRUE,  USE_BIND, 0, "bBqQe" },
    { "connect, close",                   SOCK_STREAM, TRUE,  FALSE, USE_CONNECT, STATUS_PENDING, "acdqCQe", STATUS_CANCELLED },
    { "connect, close at passive",        SOCK_STREAM, TRUE,  TRUE,  USE_CONNECT, STATUS_PENDING, "acdqCQe", STATUS_CANCELLED },
    { "bind, connect, close",             SOCK_STREAM, FALSE, FALSE, USE_BIND | USE_CONNECT, STATUS_PENDING, "bBacdqCQe", STATUS_CANCELLED },
    { "connect, disconnect, close",       SOCK_STREAM, TRUE,  FALSE, USE_CONNECT | USE_DISCONNECT, STATUS_PENDING, "acxXdqCQe", STATUS_CANCELLED },
    { "refused connect, close",           SOCK_STREAM, TRUE,  FALSE, USE_CONNECT, STATUS_CONNECTION_REFUSED, "acCdqQe", STATUS_CONNECTION_REFUSED },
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
        Dispatch->WskBind(&Socket->Socket, Address, 0, Prepare(&Bind));
        Dispatch->WskConnect(&Socket->Socket, Address, 0, Prepare(&Connect));
        Dispatch->WskDisconnect(&Socket->Socket, NULL, 0, Prepare(&Disconnect));
        HostPoolFailAfter = -1;
        Dispatch->WskCloseSocket(&Socket->Socket, Prepare(&Close));
        HOST_CHECK_MSG(Bind.Completions == 1 && Connect.Completions == 1 && Disconnect.Completions == 1 && Close.Completions == 1,
                       "allocation %u failed: completed %u, %u, %u and %u times", i,
                       Bind.Completions, Connect.Completions, Disconnect.Completions, Close.Completions);
        HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Before, "allocation %u failed: memory left", i);
    }
}

int main(void)
{
    SOCKADDR_IN Address = { AF_INET };
    PWSK_SOCKET_INTERNAL Socket;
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
    Before = HostPoolAllocations - HostPoolFrees;

    for (i = 0; i < 2 * RTL_NUMBER_OF(Cases); i++)
    {
        const CASE *Case = &Cases[i % RTL_NUMBER_OF(Cases)];
        BOOLEAN Stream = Case->Type == SOCK_STREAM;
        const WSK_PROVIDER_CONNECTION_DISPATCH *Dispatch;

        AnswerLate = i >= RTL_NUMBER_OF(Cases);
        ConnectAnswer = Case->ConnectAnswer;
        HOST_CHECK(NT_SUCCESS(CreateSocket(AF_INET, Case->Type, Stream ? IPPROTO_TCP : IPPROTO_UDP,
                                           Stream ? WSK_FLAG_CONNECTION_SOCKET : WSK_FLAG_DATAGRAM_SOCKET, &Socket)));
        Dispatch = Socket->Socket.Dispatch;
        if (Case->Bound)
        {
            Dispatch->WskBind(&Socket->Socket, (PSOCKADDR)&Address, 0, Prepare(&Bind));
            HOST_CHECK(Bind.Completions == 1 && Bind.Status == STATUS_SUCCESS);
        }
        Log[0] = 0;

        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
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
        HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Before, "%s: memory left", Case->Name);
    }
    Log[0] = 0;
    RefusedAtOnce((PSOCKADDR)&Address);
    OutOfMemory((PSOCKADDR)&Address);
    return HOST_CHECK_DONE();
}
