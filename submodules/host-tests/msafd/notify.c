/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The window messages about network events: which are sent, in which order, with which error
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/msafd/provider.h"

#define ALL_EVENTS (FD_READ | FD_WRITE | FD_OOB | FD_ACCEPT | FD_CONNECT | FD_CLOSE)
#define WINDOW ((HWND)0x77)

/* A socket whose window waits for the events, with the poll of the driver under way */
static SOCKET Watched(LONG Events)
{
    SOCKET Socket = BoundSocket();
    PSOCK_SHARED_INFO Shared = SharedOf(Socket);

    Shared->hWnd = WINDOW;
    Shared->wMsg = WM_USER + 5;
    Shared->AsyncEvents = Events;
    Shared->AsyncDisabledEvents = Events;
    StartNotifications();
    SockReenableAsyncSelectEvent(GetSocketStructure(Socket), Events);
    HOST_CHECK(Sim.Queued == 1 && GetSocketStructure(Socket)->RefCount == 2);
    RunQueue();
    HOST_CHECK(Sim.Poll && Sim.Polls == 1);
    return Socket;
}

static BOOL Message(ULONG Index, SOCKET Socket, INT Event, INT Error)
{
    return Index < Sim.MessageCount && Sim.Messages[Index].Window == WINDOW && Sim.Messages[Index].Message == WM_USER + 5
        && Sim.Messages[Index].Socket == Socket && Sim.Messages[Index].Parameter == WSAMAKESELECTREPLY(Event, Error);
}

static VOID Finish(SOCKET Socket)
{
    SharedOf(Socket)->SequenceNumber++;
    if (Sim.Poll)
        EndPoll(STATUS_SUCCESS, 0, 0);
    HOST_CHECK(GetSocketStructure(Socket)->RefCount == 1);
    Close(Socket);
    NothingLeft();
}

static VOID PolledEvents(VOID)
{
    static const struct { LONG Event; ULONG Polled; } Events[] = {
        { FD_READ, AFD_EVENT_RECEIVE }, { FD_WRITE, AFD_EVENT_SEND }, { FD_OOB, AFD_EVENT_OOB_RECEIVE }, { FD_ACCEPT, AFD_EVENT_ACCEPT },
        { FD_CONNECT, AFD_EVENT_CONNECT | AFD_EVENT_CONNECT_FAIL },
        { FD_CLOSE, AFD_EVENT_DISCONNECT | AFD_EVENT_ABORT | AFD_EVENT_CLOSE } };
    SOCKET Socket;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Events); i++)
    {
        Sim.Polls = 0;
        Socket = Watched(Events[i].Event);
        HOST_CHECK_MSG(Sim.Poll->Handles[0].Events == Events[i].Polled, "event %#x: %#x", Events[i].Event, Sim.Poll->Handles[0].Events);
        HOST_CHECK(Sim.Poll->HandleCount == 1 && Sim.Poll->Handles[0].Handle == Socket && Sim.Poll->Exclusive);
        HOST_CHECK(Sim.Poll->Timeout.QuadPart == 0x7FFFFFFFFFFFFFFFLL);
        Finish(Socket);
    }
}

static VOID EachEventOnce(VOID)
{
    SOCKET Socket = Watched(FD_READ | FD_WRITE);

    EndPoll(STATUS_SUCCESS, AFD_EVENT_RECEIVE, 0);
    HOST_CHECK(Sim.MessageCount == 1 && Message(0, Socket, FD_READ, 0));
    HOST_CHECK(SharedOf(Socket)->AsyncDisabledEvents == FD_READ);
    HOST_CHECK(Sim.Polls == 2 && Sim.Poll && Sim.Poll->Handles[0].Events == AFD_EVENT_SEND);
    EndPoll(STATUS_SUCCESS, AFD_EVENT_SEND | AFD_EVENT_RECEIVE, 0);
    HOST_CHECK(Sim.MessageCount == 2 && Message(1, Socket, FD_WRITE, 0));
    HOST_CHECK(!Sim.Poll && GetSocketStructure(Socket)->RefCount == 1);
    SockReenableAsyncSelectEvent(GetSocketStructure(Socket), FD_READ);
    HOST_CHECK(Sim.Queued == 1);
    RunQueue();
    EndPoll(STATUS_SUCCESS, AFD_EVENT_RECEIVE, 0);
    HOST_CHECK(Sim.MessageCount == 3 && Message(2, Socket, FD_READ, 0));
    /* An event that is not disabled needs no new poll */
    SharedOf(Socket)->AsyncDisabledEvents = 0;
    SockReenableAsyncSelectEvent(GetSocketStructure(Socket), FD_READ);
    HOST_CHECK(!Sim.Queued);
    Finish(Socket);
}

/* A program learns that it is connected before it is told that it can write */
static VOID ConnectFirst(VOID)
{
    SOCKET Socket = Watched(ALL_EVENTS);

    EndPoll(STATUS_SUCCESS, AFD_EVENT_SEND | AFD_EVENT_CONNECT, 0);
    HOST_CHECK(Sim.MessageCount == 2);
    HOST_CHECK_MSG(Message(0, Socket, FD_CONNECT, 0) && Message(1, Socket, FD_WRITE, 0), "first %#x, second %#x",
                   (ULONG)Sim.Messages[0].Parameter, (ULONG)Sim.Messages[1].Parameter);
    Finish(Socket);
}

static VOID ConnectError(VOID)
{
    SOCKET Socket = Watched(FD_CONNECT);

    EndPoll(STATUS_SUCCESS, AFD_EVENT_CONNECT_FAIL, STATUS_CONNECTION_REFUSED);
    HOST_CHECK(Sim.MessageCount == 1);
    HOST_CHECK_MSG(Message(0, Socket, FD_CONNECT, WSAECONNREFUSED), "message %#x", (ULONG)Sim.Messages[0].Parameter);
    Finish(Socket);
}

static VOID CloseReasons(VOID)
{
    SOCKET Socket = Watched(FD_CLOSE | FD_READ);

    EndPoll(STATUS_SUCCESS, AFD_EVENT_DISCONNECT, 0);
    HOST_CHECK(Sim.MessageCount == 1 && Message(0, Socket, FD_CLOSE, 0));
    Finish(Socket);
    Sim.Polls = Sim.MessageCount = 0;
    Socket = Watched(FD_CLOSE | FD_READ);
    EndPoll(STATUS_SUCCESS, AFD_EVENT_ABORT | AFD_EVENT_DISCONNECT | AFD_EVENT_RECEIVE, 0);
    HOST_CHECK_MSG(Sim.MessageCount == 2, "%u messages", Sim.MessageCount);
    HOST_CHECK_MSG(Message(0, Socket, FD_READ, 0) && Message(1, Socket, FD_CLOSE, WSAECONNABORTED), "first %#x, second %#x",
                   (ULONG)Sim.Messages[0].Parameter, (ULONG)Sim.Messages[1].Parameter);
    Finish(Socket);
}

/* A newer poll of the same socket, of another process perhaps, ends this one with success but without a socket */
static VOID PollGivesWay(VOID)
{
    SOCKET Socket = Watched(FD_READ);

    Sim.Poll->HandleCount = 0;
    EndPoll(STATUS_SUCCESS, AFD_EVENT_RECEIVE, 0);
    HOST_CHECK_MSG(!Sim.MessageCount, "%u messages", Sim.MessageCount);
    HOST_CHECK(!Sim.Poll && Sim.Polls == 1 && GetSocketStructure(Socket)->RefCount == 1);
    Finish(Socket);
}

static VOID PollFails(VOID)
{
    SOCKET Socket = Watched(FD_READ);

    EndPoll(STATUS_INSUFFICIENT_RESOURCES, 0, 0);
    HOST_CHECK_MSG(Message(0, Socket, 0, WSAENOBUFS), "%u messages, %#x", Sim.MessageCount, (ULONG)Sim.Messages[0].Parameter);
    HOST_CHECK(!Sim.Poll && GetSocketStructure(Socket)->RefCount == 1);
    Sim.MessageCount = 0;
    SharedOf(Socket)->AsyncDisabledEvents = FD_READ;
    SockReenableAsyncSelectEvent(GetSocketStructure(Socket), FD_READ);
    Sim.PollRefusal = STATUS_INSUFFICIENT_RESOURCES;
    RunQueue();
    HOST_CHECK_MSG(Message(0, Socket, 0, WSAENOBUFS), "%u messages", Sim.MessageCount);
    Finish(Socket);
}

static VOID Superseded(VOID)
{
    SOCKET Socket = Watched(FD_READ);

    SharedOf(Socket)->SequenceNumber++;
    EndPoll(STATUS_SUCCESS, AFD_EVENT_RECEIVE, 0);
    HOST_CHECK(!Sim.MessageCount && !Sim.Poll);
    SharedOf(Socket)->AsyncDisabledEvents = FD_READ;
    SockReenableAsyncSelectEvent(GetSocketStructure(Socket), FD_READ);
    SharedOf(Socket)->SequenceNumber++;
    RunQueue();
    HOST_CHECK(!Sim.Poll);
    Finish(Socket);
}

/* The socket is closed while the poll is under way or waits in the queue */
static VOID ClosedMeanwhile(VOID)
{
    SOCKET Socket = Watched(FD_READ | FD_CLOSE);

    Close(Socket);
    EndPoll(STATUS_SUCCESS, AFD_EVENT_RECEIVE | AFD_EVENT_CLOSE, 0);
    HOST_CHECK(!Sim.MessageCount && !Sim.Poll);
    NothingLeft();

    Sim.Polls = 0;
    Socket = Watched(FD_READ);
    EndPoll(STATUS_SUCCESS, AFD_EVENT_RECEIVE, 0);
    SockReenableAsyncSelectEvent(GetSocketStructure(Socket), FD_READ);
    HOST_CHECK(Sim.Queued == 1);
    Close(Socket);
    RunQueue();
    HOST_CHECK(!Sim.Poll && Sim.MessageCount == 1);
    NothingLeft();
}

/* Another process still has the socket: here it is closed all the same */
static VOID ClosedWithOtherHolders(VOID)
{
    SOCKET Socket = Watched(FD_READ);

    Sim.Holders[IndexOf((HANDLE)Socket)] = 2;
    Close(Socket);
    EndPoll(STATUS_SUCCESS, AFD_EVENT_RECEIVE, 0);
    HOST_CHECK_MSG(!Sim.MessageCount && !Sim.Poll, "%u messages, polled again: %d", Sim.MessageCount, Sim.Poll != NULL);
    if (Sim.Poll)
        return;
    NothingLeft();
}

/* A nonblocking connect is under way on a socket whose window waits for the events */
static SOCKET Connecting(LONG Events, NTSTATUS Status)
{
    SOCKET Socket = BoundSocket();
    INT Error = 0;

    Sim.Polls = Sim.MessageCount = 0;
    HOST_CHECK(WSPAsyncSelect(Socket, WINDOW, WM_USER + 5, Events, &Error) == 0);
    RunQueue();
    HOST_CHECK(Sim.Poll && Sim.Polls == 1);
    Sim.PendCode = IOCTL_AFD_CONNECT;
    Sim.LateStatus = Status;
    HOST_CHECK(Connect(Socket, &Error) == SOCKET_ERROR && Error == WSAEWOULDBLOCK);
    Sim.PendCode = 0;
    return Socket;
}

/* The driver ends a poll when a newer one of the same socket comes */
static VOID NextPoll(VOID)
{
    if (Sim.Poll && Sim.Queued)
        EndPoll(STATUS_SUCCESS, 0, 0);
    RunQueue();
}

static VOID Leave(SOCKET Socket)
{
    INT Error = 0;

    HOST_CHECK(WSPAsyncSelect(Socket, WINDOW, 0, 0, &Error) == 0);
    Finish(Socket);
}

/* The peer sends at once: the poll that is under way since the selection ends before the connect is known to have ended */
static VOID DataWithConnect(VOID)
{
    static const ULONG Early[] = { AFD_EVENT_CONNECT | AFD_EVENT_SEND | AFD_EVENT_RECEIVE, AFD_EVENT_RECEIVE,
                                   AFD_EVENT_RECEIVE | AFD_EVENT_OOB_RECEIVE | AFD_EVENT_DISCONNECT, 0 };
    const ULONG Known = AFD_EVENT_CONNECT | AFD_EVENT_SEND | AFD_EVENT_RECEIVE | AFD_EVENT_OOB_RECEIVE | AFD_EVENT_DISCONNECT;
    SOCKET Socket;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Early); i++)
    {
        Socket = Connecting(ALL_EVENTS, STATUS_SUCCESS);
        if (Early[i])
            EndPoll(STATUS_SUCCESS, Early[i], 0);
        HOST_CHECK_MSG(!Sim.MessageCount, "events %#x: %u messages before the end, first %#x", Early[i], Sim.MessageCount,
                       (ULONG)Sim.Messages[0].Parameter);
        RunWorker();
        HOST_CHECK(SharedOf(Socket)->State == SocketConnected && Sim.Queued == 1);
        NextPoll();
        HOST_CHECK_MSG(Sim.Poll && (Sim.Poll->Handles[0].Events & Known) == Known, "events %#x: polled for %#x", Early[i],
                       Sim.Poll ? Sim.Poll->Handles[0].Events : 0);
        EndPoll(STATUS_SUCCESS, Known, 0);
        HOST_CHECK_MSG(Sim.MessageCount == 5, "events %#x: %u messages", Early[i], Sim.MessageCount);
        HOST_CHECK_MSG(Message(0, Socket, FD_CONNECT, 0) && Message(1, Socket, FD_READ, 0) && Message(2, Socket, FD_OOB, 0)
                       && Message(3, Socket, FD_WRITE, 0) && Message(4, Socket, FD_CLOSE, 0), "events %#x: first %#x, second %#x",
                       Early[i], (ULONG)Sim.Messages[0].Parameter, (ULONG)Sim.Messages[1].Parameter);
        Leave(Socket);
    }
}

/* The error comes once, and nothing but the error */
static VOID ConnectRefusedLate(VOID)
{
    SOCKET Socket = Connecting(ALL_EVENTS, STATUS_CONNECTION_REFUSED);

    EndPoll(STATUS_SUCCESS, AFD_EVENT_CONNECT_FAIL, STATUS_CONNECTION_REFUSED);
    HOST_CHECK_MSG(!Sim.MessageCount, "%u messages before the end", Sim.MessageCount);
    RunWorker();
    NextPoll();
    EndPoll(STATUS_SUCCESS, AFD_EVENT_CONNECT_FAIL, STATUS_CONNECTION_REFUSED);
    HOST_CHECK_MSG(Sim.MessageCount == 1 && Message(0, Socket, FD_CONNECT, WSAECONNREFUSED), "%u messages, first %#x", Sim.MessageCount,
                   (ULONG)Sim.Messages[0].Parameter);
    HOST_CHECK(SharedOf(Socket)->State == SocketBound && Sim.Poll && !(Sim.Poll->Handles[0].Events & AFD_EVENT_CONNECT_FAIL));
    Leave(Socket);
}

/* The peer resets the connection at once */
static VOID AbortedWithConnect(VOID)
{
    SOCKET Socket = Connecting(ALL_EVENTS, STATUS_SUCCESS);

    EndPoll(STATUS_SUCCESS, AFD_EVENT_CONNECT | AFD_EVENT_ABORT, 0);
    HOST_CHECK_MSG(!Sim.MessageCount, "%u messages before the end", Sim.MessageCount);
    RunWorker();
    NextPoll();
    EndPoll(STATUS_SUCCESS, AFD_EVENT_CONNECT | AFD_EVENT_ABORT, 0);
    HOST_CHECK_MSG(Sim.MessageCount == 2 && Message(0, Socket, FD_CONNECT, 0) && Message(1, Socket, FD_CLOSE, WSAECONNABORTED),
                   "%u messages, first %#x, second %#x", Sim.MessageCount, (ULONG)Sim.Messages[0].Parameter,
                   (ULONG)Sim.Messages[1].Parameter);
    Leave(Socket);
}

/* WSAAsyncSelect during the connect: with FD_CONNECT everything still waits, and comes once */
static VOID SelectedAgain(VOID)
{
    SOCKET Socket = Connecting(ALL_EVENTS, STATUS_SUCCESS);
    INT Error = 0;

    HOST_CHECK(WSPAsyncSelect(Socket, WINDOW, WM_USER + 5, FD_CONNECT | FD_READ | FD_CLOSE, &Error) == 0);
    NextPoll();
    if (Sim.Poll)
        EndPoll(STATUS_SUCCESS, AFD_EVENT_CONNECT | AFD_EVENT_RECEIVE, 0);
    HOST_CHECK_MSG(!Sim.MessageCount, "%u messages before the end, first %#x", Sim.MessageCount, (ULONG)Sim.Messages[0].Parameter);
    RunWorker();
    NextPoll();
    EndPoll(STATUS_SUCCESS, AFD_EVENT_CONNECT | AFD_EVENT_RECEIVE | AFD_EVENT_SEND, 0);
    HOST_CHECK_MSG(Sim.MessageCount == 2 && Message(0, Socket, FD_CONNECT, 0) && Message(1, Socket, FD_READ, 0), "%u messages, first %#x",
                   Sim.MessageCount, (ULONG)Sim.Messages[0].Parameter);
    Leave(Socket);

    /* Without FD_CONNECT there is nothing to wait for */
    Socket = Connecting(ALL_EVENTS, STATUS_SUCCESS);
    HOST_CHECK(WSPAsyncSelect(Socket, WINDOW, WM_USER + 5, FD_READ | FD_WRITE, &Error) == 0);
    NextPoll();
    HOST_CHECK(Sim.Poll && Sim.Poll->Handles[0].Events == AFD_EVENT_RECEIVE);
    EndPoll(STATUS_SUCCESS, AFD_EVENT_RECEIVE, 0);
    HOST_CHECK(Sim.MessageCount == 1 && Message(0, Socket, FD_READ, 0));
    RunWorker();
    NextPoll();
    EndPoll(STATUS_SUCCESS, AFD_EVENT_CONNECT | AFD_EVENT_RECEIVE | AFD_EVENT_SEND, 0);
    HOST_CHECK_MSG(Sim.MessageCount == 2 && Message(1, Socket, FD_WRITE, 0), "%u messages", Sim.MessageCount);
    Leave(Socket);
}

static VOID ConnectNotSelected(VOID)
{
    SOCKET Socket = Connecting(FD_READ | FD_CLOSE, STATUS_SUCCESS);

    EndPoll(STATUS_SUCCESS, AFD_EVENT_CONNECT | AFD_EVENT_RECEIVE, 0);
    HOST_CHECK_MSG(Sim.MessageCount == 1 && Message(0, Socket, FD_READ, 0), "%u messages", Sim.MessageCount);
    RunWorker();
    NextPoll();
    EndPoll(STATUS_SUCCESS, AFD_EVENT_CONNECT | AFD_EVENT_RECEIVE | AFD_EVENT_DISCONNECT, 0);
    HOST_CHECK(Sim.MessageCount == 2 && Message(1, Socket, FD_CLOSE, 0));
    Leave(Socket);
}

/* A second connect fails at once, the first one goes on */
static VOID ConnectTwice(VOID)
{
    SOCKET Socket = Connecting(ALL_EVENTS, STATUS_SUCCESS);
    INT Error = 0;

    Refuse(IOCTL_AFD_CONNECT, STATUS_ADDRESS_ALREADY_ASSOCIATED, 1);
    HOST_CHECK(Connect(Socket, &Error) == SOCKET_ERROR && Error == WSAEALREADY);
    NextPoll();
    EndPoll(STATUS_SUCCESS, AFD_EVENT_CONNECT | AFD_EVENT_RECEIVE, 0);
    HOST_CHECK_MSG(!Sim.MessageCount, "%u messages before the end, first %#x", Sim.MessageCount, (ULONG)Sim.Messages[0].Parameter);
    RunWorker();
    NextPoll();
    EndPoll(STATUS_SUCCESS, AFD_EVENT_CONNECT | AFD_EVENT_RECEIVE, 0);
    HOST_CHECK_MSG(Sim.MessageCount == 2 && Message(0, Socket, FD_CONNECT, 0) && Message(1, Socket, FD_READ, 0), "%u messages, first %#x",
                   Sim.MessageCount, (ULONG)Sim.Messages[0].Parameter);
    Leave(Socket);
}

/* No poll can be queued when the connect ends: a later call of the application tries again */
static VOID NoPollAtTheEnd(VOID)
{
    SOCKET Socket = Connecting(FD_CONNECT | FD_READ, STATUS_SUCCESS);

    EndPoll(STATUS_SUCCESS, AFD_EVENT_CONNECT | AFD_EVENT_RECEIVE, 0);
    Sim.FailQueue = TRUE;
    RunWorker();
    Sim.FailQueue = FALSE;
    HOST_CHECK(!Sim.MessageCount && !Sim.Queued && SharedOf(Socket)->State == SocketConnected);
    SockReenableAsyncSelectEvent(GetSocketStructure(Socket), FD_READ);
    HOST_CHECK(Sim.Queued == 1);
    RunQueue();
    EndPoll(STATUS_SUCCESS, AFD_EVENT_RECEIVE, 0);
    HOST_CHECK(Sim.MessageCount == 1 && Message(0, Socket, FD_READ, 0));
    Leave(Socket);
}

static VOID ClosedWhileConnecting(VOID)
{
    SOCKET Socket = Connecting(ALL_EVENTS, STATUS_SUCCESS);

    Close(Socket);
    EndPoll(STATUS_SUCCESS, AFD_EVENT_CONNECT | AFD_EVENT_RECEIVE | AFD_EVENT_CLOSE, 0);
    RunWorker();
    HOST_CHECK_MSG(!Sim.MessageCount && !Sim.Poll && !Sim.Queued, "%u messages", Sim.MessageCount);
    NothingLeft();
}

/* Nobody tells the provider when a ConnectEx ends, and a datagram socket receives without a connect */
static VOID OthersDoNotWait(VOID)
{
    SOCKADDR_IN Name = Address4(0x0100007F, PEER_PORT);
    SOCKET Socket = BoundSocket();
    OVERLAPPED Overlapped = { 0 };
    INT Error = 0;
    DWORD Sent;

    HOST_CHECK(WSPAsyncSelect(Socket, WINDOW, WM_USER + 5, ALL_EVENTS, &Error) == 0);
    RunQueue();
    Overlapped.hEvent = NewHandle(EventHandle);
    Sim.PendCode = IOCTL_AFD_SUPER_CONNECT;
    HOST_CHECK(!WSPConnectEx(Socket, (SOCKADDR *)&Name, sizeof(Name), NULL, 0, &Sent, &Overlapped) && Sim.LastError == WSA_IO_PENDING);
    EndPoll(STATUS_SUCCESS, AFD_EVENT_RECEIVE, 0);
    HOST_CHECK_MSG(Sim.MessageCount == 1 && Message(0, Socket, FD_READ, 0), "ConnectEx: %u messages", Sim.MessageCount);
    memset(Sim.Waiting, 0, sizeof(Sim.Waiting));
    Sim.PendCode = 0;
    NtClose(Overlapped.hEvent);
    Leave(Socket);

    Sim.MessageCount = 0;
    Socket = NewSocketOf(AF_INET, SOCK_DGRAM, IPPROTO_UDP, WSA_FLAG_OVERLAPPED);
    HOST_CHECK(WSPAsyncSelect(Socket, WINDOW, WM_USER + 5, FD_CONNECT | FD_READ, &Error) == 0);
    RunQueue();
    EndPoll(STATUS_SUCCESS, AFD_EVENT_RECEIVE, 0);
    HOST_CHECK(Connect(Socket, &Error) == 0);
    NextPoll();
    EndPoll(STATUS_SUCCESS, AFD_EVENT_CONNECT | AFD_EVENT_RECEIVE, 0);
    HOST_CHECK_MSG(Sim.MessageCount == 2 && Message(0, Socket, FD_READ, 0) && Message(1, Socket, FD_CONNECT, 0), "datagram: %u messages",
                   Sim.MessageCount);
    Leave(Socket);
}

int main(void)
{
    RUN(PolledEvents);
    RUN(EachEventOnce);
    RUN(ConnectFirst);
    RUN(ConnectError);
    RUN(CloseReasons);
    RUN(PollGivesWay);
    RUN(PollFails);
    RUN(Superseded);
    RUN(ClosedMeanwhile);
    RUN(ClosedWithOtherHolders);
    RUN(DataWithConnect);
    RUN(ConnectRefusedLate);
    RUN(AbortedWithConnect);
    RUN(SelectedAgain);
    RUN(ConnectNotSelected);
    RUN(ConnectTwice);
    RUN(NoPollAtTheEnd);
    RUN(ClosedWhileConnecting);
    RUN(OthersDoNotWait);
    return HOST_CHECK_DONE();
}
