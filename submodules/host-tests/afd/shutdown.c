/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a socket and its transport do when the program shuts down one or both directions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"

#define BOTH   (AFD_DISCONNECT_RECV | AFD_DISCONNECT_SEND)
#define ABORTED (AFD_EVENT_SEND | AFD_EVENT_ABORT)

/* The socket has given up its connection: every call says so, and another shutdown changes nothing */
static VOID
CheckAborted(PTEST_SOCKET Socket)
{
    static const ULONG Types[] = { AFD_DISCONNECT_RECV, AFD_DISCONNECT_SEND, BOTH };
    const USHORT Before = Socket->Disconnects;
    NTSTATUS Status = STATUS_PENDING;
    ULONG Index, News;
    CHAR Data[8];
    KEVENT Event;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    HOST_CHECK(Events(Socket) == ABORTED && Unread(Socket) == 0);

    /* It is told once, and has no reason */
    News = AFD_EVENT_ABORT & ~Socket->Fcb->EventSelectDisabled;
    SelectEvents(Socket, &Event, AFD_EVENT_ABORT);
    HOST_CHECK(!Event.Header.SignalState == !News && Enumerate(Socket, &Event, &Status) == News && Status == STATUS_SUCCESS);
    SelectEvents(Socket, NULL, 0);
    for (Index = 0; Index <= ARRAYSIZE(Types); Index++)
    {
        HOST_CHECK(Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == STATUS_CONNECTION_ABORTED);
        HOST_CHECK(Get(Socket, Data, 1, TDI_RECEIVE_EXPEDITED) == STATUS_CONNECTION_ABORTED);
        HOST_CHECK(SendByte(Socket) == STATUS_CONNECTION_ABORTED);
        HOST_CHECK(Events(Socket) == ABORTED);
        if (Index < ARRAYSIZE(Types))
            HOST_CHECK(Disconnect(Socket, Types[Index]) == STATUS_SUCCESS);
    }
    HOST_CHECK(Socket->Disconnects == Before);
}

static VOID
StopReceiving(ULONG Type)
{
    const NTSTATUS SendStatus = Type & AFD_DISCONNECT_SEND ? STATUS_END_OF_FILE : STATUS_SUCCESS;
    const USHORT Ends = Type & AFD_DISCONNECT_SEND ? 1 : 0;
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CHAR A[16] = "", B[16] = "";
    CALL First, Second;
    KEVENT Event;

    /* The socket stays writable, and the shutdown is no event */
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    SelectEvents(Socket, &Event, AFD_ALL_EVENTS);
    Enumerate(Socket, &Event, NULL);
    HOST_CHECK(Disconnect(Socket, Type) == STATUS_SUCCESS && Disconnect(Socket, Type) == STATUS_SUCCESS);
    HOST_CHECK(Events(Socket) == AFD_EVENT_SEND && Socket->Disconnects == Ends);
    HOST_CHECK(!Event.Header.SignalState && Enumerate(Socket, &Event, NULL) == 0);
    HOST_CHECK(Get(Socket, A, 8, TDI_RECEIVE_NORMAL) == STATUS_END_OF_FILE);
    HOST_CHECK(SendByte(Socket) == SendStatus);

    /* What comes now resets the connection */
    Arrive(Socket, "abc", 3);
    HOST_CHECK(Event.Header.SignalState);
    HOST_CHECK(Socket->Disconnects == Ends + 1 && Socket->DisconnectFlags == TDI_DISCONNECT_ABORT);
    CheckAborted(Socket);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    HOST_CHECK(Disconnect(Socket, Type) == STATUS_SUCCESS);
    ArriveUrgent(Socket, '!');
    HOST_CHECK(Socket->Disconnects == Ends + 1 && Socket->DisconnectFlags == TDI_DISCONNECT_ABORT);
    CheckAborted(Socket);
    CloseSocket(Socket);

    /* Receives that waited already take what they can */
    Socket = ConnectedSocket(0);
    Receive(&First, Socket, A, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    Receive(&Second, Socket, B, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    HOST_CHECK(Disconnect(Socket, Type) == STATUS_SUCCESS && IsWaiting(&First) && IsWaiting(&Second));
    Arrive(Socket, "0123456789", 10);
    HOST_CHECK(Done(&First) == STATUS_SUCCESS && First.Io.Information == 8 && !memcmp(A, "01234567", 8));
    HOST_CHECK(Done(&Second) == STATUS_SUCCESS && Second.Io.Information == 2 && !memcmp(B, "89", 2));
    HOST_CHECK(Events(Socket) == AFD_EVENT_SEND && Socket->Disconnects == Ends);
    HOST_CHECK(SendByte(Socket) == SendStatus);
    CloseSocket(Socket);

    /* The rest finds nobody */
    Socket = ConnectedSocket(0);
    Receive(&First, Socket, A, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    HOST_CHECK(Disconnect(Socket, Type) == STATUS_SUCCESS);
    Arrive(Socket, "0123456789", 10);
    HOST_CHECK(Done(&First) == STATUS_SUCCESS && First.Io.Information == 8);
    HOST_CHECK(Socket->DisconnectFlags == TDI_DISCONNECT_ABORT);
    CheckAborted(Socket);
    CloseSocket(Socket);

    /* Nobody can receive an urgent byte any more */
    Socket = ConnectedSocket(0);
    Receive(&First, Socket, A, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    Receive(&Second, Socket, B, 1, AFD_OVERLAPPED, TDI_RECEIVE_EXPEDITED);
    HOST_CHECK(Disconnect(Socket, Type) == STATUS_SUCCESS && IsWaiting(&First) && IsWaiting(&Second));
    ArriveUrgent(Socket, '!');
    HOST_CHECK(Done(&First) == STATUS_CONNECTION_ABORTED && First.Io.Information == 0);
    HOST_CHECK(Done(&Second) == STATUS_LOCAL_DISCONNECT && Second.Io.Information == 0);
    CheckAborted(Socket);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    Receive(&Second, Socket, B, 1, AFD_OVERLAPPED, TDI_RECEIVE_EXPEDITED);
    HOST_CHECK(Disconnect(Socket, Type) == STATUS_SUCCESS && IsWaiting(&Second));
    Arrive(Socket, "ab", 2);
    HOST_CHECK(Done(&Second) == STATUS_LOCAL_DISCONNECT && Second.Io.Information == 0);
    CheckAborted(Socket);
    CloseSocket(Socket);
}

/* Data that the program has not received shows the peer that it is lost */
static VOID
StopWithUnreadData(ULONG Type)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    NTSTATUS Status = STATUS_PENDING;
    KEVENT Event;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    SelectEvents(Socket, &Event, AFD_ALL_EVENTS);
    Arrive(Socket, "abc", 3);
    Enumerate(Socket, &Event, NULL);
    HOST_CHECK(Disconnect(Socket, Type) == STATUS_SUCCESS);
    HOST_CHECK(Event.Header.SignalState && Enumerate(Socket, &Event, &Status) == AFD_EVENT_ABORT && Status == STATUS_SUCCESS);
    HOST_CHECK(Enumerate(Socket, &Event, NULL) == 0);
    HOST_CHECK(Socket->Disconnects == 1 && Socket->DisconnectFlags == TDI_DISCONNECT_ABORT);
    SelectEvents(Socket, NULL, 0);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    ArriveUrgent(Socket, '!');
    HOST_CHECK(Disconnect(Socket, Type) == STATUS_SUCCESS);
    HOST_CHECK(Socket->Disconnects == 1 && Socket->DisconnectFlags == TDI_DISCONNECT_ABORT);
    CloseSocket(Socket);

    /* Also when the peer has ended already */
    Socket = ConnectedSocket(0);
    Arrive(Socket, "abc", 3);
    End(Socket, STATUS_SUCCESS);
    HOST_CHECK(Disconnect(Socket, Type) == STATUS_SUCCESS);
    HOST_CHECK(Socket->Disconnects == 1 && Socket->DisconnectFlags == TDI_DISCONNECT_ABORT);
    HOST_CHECK((Events(Socket) & ~AFD_EVENT_DISCONNECT) == ABORTED && SendByte(Socket) == STATUS_CONNECTION_ABORTED);
    CloseSocket(Socket);

    /* The peer has got the end of the socket already, so it hears nothing of this */
    Socket = ConnectedSocket(0);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS);
    Arrive(Socket, "abc", 3);
    HOST_CHECK(Disconnect(Socket, Type) == STATUS_SUCCESS);
    HOST_CHECK(Socket->Disconnects == 1 && Socket->DisconnectFlags == TDI_DISCONNECT_RELEASE);
    CheckAborted(Socket);

    /* Until it sends more */
    if (Type == AFD_DISCONNECT_RECV)
        Arrive(Socket, "de", 2);
    else
        ArriveUrgent(Socket, '!');
    HOST_CHECK(Socket->Disconnects == 2 && Socket->DisconnectFlags == TDI_DISCONNECT_ABORT);
    CheckAborted(Socket);
    CloseSocket(Socket);
}

/* Sends that wait are given back, and the send that the transport loses does not change what the socket reports */
static VOID
StopWithWaitingSends(BOOLEAN EndFirst)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    static CHAR Big[0x40000];
    CALL First, Second;

    Socket->HoldSends = TRUE;
    FillWindow(Socket);
    Send(&First, Socket, Big, sizeof(Big), AFD_OVERLAPPED, 0);
    Send(&Second, Socket, Big, sizeof(Big), AFD_OVERLAPPED, 0);
    HOST_CHECK(IsWaiting(&First) && IsWaiting(&Second) && Socket->Send);
    if (EndFirst)
        HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS && !Socket->Disconnects && IsWaiting(&First));
    Arrive(Socket, "abc", 3);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_RECV) == STATUS_SUCCESS);
    HOST_CHECK(Done(&First) == STATUS_LOCAL_DISCONNECT && Done(&Second) == STATUS_LOCAL_DISCONNECT);
    HOST_CHECK(Socket->Disconnects == 1 && Socket->DisconnectFlags == TDI_DISCONNECT_ABORT && !Socket->Send);
    CheckAborted(Socket);
    CloseSocket(Socket);

    /* The transport needs a while to give its requests back */
    Socket = ConnectedSocket(0);
    Socket->HoldDisconnects = TRUE;
    Arrive(Socket, "abc", 3);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_RECV) == STATUS_SUCCESS);
    HOST_CHECK(Socket->Disconnecting != NULL);
    CheckAborted(Socket);
    FinishDisconnect(Socket, STATUS_SUCCESS);
    CheckAborted(Socket);
    CloseSocket(Socket);
}

/* The transport still has the graceful end when the socket gives up its connection */
static VOID
StopWhileEnding(BOOLEAN Later)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);

    Socket->HoldDisconnects = TRUE;
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS && Socket->Disconnecting);
    Arrive(Socket, "abc", 3);
    Socket->KeepWhenCancelled = Later;
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_RECV) == STATUS_SUCCESS);
    Socket->KeepWhenCancelled = FALSE;
    if (Later)
    {
        HOST_CHECK(Socket->Disconnects == 1);
        FinishDisconnect(Socket, STATUS_CANCELLED);
    }
    HOST_CHECK(Socket->Disconnects == 2 && Socket->DisconnectFlags == TDI_DISCONNECT_ABORT);
    if (Socket->Disconnecting)
        FinishDisconnect(Socket, STATUS_SUCCESS);
    CheckAborted(Socket);
    CloseSocket(Socket);
}

static VOID
StopSending(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CHAR Data[8] = "";

    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS && Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS);
    HOST_CHECK(Socket->Disconnects == 1 && Socket->DisconnectFlags == TDI_DISCONNECT_RELEASE);
    HOST_CHECK(Events(Socket) == AFD_EVENT_SEND && SendByte(Socket) == STATUS_END_OF_FILE);
    Arrive(Socket, "abc", 3);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_SEND | AFD_EVENT_RECEIVE));
    HOST_CHECK(Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == 3 && !strcmp(Data, "abc"));
    End(Socket, STATUS_SUCCESS);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_SEND | AFD_EVENT_DISCONNECT) && Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == 0);
    CloseSocket(Socket);
}

/* The end waits for the data that was accepted before it, the program does not wait */
static VOID
EndBehindSends(ULONG Type)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    static CHAR Big[0x24000];
    CALL First, Second;

    memset(Big, 'b', sizeof(Big));
    Socket->HoldSends = TRUE;
    HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS && SendByte(Socket) == STATUS_SUCCESS);
    HOST_CHECK(Disconnect(Socket, Type) == STATUS_SUCCESS && Disconnect(Socket, Type) == STATUS_SUCCESS);
    HOST_CHECK(!Socket->Disconnects && SendByte(Socket) == STATUS_END_OF_FILE);
    FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(SentIs(Socket, "xx") && !Socket->Disconnects);
    FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(Socket->Disconnects == 1 && Socket->DisconnectFlags == TDI_DISCONNECT_RELEASE);
    HOST_CHECK(Events(Socket) == AFD_EVENT_SEND && !Held(Socket));
    CloseSocket(Socket);

    /* Sends that wait for room are part of it */
    Socket = ConnectedSocket(0);
    Socket->HoldSends = TRUE;
    Send(&First, Socket, Big, sizeof(Big), AFD_OVERLAPPED, 0);
    Send(&Second, Socket, Big, sizeof(Big), AFD_OVERLAPPED, 0);
    HOST_CHECK(Disconnect(Socket, Type) == STATUS_SUCCESS && Events(Socket) == 0);
    while (Socket->Send)
    {
        HOST_CHECK(!Socket->Disconnects && IsWaiting(&Second));
        FinishSend(Socket, STATUS_SUCCESS);
    }
    HOST_CHECK(Done(&First) == STATUS_SUCCESS && First.Io.Information == sizeof(Big));
    HOST_CHECK(Done(&Second) == STATUS_SUCCESS && Second.Io.Information == sizeof(Big));
    HOST_CHECK(Socket->SentLength == 2 * sizeof(Big) && Socket->Disconnects == 1);
    HOST_CHECK(Events(Socket) == AFD_EVENT_SEND && !Held(Socket));
    CloseSocket(Socket);

    /* The connection breaks meanwhile */
    Socket = ConnectedSocket(0);
    Socket->HoldSends = TRUE;
    HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS && Disconnect(Socket, Type) == STATUS_SUCCESS);
    FinishSend(Socket, STATUS_CONNECTION_RESET);
    HOST_CHECK((Events(Socket) & AFD_EVENT_ABORT) && !Held(Socket) && !Socket->Send);
    CloseSocket(Socket);
}

/* A caller that wants to know when the end was sent waits for it, but not longer than it says */
static VOID
WaitForEnd(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CALL Call, Second;
    LONGLONG DueTime;
    LONG Fail;

    Socket->HoldDisconnects = TRUE;
    StartDisconnect(&Call, Socket, AFD_DISCONNECT_SEND, -1000000);
    HOST_CHECK(IsWaiting(&Call) && Socket->DisconnectTimeout.QuadPart == -1000000);
    FinishDisconnect(Socket, STATUS_SUCCESS);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 0);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    Socket->HoldSends = TRUE;
    HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS);
    StartDisconnect(&Call, Socket, AFD_DISCONNECT_SEND, -1000000);
    HOST_CHECK(IsWaiting(&Call) && !Socket->Disconnects && HostTimerSet(&Socket->Fcb->DisconnectTimer));
    FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Socket->Disconnects == 1 && !HostTimerSet(&Socket->Fcb->DisconnectTimer));
    CloseSocket(Socket);

    /* The program goes on, and the data that was accepted still reaches the peer in front of the end */
    Socket = ConnectedSocket(0);
    Socket->HoldSends = TRUE;
    HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS && SendByte(Socket) == STATUS_SUCCESS);
    StartDisconnect(&Call, Socket, AFD_DISCONNECT_SEND, -1000000);
    HostExpireTimer(&Socket->Fcb->DisconnectTimer);
    HostRunDpc(&Socket->Fcb->DisconnectDpc);
    HostRunWorkItems();
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS);
    HOST_CHECK(Socket->Send != NULL && !Socket->Disconnects && !(Events(Socket) & AFD_EVENT_ABORT));
    while (Socket->Send)
        FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(SentIs(Socket, "xx") && Socket->Disconnects == 1 && Socket->DisconnectFlags == TDI_DISCONNECT_RELEASE);
    HOST_CHECK(!Held(Socket));
    CloseSocket(Socket);

    /* Given up by its caller */
    Socket = ConnectedSocket(0);
    Socket->HoldSends = TRUE;
    HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS);
    StartDisconnect(&Call, Socket, AFD_DISCONNECT_SEND, -1000000);
    Cancel(&Call);
    HOST_CHECK(Done(&Call) == STATUS_CANCELLED && !Socket->Disconnects);
    FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(Socket->Disconnects == 1 && !Held(Socket));
    CloseSocket(Socket);

    /* Two of them, and one that does not wait */
    Socket = ConnectedSocket(0);
    Socket->HoldSends = TRUE;
    HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS);
    StartDisconnect(&Call, Socket, AFD_DISCONNECT_SEND, -1000000);
    DueTime = Socket->Fcb->DisconnectTimer.DueTime.QuadPart;
    StartDisconnect(&Second, Socket, AFD_DISCONNECT_SEND, -5000000);
    HOST_CHECK((LONGLONG)Socket->Fcb->DisconnectTimer.DueTime.QuadPart == DueTime);
    HOST_CHECK(Disconnect(Socket, BOTH) == STATUS_SUCCESS);
    if (Socket->Send)
        FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Done(&Second) == STATUS_SUCCESS);
    HOST_CHECK(SentIs(Socket, "x") && Socket->Disconnects == 1 && Socket->DisconnectFlags == TDI_DISCONNECT_RELEASE);
    CloseSocket(Socket);

    /* The transport refuses, or cannot be asked */
    Socket = ConnectedSocket(0);
    Socket->HoldDisconnects = TRUE;
    StartDisconnect(&Call, Socket, AFD_DISCONNECT_SEND, -1000000);
    FinishDisconnect(Socket, STATUS_INVALID_CONNECTION);
    HOST_CHECK(Done(&Call) == STATUS_INVALID_CONNECTION);
    CloseSocket(Socket);

    for (Fail = 1; Fail < 8; Fail++)
    {
        Socket = ConnectedSocket(0);
        HostPoolFailAfter = Fail;
        StartDisconnect(&Call, Socket, AFD_DISCONNECT_SEND, Fail % 2 ? -1000000 : 0);
        HostPoolFailAfter = -1;
        if (!NT_SUCCESS(Done(&Call)))
            HOST_CHECK(!Socket->Disconnects && Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS);
        HOST_CHECK(Socket->Disconnects == 1 && Socket->DisconnectFlags == TDI_DISCONNECT_RELEASE);
        HOST_CHECK(SendByte(Socket) == STATUS_END_OF_FILE);
        CloseSocket(Socket);
    }
}

/* The time is over just when something else happens */
static VOID
LateTimeout(VOID)
{
    PTEST_SOCKET Socket;
    CALL Call, Second;
    ULONG Step;

    /* The end goes out before the timer's routine runs, before its worker runs, or not at all because the peer is gone */
    for (Step = 0; Step < 4; Step++)
    {
        Socket = ConnectedSocket(0);
        Socket->HoldSends = TRUE;
        HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS);
        StartDisconnect(&Call, Socket, AFD_DISCONNECT_SEND, -1000000);
        if (Step)
            HostExpireTimer(&Socket->Fcb->DisconnectTimer);
        if (Step == 2)
            HostRunDpc(&Socket->Fcb->DisconnectDpc);
        FinishSend(Socket, Step == 3 ? STATUS_CONNECTION_RESET : STATUS_SUCCESS);
        HOST_CHECK(Done(&Call) == (Step == 3 ? STATUS_CONNECTION_RESET : STATUS_SUCCESS));
        HostRunWorkItems();
        HOST_CHECK_MSG(!Held(Socket), "step %u: %d references", Step, Held(Socket));
        HOST_CHECK(Socket->Disconnects == (Step != 3));
        CloseSocket(Socket);
    }

    /* A new request with a time of its own does not end with that of the one before, and the worker is asked for only once */
    Socket = ConnectedSocket(0);
    Socket->HoldSends = TRUE;
    HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS);
    StartDisconnect(&Call, Socket, AFD_DISCONNECT_SEND, -1000000);
    HostExpireTimer(&Socket->Fcb->DisconnectTimer);
    HostRunDpc(&Socket->Fcb->DisconnectDpc);
    Cancel(&Call);
    StartDisconnect(&Second, Socket, AFD_DISCONNECT_SEND, -1000000);
    HostRunWorkItems();
    HOST_CHECK(Done(&Call) == STATUS_CANCELLED && IsWaiting(&Second));
    HostExpireTimer(&Socket->Fcb->DisconnectTimer);
    HostRunDpc(&Socket->Fcb->DisconnectDpc);
    Cancel(&Second);
    StartDisconnect(&Call, Socket, AFD_DISCONNECT_SEND, -1000000);
    HostExpireTimer(&Socket->Fcb->DisconnectTimer);
    HostRunDpc(&Socket->Fcb->DisconnectDpc);
    HostRunWorkItems();
    HOST_CHECK(Done(&Second) == STATUS_CANCELLED && Done(&Call) == STATUS_SUCCESS && !Held(Socket));
    FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(Socket->Disconnects == 1 && Socket->DisconnectFlags == TDI_DISCONNECT_RELEASE);
    CloseSocket(Socket);

    /* Closed while the peer is gone but the transport still has the send */
    Socket = ConnectedSocket(0);
    Socket->HoldSends = TRUE;
    HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS);
    StartDisconnect(&Call, Socket, AFD_DISCONNECT_SEND, -1000000);
    End(Socket, STATUS_CONNECTION_RESET);
    CleanUp(Socket);
    HOST_CHECK(Done(&Call) == STATUS_CANCELLED);
    HOST_CHECK(!HostTimerSet(&Socket->Fcb->DisconnectTimer) && !Held(Socket));
    CloseSocket(Socket);
}

static VOID
Refused(VOID)
{
    PTEST_SOCKET Socket = NewSocket(0);
    CALL Call;

    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_INVALID_CONNECTION);
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_DISCONNECT, sizeof(AFD_DISCONNECT_INFO) - 1);
    HOST_CHECK(Done(&Call) == STATUS_INVALID_PARAMETER);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    HOST_CHECK(Disconnect(Socket, 0) == STATUS_SUCCESS && !Socket->Disconnects);
    HOST_CHECK(Events(Socket) == AFD_EVENT_SEND && SendByte(Socket) == STATUS_SUCCESS);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_ABORT) == STATUS_SUCCESS);
    HOST_CHECK(Socket->Disconnects == 1 && Socket->DisconnectFlags == TDI_DISCONNECT_ABORT);
    CheckAborted(Socket);
    CloseSocket(Socket);

    /* An abort asked for goes to the transport in any case */
    Socket = ConnectedSocket(0);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_ABORT) == STATUS_SUCCESS);
    HOST_CHECK(Socket->Disconnects == 2 && Socket->DisconnectFlags == TDI_DISCONNECT_ABORT);
    CloseSocket(Socket);
}

/* After a reset by the peer there is nothing to tell the transport */
static VOID
AfterReset(ULONG Type)
{
    const NTSTATUS ReceiveStatus = Type & AFD_DISCONNECT_RECV ? STATUS_END_OF_FILE : STATUS_CONNECTION_RESET;
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CHAR Data[8];

    Arrive(Socket, "abc", 3);
    End(Socket, STATUS_CONNECTION_RESET);
    HOST_CHECK(Disconnect(Socket, Type) == STATUS_SUCCESS && !Socket->Disconnects);
    HOST_CHECK(Events(Socket) == ABORTED);
    HOST_CHECK(Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == ReceiveStatus);
    HOST_CHECK(SendByte(Socket) == STATUS_CONNECTION_RESET);
    HOST_CHECK(Disconnect(Socket, Type) == STATUS_SUCCESS && !Socket->Disconnects);

    /* There is nothing left that could be given up */
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_ABORT) == STATUS_SUCCESS && !Socket->Disconnects);
    HOST_CHECK(SendByte(Socket) == STATUS_CONNECTION_RESET);
    CloseSocket(Socket);
}

/* Only the socket itself takes notice, what is stored stays */
static VOID
Datagrams(ULONG Type)
{
    const BOOLEAN Receives = !(Type & AFD_DISCONNECT_RECV), Sends = !(Type & AFD_DISCONNECT_SEND);
    static const USHORT Nobody[8];
    PTEST_SOCKET Socket = DatagramSocket();
    CHAR Data[8] = "";

    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "hello", 5, NULL, 0);
    Socket->Fcb->RemoteAddress = TaBuildNullTransportAddress(TDI_ADDRESS_TYPE_IP);
    HOST_CHECK(Disconnect(Socket, Type) == STATUS_SUCCESS && Disconnect(Socket, Type) == STATUS_SUCCESS);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_SEND | AFD_EVENT_RECEIVE) && Unread(Socket) == 5);
    HOST_CHECK(Socket->Fcb->RemoteAddress != NULL && !Socket->Disconnects);
    if (!Sends)
        HOST_CHECK(SendByte(Socket) == STATUS_END_OF_FILE);
    HOST_CHECK(Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == (Receives ? 5 : (LONG)STATUS_END_OF_FILE));
    HOST_CHECK(Events(Socket) == (AFD_EVENT_SEND | (Receives ? 0 : AFD_EVENT_RECEIVE)));

    /* The socket forgets its peer, once and again */
    RtlFillMemory(Socket->Fcb->ConnectedSource6, sizeof(Socket->Fcb->ConnectedSource6), 1);
    Socket->Fcb->ConnectedSourceAddress = Socket->Fcb->ConnectedSourceScope = 1;
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_DATAGRAM) == STATUS_SUCCESS && !Socket->Fcb->RemoteAddress);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_DATAGRAM) == STATUS_SUCCESS);
    HOST_CHECK(!memcmp(Socket->Fcb->ConnectedSource6, Nobody, sizeof(Nobody)));
    HOST_CHECK(!Socket->Fcb->ConnectedSourceAddress && !Socket->Fcb->ConnectedSourceScope);
    CloseSocket(Socket);

    Socket = DatagramSocket();
    Socket->Fcb->RemoteAddress = TaBuildNullTransportAddress(TDI_ADDRESS_TYPE_IP);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_DATAGRAM) == STATUS_SUCCESS && !Socket->Fcb->RemoteAddress);
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "hello", 5, NULL, 0);
    HOST_CHECK(Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == 5 && SendByte(Socket) == STATUS_INVALID_CONNECTION);
    CloseSocket(Socket);
}

VOID
TestShutdown(VOID)
{
    static const ULONG Types[] = { AFD_DISCONNECT_RECV, BOTH, AFD_DISCONNECT_SEND };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Types); Index++)
    {
        AfterReset(Types[Index]);
        Datagrams(Types[Index]);
    }
    for (Index = 0; Index < 2; Index++)
    {
        StopReceiving(Types[Index]);
        StopWithUnreadData(Types[Index]);
        StopWithWaitingSends((BOOLEAN)Index);
        EndBehindSends(Types[Index + 1]);
    }
    StopWhileEnding(FALSE);
    StopWhileEnding(TRUE);
    StopSending();
    WaitForEnd();
    LateTimeout();
    Refused();
}
