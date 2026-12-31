/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sockets of the complete socket driver on a transport that the test plays
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"

DRIVER_INITIALIZE DriverEntry;

static POBJECT_TYPE AnyType;
POBJECT_TYPE *ExEventObjectType = &AnyType;
POBJECT_TYPE *IoFileObjectType = &AnyType;

PDEVICE_OBJECT Afd, TransportDevice;
BOOLEAN MutexTaken, Caller32, CancelledBefore;
PIO_COMPLETION_ROUTINE OnCompletion;
LONG MapFailAfter = -1;
PVOID BadPage;
static DRIVER_OBJECT AfdDriver, TransportDriver;

/* The lock of a socket is a mutex that its owner can take again */
VOID NTAPI
KeInitializeMutex(PRKMUTEX Mutex, ULONG Level)
{
    RtlZeroMemory(Mutex, sizeof(*Mutex));
    Mutex->Header.Type = MutantObject;
    Mutex->Header.SignalState = 1;
}

LONG NTAPI
KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait)
{
    if (Mutex->Header.SignalState >= 1 || Mutex->OwnerThread != KeGetCurrentThread())
        HostFail("mutex %p released by someone who does not have it", Mutex);
    if (++Mutex->Header.SignalState == 1)
        Mutex->OwnerThread = NULL;
    return Mutex->Header.SignalState - 1;
}

NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PRKMUTEX Mutex = Object;

    if (Mutex->Header.Type != MutantObject)
    {
        if (Mutex->Header.SignalState <= 0)
            HostFail("wait for %p would never end", Object);
        return STATUS_SUCCESS;
    }
    if (MutexTaken)
    {
        if (Timeout && !Timeout->QuadPart)
            return STATUS_TIMEOUT;
        HostFail("wait for the mutex %p would block", Object);
    }
    Mutex->Header.SignalState--;
    Mutex->OwnerThread = KeGetCurrentThread();
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI
IoIs32bitProcess(PIRP Irp)
{
    return Caller32;
}

KPROCESSOR_MODE NTAPI
ExGetPreviousMode(VOID)
{
    return UserMode;
}

PDEVICE_OBJECT NTAPI
IoGetRelatedDeviceObject(PFILE_OBJECT File)
{
    return File->DeviceObject;
}

/* A handle is the address of its object */
NTSTATUS NTAPI
ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object,
                          POBJECT_HANDLE_INFORMATION Information)
{
    *Object = Handle;
    ObReferenceObject(Handle);
    return STATUS_SUCCESS;
}

/* The only file that the driver opens is the address of a socket that is being bound */
static PTEST_SOCKET Binding;

NTSTATUS NTAPI
ZwCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Io, PLARGE_INTEGER Size,
             ULONG FileAttributes, ULONG Share, ULONG Disposition, ULONG Options, PVOID Ea, ULONG EaLength)
{
    if (!Binding)
        HostFail("no file can be opened now");
    *Handle = &Binding->Transport;
    Io->Status = STATUS_SUCCESS;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwClose(HANDLE Handle)
{
    return STATUS_SUCCESS;
}

/* Requests that the driver sends to its transport and waits for; no test needs their answer */
PIRP NTAPI
IoBuildDeviceIoControlRequest(ULONG Code, PDEVICE_OBJECT Device, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength,
                              BOOLEAN Internal, PKEVENT Event, PIO_STATUS_BLOCK Io)
{
    return NULL;
}

VOID NTAPI
DbgBreakPoint(VOID)
{
    HostFail("breakpoint");
}

NTSTATUS NTAPI
TdiRegisterPnPHandlers(PTDI_CLIENT_INTERFACE_INFO Info, ULONG Size, HANDLE *Handle)
{
    return STATUS_NOT_SUPPORTED;
}

VOID NTAPI
MmProbeAndLockPages(PMDL Mdl, KPROCESSOR_MODE Mode, LOCK_OPERATION Operation)
{
    if (BadPage && MmGetMdlVirtualAddress(Mdl) == BadPage)
        ExRaiseStatus(STATUS_ACCESS_VIOLATION);
    Mdl->MdlFlags |= MDL_PAGES_LOCKED;
}

PVOID NTAPI
MmMapLockedPagesSpecifyCache(PMDL Mdl, KPROCESSOR_MODE Mode, MEMORY_CACHING_TYPE Type, PVOID Address, ULONG BugCheck, ULONG Priority)
{
    HOST_CHECK(Mdl->MdlFlags & (MDL_PAGES_LOCKED | MDL_SOURCE_IS_NONPAGED_POOL));
    if (MapFailAfter >= 0 && MapFailAfter-- == 0)
    {
        if (BugCheck)
            HostFail("a mapping that must not fail failed");
        return NULL;
    }
    Mdl->MappedSystemVa = MmGetMdlVirtualAddress(Mdl);
    Mdl->MdlFlags |= MDL_MAPPED_TO_SYSTEM_VA;
    return Mdl->MappedSystemVa;
}

PVOID NTAPI
MmMapLockedPages(PMDL Mdl, KPROCESSOR_MODE Mode)
{
    return MmMapLockedPagesSpecifyCache(Mdl, Mode, MmCached, NULL, TRUE, HighPagePriority);
}

/* The transport */
static PTEST_SOCKET
SocketOfTransport(PFILE_OBJECT File)
{
    return CONTAINING_RECORD(File, TEST_SOCKET, Transport);
}

static NTSTATUS
CompleteTransport(PIRP Irp, NTSTATUS Status, ULONG_PTR Information)
{
    IoSetCancelRoutine(Irp, NULL);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

/* An urgent byte is given alone and with a status of its own. The end comes behind all data, a waiting packet gets nothing else */
static NTSTATUS
ReadQueue(PTEST_SOCKET Socket, PIRP Irp, PULONG Count)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PTDI_REQUEST_KERNEL_RECEIVE Request = (PTDI_REQUEST_KERNEL_RECEIVE)&Stack->Parameters;
    ULONG Length = min(Request->ReceiveLength, Socket->Tail - Socket->Head);
    NTSTATUS Status = STATUS_SUCCESS;

    *Count = 0;
    if (Socket->Head == Socket->Tail)
        return Socket->Ended ? Socket->EndStatus : STATUS_PENDING;
    if (!Length)
        return STATUS_SUCCESS;
    if (Socket->MarkCount && Socket->Marks[0] == Socket->Head)
    {
        Length = 1;
        Status = STATUS_RECEIVE_EXPEDITED;
    }
    else if (Socket->MarkCount)
    {
        Length = min(Length, Socket->Marks[0] - Socket->Head);
    }
    HOST_CHECK(Request->ReceiveLength <= MmGetMdlByteCount(Irp->MdlAddress));
    RtlCopyMemory(MmGetMdlVirtualAddress(Irp->MdlAddress), Socket->Queue + Socket->Head, Length);
    if (!(Request->ReceiveFlags & TDI_RECEIVE_PEEK))
    {
        Socket->Head += Length;
        if (Status == STATUS_RECEIVE_EXPEDITED)
            RtlMoveMemory(Socket->Marks, Socket->Marks + 1, --Socket->MarkCount * sizeof(Socket->Marks[0]));
    }
    *Count = Length;
    return Status;
}

static VOID
GiveToWaiting(PTEST_SOCKET Socket)
{
    PIRP Irp = Socket->Waiting;
    NTSTATUS Status;
    ULONG Count;

    if (!Irp)
        return;
    Status = ReadQueue(Socket, Irp, &Count);
    if (Status == STATUS_PENDING)
        return;
    Socket->Waiting = NULL;
    CompleteTransport(Irp, Status, Count);
}

VOID
CompleteWaiting(PTEST_SOCKET Socket, NTSTATUS Status, ULONG_PTR Information)
{
    PIRP Irp = Socket->Waiting;

    HOST_CHECK(Irp != NULL);
    if (!Irp)
        return;
    Socket->Waiting = NULL;
    CompleteTransport(Irp, Status, Information);
}

static VOID NTAPI
CancelTransport(PDEVICE_OBJECT Device, PIRP Irp)
{
    PTEST_SOCKET Socket = SocketOfTransport(IoGetCurrentIrpStackLocation(Irp)->FileObject);

    IoReleaseCancelSpinLock(Irp->CancelIrql);
    HOST_CHECK(Socket->Waiting == Irp);
    CompleteWaiting(Socket, STATUS_CANCELLED, 0);
}

static NTSTATUS NTAPI
DispatchTransport(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PTEST_SOCKET Socket = SocketOfTransport(Stack->FileObject);
    PTDI_REQUEST_KERNEL_RECEIVE Request = (PTDI_REQUEST_KERNEL_RECEIVE)&Stack->Parameters;
    NTSTATUS Status;
    ULONG Count = 0;

    if (Stack->MinorFunction == TDI_DISCONNECT)
    {
        Socket->Disconnects++;
        Socket->DisconnectFlags = (USHORT)((PTDI_REQUEST_KERNEL_DISCONNECT)&Stack->Parameters)->RequestFlags;
        return CompleteTransport(Irp, STATUS_SUCCESS, 0);
    }
    if (Stack->MinorFunction == TDI_SEND)
        return CompleteTransport(Irp, Socket->SendStatus, Socket->SendStatus ? 0 : MmGetMdlByteCount(Irp->MdlAddress));
    if (Stack->MinorFunction != TDI_RECEIVE && Stack->MinorFunction != TDI_RECEIVE_DATAGRAM)
        return CompleteTransport(Irp, STATUS_NOT_SUPPORTED, 0);

    /* The driver has one receive at a time, and none that writes nothing */
    HOST_CHECK(!Socket->Waiting);
    if (Stack->MinorFunction == TDI_RECEIVE)
    {
        HOST_CHECK(Request->ReceiveLength != 0);
        if (Request->ReceiveFlags & TDI_RECEIVE_PEEK)
            Socket->Peeks++;
        else
            Socket->Receives++;
        Socket->LongestReceive = max(Socket->LongestReceive, Request->ReceiveLength);
        if (Socket->Refuse)
        {
            Status = Socket->Refuse;
            Socket->Refuse = STATUS_SUCCESS;
            return CompleteTransport(Irp, Status, 0);
        }
        Status = ReadQueue(Socket, Irp, &Count);
        if (Status != STATUS_PENDING)
            return CompleteTransport(Irp, Status, Count);
    }
    else
    {
        Socket->Receives++;
    }
    IoMarkIrpPending(Irp);
    Socket->Waiting = Irp;
    IoSetCancelRoutine(Irp, CancelTransport);
    return STATUS_PENDING;
}

VOID
Arrive(PTEST_SOCKET Socket, const VOID *Data, ULONG Length)
{
    if (Socket->Head == Socket->Tail && !Socket->MarkCount)
        Socket->Head = Socket->Tail = 0;
    if (Length > QUEUE_SIZE - Socket->Tail)
        HostFail("the test sends more than its transport can hold");
    RtlCopyMemory(Socket->Queue + Socket->Tail, Data, Length);
    Socket->Tail += Length;
    GiveToWaiting(Socket);
}

VOID
ArriveUrgent(PTEST_SOCKET Socket, CHAR Byte)
{
    if (Socket->Head == Socket->Tail && !Socket->MarkCount)
        Socket->Head = Socket->Tail = 0;
    if (Socket->MarkCount == MOST_MARKS)
        HostFail("the test sends more urgent bytes than its transport can hold");
    Socket->Marks[Socket->MarkCount++] = Socket->Tail;
    Arrive(Socket, &Byte, 1);
}

static VOID
SetAddress(PTA_IP_ADDRESS Address, USHORT Port)
{
    RtlZeroMemory(Address, sizeof(*Address));
    Address->TAAddressCount = 1;
    Address->Address[0].AddressLength = TDI_ADDRESS_LENGTH_IP;
    Address->Address[0].AddressType = TDI_ADDRESS_TYPE_IP;
    Address->Address[0].Address[0].in_addr = 0x0100007f;
    Address->Address[0].Address[0].sin_port = Port;
}

/* A datagram that finds no receive waiting is lost */
VOID
ArriveDatagram(PTEST_SOCKET Socket, NTSTATUS Status, USHORT Port, const VOID *Data, ULONG Length, const VOID *Control, ULONG ControlLength)
{
    PTDI_REQUEST_KERNEL_RECEIVEDG Request;
    PTDI_CONNECTION_INFORMATION From;

    HOST_CHECK(Socket->Waiting != NULL);
    if (!Socket->Waiting)
        return;
    Request = (PTDI_REQUEST_KERNEL_RECEIVEDG)&IoGetCurrentIrpStackLocation(Socket->Waiting)->Parameters;
    From = Request->ReturnDatagramInformation;
    HOST_CHECK(Request->ReceiveLength >= Length && From->OptionsLength >= (LONG)ControlLength);
    RtlCopyMemory(MmGetMdlVirtualAddress(Socket->Waiting->MdlAddress), Data, Length);
    if (ControlLength)
        RtlCopyMemory(From->Options, Control, ControlLength);
    From->OptionsLength = ControlLength;
    SetAddress(From->RemoteAddress, Port);
    CompleteWaiting(Socket, Status, Length);
}

VOID
End(PTEST_SOCKET Socket, NTSTATUS Status)
{
    Socket->Ended = TRUE;
    Socket->EndStatus = Status;
    GiveToWaiting(Socket);
}

/* The program */
VOID
Submit(PCALL Call, PTEST_SOCKET Socket, UCHAR Major, ULONG Code, ULONG Length)
{
    const LONG Before = Socket->Fcb ? Socket->Fcb->Mutex.Header.SignalState : 0;
    PIO_STACK_LOCATION Stack;

    Call->Socket = Socket;
    Call->Irp = IoAllocateIrp(1, FALSE);
    Call->Irp->Cancel = CancelledBefore;
    Call->Irp->RequestorMode = UserMode;
    Call->Irp->UserIosb = &Call->Io;
    Call->Io.Status = STATUS_PENDING;
    Call->Io.Information = 0;
    Stack = IoGetNextIrpStackLocation(Call->Irp);
    Stack->MajorFunction = Major;
    Stack->FileObject = &Socket->File;
    if (Major == IRP_MJ_DEVICE_CONTROL)
    {
        Stack->Parameters.DeviceIoControl.IoControlCode = Code;
        Stack->Parameters.DeviceIoControl.InputBufferLength = Length;
        Stack->Parameters.DeviceIoControl.OutputBufferLength = Length;
        Stack->Parameters.DeviceIoControl.Type3InputBuffer = &Call->Request;
        Call->Irp->AssociatedIrp.SystemBuffer = &Call->Request;
    }
    else if (Major == IRP_MJ_READ)
    {
        Stack->Parameters.Read.Length = Length;
        Call->Irp->UserBuffer = Call->Buffers[0].buf;
    }
    if (OnCompletion)
        IoSetCompletionRoutine(Call->Irp, OnCompletion, Socket, TRUE, TRUE, TRUE);
    OnCompletion = NULL;
    Call->Returned = IoCallDriver(Afd, Call->Irp);

    /* A packet is marked as pending exactly if the call says so; everything else is complete when the call returns */
    Stack = (PIO_STACK_LOCATION)(Call->Irp + 1);
    if (Call->Returned == STATUS_PENDING)
    {
        HOST_CHECK(Stack->Control & SL_PENDING_RETURNED);
    }
    else
    {
        HOST_CHECK(!(Stack->Control & SL_PENDING_RETURNED));
        HOST_CHECK(Call->Io.Status == Call->Returned);
    }
    HOST_CHECK(!Socket->Fcb || Socket->Fcb->Mutex.Header.SignalState == Before);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
}

static VOID NTAPI
CancelAcceptData(PDEVICE_OBJECT Device, PIRP Irp)
{
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    AfdCompleteAcceptData(Irp, STATUS_CANCELLED, 0);
}

/* As an accept that wants the first data waits on the new connection */
VOID
WaitForAcceptData(PCALL Call, PTEST_SOCKET Socket, PVOID Buffer, ULONG Length)
{
    PAFD_SUPER_ACCEPT_INFO Info = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Info), TAG_AFD_ACCEPT_QUEUE);

    RtlZeroMemory(Info, sizeof(*Info));
    Info->ReceiveDataLength = Length;
    Call->Socket = Socket;
    Call->Irp = IoAllocateIrp(1, FALSE);
    Call->Irp->UserIosb = &Call->Io;
    Call->Io.Status = STATUS_PENDING;
    IoSetNextIrpStackLocation(Call->Irp);
    Call->Irp->Tail.Overlay.DriverContext[0] = Buffer;
    Call->Irp->Tail.Overlay.DriverContext[3] = Info;
    HOST_CHECK(SocketAcquireStateLock(Socket->Fcb));
    InsertTailList(&Socket->Fcb->PendingIrpList[FUNCTION_ACCEPT], &Call->Irp->Tail.Overlay.ListEntry);
    (void)IoSetCancelRoutine(Call->Irp, CancelAcceptData);
    IoMarkIrpPending(Call->Irp);
    AfdSatisfyAcceptData(Socket->Fcb);
    SocketStateUnlock(Socket->Fcb);
}

BOOLEAN
IsWaiting(PCALL Call)
{
    return Call->Io.Status == STATUS_PENDING;
}

NTSTATUS
Done(PCALL Call)
{
    if (IsWaiting(Call))
    {
        HOST_CHECK_MSG(FALSE, "a call has not come back");
        IoCancelIrp(Call->Irp);
    }
    if (IsWaiting(Call))
        HostFail("a call cannot be cancelled");
    HOST_CHECK(!Call->Irp->MdlAddress);
    IoFreeIrp(Call->Irp);
    Call->Irp = NULL;
    return Call->Io.Status;
}

VOID
Cancel(PCALL Call)
{
    IoCancelIrp(Call->Irp);
}

static ULONG
PrepareReceive(PCALL Call, ULONG Count, ULONG AfdFlags, ULONG TdiFlags)
{
    PAFD_RECV_INFO Request = &Call->Request.Stream;

    Request->BufferArray = Call->Buffers;
    Request->BufferCount = Count;
    Request->AfdFlags = AfdFlags;
    Request->TdiFlags = TdiFlags;
    return sizeof(*Request);
}

VOID
ReceiveBuffers(PCALL Call, PTEST_SOCKET Socket, ULONG Count, ULONG AfdFlags, ULONG TdiFlags)
{
    Submit(Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_RECV, PrepareReceive(Call, Count, AfdFlags, TdiFlags));
}

VOID
Receive(PCALL Call, PTEST_SOCKET Socket, PVOID Buffer, ULONG Length, ULONG AfdFlags, ULONG TdiFlags)
{
    Call->Buffers[0].buf = Buffer;
    Call->Buffers[0].len = Length;
    ReceiveBuffers(Call, Socket, 1, AfdFlags, TdiFlags);
}

BOOLEAN
FastReceive(PCALL Call, PTEST_SOCKET Socket, ULONG Count, ULONG AfdFlags, ULONG TdiFlags)
{
    ULONG Length = PrepareReceive(Call, Count, AfdFlags, TdiFlags);
    BOOLEAN Taken;

    Taken = AfdDriver.FastIoDispatch->FastIoDeviceControl(&Socket->File, TRUE, &Call->Request, Length, NULL, 0, IOCTL_AFD_RECV, &Call->Io,
                                                          Afd);
    HOST_CHECK(Socket->Fcb->Mutex.Header.SignalState == 1);
    return Taken;
}

LONG
Get(PTEST_SOCKET Socket, PVOID Buffer, ULONG Length, ULONG TdiFlags)
{
    CALL Call;
    NTSTATUS Status;

    Receive(&Call, Socket, Buffer, Length, AFD_IMMEDIATE, TdiFlags);
    Status = Done(&Call);
    return NT_SUCCESS(Status) ? (LONG)Call.Io.Information : (LONG)Status;
}

NTSTATUS
SendByte(PTEST_SOCKET Socket)
{
    AFD_SEND_INFO *Request;
    CALL Call;

    Request = (AFD_SEND_INFO *)&Call.Request;
    RtlZeroMemory(Request, sizeof(*Request));
    Call.Buffers[0] = (AFD_WSABUF){ 1, "x" };
    Request->BufferArray = Call.Buffers;
    Request->BufferCount = 1;
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SEND, sizeof(*Request));
    return Done(&Call);
}

ULONG
Unread(PTEST_SOCKET Socket)
{
    CALL Call;

    Call.Request.Info.InformationClass = AFD_INFO_RECEIVE_CONTENT_SIZE;
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_INFO, sizeof(Call.Request.Info));
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS);
    return Call.Request.Info.Information.Ulong;
}

VOID
SetSocket(PTEST_SOCKET Socket, ULONG Class, ULONG Value)
{
    CALL Call;

    RtlZeroMemory(&Call.Request.Info, sizeof(Call.Request.Info));
    Call.Request.Info.InformationClass = Class;
    Call.Request.Info.Information.Ulong = Value;
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SET_INFO, sizeof(Call.Request.Info));
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS);
}

NTSTATUS
Disconnect(PTEST_SOCKET Socket, ULONG Type)
{
    CALL Call;

    Call.Request.Disconnect.DisconnectType = Type;
    Call.Request.Disconnect.Timeout.QuadPart = -10000000;
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_DISCONNECT, sizeof(Call.Request.Disconnect));
    return Done(&Call);
}

/* What a poll that does not wait finds */
ULONG
Events(PTEST_SOCKET Socket)
{
    PAFD_POLL_INFO Poll;
    CALL Call;

    Poll = &Call.Request.Poll;
    RtlZeroMemory(Poll, sizeof(*Poll));
    Poll->HandleCount = 1;
    Poll->Handles[0].Handle = (SOCKET)&Socket->File;
    Poll->Handles[0].Events = AFD_ALL_EVENTS;
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SELECT, sizeof(*Poll));
    if (IsWaiting(&Call))
    {
        Cancel(&Call);
        Done(&Call);
        return 0;
    }
    HOST_CHECK(NT_SUCCESS(Done(&Call)));
    return Poll->HandleCount ? Poll->Handles[0].Events : 0;
}

VOID
SelectEvents(PTEST_SOCKET Socket, PKEVENT Event, ULONG Events)
{
    CALL Call;

    Call.Request.Select.EventObject = Event;
    Call.Request.Select.Events = Events;
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_EVENT_SELECT, sizeof(Call.Request.Select));
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS);
}

ULONG
Enumerate(PTEST_SOCKET Socket, PKEVENT Event, PNTSTATUS CloseStatus)
{
    CALL Call;

    RtlZeroMemory(&Call.Request.Enumerate, sizeof(Call.Request.Enumerate));
    Call.Request.Enumerate.Event = Event;
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_ENUM_NETWORK_EVENTS, sizeof(Call.Request.Enumerate));
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS);
    if (CloseStatus)
        *CloseStatus = Call.Request.Enumerate.EventStatus[FD_CLOSE_BIT];
    return Call.Request.Enumerate.PollEvents;
}

PTEST_SOCKET
NewSocket(ULONG Flags)
{
    static const WCHAR Name[] = L"\\Device\\Test";
    PTEST_SOCKET Socket = calloc(1, sizeof(*Socket));
    UCHAR Space[256] = { 0 };
    PFILE_FULL_EA_INFORMATION Ea = (PFILE_FULL_EA_INFORMATION)Space;
    PAFD_CREATE_PACKET Packet;
    PIO_STACK_LOCATION Stack;
    PIRP Irp;

    Socket->Queue = malloc(QUEUE_SIZE);
    Socket->File.DeviceObject = Afd;
    Socket->Transport.DeviceObject = TransportDevice;

    Ea->EaNameLength = AFD_PACKET_COMMAND_LENGTH;
    RtlCopyMemory(Ea->EaName, AfdCommand, sizeof(AfdCommand));
    Packet = (PAFD_CREATE_PACKET)(Ea->EaName + Ea->EaNameLength + 1);
    Packet->EndpointFlags = Flags;
    Packet->SizeOfTransportName = sizeof(Name) - sizeof(WCHAR);
    RtlCopyMemory(Packet->TransportName, Name, sizeof(Name));
    Ea->EaValueLength = FIELD_OFFSET(AFD_CREATE_PACKET, TransportName) + sizeof(Name);

    Irp = IoAllocateIrp(1, FALSE);
    Irp->AssociatedIrp.SystemBuffer = Ea;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_CREATE;
    Stack->FileObject = &Socket->File;
    HOST_CHECK(IoCallDriver(Afd, Irp) == STATUS_SUCCESS);
    IoFreeIrp(Irp);
    Socket->Fcb = Socket->File.FsContext;
    if (!Socket->Fcb)
        HostFail("no socket");
    return Socket;
}

/* As the driver makes one when its transport has connected it */
PTEST_SOCKET
ConnectedSocket(ULONG Window)
{
    PTEST_SOCKET Socket = NewSocket(0);
    PAFD_FCB Fcb = Socket->Fcb;

    if (Window)
        Fcb->Recv.Size = Window;
    Fcb->Connection.Object = &Socket->Transport;
    Fcb->RemoteAddress = TaBuildNullTransportAddress(TDI_ADDRESS_TYPE_IP);
    HOST_CHECK(TdiBuildConnectionInfo(&Fcb->ConnectCallInfo, Fcb->RemoteAddress) == STATUS_SUCCESS);
    HOST_CHECK(TdiBuildConnectionInfo(&Fcb->ConnectReturnInfo, Fcb->RemoteAddress) == STATUS_SUCCESS);
    HOST_CHECK(SocketAcquireStateLock(Fcb));
    HOST_CHECK(MakeSocketIntoConnection(Fcb) == STATUS_SUCCESS);
    Fcb->PollState &= ~AFD_EVENT_CONNECT;
    SocketStateUnlock(Fcb);
    return Socket;
}

PTEST_SOCKET
DatagramSocket(VOID)
{
    PTEST_SOCKET Socket = NewSocket(AFD_ENDPOINT_CONNECTIONLESS | AFD_ENDPOINT_MESSAGE_ORIENTED);
    union
    {
        AFD_BIND_DATA Bind;
        UCHAR Space[128];
    } Request = { 0 };
    PIO_STACK_LOCATION Stack;
    PIRP Irp;

    Request.Bind.ShareType = AFD_SHARE_WILDCARD;
    SetAddress((PTA_IP_ADDRESS)&Request.Bind.Address, 1000);
    Irp = IoAllocateIrp(1, FALSE);
    Irp->RequestorMode = KernelMode;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->FileObject = &Socket->File;
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_AFD_BIND;
    Stack->Parameters.DeviceIoControl.InputBufferLength = FIELD_OFFSET(AFD_BIND_DATA, Address) + sizeof(TA_IP_ADDRESS);
    Stack->Parameters.DeviceIoControl.Type3InputBuffer = &Request;
    Binding = Socket;
    HOST_CHECK(IoCallDriver(Afd, Irp) == STATUS_SUCCESS);
    Binding = NULL;
    IoFreeIrp(Irp);
    HOST_CHECK(Socket->Waiting != NULL);
    return Socket;
}

VOID
CloseSocket(PTEST_SOCKET Socket)
{
    CALL Call;

    Submit(&Call, Socket, IRP_MJ_CLEANUP, 0, 0);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS);
    Socket->Fcb = NULL;
    Submit(&Call, Socket, IRP_MJ_CLOSE, 0, 0);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS);
    HOST_CHECK(!Socket->Waiting);
    HOST_CHECK(!HostQueuedWorkItems());
    free(Socket->Queue);
    free(Socket);
}

int
StartDriver(VOID)
{
    ULONG Index;

    for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; Index++)
        TransportDriver.MajorFunction[Index] = DispatchTransport;
    if (!NT_SUCCESS(IoCreateDevice(&TransportDriver, 0, NULL, FILE_DEVICE_NETWORK, 0, FALSE, &TransportDevice)) ||
        !NT_SUCCESS(DriverEntry(&AfdDriver, NULL)))
        HostFail("the driver does not start");
    Afd = AfdDriver.DeviceObject;
    return Afd != NULL;
}
