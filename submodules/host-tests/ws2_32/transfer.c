/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sending, receiving, control codes and events: what the provider gets, and what the caller gets back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/ws2_32/library.h"

#define ROUTINE ((LPWSAOVERLAPPED_COMPLETION_ROUTINE)(ULONG_PTR)0x6660)
#define EVENT ((WSAEVENT)(ULONG_PTR)0x7770)

static SOCKADDR_IN Name = { AF_INET };
static CHAR Data[8];
static WSABUF Buffers[2] = { { 3, Data }, { 5, Data + 3 } };
static WSAOVERLAPPED Overlapped;
static DWORD Bytes, Flags;

static struct
{
    HANDLE Handle;
    BOOL Result, Raise;
    DWORD Error, Wait;
    LPSECURITY_ATTRIBUTES Attributes;
    LPCWSTR Name;
    LONG Numbers[4];
    const void *Handles;
} Event;

static BOOL EventResult(HANDLE Handle)
{
    Event.Handle = Handle;
    if (Event.Raise)
        *(volatile char *)BAD = 0;
    if (!Event.Result)
        Lib.LastError = Event.Error;
    return Event.Result;
}
BOOL WINAPI CloseHandle(HANDLE Handle) { return EventResult(Handle); }
BOOL WINAPI SetEvent(HANDLE Handle) { return EventResult(Handle); }
BOOL WINAPI ResetEvent(HANDLE Handle) { return EventResult(Handle); }
HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Attributes, BOOL Manual, BOOL State, LPCWSTR EventName)
{
    Event.Attributes = Attributes;
    Event.Numbers[0] = Manual;
    Event.Numbers[1] = State;
    Event.Name = EventName;
    return EventResult(NULL) ? EVENT : NULL;
}
DWORD WINAPI WaitForMultipleObjectsEx(DWORD Count, const HANDLE *Handles, BOOL All, DWORD Timeout, BOOL Alertable)
{
    Event.Handles = Handles;
    Event.Numbers[0] = Count;
    Event.Numbers[1] = All;
    Event.Numbers[2] = Timeout;
    Event.Numbers[3] = Alertable;
    return Event.Wait;
}

static VOID Send(VOID)
{
    Lib.Moved = 2;
    HOST_CHECK(send(SECOND, Data, 3, MSG_OOB) == 2 && Lib.Handle == SECOND);
    HOST_CHECK(Lib.Buffer.buf == Data && Lib.Buffer.len == 3 && Lib.Numbers[0] == 1 && Lib.Numbers[1] == MSG_OOB);
    HOST_CHECK(Lib.Pointers[1] && !Lib.Pointers[3] && !Lib.Pointers[4] && Lib.ThreadId == &Thread.WahThreadId);
    HOST_CHECK(send(FIRST, NULL, -1, 0) == 2 && !Lib.Buffer.buf && Lib.Buffer.len == 0xFFFFFFFF);
    Lib.Moved = 0;
    HOST_CHECK(!send(FIRST, Data, 0, 0) && !Lib.Buffer.len);

    Lib.Moved = 8;
    HOST_CHECK(sendto(SECOND, Data, 8, MSG_DONTROUTE, (SOCKADDR *)&Name, 9) == 8 && Lib.Handle == SECOND);
    HOST_CHECK(Lib.Buffer.buf == Data && Lib.Buffer.len == 8 && Lib.Numbers[0] == 1 && Lib.Numbers[1] == MSG_DONTROUTE);
    HOST_CHECK(Lib.Pointers[2] == &Name && Lib.Numbers[2] == 9 && !Lib.Pointers[3] && !Lib.Pointers[4]);
    HOST_CHECK(Lib.ThreadId == &Thread.WahThreadId && !Lib.LastError);
}

static VOID SendOverlapped(VOID)
{
    EXPECT(0, WSASend(SECOND, Buffers, 2, &Bytes, MSG_PARTIAL, &Overlapped, ROUTINE));
    HOST_CHECK(Lib.Handle == SECOND && Lib.Pointers[0] == Buffers && Lib.Pointers[1] == &Bytes && Lib.Pointers[3] == &Overlapped);
    HOST_CHECK(Lib.Pointers[4] == (PVOID)ROUTINE && Lib.Numbers[0] == 2 && Lib.Numbers[1] == MSG_PARTIAL && Bytes == 3);
    HOST_CHECK(Lib.ThreadId == &Thread.WahThreadId);
    EXPECT(0, WSASendTo(SECOND, Buffers, 2, &Bytes, MSG_OOB, (SOCKADDR *)&Name, 16, &Overlapped, ROUTINE));
    HOST_CHECK(Lib.Handle == SECOND && Lib.Pointers[0] == Buffers && Lib.Pointers[1] == &Bytes && Lib.Pointers[2] == &Name);
    HOST_CHECK(Lib.Pointers[3] == &Overlapped && Lib.Pointers[4] == (PVOID)ROUTINE && Lib.Numbers[0] == 2);
    HOST_CHECK(Lib.Numbers[1] == MSG_OOB && Lib.Numbers[2] == 16 && Lib.ThreadId == &Thread.WahThreadId);
    Fail(WSA_IO_PENDING);
    EXPECT(WSA_IO_PENDING, WSASend(FIRST, Buffers, 2, &Bytes, 0, &Overlapped, NULL));
    Fail(WSA_IO_PENDING);
    EXPECT(WSA_IO_PENDING, WSASendTo(FIRST, Buffers, 2, &Bytes, 0, NULL, 0, &Overlapped, NULL));
}

static VOID Receive(VOID)
{
    INT Length = 16;

    Lib.Moved = 2;
    HOST_CHECK(recv(SECOND, Data, 3, MSG_PEEK) == 2 && Lib.Handle == SECOND);
    HOST_CHECK(Lib.Buffer.buf == Data && Lib.Buffer.len == 3 && Lib.Numbers[0] == 1 && Lib.Numbers[1] == MSG_PEEK);
    HOST_CHECK(Lib.Pointers[1] && Lib.Pointers[5] && !Lib.Pointers[3] && !Lib.Pointers[4] && Lib.ThreadId == &Thread.WahThreadId);
    HOST_CHECK(recvfrom(SECOND, Data, 8, MSG_PEEK, (SOCKADDR *)&Name, &Length) == 2 && Lib.Handle == SECOND);
    HOST_CHECK(Lib.Buffer.buf == Data && Lib.Buffer.len == 8 && Lib.Numbers[0] == 1 && Lib.Numbers[1] == MSG_PEEK);
    HOST_CHECK(Lib.Pointers[2] == &Name && Lib.Numbers[2] == 16 && !Lib.Pointers[3] && !Lib.Pointers[4]);
    HOST_CHECK(Lib.ThreadId == &Thread.WahThreadId);
    Lib.Flags = MSG_OOB;
    HOST_CHECK(recv(FIRST, Data, 3, 0) == 2 && recvfrom(FIRST, Data, 3, 0, NULL, NULL) == 2);
    Lib.Moved = 0;
    HOST_CHECK(!recv(FIRST, Data, 3, 0) && !recvfrom(FIRST, Data, 3, 0, NULL, NULL) && !Lib.LastError);

    /* What is left of a message shows in the flags: these two calls cannot return them */
    Lib.Moved = 3;
    Lib.Flags = MSG_PARTIAL;
    EXPECT(WSAEMSGSIZE, recv(FIRST, Data, 3, 0) == SOCKET_ERROR);
    EXPECT(WSAEMSGSIZE, recvfrom(FIRST, Data, 3, 0, NULL, NULL) == SOCKET_ERROR);
    Lib.Flags = 0;
    HOST_CHECK(recv(FIRST, Data, 3, MSG_PARTIAL) == 3 && recvfrom(FIRST, Data, 3, MSG_PARTIAL, NULL, NULL) == 3);
    Lib.Flags = MSG_PARTIAL;
    Fail(WSAECONNRESET);
    EXPECT(WSAECONNRESET, recv(FIRST, Data, 3, 0) == SOCKET_ERROR);
    Fail(WSAECONNRESET);
    EXPECT(WSAECONNRESET, recvfrom(FIRST, Data, 3, 0, NULL, NULL) == SOCKET_ERROR);
}

static VOID ReceiveOverlapped(VOID)
{
    INT Length = 16;

    Lib.Flags = MSG_PARTIAL;
    Flags = MSG_PEEK;
    EXPECT(0, WSARecv(SECOND, Buffers, 2, &Bytes, &Flags, &Overlapped, ROUTINE));
    HOST_CHECK(Lib.Handle == SECOND && Lib.Pointers[0] == Buffers && Lib.Pointers[1] == &Bytes && Lib.Pointers[3] == &Overlapped);
    HOST_CHECK(Lib.Pointers[4] == (PVOID)ROUTINE && Lib.Pointers[5] == &Flags && Lib.Numbers[0] == 2 && Lib.Numbers[1] == MSG_PEEK);
    HOST_CHECK(Bytes == 3 && Flags == MSG_PARTIAL && Lib.ThreadId == &Thread.WahThreadId);
    Flags = 0;
    EXPECT(0, WSARecvFrom(SECOND, Buffers, 2, &Bytes, &Flags, (SOCKADDR *)&Name, &Length, &Overlapped, ROUTINE));
    HOST_CHECK(Lib.Handle == SECOND && Lib.Pointers[0] == Buffers && Lib.Pointers[1] == &Bytes && Lib.Pointers[2] == &Name);
    HOST_CHECK(Lib.Pointers[3] == &Overlapped && Lib.Pointers[4] == (PVOID)ROUTINE && Lib.Pointers[5] == &Flags);
    HOST_CHECK(Lib.Numbers[0] == 2 && Lib.Numbers[2] == 16 && Flags == MSG_PARTIAL && Lib.ThreadId == &Thread.WahThreadId);
    Fail(WSA_IO_PENDING);
    EXPECT(WSA_IO_PENDING, WSARecv(FIRST, Buffers, 2, &Bytes, &Flags, &Overlapped, NULL));
    Fail(WSA_IO_PENDING);
    EXPECT(WSA_IO_PENDING, WSARecvFrom(FIRST, Buffers, 2, &Bytes, &Flags, NULL, NULL, &Overlapped, NULL));
}

/* The library leaves all judgement about pointers to the provider */
static VOID ForwardedPointers(VOID)
{
    EXPECT(0, WSASend(FIRST, BAD, 1, BAD, 0, BAD, NULL));
    HOST_CHECK(Lib.Pointers[0] == BAD && Lib.Pointers[1] == BAD && Lib.Pointers[3] == BAD);
    EXPECT(0, WSASendTo(FIRST, BAD, 1, BAD, 0, BAD, 5, BAD, NULL));
    HOST_CHECK(Lib.Pointers[0] == BAD && Lib.Pointers[1] == BAD && Lib.Pointers[2] == BAD && Lib.Pointers[3] == BAD);
    EXPECT(0, WSARecv(FIRST, BAD, 1, BAD, BAD, BAD, NULL));
    HOST_CHECK(Lib.Pointers[0] == BAD && Lib.Pointers[1] == BAD && Lib.Pointers[3] == BAD && Lib.Pointers[5] == BAD);
    EXPECT(0, WSARecvFrom(FIRST, BAD, 1, BAD, NULL, BAD, BAD, BAD, NULL));
    HOST_CHECK(Lib.Pointers[0] == BAD && Lib.Pointers[1] == BAD && Lib.Pointers[2] == BAD && !Lib.Pointers[5]);
    EXPECT(0, WSASendDisconnect(FIRST, BAD));
    HOST_CHECK(Lib.Pointers[0] == BAD);
    EXPECT(0, WSARecvDisconnect(FIRST, BAD));
    HOST_CHECK(Lib.Pointers[0] == BAD);
    EXPECT(0, WSAEnumNetworkEvents(FIRST, EVENT, BAD));
    HOST_CHECK(Lib.Pointers[0] == EVENT && Lib.Pointers[1] == BAD);
}

/* The first call of a thread makes what the library keeps for the thread */
static VOID NewThread(VOID)
{
    Lib.NewThread = TRUE;
    HOST_CHECK(send(FIRST, Data, 3, 0) == 3 && Lib.ThreadId == &Thread.WahThreadId && !Lib.NewThread);
    Lib.NewThread = TRUE;
    HOST_CHECK(recv(FIRST, Data, 3, 0) == 3 && Lib.ThreadId == &Thread.WahThreadId && !Lib.NewThread);
    Lib.NewThread = TRUE;
    HOST_CHECK(!WSAIoctl(FIRST, SIO_FLUSH, NULL, 0, NULL, 0, &Bytes, NULL, NULL) && Lib.ThreadId == &Thread.WahThreadId && !Lib.NewThread);
}

static VOID Control(VOID)
{
    ULONG Value = 1;

    EXPECT(0, WSAIoctl(SECOND, SIO_ADDRESS_LIST_QUERY, Data, 5, Buffers, 6, &Bytes, &Overlapped, ROUTINE));
    HOST_CHECK(Lib.Handle == SECOND && (DWORD)Lib.Numbers[0] == SIO_ADDRESS_LIST_QUERY && Lib.Pointers[0] == Data && Lib.Numbers[1] == 5);
    HOST_CHECK(Lib.Pointers[1] == Buffers && Lib.Numbers[2] == 6 && Lib.Pointers[2] == &Bytes && Lib.Pointers[3] == &Overlapped);
    HOST_CHECK(Lib.Pointers[4] == (PVOID)ROUTINE && Lib.ThreadId == &Thread.WahThreadId);
    EXPECT(0, WSAIoctl(FIRST, SIO_FLUSH, BAD, 1, BAD, 1, NULL, BAD, NULL));
    HOST_CHECK(Lib.Pointers[0] == BAD && Lib.Pointers[1] == BAD && !Lib.Pointers[2] && Lib.Pointers[3] == BAD && !Lib.Pointers[4]);
    Fail(WSA_IO_PENDING);
    EXPECT(WSA_IO_PENDING, WSAIoctl(FIRST, SIO_FLUSH, NULL, 0, NULL, 0, &Bytes, &Overlapped, NULL));

    EXPECT(0, ioctlsocket(SECOND, FIONBIO, &Value));
    HOST_CHECK(Lib.Handle == SECOND && (DWORD)Lib.Numbers[0] == FIONBIO && Lib.Pointers[0] == &Value && Lib.Numbers[1] == 4);
    HOST_CHECK(Lib.Pointers[1] == &Value && Lib.Numbers[2] == 4 && Lib.Pointers[2] && !Lib.Pointers[3] && !Lib.Pointers[4]);
    EXPECT(0, ioctlsocket(FIRST, FIONREAD, NULL));
    HOST_CHECK(!Lib.Pointers[0] && !Lib.Pointers[1] && Lib.Numbers[1] == 4 && Lib.Numbers[2] == 4 && Lib.Pointers[2]);
}

static INT SendIt(SOCKET Handle) { return WSASendMsg(Handle, BAD, MSG_PARTIAL, &Bytes, &Overlapped, ROUTINE); }

/* The message goes to the handle of the lowest provider, which judges all of it */
static VOID Message(VOID)
{
    Lib.Base = SECOND;
    EXPECT(0, SendIt(FIRST));
    HOST_CHECK(Lib.Messages == 1 && Lib.Handle == SECOND && Lib.ThreadId == &Thread.WahThreadId);
    HOST_CHECK(Lib.Message.lpMsg == BAD && Lib.Message.dwFlags == MSG_PARTIAL && Lib.Message.lpNumberOfBytesSent == &Bytes);
    HOST_CHECK(Lib.Message.lpOverlapped == &Overlapped && Lib.Message.lpCompletionRoutine == ROUTINE);
    HOST_CHECK(!Lib.LastError);
    Lib.MessageError = WSAEOPNOTSUPP;
    EXPECT(WSAEOPNOTSUPP, SendIt(FIRST) == SOCKET_ERROR);
    Lib.MessageError = WSA_IO_PENDING;
    EXPECT(WSA_IO_PENDING, SendIt(FIRST) == SOCKET_ERROR);
    HOST_CHECK(Lib.Messages == 3);
}

static VOID MessageFails(VOID)
{
    EXPECT(WSAEINVAL, SendIt(0));
    EXPECT(WSAENOTSOCK, SendIt(INVALID_SOCKET));
    EXPECT(WSAENOTSOCK, SendIt(0x4444));
    HOST_CHECK(!Lib.Calls[ControlCall]);
    Lib.BaseError = WSAEOPNOTSUPP;
    EXPECT(WSAEOPNOTSUPP, SendIt(FIRST));
    HOST_CHECK(!Lib.Messages);
    Lib.BaseError = NO_ERROR;
    Fail(WSAENOBUFS);
    EXPECT(WSAENOBUFS, SendIt(FIRST));
    Fail(NO_ERROR);
    EXPECT(WSASYSCALLFAILURE, SendIt(FIRST));
    CurrentWsProcess = NULL;
    EXPECT(WSANOTINITIALISED, SendIt(0));
    EXPECT(WSANOTINITIALISED, SendIt(FIRST));
    CurrentWsProcess = &Process;
}

static VOID Events(VOID)
{
    static const HANDLE Handles[2] = { EVENT, EVENT };

    Event.Result = TRUE;
    Lib.LastError = 77;
    HOST_CHECK(WSACreateEvent() == EVENT && !Event.Attributes && Event.Numbers[0] && !Event.Numbers[1] && !Event.Name);
    HOST_CHECK(WSASetEvent(EVENT) == TRUE && Event.Handle == EVENT);
    Event.Handle = NULL;
    HOST_CHECK(WSAResetEvent(EVENT) == TRUE && Event.Handle == EVENT);
    Event.Handle = NULL;
    HOST_CHECK(WSACloseEvent(EVENT) == TRUE && Event.Handle == EVENT && Lib.LastError == 77);
    Event.Wait = WAIT_IO_COMPLETION;
    HOST_CHECK(WSAWaitForMultipleEvents(2, Handles, 3, 4, 5) == WAIT_IO_COMPLETION && Event.Handles == Handles);
    HOST_CHECK(Event.Numbers[0] == 2 && Event.Numbers[1] == 3 && Event.Numbers[2] == 4 && Event.Numbers[3] == 5);

    Event.Result = FALSE;
    Event.Error = ERROR_ACCESS_DENIED;
    EXPECT(ERROR_ACCESS_DENIED, WSACreateEvent() == WSA_INVALID_EVENT);
    EXPECT(ERROR_ACCESS_DENIED, !WSASetEvent(EVENT));
    EXPECT(ERROR_ACCESS_DENIED, !WSAResetEvent(EVENT));
    EXPECT(WSA_INVALID_HANDLE, !WSACloseEvent(EVENT));
}
/* A debugger makes the system raise an exception for a bad handle */
static VOID CloseRaises(VOID)
{
    Event.Raise = TRUE;
    EXPECT(WSA_INVALID_HANDLE, !WSACloseEvent(EVENT));
}

/* A handle that was closed without the library comes back as another socket */
static VOID HandleComesBack(VOID)
{
    PWSSOCKET Old = WsSockGetSocket(FIRST), New;

    New = Add(FIRST, TRUE);
    HOST_CHECK(New != Old && SocketOf(FIRST) == New && New->RefCount == 1);
    HOST_CHECK_MSG(Old->RefCount == 1, "%d references of the call that still runs", Old->RefCount);
    WsSockDereference(Old);
    HOST_CHECK(send(FIRST, Data, 3, 0) == 3 && Lib.References == 2);
    Lib.TableFull = TRUE;
    New = WsSockAllocate();
    WsSockInitialize(New, &Entries[0]);
    HOST_CHECK(WsSockAssociateHandle(New, NEW_SOCKET, TRUE) == WSAENOBUFS && New->RefCount == 2);
    WsSockDereference(New);
    WsSockDereference(New);
    HOST_CHECK(WsSockAddApiReference(FIRST) == NO_ERROR && SocketOf(FIRST)->ApiSocket && SocketOf(FIRST)->RefCount == 1);
    HOST_CHECK(WsSockAddApiReference(NEW_SOCKET) == WSASYSCALLFAILURE);
}

int main(void)
{
    RUN(Send);
    RUN(SendOverlapped);
    RUN(Receive);
    RUN(ReceiveOverlapped);
    RUN(ForwardedPointers);
    RUN(NewThread);
    RUN(Control);
    RUN(Message);
    RUN(MessageFails);
    RUN(Events);
    RUN(CloseRaises);
    RUN(HandleComesBack);
    return HOST_CHECK_DONE();
}
