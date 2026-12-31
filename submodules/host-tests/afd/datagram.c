/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Receiving datagrams: buffers, address, control data, the queue and its limits
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"

typedef struct _MESSAGE
{
    CALL Call;
    TA_IP_ADDRESS From;
    INT FromLength;
    UCHAR Control[64];
    ULONG ControlLength, Flags;
} MESSAGE, *PMESSAGE;

/* recvfrom, or WSARecvMsg if there is room for control data */
static VOID
ReceiveFrom(PMESSAGE Message, PTEST_SOCKET Socket, PVOID Buffer, ULONG Length, ULONG AfdFlags, ULONG TdiFlags, LONG ControlLength)
{
    PAFD_RECV_MSG_INFO Request = &Message->Call.Request.Message;

    C_ASSERT(sizeof(AFD_RECV_MSG_INFO) <= sizeof(Message->Call.Request));
    Message->Call.Buffers[0] = (AFD_WSABUF){ min(Length, 3), Buffer };
    Message->Call.Buffers[1] = (AFD_WSABUF){ Length - min(Length, 3), (PCHAR)Buffer + 3 };
    Message->FromLength = sizeof(Message->From);
    RtlFillMemory(Message->Control, sizeof(Message->Control), 0xcc);
    Message->ControlLength = max(ControlLength, 0);
    Message->Flags = 0x5555;
    Request->Datagram.BufferArray = Message->Call.Buffers;
    Request->Datagram.BufferCount = 2;
    Request->Datagram.AfdFlags = AfdFlags;
    Request->Datagram.TdiFlags = TdiFlags;
    Request->Datagram.Address = &Message->From;
    Request->Datagram.AddressLength = &Message->FromLength;
    Request->ControlBuffer = ControlLength > 0 ? Message->Control : NULL;
    Request->ControlLength = &Message->ControlLength;
    Request->MsgFlags = &Message->Flags;
    Submit(&Message->Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_RECV_DATAGRAM,
           ControlLength < 0 ? sizeof(AFD_RECV_INFO_UDP) : sizeof(AFD_RECV_MSG_INFO));
}

static BOOLEAN
Came(PMESSAGE Message, NTSTATUS Status, ULONG Length, USHORT Port)
{
    /* The address comes as a program knows it: the family, then the rest */
    PUSHORT From = (PUSHORT)&Message->From;

    return Done(&Message->Call) == Status && Message->Call.Io.Information == Length &&
           Message->FromLength == sizeof(USHORT) + TDI_ADDRESS_LENGTH_IP && From[0] == TDI_ADDRESS_TYPE_IP && From[1] == Port;
}

static VOID
Queue(VOID)
{
    PTEST_SOCKET Socket = DatagramSocket();
    MESSAGE First, Second;
    CHAR A[16] = "", B[16] = "";

    HOST_CHECK(Events(Socket) == AFD_EVENT_SEND);
    ReceiveFrom(&First, Socket, A, 8, AFD_IMMEDIATE, TDI_RECEIVE_NORMAL, -1);
    HOST_CHECK(Done(&First.Call) == STATUS_CANT_WAIT);

    /* Waiting receives, the oldest first */
    ReceiveFrom(&First, Socket, A, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL, -1);
    ReceiveFrom(&Second, Socket, B, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL, -1);
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "hello", 5, NULL, 0);
    HOST_CHECK(Came(&First, STATUS_SUCCESS, 5, 1) && !strcmp(A, "hello") && IsWaiting(&Second.Call));
    ArriveDatagram(Socket, STATUS_SUCCESS, 2, "", 0, NULL, 0);
    HOST_CHECK(Came(&Second, STATUS_SUCCESS, 0, 2) && Events(Socket) == AFD_EVENT_SEND);

    /* Datagrams that wait */
    ArriveDatagram(Socket, STATUS_SUCCESS, 3, "0123456789", 10, NULL, 0);
    ArriveDatagram(Socket, STATUS_SUCCESS, 4, "xyz", 3, NULL, 0);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_SEND | AFD_EVENT_RECEIVE) && Unread(Socket) == 13);
    ReceiveFrom(&First, Socket, A, 4, 0, TDI_RECEIVE_NORMAL | TDI_RECEIVE_PEEK, -1);
    HOST_CHECK(Came(&First, STATUS_BUFFER_OVERFLOW, 4, 3) && !memcmp(A, "0123o", 5) && Unread(Socket) == 13);
    ReceiveFrom(&First, Socket, A, 4, 0, TDI_RECEIVE_NORMAL, -1);
    HOST_CHECK(Came(&First, STATUS_BUFFER_OVERFLOW, 4, 3) && Unread(Socket) == 3);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_SEND | AFD_EVENT_RECEIVE));
    ReceiveFrom(&First, Socket, B, 16, 0, TDI_RECEIVE_NORMAL, -1);
    HOST_CHECK(Came(&First, STATUS_SUCCESS, 3, 4) && !strcmp(B, "xyz") && Events(Socket) == AFD_EVENT_SEND);

    /* A peek that waits leaves the datagram to the next */
    ReceiveFrom(&First, Socket, A, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL | TDI_RECEIVE_PEEK, -1);
    ReceiveFrom(&Second, Socket, B, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL, -1);
    ArriveDatagram(Socket, STATUS_SUCCESS, 5, "both", 5, NULL, 0);
    HOST_CHECK(Came(&First, STATUS_SUCCESS, 5, 5) && !strcmp(A, "both"));
    HOST_CHECK(Came(&Second, STATUS_SUCCESS, 5, 5) && !strcmp(B, "both") && !Unread(Socket));

    /* recv on a datagram socket */
    ArriveDatagram(Socket, STATUS_SUCCESS, 6, "recv", 5, NULL, 0);
    HOST_CHECK(Get(Socket, A, 16, TDI_RECEIVE_NORMAL) == 5 && !strcmp(A, "recv"));
    HOST_CHECK(Get(Socket, A, 16, TDI_RECEIVE_NORMAL) == STATUS_CANT_WAIT);
    Receive(&First.Call, Socket, A, 16, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    ArriveDatagram(Socket, STATUS_SUCCESS, 7, "more", 5, NULL, 0);
    HOST_CHECK(Done(&First.Call) == STATUS_SUCCESS && First.Call.Io.Information == 5 && !strcmp(A, "more"));
    HOST_CHECK(!FastReceive(&First.Call, Socket, 1, 0, TDI_RECEIVE_NORMAL));

    ReceiveFrom(&First, Socket, A, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL, -1);
    Cancel(&First.Call);
    HOST_CHECK(Done(&First.Call) == STATUS_CANCELLED);
    CloseSocket(Socket);
}

/* What the system keeps for a socket: one more as long as there is room at all */
static VOID
Limits(VOID)
{
    PTEST_SOCKET Socket = DatagramSocket();
    CHAR Data[16] = "";

    SetSocket(Socket, AFD_INFO_RECEIVE_WINDOW_SIZE, 10);
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "123456", 6, NULL, 0);
    HOST_CHECK(Get(Socket, Data, 16, TDI_RECEIVE_NORMAL) == 6);
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "123456", 6, NULL, 0);
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "abcdef", 6, NULL, 0);
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "lost", 4, NULL, 0);
    HOST_CHECK(Unread(Socket) == 12);
    HOST_CHECK(Get(Socket, Data, 16, TDI_RECEIVE_NORMAL) == 6 && Get(Socket, Data, 16, TDI_RECEIVE_NORMAL) == 6);
    HOST_CHECK(!memcmp(Data, "abcdef", 6));
    HOST_CHECK(Get(Socket, Data, 16, TDI_RECEIVE_NORMAL) == STATUS_CANT_WAIT);

    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "0123456789", 10, NULL, 0);
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "lost", 4, NULL, 0);
    HOST_CHECK(Unread(Socket) == 10 && Get(Socket, Data, 16, TDI_RECEIVE_NORMAL) == 10);

    SetSocket(Socket, AFD_INFO_RECEIVE_WINDOW_SIZE, 0);
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "", 0, NULL, 0);
    HOST_CHECK(Get(Socket, Data, 16, TDI_RECEIVE_NORMAL) == 0);
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "one", 3, NULL, 0);
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "two", 3, NULL, 0);
    HOST_CHECK(Get(Socket, Data, 16, TDI_RECEIVE_NORMAL) == 3 && !memcmp(Data, "one", 3));
    HOST_CHECK(Get(Socket, Data, 16, TDI_RECEIVE_NORMAL) == STATUS_CANT_WAIT);
    CloseSocket(Socket);
}

/* A report that nobody took a datagram fails one receive */
static VOID
Unreachable(VOID)
{
    PTEST_SOCKET Socket = DatagramSocket();
    CHAR Data[16];
    MESSAGE Message;

    ArriveDatagram(Socket, STATUS_PORT_UNREACHABLE, 9, "", 0, NULL, 0);
    ArriveDatagram(Socket, STATUS_PORT_UNREACHABLE, 9, "", 0, NULL, 0);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_SEND | AFD_EVENT_RECEIVE));
    HOST_CHECK(Socket->Fcb->PollStatus[FD_READ_BIT] == STATUS_PORT_UNREACHABLE);
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "data", 4, NULL, 0);
    ReceiveFrom(&Message, Socket, Data, 8, 0, TDI_RECEIVE_NORMAL, -1);
    HOST_CHECK(Came(&Message, STATUS_PORT_UNREACHABLE, 0, 9));
    HOST_CHECK(Socket->Fcb->PollStatus[FD_READ_BIT] == STATUS_SUCCESS);
    HOST_CHECK(Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == 4 && Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == STATUS_CANT_WAIT);
    ReceiveFrom(&Message, Socket, Data, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL, -1);
    ArriveDatagram(Socket, STATUS_PORT_UNREACHABLE, 9, "", 0, NULL, 0);
    HOST_CHECK(Came(&Message, STATUS_PORT_UNREACHABLE, 0, 9));
    CloseSocket(Socket);
}

static VOID
ConnectedPeer(VOID)
{
    PTEST_SOCKET Socket = DatagramSocket();
    UCHAR Space[64] = { 0 };
    PTRANSPORT_ADDRESS Other = (PTRANSPORT_ADDRESS)Space;
    CHAR Data[16];
    TA_IP_ADDRESS Peer = { 1, { { TDI_ADDRESS_LENGTH_IP, TDI_ADDRESS_TYPE_IP, { { 77, 0x0100007f } } } } };

    Socket->Fcb->RemoteAddress = TaCopyTransportAddress((PTRANSPORT_ADDRESS)&Peer);
    ArriveDatagram(Socket, STATUS_SUCCESS, 76, "no", 2, NULL, 0);
    HOST_CHECK(!Unread(Socket) && Events(Socket) == AFD_EVENT_SEND);
    ArriveDatagram(Socket, STATUS_SUCCESS, 77, "yes", 3, NULL, 0);
    HOST_CHECK(Unread(Socket) == 3 && Get(Socket, Data, 16, TDI_RECEIVE_NORMAL) == 3);
    ExFreePoolWithTag(Socket->Fcb->RemoteAddress, AFD_TAG_TRANSPORT_ADDRESS);

    /* No address at all takes from everybody, one of another family from nobody here */
    Socket->Fcb->RemoteAddress = TaCopyTransportAddress(Other);
    ArriveDatagram(Socket, STATUS_SUCCESS, 76, "all", 3, NULL, 0);
    HOST_CHECK(Unread(Socket) == 3 && Get(Socket, Data, 16, TDI_RECEIVE_NORMAL) == 3);
    ExFreePoolWithTag(Socket->Fcb->RemoteAddress, AFD_TAG_TRANSPORT_ADDRESS);
    Other->TAAddressCount = 1;
    Other->Address[0].AddressLength = TDI_ADDRESS_LENGTH_IP6;
    Other->Address[0].AddressType = TDI_ADDRESS_TYPE_IP6;
    Socket->Fcb->RemoteAddress = TaCopyTransportAddress(Other);
    ArriveDatagram(Socket, STATUS_SUCCESS, 76, "none", 4, NULL, 0);
    HOST_CHECK(!Unread(Socket));
    CloseSocket(Socket);
}

static ULONG
AddControl(PUCHAR Control, ULONG Length, LONG Type, const VOID *Data, ULONG DataLength)
{
    TDI_CMSGHDR *Header = (TDI_CMSGHDR *)(Control + Length);

    TDI_INIT_CMSGHDR(Header, 0, Type, DataLength);
    RtlCopyMemory(TDI_CMSG_DATA(Header), Data, DataLength);
    return Length + (ULONG)TDI_CMSG_SPACE(DataLength);
}

static VOID
Control(VOID)
{
    PTEST_SOCKET Socket = DatagramSocket();
    UCHAR Sent[128] __attribute__((aligned(16))) = { 0 };
    ULONG Length, Index;
    CHAR Data[8];
    MESSAGE Message;

    Length = AddControl(Sent, 0, 19, "\1\2\3\4\5\6\7", 8);
    Length = AddControl(Sent, Length, 21, "tos", 4);

    ReceiveFrom(&Message, Socket, Data, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL, 64);
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "abcde", 5, Sent, Length);
    HOST_CHECK(Came(&Message, STATUS_SUCCESS, 5, 1) && Message.Flags == 0 && Message.ControlLength == Length);
    HOST_CHECK(!memcmp(Message.Control, Sent, Length) && Message.Control[Length] == 0xcc);

    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "abcde", 5, Sent, Length);
    ReceiveFrom(&Message, Socket, Data, 5, 0, TDI_RECEIVE_NORMAL, Length);
    HOST_CHECK(Came(&Message, STATUS_SUCCESS, 5, 1) && Message.Flags == 0 && Message.ControlLength == Length);

    /* Too little room for the control data, for the data, for both, and none wanted */
    for (Index = 0; Index < 4; Index++)
    {
        static const ULONG DataRoom[] = { 8, 4, 4, 8 }, Flags[] = { MSG_CTRUNC, MSG_TRUNC, MSG_TRUNC | MSG_CTRUNC, MSG_CTRUNC };
        static const LONG ControlRoom[] = { 47, 64, 1, 0 };

        ArriveDatagram(Socket, STATUS_SUCCESS, 1, "abcde", 5, Sent, Length);
        ReceiveFrom(&Message, Socket, Data, DataRoom[Index], 0, TDI_RECEIVE_NORMAL, ControlRoom[Index]);
        HOST_CHECK(Came(&Message, STATUS_BUFFER_OVERFLOW, min(5, DataRoom[Index]), 1));
        HOST_CHECK(Message.Flags == Flags[Index] && Message.ControlLength == Length);
        HOST_CHECK(Message.Control[0] == (Flags[Index] & MSG_CTRUNC ? 0xcc : Sent[0]));
    }

    /* None sent, and a header that claims more than there is */
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "abcde", 5, NULL, 0);
    ReceiveFrom(&Message, Socket, Data, 8, 0, TDI_RECEIVE_NORMAL, 64);
    HOST_CHECK(Came(&Message, STATUS_SUCCESS, 5, 1) && Message.Flags == 0 && Message.ControlLength == 0);
    ((TDI_CMSGHDR *)(Sent + TDI_CMSG_SPACE(8)))->cmsg_len = 1000;
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "abcde", 5, Sent, Length);
    ReceiveFrom(&Message, Socket, Data, 8, 0, TDI_RECEIVE_NORMAL, 64);
    HOST_CHECK(Came(&Message, STATUS_SUCCESS, 5, 1) && Message.ControlLength == TDI_CMSG_SPACE(8));
    CloseSocket(Socket);
}

/* A 32-bit program: headers of three ULONGs, everything aligned to four bytes */
static VOID
Control32(VOID)
{
    static struct { ULONG Length, Buffer; } Buffers[1];
    static struct
    {
        ULONG BufferArray, BufferCount, AfdFlags, TdiFlags, Address, AddressLength, ControlBuffer, ControlLength, MsgFlags;
    } Request;
    static UCHAR ControlData[64];
    static ULONG ControlLength, Flags;
    static USHORT From[8];
    static INT FromLength;
    static CHAR Data[8];
    static const ULONG Expected[] = { 20, 0, 19, 0x04030201, 0x00070605, 16, 0, 21, 0x00736f74 };
    PTEST_SOCKET Socket = DatagramSocket();
    UCHAR Sent[128] __attribute__((aligned(16))) = { 0 };
    ULONG Length;
    CALL Call;

    Length = AddControl(Sent, 0, 19, "\1\2\3\4\5\6\7", 8);
    Length = AddControl(Sent, Length, 21, "tos", 4);
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "abcde", 5, Sent, Length);

    Buffers[0].Length = sizeof(Data);
    Buffers[0].Buffer = PtrToUlong(Data);
    Request.BufferArray = PtrToUlong(Buffers);
    Request.BufferCount = 1;
    Request.TdiFlags = TDI_RECEIVE_NORMAL;
    Request.Address = PtrToUlong(From);
    Request.AddressLength = PtrToUlong(&FromLength);
    Request.ControlBuffer = PtrToUlong(ControlData);
    Request.ControlLength = PtrToUlong(&ControlLength);
    Request.MsgFlags = PtrToUlong(&Flags);
    FromLength = sizeof(From);
    ControlLength = sizeof(ControlData);
    RtlCopyMemory(&Call.Request, &Request, sizeof(Request));
    Caller32 = TRUE;
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_RECV_DATAGRAM, sizeof(Request));
    Caller32 = FALSE;
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 5 && !strcmp(Data, "abcde"));
    HOST_CHECK(ControlLength == sizeof(Expected) && Flags == 0 && !memcmp(ControlData, Expected, sizeof(Expected)));
    HOST_CHECK(FromLength == 16 && From[0] == TDI_ADDRESS_TYPE_IP && From[1] == 1);
    CloseSocket(Socket);
}

/* The transport may complete a receive while someone else has the socket, or at a raised level */
static VOID
Deferred(VOID)
{
    PTEST_SOCKET Socket = DatagramSocket();
    CHAR Data[8] = "";
    MESSAGE Message;
    KIRQL Irql;

    ReceiveFrom(&Message, Socket, Data, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL, -1);
    MutexTaken = TRUE;
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "later", 5, NULL, 0);
    HOST_CHECK(IsWaiting(&Message.Call) && !Socket->Waiting && HostQueuedWorkItems() == 1);
    MutexTaken = FALSE;
    HostRunWorkItems();
    HOST_CHECK(Came(&Message, STATUS_SUCCESS, 5, 1) && !strcmp(Data, "later") && Socket->Waiting);

    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "higher", 6, NULL, 0);
    KeLowerIrql(Irql);
    HOST_CHECK(!Unread(Socket) && HostQueuedWorkItems() == 1);
    HostRunWorkItems();
    HOST_CHECK(Unread(Socket) == 6 && Socket->Waiting);
    CloseSocket(Socket);
}

static VOID
Endings(VOID)
{
    PTEST_SOCKET Socket = DatagramSocket();
    CHAR Data[8];
    MESSAGE First, Second;

    ReceiveFrom(&First, Socket, Data, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL, 64);
    Receive(&Second.Call, Socket, Data, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    CloseSocket(Socket);
    HOST_CHECK(!NT_SUCCESS(Done(&First.Call)) && !NT_SUCCESS(Done(&Second.Call)));

    Socket = DatagramSocket();
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "abc", 3, NULL, 0);
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "def", 3, NULL, 0);
    CloseSocket(Socket);

    Socket = DatagramSocket();
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_RECV) == STATUS_SUCCESS);
    ReceiveFrom(&First, Socket, Data, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL, -1);
    HOST_CHECK(Done(&First.Call) == STATUS_END_OF_FILE);
    HOST_CHECK(Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == STATUS_END_OF_FILE);
    CloseSocket(Socket);

    Socket = NewSocket(AFD_ENDPOINT_CONNECTIONLESS | AFD_ENDPOINT_MESSAGE_ORIENTED);
    ReceiveFrom(&First, Socket, Data, 8, 0, TDI_RECEIVE_NORMAL, -1);
    HOST_CHECK(Done(&First.Call) == STATUS_INVALID_PARAMETER);
    CloseSocket(Socket);

    /* Buffers that are not there */
    Socket = DatagramSocket();
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "abc", 3, NULL, 0);
    BadPage = &First.Flags;
    ReceiveFrom(&First, Socket, Data, 8, 0, TDI_RECEIVE_NORMAL, 64);
    HOST_CHECK(Done(&First.Call) == STATUS_ACCESS_VIOLATION);
    BadPage = Data;
    ReceiveFrom(&First, Socket, Data, 8, 0, TDI_RECEIVE_NORMAL, -1);
    HOST_CHECK(Done(&First.Call) == STATUS_ACCESS_VIOLATION);
    BadPage = NULL;
    HOST_CHECK(Unread(Socket) == 3);
    CloseSocket(Socket);
}

/* A receive that waits is not forgotten when memory is short or the transport fails */
static VOID
NoMemory(VOID)
{
    PTEST_SOCKET Socket;
    CHAR Data[8];
    CALL Call;
    LONG Fail;

    for (Fail = 1; Fail < 8; Fail++)
    {
        Socket = DatagramSocket();
        Receive(&Call, Socket, Data, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
        HostPoolFailAfter = Fail;
        ArriveDatagram(Socket, STATUS_SUCCESS, 1, "abc", 3, NULL, 0);
        HostPoolFailAfter = -1;
        if (IsWaiting(&Call))
        {
            HOST_CHECK_MSG(Socket->Waiting != NULL, "%d: nothing can come any more", Fail);
            if (Socket->Waiting)
                ArriveDatagram(Socket, STATUS_SUCCESS, 1, "def", 3, NULL, 0);
            else
                Cancel(&Call);
        }
        HOST_CHECK(Done(&Call) == STATUS_SUCCESS ? Call.Io.Information == 3 : Call.Io.Information == 0);

        /* The next receive starts again */
        Receive(&Call, Socket, Data, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
        HOST_CHECK(IsWaiting(&Call) && Socket->Waiting);
        ArriveDatagram(Socket, STATUS_SUCCESS, 1, "ghi", 3, NULL, 0);
        HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 3 && !memcmp(Data, "ghi", 3));
        CloseSocket(Socket);
    }

    Socket = DatagramSocket();
    Receive(&Call, Socket, Data, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    CompleteWaiting(Socket, STATUS_INSUFFICIENT_RESOURCES, 0);
    HOST_CHECK(!IsWaiting(&Call) || Socket->Waiting);
    if (IsWaiting(&Call))
        Cancel(&Call);
    Done(&Call);
    CloseSocket(Socket);

    Socket = DatagramSocket();
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "abc", 3, NULL, 0);
    CompleteWaiting(Socket, STATUS_INSUFFICIENT_RESOURCES, 0);
    HOST_CHECK(Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == 3 && Socket->Waiting);
    CloseSocket(Socket);

    /* The buffers of the program cannot be mapped */
    for (Fail = 0; Fail < 8; Fail++)
    {
        MESSAGE Message;

        Socket = DatagramSocket();
        ArriveDatagram(Socket, STATUS_SUCCESS, 1, "abcdef", 6, NULL, 0);
        MapFailAfter = Fail;
        ReceiveFrom(&Message, Socket, Data, 8, 0, TDI_RECEIVE_NORMAL, 64);
        MapFailAfter = -1;
        if (Done(&Message.Call) == STATUS_SUCCESS)
            HOST_CHECK(Fail == 7 && Message.Call.Io.Information == 6 && !memcmp(Data, "abcdef", 6));
        else
            HOST_CHECK(Message.Call.Io.Status == STATUS_INSUFFICIENT_RESOURCES && Unread(Socket) == 6);
        CloseSocket(Socket);
    }
}

/* Receives that wait go on after the program gave up receiving, and datagrams are still stored */
static VOID
OwnReceiveShutdown(VOID)
{
    PTEST_SOCKET Socket = DatagramSocket();
    CHAR Data[8];
    CALL Calls[2];

    Receive(&Calls[0], Socket, Data, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    Receive(&Calls[1], Socket, Data, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_RECV) == STATUS_SUCCESS);
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "hello", 5, NULL, 0);
    HOST_CHECK(Done(&Calls[0]) == STATUS_SUCCESS && Calls[0].Io.Information == 5 && !memcmp(Data, "hello", 5));
    HOST_CHECK(IsWaiting(&Calls[1]));
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "bye", 3, NULL, 0);
    HOST_CHECK(Done(&Calls[1]) == STATUS_SUCCESS && Calls[1].Io.Information == 3);
    HOST_CHECK(Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == STATUS_END_OF_FILE);
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "hello", 5, NULL, 0);
    HOST_CHECK(Unread(Socket) == 5 && Events(Socket) == (AFD_EVENT_RECEIVE | AFD_EVENT_SEND));

    /* A transport that refuses is not asked again and again */
    CompleteWaiting(Socket, STATUS_CANCELLED, 0);
    HOST_CHECK(!Socket->Waiting);
    CloseSocket(Socket);
}

VOID
TestDatagram(VOID)
{
    Queue();
    Limits();
    Unreachable();
    ConnectedPeer();
    Control();
    Control32();
    Deferred();
    Endings();
    OwnReceiveShutdown();
    NoMemory();
}
