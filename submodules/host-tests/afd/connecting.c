/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Connecting a socket: what a program may ask, what the transport answers, and a program that gives up
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"

#define HEADER FIELD_OFFSET(AFD_CONNECT_INFO, RemoteAddress)

typedef union _CONNECT_REQUEST
{
    AFD_CONNECT_INFO Info;
    UCHAR Space[160];
} CONNECT_REQUEST, *PCONNECT_REQUEST;

static const USHORT Types[] = { TDI_ADDRESS_TYPE_IP, TDI_ADDRESS_TYPE_IP6 };

static ULONG
Fill(PCONNECT_REQUEST Request, USHORT Type, USHORT Number)
{
    RtlZeroMemory(Request, sizeof(*Request));
    return HEADER + MakeAddress(&Request->Info.RemoteAddress, Type, Number, FALSE);
}

static VOID
Start(PCALL Call, PTEST_SOCKET Socket, USHORT Type, USHORT Number)
{
    CONNECT_REQUEST Request;
    ULONG Length = Fill(&Request, Type, Number);

    SubmitBuffers(Call, Socket, IOCTL_AFD_CONNECT, &Request, Length, NULL, 0);
}

static NTSTATUS
Try(PTEST_SOCKET Socket, PVOID Request, ULONG Length)
{
    NTSTATUS Status;
    CALL Call;

    SubmitBuffers(&Call, Socket, IOCTL_AFD_CONNECT, Request, Length, NULL, 0);
    Status = Done(&Call);
    HOST_CHECK(NT_SUCCESS(Status) || Call.Io.Information == 0);
    return Status;
}

static NTSTATUS
PeerName(PTEST_SOCKET Socket, PVOID Name, ULONG Length)
{
    CALL Call;

    SubmitBuffers(&Call, Socket, IOCTL_AFD_GET_PEER_NAME, NULL, 0, Name, Length);
    return Done(&Call);
}

/* The socket works in both directions */
static VOID
Exchange(PTEST_SOCKET Socket, PTEST_SOCKET Connection)
{
    CHAR Data[8] = "";

    Connection->SentLength = 0;
    HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS && SentIs(Connection, "x"));
    Arrive(Connection, "abc", 3);
    HOST_CHECK(Get(Socket, Data, sizeof(Data), TDI_RECEIVE_NORMAL) == 3 && !strcmp(Data, "abc"));
}

/* After everything that went wrong the socket can still be connected, over one connection that is not one of before */
static VOID
CanConnect(PTEST_SOCKET Socket)
{
    PTEST_SOCKET Connection;
    CALL Call;

    Start(&Call, Socket, TDI_ADDRESS_TYPE_IP, 77);
    Connection = Attempt(Socket);
    HOST_CHECK(IsWaiting(&Call) && Connection && Connection->Connecting);
    if (Connection && Connection->Connecting)
    {
        AnswerConnect(Connection, STATUS_SUCCESS);
        HOST_CHECK(Done(&Call) == STATUS_SUCCESS);
        HOST_CHECK_MSG(OpenConnections == 1, "%u connections are open", OpenConnections);
        Exchange(Socket, Connection);
    }
    else
    {
        Done(&Call);
    }
}

static VOID
Requests(VOID)
{
    PTEST_SOCKET Socket = BoundSocket(TDI_ADDRESS_TYPE_IP), Other;
    CONNECT_REQUEST Request;
    ULONG Length = Fill(&Request, TDI_ADDRESS_TYPE_IP, 3), Index;
    PVOID Short;

    for (Index = 0; Index < Length; Index++)
    {
        Short = malloc(Index + 1);
        RtlCopyMemory(Short, &Request, Index);
        HOST_CHECK_MSG(Try(Socket, Short, Index) == STATUS_INVALID_PARAMETER, "%u bytes", Index);
        free(Short);
    }
    for (Index = 0; Index < 4; Index++)
    {
        static const ULONG Counts[] = { 0, 3, 0x10000, MAXULONG };

        Request.Info.RemoteAddress.TAAddressCount = Counts[Index];
        HOST_CHECK_MSG(Try(Socket, &Request, sizeof(Request)) == STATUS_INVALID_PARAMETER, "%u addresses", Counts[Index]);
    }

    /* An address that is longer than those of its kind */
    Fill(&Request, TDI_ADDRESS_TYPE_IP, 3);
    Request.Info.RemoteAddress.Address[0].AddressLength = 100;
    HOST_CHECK(Try(Socket, &Request, sizeof(Request)) == STATUS_INVALID_PARAMETER);
    Fill(&Request, TDI_ADDRESS_TYPE_IP, 3);
    Request.Info.RemoteAddress.Address[0].AddressType = 0x7000;
    HOST_CHECK(Try(Socket, &Request, sizeof(Request)) == STATUS_INVALID_PARAMETER);

    HOST_CHECK(Try(Socket, NOWHERE, Length) == STATUS_ACCESS_VIOLATION);
    OnProbe = ProbeSystem;
    HOST_CHECK(Try(Socket, KernelBytes, Length) == STATUS_ACCESS_VIOLATION);
    OnProbe = NULL;
    HOST_CHECK(Events(Socket) == 0 && !Attempt(Socket) && OpenConnections == 0);
    CanConnect(Socket);
    CloseSocket(Socket);

    /* Sockets that cannot be connected */
    Fill(&Request, TDI_ADDRESS_TYPE_IP, 3);
    Socket = ListeningSocket(TDI_ADDRESS_TYPE_IP);
    HOST_CHECK(Try(Socket, &Request, Length) == STATUS_INVALID_PARAMETER);
    CloseSocket(Socket);
    Socket = NewSocket(0);
    Binding = Socket;
    HOST_CHECK(Try(Socket, &Request, Length) == STATUS_INVALID_PARAMETER);
    Binding = NULL;
    CloseSocket(Socket);
    Socket = NewSocket(AFD_ENDPOINT_CONNECTIONLESS | AFD_ENDPOINT_MESSAGE_ORIENTED);
    HOST_CHECK(Try(Socket, &Request, Length) == STATUS_INVALID_PARAMETER);
    CloseSocket(Socket);

    /* One that is to take the next connection of a listener */
    Other = ListeningSocket(TDI_ADDRESS_TYPE_IP);
    Socket = BoundSocket(TDI_ADDRESS_TYPE_IP);
    Socket->Fcb->SuperAcceptIrp = (PIRP)Socket;
    HOST_CHECK(Try(Socket, &Request, Length) == STATUS_INVALID_PARAMETER);
    Socket->Fcb->SuperAcceptIrp = NULL;
    CloseSocket(Socket);
    CloseSocket(Other);
    ForgetConnections();
}

/* A driver need not bind its socket before */
static VOID
Drivers(VOID)
{
    PTEST_SOCKET Socket = NewSocket(0), Connection;
    CALL Call;

    CallerMode = KernelMode;
    Binding = Socket;
    BindStatus = STATUS_ADDRESS_ALREADY_EXISTS;
    Start(&Call, Socket, TDI_ADDRESS_TYPE_IP6, 9);
    HOST_CHECK(Done(&Call) == STATUS_ADDRESS_ALREADY_EXISTS && Socket->Fcb->SharedData.State == SOCKET_STATE_CREATED);
    BindStatus = STATUS_SUCCESS;
    Joining = Socket;
    Start(&Call, Socket, TDI_ADDRESS_TYPE_IP6, 9);
    Binding = Joining = NULL;
    CallerMode = UserMode;
    Connection = Socket;
    HOST_CHECK(IsWaiting(&Call) && Connection->Connecting);
    AnswerConnect(Connection, STATUS_SUCCESS);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS);
    Exchange(Socket, Connection);
    CloseSocket(Socket);
}

static VOID
Answers(USHORT Type)
{
    PTEST_SOCKET Socket = BoundSocket(Type), Connection;
    ULONG Space[40], Name[40], Length = MakeAddress((PTRANSPORT_ADDRESS)Space, Type, 5, FALSE);
    CONNECT_REQUEST Request;
    CALL Call, Second;

    HOST_CHECK(PeerName(Socket, Name, sizeof(Name)) == STATUS_INVALID_PARAMETER);
    Start(&Call, Socket, Type, 5);
    Connection = Attempt(Socket);
    HOST_CHECK(IsWaiting(&Call) && Connection && Connection->Connecting);
    if (!Connection || !Connection->Connecting)
        HostFail("the driver does not connect");
    HOST_CHECK(Connection->Call->RemoteAddressLength == (LONG)Length && !memcmp(Connection->Call->RemoteAddress, Space, Length));
    HOST_CHECK(!Connection->Call->UserDataLength && !Connection->Call->OptionsLength);
    HOST_CHECK(Events(Socket) == 0 && Connection->Receives == 0);
    Fill(&Request, Type, 6);
    HOST_CHECK(Try(Socket, &Request, HEADER + Length) == STATUS_ADDRESS_ALREADY_ASSOCIATED);
    HOST_CHECK(IsWaiting(&Call) && Connection == Attempt(Socket) && OpenConnections == 1);

    AnswerConnect(Connection, STATUS_SUCCESS);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 0);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_CONNECT | AFD_EVENT_SEND) && Connection->Receives == 1);
    HOST_CHECK(Connection->LongestReceive == Socket->Fcb->Recv.Size);
    RtlFillMemory(Name, sizeof(Name), 0xcc);
    HOST_CHECK(PeerName(Socket, Name, sizeof(Name)) == STATUS_SUCCESS && !memcmp(Name, Space, Length));
    HOST_CHECK(Try(Socket, &Request, HEADER + Length) == STATUS_CONNECTION_ACTIVE);
    Exchange(Socket, Connection);
    CloseSocket(Socket);
    HOST_CHECK(OpenConnections == 0);

    /* The transport is faster than the call, and the peer has sent data and its end already */
    Socket = BoundSocket(Type);
    ConnectStatus = STATUS_SUCCESS;
    Start(&Second, Socket, Type, 5);
    ConnectStatus = STATUS_PENDING;
    HOST_CHECK(!IsWaiting(&Second) && Done(&Second) == STATUS_SUCCESS);
    Exchange(Socket, Attempt(Socket));
    CloseSocket(Socket);
    ForgetConnections();
}

static VOID
Refusals(VOID)
{
    static const NTSTATUS Reasons[] = { STATUS_CONNECTION_REFUSED, STATUS_NETWORK_UNREACHABLE, STATUS_IO_TIMEOUT, STATUS_CANCELLED };
    PTEST_SOCKET Socket = BoundSocket(TDI_ADDRESS_TYPE_IP), Connection;
    ULONG Name[40], Index;
    NTSTATUS Status;
    KEVENT Event;
    CALL Call;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    SelectEvents(Socket, &Event, AFD_EVENT_CONNECT | AFD_EVENT_CONNECT_FAIL);
    for (Index = 0; Index < 2 * RTL_NUMBER_OF(Reasons); Index++)
    {
        const BOOLEAN Late = Index & 1;

        Status = Reasons[Index / 2];
        if (!Late)
            ConnectStatus = Status;
        Start(&Call, Socket, TDI_ADDRESS_TYPE_IP, 5);
        ConnectStatus = STATUS_PENDING;
        if (Late)
        {
            HOST_CHECK(IsWaiting(&Call) && !Event.Header.SignalState);
            Connection = Attempt(Socket);
            if (!Connection)
                HostFail("the driver does not connect");
            AnswerConnect(Connection, Status);
        }
        HOST_CHECK(Done(&Call) == Status && Call.Io.Information == 0);
        HOST_CHECK(Socket->Fcb->SharedData.State == SOCKET_STATE_BOUND && Socket->Fcb->PollStatus[FD_CONNECT_BIT] == Status);
        HOST_CHECK(Events(Socket) == AFD_EVENT_CONNECT_FAIL && Event.Header.SignalState);
        HOST_CHECK(Enumerate(Socket, &Event, NULL) == AFD_EVENT_CONNECT_FAIL && !Event.Header.SignalState);
        HOST_CHECK(PeerName(Socket, Name, sizeof(Name)) == STATUS_INVALID_PARAMETER);
        HOST_CHECK_MSG(OpenConnections <= 1, "%u connections are open", OpenConnections);
    }
    CanConnect(Socket);
    HOST_CHECK(Event.Header.SignalState && Enumerate(Socket, &Event, NULL) == AFD_EVENT_CONNECT);
    SelectEvents(Socket, NULL, 0);
    CloseSocket(Socket);
    ForgetConnections();
}

/* A transport that looks at the cancel flag of a request, and one that ends an attempt only with its connection */
static VOID
GivingUp(BOOLEAN Stubborn)
{
    PTEST_SOCKET Socket = BoundSocket(TDI_ADDRESS_TYPE_IP), Connection;
    CALL Call;

    Start(&Call, Socket, TDI_ADDRESS_TYPE_IP, 5);
    Connection = Attempt(Socket);
    Connection->KeepWhenCancelled = Stubborn;
    Cancel(&Call);
    HOST_CHECK(Done(&Call) == STATUS_CANCELLED);
    HOST_CHECK(!Connection->Connecting && Socket->Fcb->SharedData.State == SOCKET_STATE_BOUND);
    HOST_CHECK(Events(Socket) == AFD_EVENT_CONNECT_FAIL);
    if (Connection->Connecting)
        AnswerConnect(Connection, STATUS_CONNECTION_REFUSED);
    CanConnect(Socket);
    CloseSocket(Socket);
    ForgetConnections();

    /* The last handle is closed meanwhile */
    Socket = BoundSocket(TDI_ADDRESS_TYPE_IP);
    Start(&Call, Socket, TDI_ADDRESS_TYPE_IP, 5);
    Connection = Attempt(Socket);
    Connection->KeepWhenCancelled = Stubborn;
    Socket->Fcb->PollState = 0;
    CleanUp(Socket);
    HOST_CHECK(Done(&Call) == STATUS_CANCELLED || Call.Io.Status == STATUS_FILE_CLOSED);
    HOST_CHECK(!Connection->Connecting && OpenConnections == 0);
    CloseSocket(Socket);
    ForgetConnections();
}

/* The transport answers with a success while the program gives up. Then the socket is connected, and the program knows it */
static PTEST_SOCKET Racing;
static VOID
AnswerMeanwhile(VOID)
{
    AnswerConnect(Racing, STATUS_SUCCESS);
}

static VOID
Races(VOID)
{
    PTEST_SOCKET Socket = BoundSocket(TDI_ADDRESS_TYPE_IP);
    CALL Call;

    CancelledBefore = TRUE;
    Start(&Call, Socket, TDI_ADDRESS_TYPE_IP, 5);
    CancelledBefore = FALSE;
    HOST_CHECK(Done(&Call) == STATUS_CANCELLED && !Attempt(Socket) && Socket->Fcb->SharedData.State == SOCKET_STATE_BOUND);

    Start(&Call, Socket, TDI_ADDRESS_TYPE_IP, 5);
    Racing = Attempt(Socket);
    OnLock = AnswerMeanwhile;
    Cancel(&Call);
    HOST_CHECK(!OnLock && Done(&Call) == STATUS_SUCCESS && Socket->Fcb->SharedData.State == SOCKET_STATE_CONNECTED);
    Exchange(Socket, Racing);
    CloseSocket(Socket);
    ForgetConnections();
}

/* Whatever fails on the way, the socket is as before and nothing is left over */
static VOID
Shortages(VOID)
{
    PTEST_SOCKET Socket = BoundSocket(TDI_ADDRESS_TYPE_IP);
    BOOLEAN Connected = FALSE;
    ULONG Count = 0;
    CALL Call;

    OpenStatus = STATUS_TOO_MANY_OPENED_FILES;
    Start(&Call, Socket, TDI_ADDRESS_TYPE_IP, 5);
    OpenStatus = STATUS_SUCCESS;
    HOST_CHECK(Done(&Call) == STATUS_TOO_MANY_OPENED_FILES && Events(Socket) == 0);
    AssociateStatus = STATUS_INVALID_HANDLE;
    Start(&Call, Socket, TDI_ADDRESS_TYPE_IP, 5);
    AssociateStatus = STATUS_SUCCESS;
    HOST_CHECK(Done(&Call) == STATUS_INVALID_HANDLE && Events(Socket) == 0);
    HOST_CHECK_MSG(OpenConnections <= 1, "%u connections are open", OpenConnections);

    while (!Connected && Count < 100)
    {
        ConnectStatus = STATUS_SUCCESS;
        HostPoolFailAfter = ++Count;
        Start(&Call, Socket, TDI_ADDRESS_TYPE_IP, 5);
        HostPoolFailAfter = -1;
        ConnectStatus = STATUS_PENDING;
        Connected = NT_SUCCESS(Done(&Call));
        HOST_CHECK_MSG(Connected || Call.Io.Status == STATUS_INSUFFICIENT_RESOURCES, "allocation %u: %x", Count, Call.Io.Status);
        HOST_CHECK(Socket->Fcb->SharedData.State == (Connected ? SOCKET_STATE_CONNECTED : SOCKET_STATE_BOUND));
        HOST_CHECK(Connected || (!Socket->Fcb->Recv.Window && !Socket->Fcb->Send.Window));
    }
    HOST_CHECK(Connected && Count > 5);
    Exchange(Socket, Attempt(Socket));
    CloseSocket(Socket);
    ForgetConnections();
}

/* Datagrams have no connection, only a peer */
static NTSTATUS
Name(PTEST_SOCKET Socket, USHORT Type, USHORT Number)
{
    CONNECT_REQUEST Request;
    ULONG Length = Fill(&Request, Type, Number);

    return Try(Socket, &Request, Length);
}

static VOID
Peers(VOID)
{
    PTEST_SOCKET Socket = DatagramSocket();
    ULONG Space[40], Told[40], Length, Index;
    CONNECT_REQUEST Request;

    for (Index = 0; Index < RTL_NUMBER_OF(Types); Index++)
    {
        RtlZeroMemory(&RouteSource, sizeof(RouteSource));
        RouteSource.si_family = Types[Index] == TDI_ADDRESS_TYPE_IP ? AF_INET : AF_INET6;
        RtlFillMemory(&RouteSource.Ipv6.sin6_addr, sizeof(RouteSource.Ipv6.sin6_addr), 0x36);
        if (Types[Index] == TDI_ADDRESS_TYPE_IP)
            RouteSource.Ipv4.sin_addr.s_addr = 0x12345678;
        else
            RouteSource.Ipv6.sin6_scope_id = 4;
        Length = MakeAddress((PTRANSPORT_ADDRESS)Space, Types[Index], 20, FALSE);
        HOST_CHECK(Name(Socket, Types[Index], 20) == STATUS_SUCCESS);
        HOST_CHECK(PeerName(Socket, Told, sizeof(Told)) == STATUS_SUCCESS && !memcmp(Told, Space, Length));
        HOST_CHECK(Socket->Fcb->ConnectedSourceAddress == (Index ? 0 : 0x12345678));
        HOST_CHECK(Socket->Fcb->ConnectedSource6[7] == (Index ? 0x3636 : 0) && Socket->Fcb->ConnectedSourceScope == (Index ? 4 : 0));

        /* A route of the other family is no route */
        RouteSource.si_family = Index ? AF_INET : AF_INET6;
        HOST_CHECK(Name(Socket, Types[Index], 21) == STATUS_SUCCESS);
        HOST_CHECK(!Socket->Fcb->ConnectedSourceAddress && !Socket->Fcb->ConnectedSource6[7] && !Socket->Fcb->ConnectedSourceScope);
        RouteStatus = STATUS_NOT_FOUND;
        RouteSource.si_family = Index ? AF_INET6 : AF_INET;
        HOST_CHECK(Name(Socket, Types[Index], 20) == STATUS_SUCCESS && !Socket->Fcb->ConnectedSourceAddress);
        RouteStatus = STATUS_SUCCESS;

        /* Without memory for the new peer the old one stays */
        HostPoolFailAfter = 1;
        HOST_CHECK(Name(Socket, Types[Index], 21) == STATUS_INSUFFICIENT_RESOURCES);
        HostPoolFailAfter = 2;
        HOST_CHECK(Name(Socket, Types[Index], 21) == STATUS_INSUFFICIENT_RESOURCES);
        HostPoolFailAfter = -1;
        HOST_CHECK(PeerName(Socket, Told, sizeof(Told)) == STATUS_SUCCESS && !memcmp(Told, Space, Length));

        /* An address of zeros and one without a family take the peer away */
        HOST_CHECK(Name(Socket, Types[Index], 20) == STATUS_SUCCESS);
        Length = Fill(&Request, Types[Index], 0);
        RtlZeroMemory(Request.Info.RemoteAddress.Address[0].Address, Request.Info.RemoteAddress.Address[0].AddressLength);
        HOST_CHECK(Try(Socket, &Request, Length) == STATUS_SUCCESS);
        HOST_CHECK(PeerName(Socket, Told, sizeof(Told)) == STATUS_INVALID_PARAMETER);
        HOST_CHECK(!Socket->Fcb->ConnectedSourceAddress && !Socket->Fcb->ConnectedSource6[7] && !Socket->Fcb->ConnectedSourceScope);
        HOST_CHECK(Name(Socket, Types[Index], 20) == STATUS_SUCCESS);
        Request.Info.RemoteAddress.Address[0].AddressType = AF_UNSPEC;
        Request.Space[HEADER + FIELD_OFFSET(TRANSPORT_ADDRESS, Address[0].Address) + 2] = 1;
        HOST_CHECK(Try(Socket, &Request, Length) == STATUS_SUCCESS);
        HOST_CHECK(PeerName(Socket, Told, sizeof(Told)) == STATUS_INVALID_PARAMETER);
    }
    CloseSocket(Socket);
}

VOID
TestConnecting(VOID)
{
    ULONG Index;

    Requests();
    Drivers();
    for (Index = 0; Index < RTL_NUMBER_OF(Types); Index++)
        Answers(Types[Index]);
    Refusals();
    GivingUp(FALSE);
    GivingUp(TRUE);
    Races();
    Shortages();
    Peers();
}
