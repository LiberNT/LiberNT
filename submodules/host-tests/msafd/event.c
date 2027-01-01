/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Selecting events and window messages, how one selection ends the other, and asking what has happened
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/msafd/provider.h"

#define EVENT ((WSAEVENT)0x88)
#define WINDOW ((HWND)0x77)

static INT Error;

static INT SelectEvent(SOCKET Socket, WSAEVENT Event, LONG Events)
{
    Error = 0x5555;
    return WSPEventSelect(Socket, Event, Events, &Error) == SOCKET_ERROR ? Error : NO_ERROR;
}
static INT SelectWindow(SOCKET Socket, HWND Window, LONG Events)
{
    Error = 0x5555;
    return WSPAsyncSelect(Socket, Window, WM_USER, Events, &Error) == SOCKET_ERROR ? Error : NO_ERROR;
}
static ULONG Asked(VOID)
{
    CALL *Call = Find(IOCTL_AFD_EVENT_SELECT);

    return Call ? ((PAFD_EVENT_SELECT_INFO)Call->Input)->Events : 0xBAD;
}

static VOID EventMask(VOID)
{
    static const struct { LONG Events; ULONG Asked; } Masks[] =
    {
        { FD_READ, AFD_EVENT_RECEIVE }, { FD_WRITE, AFD_EVENT_SEND }, { FD_OOB, AFD_EVENT_OOB_RECEIVE }, { FD_ACCEPT, AFD_EVENT_ACCEPT },
        { FD_CONNECT, AFD_EVENT_CONNECT | AFD_EVENT_CONNECT_FAIL },
        { FD_CLOSE, AFD_EVENT_DISCONNECT | AFD_EVENT_ABORT | AFD_EVENT_CLOSE }, { FD_QOS, AFD_EVENT_QOS },
        { FD_GROUP_QOS, AFD_EVENT_GROUP_QOS }, { FD_ROUTING_INTERFACE_CHANGE, AFD_EVENT_ROUTING_INTERFACE_CHANGE },
        { FD_ADDRESS_LIST_CHANGE, AFD_EVENT_ADDRESS_LIST_CHANGE }, { FD_READ | FD_WRITE, AFD_EVENT_RECEIVE | AFD_EVENT_SEND },
    };
    SOCKET Socket = NewSocket();
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Masks); i++)
    {
        HOST_CHECK(SelectEvent(Socket, EVENT, Masks[i].Events) == NO_ERROR);
        HOST_CHECK_MSG(Asked() == Masks[i].Asked, "events %#x: %#x", Masks[i].Events, Asked());
        HOST_CHECK(((PAFD_EVENT_SELECT_INFO)Find(IOCTL_AFD_EVENT_SELECT)->Input)->EventObject == EVENT);
        HOST_CHECK(GetSocketStructure(Socket)->EventObject == EVENT && GetSocketStructure(Socket)->NetworkEvents == Masks[i].Events);
    }
    HOST_CHECK(SelectEvent(Socket, NULL, 0) == NO_ERROR && !GetSocketStructure(Socket)->NetworkEvents);
    HOST_CHECK(SharedOf(Socket)->NonBlocking);
    HOST_CHECK(SelectEvent(0x4444, EVENT, FD_READ) == WSAENOTSOCK);
    Close(Socket);
    NothingLeft();
}

static VOID EventRefusals(VOID)
{
    SOCKET Socket = NewSocket();

    HOST_CHECK(SelectEvent(Socket, EVENT, 0x400) == WSAEINVAL);
    HOST_CHECK(SharedOf(Socket)->NonBlocking && !GetSocketStructure(Socket)->NetworkEvents);
    HOST_CHECK(SelectEvent(Socket, NULL, FD_READ) == WSAEINVAL && !GetSocketStructure(Socket)->NetworkEvents);
    Refuse(IOCTL_AFD_EVENT_SELECT, STATUS_INVALID_HANDLE, 1);
    HOST_CHECK(SelectEvent(Socket, EVENT, FD_READ) == WSAENOTSOCK && !GetSocketStructure(Socket)->NetworkEvents);
    SharedOf(Socket)->NonBlocking = FALSE;
    Refuse(IOCTL_AFD_SET_INFO, STATUS_INSUFFICIENT_RESOURCES, 1);
    HOST_CHECK(SelectEvent(Socket, EVENT, FD_READ) == WSAENOBUFS && !SharedOf(Socket)->NonBlocking);
    RunOutOfEvents();
    HOST_CHECK(SelectEvent(Socket, EVENT, FD_READ) == WSAENOBUFS);
    Sim.FailEvents = FALSE;
    Sim.Pend = TRUE;
    HOST_CHECK(SelectEvent(Socket, EVENT, FD_READ) == NO_ERROR);
    Sim.Pend = FALSE;
    Close(Socket);
    NothingLeft();
}

/* The last selection counts */
static VOID Exchange(VOID)
{
    SOCKET Socket = ConnectedSocket();
    PSOCK_SHARED_INFO Shared = SharedOf(Socket);
    DWORD Sequence;

    HOST_CHECK(SelectWindow(Socket, WINDOW, FD_READ) == NO_ERROR);
    HOST_CHECK(Shared->hWnd == WINDOW && Shared->AsyncEvents == FD_READ && Shared->NonBlocking);
    RunQueue();
    HOST_CHECK(Sim.Poll != NULL);
    Sequence = Shared->SequenceNumber;
    HOST_CHECK(SelectEvent(Socket, EVENT, FD_READ) == NO_ERROR);
    HOST_CHECK_MSG(!Shared->AsyncEvents && !Shared->hWnd && Shared->SequenceNumber != Sequence, "events %#x", Shared->AsyncEvents);
    EndPoll(STATUS_SUCCESS, AFD_EVENT_RECEIVE, STATUS_SUCCESS);
    HOST_CHECK(!Sim.MessageCount && GetSocketStructure(Socket)->RefCount == 1);

    Forget();
    HOST_CHECK(SelectWindow(Socket, WINDOW, FD_READ | FD_CLOSE) == NO_ERROR);
    HOST_CHECK_MSG(Asked() == 0 && !GetSocketStructure(Socket)->NetworkEvents, "%#x is still selected", Asked());
    RunQueue();
    HOST_CHECK(SelectWindow(Socket, WINDOW, 0) == NO_ERROR && !Shared->AsyncEvents);
    if (Sim.Poll)
        EndPoll(STATUS_SUCCESS, AFD_EVENT_RECEIVE, STATUS_SUCCESS);
    HOST_CHECK(!Sim.MessageCount);
    Close(Socket);
}

static VOID WindowRefusals(VOID)
{
    SOCKET Socket = ConnectedSocket();

    HOST_CHECK(SelectWindow(Socket, NULL, FD_READ) == WSAEINVAL);
    HOST_CHECK(SelectWindow(Socket, NULL, 0) == WSAEINVAL);
    HOST_CHECK(SelectWindow(Socket, NO_WINDOW, FD_READ) == WSAEINVAL);
    HOST_CHECK(SelectWindow(Socket, WINDOW, 0x400) == WSAEINVAL);
    HOST_CHECK(!SharedOf(Socket)->NonBlocking && !SharedOf(Socket)->AsyncEvents);
    HOST_CHECK(SelectWindow(0x4444, WINDOW, FD_READ) == WSAENOTSOCK);
    Sim.Queued = 0;
    Sim.FailQueue = TRUE;
    HOST_CHECK(SelectWindow(Socket, WINDOW, FD_READ) == WSAENOBUFS && !SharedOf(Socket)->AsyncEvents);
    Sim.FailQueue = FALSE;
    SharedOf(Socket)->NonBlocking = FALSE;
    Refuse(IOCTL_AFD_SET_INFO, STATUS_INSUFFICIENT_RESOURCES, 1);
    HOST_CHECK(SelectWindow(Socket, WINDOW, FD_READ) == WSAENOBUFS && !SharedOf(Socket)->AsyncEvents);
    HOST_CHECK(GetSocketStructure(Socket)->RefCount == 1);
    Close(Socket);
}

/* What is no news at the time of the selection */
static VOID WindowStart(VOID)
{
    SOCKET Stream = NewSocket(), Connected = ConnectedSocket(), Datagram;

    Datagram = NewSocketOf(AF_INET, SOCK_DGRAM, IPPROTO_UDP, WSA_FLAG_OVERLAPPED);
    HOST_CHECK(SelectWindow(Stream, WINDOW, FD_CONNECT | FD_WRITE) == NO_ERROR);
    HOST_CHECK_MSG(SharedOf(Stream)->AsyncDisabledEvents == FD_WRITE, "%#x is off", SharedOf(Stream)->AsyncDisabledEvents);
    HOST_CHECK(SelectWindow(Connected, WINDOW, FD_CONNECT) == NO_ERROR);
    HOST_CHECK(SharedOf(Connected)->AsyncDisabledEvents == FD_CONNECT);
    HOST_CHECK(SelectWindow(Datagram, WINDOW, FD_WRITE) == NO_ERROR && !SharedOf(Datagram)->AsyncDisabledEvents);
    HOST_CHECK_MSG(Sim.Queued == 2, "%u polls", Sim.Queued);
    SharedOf(Stream)->AsyncEvents = SharedOf(Connected)->AsyncEvents = SharedOf(Datagram)->AsyncEvents = 0;
    RunQueue();
    Close(Datagram);
    Close(Connected);
    Close(Stream);
}

static VOID Enumerate(VOID)
{
    SOCKET Socket = NewSocket();
    WSANETWORKEVENTS Events;
    PAFD_ENUM_NETWORK_EVENTS_INFO Request;

    memset(&Events, 0xCC, sizeof(Events));
    HOST_CHECK(WSPEnumNetworkEvents(Socket, EVENT, &Events, &Error) == 0 && !Events.lNetworkEvents);
    Request = (PAFD_ENUM_NETWORK_EVENTS_INFO)Find(IOCTL_AFD_ENUM_NETWORK_EVENTS)->Input;
    HOST_CHECK(Request->Event == EVENT);

    Sim.PollEvents = AFD_EVENT_RECEIVE | AFD_EVENT_SEND | AFD_EVENT_OOB_RECEIVE | AFD_EVENT_ACCEPT | AFD_EVENT_CONNECT_FAIL
                   | AFD_EVENT_DISCONNECT | AFD_EVENT_QOS | AFD_EVENT_GROUP_QOS;
    Sim.EventStatus[FD_CONNECT_BIT] = STATUS_CONNECTION_REFUSED;
    HOST_CHECK(WSPEnumNetworkEvents(Socket, NULL, &Events, &Error) == 0);
    HOST_CHECK_MSG(Events.lNetworkEvents == (FD_READ | FD_WRITE | FD_OOB | FD_ACCEPT | FD_CONNECT | FD_CLOSE | FD_QOS | FD_GROUP_QOS),
                   "events %#x", Events.lNetworkEvents);
    HOST_CHECK(Events.iErrorCode[FD_CONNECT_BIT] == WSAECONNREFUSED && !Events.iErrorCode[FD_READ_BIT]
               && !Events.iErrorCode[FD_CLOSE_BIT]);
    Sim.PollEvents = AFD_EVENT_ADDRESS_LIST_CHANGE | AFD_EVENT_ROUTING_INTERFACE_CHANGE;
    HOST_CHECK(WSPEnumNetworkEvents(Socket, NULL, &Events, &Error) == 0);
    HOST_CHECK(Events.lNetworkEvents == (FD_ADDRESS_LIST_CHANGE | FD_ROUTING_INTERFACE_CHANGE));
    Sim.PollEvents = AFD_EVENT_ABORT;
    HOST_CHECK(WSPEnumNetworkEvents(Socket, NULL, &Events, &Error) == 0);
    HOST_CHECK(Events.lNetworkEvents == FD_CLOSE && Events.iErrorCode[FD_CLOSE_BIT] == WSAECONNABORTED);
    Sim.EventStatus[FD_CLOSE_BIT] = STATUS_FILE_CLOSED;
    HOST_CHECK(WSPEnumNetworkEvents(Socket, NULL, &Events, &Error) == 0);
    HOST_CHECK(Events.iErrorCode[FD_CLOSE_BIT] == WSAECONNRESET);

    Forget();
    HOST_CHECK(WSPEnumNetworkEvents(0x4444, NULL, &Events, &Error) == SOCKET_ERROR && Error == WSAENOTSOCK);
    HOST_CHECK(WSPEnumNetworkEvents(Socket, NULL, NULL, &Error) == SOCKET_ERROR && Error == WSAEINVAL);
    HOST_CHECK(!Count(IOCTL_AFD_ENUM_NETWORK_EVENTS));
    Refuse(IOCTL_AFD_ENUM_NETWORK_EVENTS, STATUS_INVALID_HANDLE, 1);
    HOST_CHECK(WSPEnumNetworkEvents(Socket, EVENT, &Events, &Error) == SOCKET_ERROR && Error == WSAENOTSOCK);
    RunOutOfEvents();
    HOST_CHECK(WSPEnumNetworkEvents(Socket, NULL, &Events, &Error) == SOCKET_ERROR && Error == WSAENOBUFS);
    Sim.FailEvents = FALSE;
    Close(Socket);
    NothingLeft();
}

static VOID EnumerateBadResult(VOID)
{
    Sim.PollEvents = AFD_EVENT_RECEIVE;
    HOST_CHECK(WSPEnumNetworkEvents(NewSocket(), NULL, (PVOID)(ULONG_PTR)0x10, &Error) == SOCKET_ERROR && Error == WSAEFAULT);
}

int main(void)
{
    RUN(EventMask);
    RUN(EventRefusals);
    RUN(Exchange);
    RUN(WindowRefusals);
    RUN(WindowStart);
    RUN(Enumerate);
    RUN(EnumerateBadResult);
    return HOST_CHECK_DONE();
}
