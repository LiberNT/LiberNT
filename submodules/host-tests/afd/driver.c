/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Creating sockets, and requests that carry no data of the connection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"
#include <mstcpip.h>

/* A buffered request, or one with a user buffer for its answer */
static KPROCESSOR_MODE Caller = UserMode;

static NTSTATUS
Ask(PTEST_SOCKET Socket, UCHAR Major, ULONG Code, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength, PULONG_PTR Information)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    IO_STATUS_BLOCK Io = { { 0 } };
    NTSTATUS Status;

    Irp->RequestorMode = Caller;
    Irp->UserIosb = &Io;
    Irp->UserBuffer = Output;
    Irp->AssociatedIrp.SystemBuffer = Input;
    Stack->MajorFunction = Major;
    Stack->FileObject = &Socket->File;
    if (Major == IRP_MJ_QUERY_VOLUME_INFORMATION)
    {
        Irp->AssociatedIrp.SystemBuffer = Output;
        Stack->Parameters.QueryVolume.Length = OutputLength;
        Stack->Parameters.QueryVolume.FsInformationClass = Code;
    }
    else
    {
        Stack->Parameters.DeviceIoControl.IoControlCode = Code;
        Stack->Parameters.DeviceIoControl.InputBufferLength = InputLength;
        Stack->Parameters.DeviceIoControl.OutputBufferLength = OutputLength;
        Stack->Parameters.DeviceIoControl.Type3InputBuffer = Input;
    }
    Io.Status = STATUS_PENDING;
    Status = IoCallDriver(Afd, Irp);
    HOST_CHECK(Status == Io.Status && !Irp->MdlAddress);
    if (Information)
        *Information = Io.Information;
    IoFreeIrp(Irp);
    return Status;
}

static NTSTATUS
Control(PTEST_SOCKET Socket, ULONG Code, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength, PULONG_PTR Information)
{
    return Ask(Socket, IRP_MJ_DEVICE_CONTROL, Code, Input, InputLength, Output, OutputLength, Information);
}

static NTSTATUS
Create(PFILE_OBJECT File, ULONG ValueLength, ULONG NameLength, ULONG Flags)
{
    union
    {
        FILE_FULL_EA_INFORMATION Ea;
        UCHAR Space[256];
    } Buffer = { { 0 } };
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    PAFD_CREATE_PACKET Packet;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    RtlZeroMemory(File, sizeof(*File));
    File->DeviceObject = Afd;
    Buffer.Ea.EaNameLength = AFD_PACKET_COMMAND_LENGTH;
    RtlCopyMemory(Buffer.Ea.EaName, AfdCommand, sizeof(AfdCommand));
    Buffer.Ea.EaValueLength = (USHORT)ValueLength;
    Packet = (PAFD_CREATE_PACKET)(Buffer.Ea.EaName + Buffer.Ea.EaNameLength + 1);
    Packet->EndpointFlags = Flags;
    Packet->GroupID = 7;
    Packet->SizeOfTransportName = NameLength;
    RtlFillMemory(Packet->TransportName, 32, 'A');
    Irp->UserIosb = &Io;
    Irp->AssociatedIrp.SystemBuffer = ValueLength ? &Buffer : NULL;
    Stack->MajorFunction = IRP_MJ_CREATE;
    Stack->FileObject = File;
    Status = IoCallDriver(Afd, Irp);
    HOST_CHECK(Io.Status == Status && Io.Information == 0);
    IoFreeIrp(Irp);
    return Status;
}

static VOID
Destroy(PFILE_OBJECT File)
{
    static const UCHAR Major[] = { IRP_MJ_CLEANUP, IRP_MJ_CLOSE };
    PIRP Irp;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Major); Index++)
    {
        Irp = IoAllocateIrp(1, FALSE);
        IoGetNextIrpStackLocation(Irp)->MajorFunction = Major[Index];
        IoGetNextIrpStackLocation(Irp)->FileObject = File;
        HOST_CHECK(IoCallDriver(Afd, Irp) == STATUS_SUCCESS);
        IoFreeIrp(Irp);
    }
}

static VOID
Creating(VOID)
{
    const ULONG Header = FIELD_OFFSET(AFD_CREATE_PACKET, TransportName);
    const ULONG Datagram = AFD_ENDPOINT_CONNECTIONLESS | AFD_ENDPOINT_MESSAGE_ORIENTED;
    ULONG Before = HostPoolAllocations - HostPoolFrees;
    FILE_OBJECT File;
    NTSTATUS Status;
    PAFD_FCB Fcb;
    LONG Fail;

    /* Without a packet it is a socket that nothing is connected to */
    HOST_CHECK(Create(&File, 0, 0, 0) == STATUS_SUCCESS && File.FsContext && (File.Flags & FO_NAMED_PIPE));
    Fcb = File.FsContext;
    HOST_CHECK(Fcb->FileObject == &File && Fcb->SharedData.State == SOCKET_STATE_CREATED && !Fcb->TdiDeviceName.Length && !Fcb->PollState);
    Destroy(&File);

    HOST_CHECK(Create(&File, Header + 20 + 2, 20, 0) == STATUS_SUCCESS);
    Fcb = File.FsContext;
    HOST_CHECK(Fcb->TdiDeviceName.Length == 20 && Fcb->TdiDeviceName.Buffer[9] == 0x4141 && Fcb->GroupID == 7 && !Fcb->PollState);
    HOST_CHECK(Fcb->Recv.Size == AfdReceiveWindowSize && Fcb->ReportedReceiveWindowSize == 0x10000 && Fcb->Send.Size == 0x10000);
    Destroy(&File);

    HOST_CHECK(Create(&File, Header + 20 + 2, 20, Datagram) == STATUS_SUCCESS);
    Fcb = File.FsContext;
    HOST_CHECK(Fcb->Flags == Datagram && Fcb->PollState == AFD_EVENT_SEND && Fcb->ReceiveWorkItem);
    Destroy(&File);

    HOST_CHECK(Create(&File, Header + 1, 2, 0) == STATUS_ACCESS_VIOLATION && !File.FsContext);
    HOST_CHECK(Create(&File, Header + 20 + 2, 0, 0) == STATUS_ACCESS_VIOLATION && !File.FsContext);
    HOST_CHECK(Create(&File, Header + 20 + 2, 22, 0) == STATUS_ACCESS_VIOLATION && !File.FsContext);
    HOST_CHECK(Create(&File, Header + 20 + 2, 0xfffffffe, 0) == STATUS_ACCESS_VIOLATION && !File.FsContext);
    HOST_CHECK(Create(&File, Header + 20 + 2, 19, 0) == STATUS_INVALID_PARAMETER && !File.FsContext);

    for (Fail = 1; Fail < 16; Fail++)
    {
        HostPoolFailAfter = Fail;
        Status = Create(&File, Header + 20 + 2, 20, Datagram);
        HostPoolFailAfter = -1;
        if (Status == STATUS_SUCCESS)
        {
            Destroy(&File);
            break;
        }
        HOST_CHECK(Status == STATUS_NO_MEMORY && !File.FsContext);
    }
    HOST_CHECK(Fail > 2 && Fail < 16);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Before);
}

static VOID
UnknownRequests(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    FILE_FS_DEVICE_INFORMATION Device = { 0, 0x55 };
    ULONG_PTR Information = 5;
    UCHAR Data[64] = { 0 };

    HOST_CHECK(Control(Socket, 0x12fff, Data, 4, NULL, 0, NULL) == STATUS_INVALID_DEVICE_REQUEST);
    HOST_CHECK(Control(Socket, 0, Data, 4, NULL, 0, NULL) == STATUS_INVALID_DEVICE_REQUEST);
    HOST_CHECK(Ask(Socket, IRP_MJ_INTERNAL_DEVICE_CONTROL, IOCTL_AFD_RECV, Data, 4, NULL, 0, NULL) == STATUS_INVALID_DEVICE_REQUEST);
    HOST_CHECK(Events(Socket) == AFD_EVENT_SEND);

    HOST_CHECK(Ask(Socket, IRP_MJ_QUERY_VOLUME_INFORMATION, FileFsDeviceInformation, NULL, 0, &Device, sizeof(Device), &Information) ==
               STATUS_SUCCESS);
    HOST_CHECK(Information == sizeof(Device) && Device.DeviceType == FILE_DEVICE_NAMED_PIPE && Device.Characteristics == 0);
    HOST_CHECK(Ask(Socket, IRP_MJ_QUERY_VOLUME_INFORMATION, FileFsDeviceInformation, NULL, 0, &Device, sizeof(Device) - 1, &Information) ==
               STATUS_INFO_LENGTH_MISMATCH && Information == 0);
    HOST_CHECK(Ask(Socket, IRP_MJ_QUERY_VOLUME_INFORMATION, FileFsSizeInformation, NULL, 0, Data, sizeof(Data), &Information) ==
               STATUS_INVALID_INFO_CLASS && Information == 0);
    CloseSocket(Socket);
}

static VOID
LoopbackHint(VOID)
{
    PTEST_SOCKET Socket = NewSocket(0);
    ULONG On = 1;

    HOST_CHECK(Control(Socket, SIO_LOOPBACK_FAST_PATH, &On, sizeof(On), NULL, 0, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Control(Socket, SIO_LOOPBACK_FAST_PATH, &On, 0, NULL, 0, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Control(Socket, SIO_LOOPBACK_FAST_PATH, NULL, 0, NULL, 0, NULL) == STATUS_INVALID_PARAMETER);
    CleanUp(Socket);
    HOST_CHECK(Control(Socket, SIO_LOOPBACK_FAST_PATH, &On, sizeof(On), NULL, 0, NULL) == STATUS_FILE_CLOSED);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    HOST_CHECK(Control(Socket, SIO_LOOPBACK_FAST_PATH, &On, sizeof(On), NULL, 0, NULL) == STATUS_NOT_IMPLEMENTED);
    CloseSocket(Socket);
    Socket = DatagramSocket();
    HOST_CHECK(Control(Socket, SIO_LOOPBACK_FAST_PATH, &On, sizeof(On), NULL, 0, NULL) == STATUS_NOT_IMPLEMENTED);
    CloseSocket(Socket);
}

/* The transport's own files, as handles of the caller */
static VOID
TransportHandles(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    AFD_TDI_HANDLE_DATA Handles;
    AFD_TDI_HANDLE_DATA32 Handles32;
    ULONG_PTR Information;
    ULONG Which, Closed;

    for (Which = 0; Which < 6; Which++)
    {
        const BOOLEAN Known = Which >= 1 && Which <= 3;

        Handles.TdiAddressHandle = Handles.TdiConnectionHandle = (HANDLE)0x55;
        HOST_CHECK(Control(Socket, IOCTL_AFD_GET_TDI_HANDLES, &Which, sizeof(Which), &Handles, sizeof(Handles), &Information) ==
                   (Known ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER));
        HOST_CHECK(Information == (Known ? sizeof(Handles) : 0));
        HOST_CHECK(Handles.TdiAddressHandle == (Known ? NULL : (HANDLE)0x55));
        HOST_CHECK(Handles.TdiConnectionHandle == (!Known ? (HANDLE)0x55 : Which & AFD_CONNECTION_HANDLE ? (HANDLE)&Socket->Transport : NULL));
    }
    Which = AFD_ADDRESS_HANDLE;
    HOST_CHECK(Control(Socket, IOCTL_AFD_GET_TDI_HANDLES, &Which, sizeof(Which), &Handles, sizeof(Handles) - 1, &Information) ==
               STATUS_BUFFER_TOO_SMALL && Information == 0);
    HOST_CHECK(Control(Socket, IOCTL_AFD_GET_TDI_HANDLES, &Which, sizeof(Which) - 1, &Handles, sizeof(Handles), NULL) ==
               STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(Control(Socket, IOCTL_AFD_GET_TDI_HANDLES, NULL, 0, &Handles, sizeof(Handles), NULL) == STATUS_BUFFER_TOO_SMALL);

    Caller32 = TRUE;
    Handles32.TdiAddressHandle = Handles32.TdiConnectionHandle = 0x55;
    HOST_CHECK(Control(Socket, IOCTL_AFD_GET_TDI_HANDLES, &Which, sizeof(Which), &Handles32, sizeof(Handles32), &Information) ==
               STATUS_SUCCESS && Information == sizeof(Handles32));
    HOST_CHECK(!Handles32.TdiAddressHandle && !Handles32.TdiConnectionHandle);
    HOST_CHECK(Control(Socket, IOCTL_AFD_GET_TDI_HANDLES, &Which, sizeof(Which), &Handles32, sizeof(Handles32) - 1, NULL) ==
               STATUS_BUFFER_TOO_SMALL);
    Caller32 = FALSE;

    /* The handles of a driver are not for the process it happens to run in, and nobody gets a handle he cannot be told of */
    Which = AFD_CONNECTION_HANDLE;
    HOST_CHECK(!(HandleAttributes & OBJ_KERNEL_HANDLE));
    Caller = KernelMode;
    HOST_CHECK(Control(Socket, IOCTL_AFD_GET_TDI_HANDLES, &Which, sizeof(Which), &Handles, sizeof(Handles), NULL) == STATUS_SUCCESS);
    Caller = UserMode;
    HOST_CHECK(HandleAttributes & OBJ_KERNEL_HANDLE);
    Closed = HandlesClosed;
    Which = AFD_ADDRESS_HANDLE | AFD_CONNECTION_HANDLE;
    ObReferenceObject(&Socket->Transport);
    Socket->Fcb->AddressFile.Object = &Socket->Transport;
    HOST_CHECK(Control(Socket, IOCTL_AFD_GET_TDI_HANDLES, &Which, sizeof(Which), (PVOID)8, sizeof(Handles), &Information) ==
               STATUS_ACCESS_VIOLATION && Information == 0);
    HOST_CHECK(HandlesClosed == Closed + 2);
    CloseSocket(Socket);
}

static VOID
StartAccept(PCALL Call, PTEST_SOCKET Listener, PTEST_SOCKET Socket)
{
    PAFD_SUPER_ACCEPT_INFO Info = (PAFD_SUPER_ACCEPT_INFO)Call->Request.Raw;

    *Info = (AFD_SUPER_ACCEPT_INFO){ &Socket->File, 0, 32, 32 };
    Submit(Call, Listener, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SUPER_ACCEPT, 64);
    HOST_CHECK(IsWaiting(Call) && Socket->Fcb->SuperAcceptIrp == Call->Irp);
}

/* An accept that names its socket ends with the request, with the listener and with that socket, which is free again afterwards */
static VOID
Accepting(VOID)
{
    PTEST_SOCKET Listener, Socket;
    LONG References;
    ULONG Way;
    CALL Call;

    for (Way = 0; Way < 3; Way++)
    {
        Listener = NewSocket(0);
        Socket = NewSocket(0);
        Listener->Fcb->SharedData.State = SOCKET_STATE_LISTENING;
        References = HostObjectReferences;
        StartAccept(&Call, Listener, Socket);
        if (Way == 0)
            Cancel(&Call);
        else
            CleanUp(Way == 1 ? Listener : Socket);
        HOST_CHECK(Done(&Call) == STATUS_CANCELLED);
        HOST_CHECK(!Socket->Fcb->SuperAcceptIrp && !Socket->Fcb->SuperAcceptListener);
        HOST_CHECK_MSG(HostObjectReferences == References, "way %u: %d references", Way, HostObjectReferences - References);
        CloseSocket(Socket);
        CloseSocket(Listener);
    }
}

/* Bytes that go with the end, and those the peer has sent with its own */
static VOID
DisconnectBytes(ULONG Set, ULONG SetSize, ULONG Get)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    ULONG_PTR Information = 5;
    CHAR Data[16] = "";
    ULONG Size = 8;

    HOST_CHECK(Control(Socket, Get, NULL, 0, Data, sizeof(Data), &Information) == STATUS_INVALID_PARAMETER && Information == 0);
    HOST_CHECK(Control(Socket, SetSize, &Size, 3, NULL, 0, NULL) == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(Control(Socket, Set, NULL, 0, NULL, 0, NULL) == STATUS_NO_MEMORY);
    HOST_CHECK(Control(Socket, SetSize, NULL, 0, NULL, 0, NULL) == STATUS_NO_MEMORY);
    HOST_CHECK(Control(Socket, SetSize, &Size, sizeof(Size), NULL, 0, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Control(Socket, Get, NULL, 0, Data, sizeof(Data), &Information) == STATUS_SUCCESS && Information == 0);
    HOST_CHECK(Control(Socket, Set, "bye", 3, NULL, 0, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Control(Socket, Get, NULL, 0, Data, sizeof(Data), &Information) == STATUS_SUCCESS && Information == 0);
    HOST_CHECK(Control(Socket, SetSize, &Size, sizeof(Size), NULL, 0, NULL) == STATUS_SUCCESS);

    /* What the transport hands out with the end, as much as there is room for */
    Socket->PeerBytes = "0123456789";
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS);
    HOST_CHECK(Control(Socket, Get, NULL, 0, Data, 4, &Information) == STATUS_SUCCESS && Information == 4 && !strcmp(Data, "0123"));
    HOST_CHECK(Control(Socket, Get, NULL, 0, Data, 16, &Information) == STATUS_SUCCESS && Information == 8 && !strcmp(Data, "01234567"));
    CloseSocket(Socket);
}

static VOID
AddressChanges(VOID)
{
    PTEST_SOCKET Socket = DatagramSocket(), Other = DatagramSocket(), Third = NewSocket(0);
    TA_ADDRESS Ip4 = { 0, TDI_ADDRESS_TYPE_IP }, Ip6 = { 0, TDI_ADDRESS_TYPE_IP6 };
    CALL First, Second, Lost;
    KEVENT Event;

    HOST_CHECK(OnNewAddress && OnLostAddress);
    if (!OnNewAddress || !OnLostAddress)
        return;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    SelectEvents(Socket, &Event, AFD_EVENT_ADDRESS_LIST_CHANGE);
    Submit(&First, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_ADDRESS_LIST_CHANGE, 0);
    Submit(&Second, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_ADDRESS_LIST_CHANGE, 0);
    Submit(&Lost, Third, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_ADDRESS_LIST_CHANGE, 0);
    First.Request.Raw[0] = 0;
    OnNewAddress(&Ip6, NULL, NULL);
    HOST_CHECK(IsWaiting(&First) && IsWaiting(&Second) && !Event.Header.SignalState);
    HOST_CHECK(Done(&Lost) == STATUS_SUCCESS);
    OnNewAddress(&Ip4, NULL, NULL);
    HOST_CHECK(Done(&First) == STATUS_SUCCESS && Done(&Second) == STATUS_SUCCESS && Event.Header.SignalState);
    HOST_CHECK(Enumerate(Socket, &Event, NULL) == AFD_EVENT_ADDRESS_LIST_CHANGE && Enumerate(Socket, &Event, NULL) == 0);
    HOST_CHECK(Events(Other) == AFD_EVENT_SEND);

    /* A caller that does not wait gets the event alone, once for each time it asks */
    OnLostAddress(&Ip4, NULL, NULL);
    HOST_CHECK(!Event.Header.SignalState);
    *(PULONG)&First.Request = AFD_IMMEDIATE;
    Submit(&First, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_ADDRESS_LIST_CHANGE, sizeof(ULONG));
    HOST_CHECK(Done(&First) == STATUS_CANT_WAIT && !(Events(Socket) & AFD_EVENT_ADDRESS_LIST_CHANGE));
    OnLostAddress(&Ip4, NULL, NULL);
    HOST_CHECK(Event.Header.SignalState && Enumerate(Socket, &Event, NULL) == AFD_EVENT_ADDRESS_LIST_CHANGE);

    Submit(&First, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_ADDRESS_LIST_CHANGE, 0);
    Cancel(&First);
    HOST_CHECK(Done(&First) == STATUS_CANCELLED);
    CancelledBefore = TRUE;
    Submit(&First, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_ADDRESS_LIST_CHANGE, 0);
    CancelledBefore = FALSE;
    HOST_CHECK(Done(&First) == STATUS_CANCELLED);

    /* A socket that is closed is not told any more */
    Submit(&First, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_ADDRESS_LIST_CHANGE, 0);
    SelectEvents(Socket, NULL, 0);
    CloseSocket(Socket);
    HOST_CHECK(Done(&First) == STATUS_CANCELLED);
    OnNewAddress(&Ip4, NULL, NULL);
    CloseSocket(Other);
    CloseSocket(Third);
}

static PTEST_SOCKET Sender;

static VOID
SendMeanwhile(VOID)
{
    while (Sender->Send)
        FinishSend(Sender, STATUS_SUCCESS);
}

static VOID
Cancelling(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    static CHAR Big[0x40000];
    CALL First, Second;

    /* Sends that wait, from the middle of the queue as well */
    Socket->HoldSends = TRUE;
    Send(&First, Socket, Big, sizeof(Big), AFD_OVERLAPPED, 0);
    Send(&Second, Socket, Big, sizeof(Big), AFD_OVERLAPPED, 0);
    Cancel(&Second);
    HOST_CHECK(Done(&Second) == STATUS_CANCELLED && IsWaiting(&First));
    Send(&Second, Socket, "z", 1, AFD_OVERLAPPED, 0);
    HOST_CHECK(IsWaiting(&Second));
    while (Socket->Send)
        FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(Done(&First) == STATUS_SUCCESS && Done(&Second) == STATUS_SUCCESS);
    HOST_CHECK(Socket->SentLength == sizeof(Big) + 1 && Socket->Sent[sizeof(Big)] == 'z');

    /* The transport is faster than the one who cancels */
    Send(&First, Socket, "!", 1, AFD_OVERLAPPED, TDI_SEND_EXPEDITED);
    HOST_CHECK(IsWaiting(&First));
    Sender = Socket;
    OnLock = SendMeanwhile;
    Cancel(&First);
    HOST_CHECK(!OnLock && Done(&First) == STATUS_SUCCESS && First.Io.Information == 1);
    CloseSocket(Socket);
}

static VOID
FastPath(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CALL Call;

    Call.Buffers[0] = (AFD_WSABUF){ 3, "abc" };
    Call.Request.Send = (AFD_SEND_INFO){ Call.Buffers, 1, 0, 0 };
    Call.Io.Information = 0;
    HOST_CHECK(!Fast(IOCTL_AFD_SEND, FALSE, &Call, Socket, sizeof(Call.Request.Send)));
    HOST_CHECK(Socket->SentLength == 0);
    HOST_CHECK(Fast(IOCTL_AFD_SEND, TRUE, &Call, Socket, sizeof(Call.Request.Send)));
    HOST_CHECK(Call.Io.Status == STATUS_SUCCESS && Call.Io.Information == 3 && SentIs(Socket, "abc"));
    HOST_CHECK(!Fast(IOCTL_AFD_GET_INFO, TRUE, &Call, Socket, sizeof(Call.Request.Info)));
    CloseSocket(Socket);
}

VOID
TestDriver(VOID)
{
    Creating();
    UnknownRequests();
    LoopbackHint();
    TransportHandles();
    Accepting();
    DisconnectBytes(IOCTL_AFD_SET_DISCONNECT_DATA, IOCTL_AFD_SET_DISCONNECT_DATA_SIZE, IOCTL_AFD_GET_DISCONNECT_DATA);
    DisconnectBytes(IOCTL_AFD_SET_DISCONNECT_OPTIONS, IOCTL_AFD_SET_DISCONNECT_OPTIONS_SIZE, IOCTL_AFD_GET_DISCONNECT_OPTIONS);
    AddressChanges();
    Cancelling();
    FastPath();
}
