/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     How the connection of a socket ends when its last handle is closed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"

static CHAR Big[0x24000];

/* More than the driver takes over from sends that wait */
static CHAR Huge[0x900000];

static BOOLEAN
Ended(PTEST_SOCKET Socket, USHORT Disconnects, USHORT Flags)
{
    HOST_CHECK_MSG(Socket->Disconnects == Disconnects, "%u disconnects, expected %u", Socket->Disconnects, Disconnects);
    HOST_CHECK_MSG(Socket->DisconnectFlags == Flags, "disconnect %#x, expected %#x", Socket->DisconnectFlags, Flags);
    return Socket->Disconnects == Disconnects && Socket->DisconnectFlags == Flags;
}

/* With nothing left the peer gets a graceful end, also from a program that never asked for one */
static VOID
NothingLeft(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);

    CleanUp(Socket);
    Ended(Socket, 1, TDI_DISCONNECT_RELEASE);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    End(Socket, STATUS_SUCCESS);
    CleanUp(Socket);
    Ended(Socket, 1, TDI_DISCONNECT_RELEASE);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_RECV) == STATUS_SUCCESS);
    CleanUp(Socket);
    Ended(Socket, 1, TDI_DISCONNECT_RELEASE);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS);
    CleanUp(Socket);
    Ended(Socket, 1, TDI_DISCONNECT_RELEASE);
    CloseSocket(Socket);

    /* A connection that is broken already */
    Socket = ConnectedSocket(0);
    End(Socket, STATUS_CONNECTION_RESET);
    CleanUp(Socket);
    Ended(Socket, 0, 0);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_ABORT) == STATUS_SUCCESS);
    CleanUp(Socket);
    Ended(Socket, 1, TDI_DISCONNECT_ABORT);
    CloseSocket(Socket);

    /* The transport needs its time */
    Socket = ConnectedSocket(0);
    Socket->HoldDisconnects = TRUE;
    CleanUp(Socket);
    HOST_CHECK(Socket->Disconnecting != NULL);
    if (Socket->Disconnecting)
        FinishDisconnect(Socket, STATUS_SUCCESS);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    Socket->HoldDisconnects = TRUE;
    Arrive(Socket, "abc", 3);
    CleanUp(Socket);
    Ended(Socket, 1, TDI_DISCONNECT_ABORT);
    if (Socket->Disconnecting)
        FinishDisconnect(Socket, STATUS_SUCCESS);
    CloseSocket(Socket);
}

/* What the program has not received is lost, and the peer learns that */
static VOID
UnreadData(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);

    Arrive(Socket, "abc", 3);
    CleanUp(Socket);
    Ended(Socket, 1, TDI_DISCONNECT_ABORT);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    ArriveUrgent(Socket, '!');
    CleanUp(Socket);
    Ended(Socket, 1, TDI_DISCONNECT_ABORT);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    Arrive(Socket, "abc", 3);
    End(Socket, STATUS_SUCCESS);
    CleanUp(Socket);
    Ended(Socket, 1, TDI_DISCONNECT_ABORT);
    CloseSocket(Socket);

    /* Not if the peer already has all data of the socket and its end: a reset could take that away from it */
    Socket = ConnectedSocket(0);
    HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS && Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS);
    Arrive(Socket, "abc", 3);
    CleanUp(Socket);
    Ended(Socket, 1, TDI_DISCONNECT_RELEASE);
    CloseSocket(Socket);
}

static VOID
WaitingReceives(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0), Connection;
    CHAR Data[8], Space[2 + REMOTE_ROOM];
    CALL First, Second, Urgent, Accept;

    Receive(&First, Socket, Data, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    Receive(&Second, Socket, Data, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    Receive(&Urgent, Socket, Data, 1, AFD_OVERLAPPED, TDI_RECEIVE_EXPEDITED);
    CleanUp(Socket);
    HOST_CHECK(Done(&First) == STATUS_CONNECTION_ABORTED && Done(&Second) == STATUS_CONNECTION_ABORTED);
    HOST_CHECK(Done(&Urgent) == STATUS_LOCAL_DISCONNECT);
    Ended(Socket, 1, TDI_DISCONNECT_ABORT);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    Receive(&Urgent, Socket, Data, 1, AFD_OVERLAPPED, TDI_RECEIVE_EXPEDITED);
    CleanUp(Socket);
    HOST_CHECK(Done(&Urgent) == STATUS_LOCAL_DISCONNECT);
    Ended(Socket, 1, TDI_DISCONNECT_ABORT);
    CloseSocket(Socket);

    Socket = AcceptingSocket(&Accept, Space, 2, "", &Connection);
    CleanUp(Socket);
    HOST_CHECK(Done(&Accept) == STATUS_CONNECTION_ABORTED);
    Ended(Connection, 1, TDI_DISCONNECT_ABORT);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    Receive(&First, Socket, Data, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS);
    CleanUp(Socket);
    HOST_CHECK(Done(&First) == STATUS_CANCELLED);
    Ended(Socket, 1, TDI_DISCONNECT_RELEASE);
    CloseSocket(Socket);

    /* A datagram socket has no peer to tell */
    Socket = DatagramSocket();
    Receive(&First, Socket, Data, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    CleanUp(Socket);
    HOST_CHECK(Done(&First) == STATUS_CANCELLED && !Socket->Disconnects);
    CloseSocket(Socket);
}

static VOID
Expire(PTEST_SOCKET Socket)
{
    HostExpireTimer(&Socket->Fcb->DisconnectTimer);
    HostRunDpc(&Socket->Fcb->DisconnectDpc);
    HostRunWorkItems();
}

/* Data that the socket has accepted goes out after the handle is gone */
static VOID
AcceptedData(VOID)
{
    PTEST_SOCKET Socket;
    ULONG EndFirst;

    for (EndFirst = 0; EndFirst < 2; EndFirst++)
    {
        Socket = ConnectedSocket(0);
        Socket->HoldSends = TRUE;
        HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS && SendByte(Socket) == STATUS_SUCCESS);
        if (EndFirst)
            HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS);
        CleanUp(Socket);
        HOST_CHECK(Socket->Send && !Socket->Disconnects && Held(Socket));
        HOST_CHECK(HostTimerSet(&Socket->Fcb->DisconnectTimer));
        while (Socket->Send)
            FinishSend(Socket, STATUS_SUCCESS);
        HOST_CHECK(SentIs(Socket, "xx") && !Held(Socket));
        HOST_CHECK(!HostTimerSet(&Socket->Fcb->DisconnectTimer));
        Ended(Socket, 1, TDI_DISCONNECT_RELEASE);
        CloseSocket(Socket);

        /* The peer does not take it */
        Socket = ConnectedSocket(0);
        Socket->HoldSends = TRUE;
        HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS);
        if (EndFirst)
            HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS);
        CleanUp(Socket);
        if (HostTimerSet(&Socket->Fcb->DisconnectTimer))
            Expire(Socket);
        HOST_CHECK(!Socket->Send && !Held(Socket));
        Ended(Socket, 1, TDI_DISCONNECT_ABORT);
        CloseSocket(Socket);

        /* The peer sends to a socket that is gone */
        Socket = ConnectedSocket(0);
        Socket->HoldSends = TRUE;
        HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS);
        if (EndFirst)
            HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS);
        CleanUp(Socket);
        Arrive(Socket, "abc", 3);
        HOST_CHECK(!Socket->Send && !Held(Socket));
        Ended(Socket, 1, TDI_DISCONNECT_ABORT);
        CloseSocket(Socket);

        /* Unread data as well */
        Socket = ConnectedSocket(0);
        Socket->HoldSends = TRUE;
        HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS);
        if (EndFirst)
            HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS);
        Arrive(Socket, "abc", 3);
        CleanUp(Socket);
        HOST_CHECK(!Socket->Send && !Held(Socket));
        Ended(Socket, 1, TDI_DISCONNECT_ABORT);
        CloseSocket(Socket);
    }
}

static BOOLEAN
SentBig(PTEST_SOCKET Socket, ULONG Offset)
{
    return Socket->SentLength >= Offset + sizeof(Big) && !memcmp(Socket->Sent + Offset, Big, sizeof(Big));
}

/* Sends that still wait for room */
static VOID
WaitingSends(VOID)
{
    PTEST_SOCKET Socket;
    CALL First, Second;
    ULONG Blocks, Fail, Filled;

    for (Fail = 0; Fail < sizeof(Big); Fail++)
        Big[Fail] = (CHAR)(Fail * 7 + (Fail >> 8));

    /* Without an end the program breaks them off */
    Socket = ConnectedSocket(0);
    Socket->HoldSends = TRUE;
    FillWindow(Socket);
    Send(&First, Socket, Big, sizeof(Big), AFD_OVERLAPPED, 0);
    Send(&Second, Socket, Big, sizeof(Big), AFD_OVERLAPPED, 0);
    CleanUp(Socket);
    HOST_CHECK(Done(&First) == STATUS_LOCAL_DISCONNECT && Done(&Second) == STATUS_LOCAL_DISCONNECT);
    HOST_CHECK(!Socket->Send && !Held(Socket));
    Ended(Socket, 1, TDI_DISCONNECT_ABORT);
    CloseSocket(Socket);

    /* Behind an end the requests end with the handle, and all of their data is still sent in front of the end */
    for (Fail = 0; Fail < 2; Fail++)
    {
        Socket = ConnectedSocket(0);
        Socket->HoldSends = TRUE;
        HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS);
        Filled = 1 + FillWindow(Socket);
        Send(&First, Socket, Big, sizeof(Big), AFD_OVERLAPPED, 0);
        Send(&Second, Socket, Fail ? Huge : Big, Fail ? sizeof(Huge) : sizeof(Big), AFD_OVERLAPPED, 0);
        FinishSend(Socket, STATUS_SUCCESS);
        HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS && IsWaiting(&First) && IsWaiting(&Second));
        Blocks = HostPoolAllocations - HostPoolFrees;
        CleanUp(Socket);
        HOST_CHECK(HostPoolAllocations - HostPoolFrees <= Blocks);
        if (Fail)
        {
            /* Never an end that looks complete behind data that is not */
            HOST_CHECK(Done(&First) == STATUS_LOCAL_DISCONNECT && Done(&Second) == STATUS_LOCAL_DISCONNECT && !Socket->Send);
            Ended(Socket, 1, TDI_DISCONNECT_ABORT);
        }
        else
        {
            HOST_CHECK(Done(&First) == STATUS_CANCELLED && Done(&Second) == STATUS_CANCELLED);
            HOST_CHECK(Socket->Send && !Socket->Disconnects && Held(Socket));
            while (Socket->Send)
                FinishSend(Socket, STATUS_SUCCESS);
            HOST_CHECK_MSG(Socket->SentLength == Filled + 2 * sizeof(Big), "%u bytes sent", Socket->SentLength);
            HOST_CHECK(SentBig(Socket, Filled) && SentBig(Socket, Filled + sizeof(Big)));
            Ended(Socket, 1, TDI_DISCONNECT_RELEASE);
        }
        HOST_CHECK(!Held(Socket));
        CloseSocket(Socket);
    }

    /* The same for a caller that waits for the end */
    Socket = ConnectedSocket(0);
    Socket->HoldSends = TRUE;
    HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS && SendByte(Socket) == STATUS_SUCCESS);
    StartDisconnect(&First, Socket, AFD_DISCONNECT_SEND, -1000000);
    CleanUp(Socket);
    HOST_CHECK(Done(&First) == STATUS_CANCELLED);
    HOST_CHECK(Held(Socket) && HostTimerSet(&Socket->Fcb->DisconnectTimer));
    while (Socket->Send)
        FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(SentIs(Socket, "xx") && !Held(Socket));
    Ended(Socket, 1, TDI_DISCONNECT_RELEASE);
    CloseSocket(Socket);
}

/* An urgent byte that waits behind other sends stays one */
static VOID
WaitingUrgentSend(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CALL First, Second;
    ULONG Length;

    Socket->HoldSends = TRUE;
    Length = FillWindow(Socket) + sizeof(Big);
    Send(&First, Socket, Big, sizeof(Big), AFD_OVERLAPPED, 0);
    Send(&Second, Socket, "!", 1, AFD_OVERLAPPED, TDI_SEND_EXPEDITED);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS && IsWaiting(&First) && IsWaiting(&Second));
    CleanUp(Socket);
    HOST_CHECK(Done(&First) == STATUS_CANCELLED && Done(&Second) == STATUS_CANCELLED);
    Socket->UrgentSends = 0;
    while (Socket->Send)
        FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(Socket->UrgentSends == 1 && Socket->SentLength == Length + 1 && Socket->Sent[Length] == '!');
    Ended(Socket, 1, TDI_DISCONNECT_RELEASE);
    CloseSocket(Socket);
}

/* Nothing can be asked of a socket whose handles are gone */
static VOID
AfterClosing(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);

    CleanUp(Socket);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_FILE_CLOSED);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_ABORT) == STATUS_FILE_CLOSED);
    Ended(Socket, 1, TDI_DISCONNECT_RELEASE);
    CloseSocket(Socket);

    Socket = NewSocket(0);
    CloseSocket(Socket);
}

/* The request was given up before it came to the driver. It ends once, and what it asked for happens */
static VOID
CancelledRequest(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CALL Call;

    Socket->HoldSends = TRUE;
    HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS);
    CancelledBefore = TRUE;
    StartDisconnect(&Call, Socket, AFD_DISCONNECT_SEND, -1000000);
    CancelledBefore = FALSE;
    HOST_CHECK(Done(&Call) == STATUS_CANCELLED);
    FinishSend(Socket, STATUS_SUCCESS);
    Ended(Socket, 1, TDI_DISCONNECT_RELEASE);
    HOST_CHECK(!Held(Socket));
    CloseSocket(Socket);
}

/* The transport takes its time to give the end back that the socket no longer wants */
static VOID
LateTransport(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);

    Socket->HoldDisconnects = Socket->KeepWhenCancelled = TRUE;
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS && Socket->Disconnecting);
    Arrive(Socket, "abc", 3);
    CleanUp(Socket);
    HOST_CHECK(Socket->Disconnecting && Held(Socket));
    Socket->HoldDisconnects = Socket->KeepWhenCancelled = FALSE;
    FinishDisconnect(Socket, STATUS_CANCELLED);
    HOST_CHECK(!Held(Socket));
    Ended(Socket, 2, TDI_DISCONNECT_ABORT);
    CloseSocket(Socket);
}

static PTEST_SOCKET Slow;

static VOID
GiveBack(VOID)
{
    HOST_CHECK(Slow->Waiting != NULL);
    CompleteWaiting(Slow, STATUS_CANCELLED, 0);
}

/* The socket is not freed while the transport has a request of it */
static VOID
SlowReceive(VOID)
{
    Slow = ConnectedSocket(0);
    HOST_CHECK(Slow->Waiting != NULL);
    CleanUp(Slow);
    Slow->KeepWhenCancelled = TRUE;
    OnWait = GiveBack;
    CloseSocket(Slow);
    OnWait = NULL;
}

/* Only a connection keeps its address longer than its last handle, and polls end with the handle in any case */
static VOID
GivenBack(VOID)
{
    PTEST_SOCKET Other = DatagramSocket(), Sockets[2];
    ULONG Index;
    CALL Poll;

    Sockets[0] = DatagramSocket();
    Sockets[1] = ConnectedSocket(0);
    for (Index = 0; Index < ARRAYSIZE(Sockets); Index++)
    {
        RtlZeroMemory(&Poll.Request.Poll, sizeof(Poll.Request.Poll));
        Poll.Request.Poll.Timeout.QuadPart = -MAXLONGLONG;
        Poll.Request.Poll.HandleCount = 1;
        Poll.Request.Poll.Handles[0].Handle = (SOCKET)&Sockets[Index]->File;
        Poll.Request.Poll.Handles[0].Events = AFD_EVENT_OOB_RECEIVE;
        Submit(&Poll, Other, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SELECT, sizeof(Poll.Request.Poll));
        HOST_CHECK(IsWaiting(&Poll));
        CleanUp(Sockets[Index]);
        HOST_CHECK(Done(&Poll) == STATUS_SUCCESS && Poll.Request.Poll.HandleCount == 1);
        HOST_CHECK((Sockets[Index]->Fcb->SharedData.State == AFD_STATE_CLOSED) == !Index);
        CloseSocket(Sockets[Index]);
    }
    CloseSocket(Other);
}

/* Several buffers of which the transport has got a part already, and a new size for the window that nobody has seen yet */
static VOID
WaitingParts(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    ULONG Filled;
    CALL Call;

    Socket->HoldSends = TRUE;
    Filled = FillWindow(Socket);
    Call.Buffers[0] = (AFD_WSABUF){ 0x3000, Big };
    Call.Buffers[1] = (AFD_WSABUF){ 0, Big };
    Call.Buffers[2] = (AFD_WSABUF){ sizeof(Big) - 0x3000, Big + 0x3000 };
    Call.Request.Send = (AFD_SEND_INFO){ Call.Buffers, 3, AFD_OVERLAPPED, 0 };
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SEND, sizeof(Call.Request.Send));
    SetSocket(Socket, AFD_INFO_SEND_WINDOW_SIZE, 0x8000);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS && IsWaiting(&Call));
    CleanUp(Socket);
    HOST_CHECK(Done(&Call) == STATUS_CANCELLED && Socket->Fcb->PendingSendWindow);
    FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(!Socket->Fcb->PendingSendWindow);
    while (Socket->Send)
        FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(Socket->SentLength == Filled + sizeof(Big) && SentBig(Socket, Filled));
    Ended(Socket, 1, TDI_DISCONNECT_RELEASE);
    CloseSocket(Socket);
}

VOID
TestClosing(VOID)
{
    LateTransport();
    SlowReceive();
    GivenBack();
    NothingLeft();
    UnreadData();
    WaitingReceives();
    AcceptedData();
    WaitingSends();
    WaitingUrgentSend();
    AfterClosing();
    CancelledRequest();
    WaitingParts();
}
