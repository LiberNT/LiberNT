/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sends and receives: flags, addresses, results, time limits, completions, and what bad pointers do
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/msafd/provider.h"

#define BAD ((PVOID)(ULONG_PTR)0x10)
#define USER_EVENT ((HANDLE)0x5550)
#define FAILED(Call) ((Call) == SOCKET_ERROR ? Error : NO_ERROR)
#define EXPECT(Expected, Call) \
    do \
    { \
        INT Seen; \
        Error = 0x5555; \
        Seen = FAILED(Call); \
        HOST_CHECK_MSG(Seen == (Expected), "%s: error %d, expected %d", #Call, Seen, (INT)(Expected)); \
    } while (0)

static CHAR First[4] = "abc", Second[4] = "def";
static WSABUF Buffers[2] = { { 3, First }, { 4, Second } };
static INT Error;
static DWORD Bytes, Flags;

static SOCKET Datagram(VOID) { return NewSocketOf(AF_INET, SOCK_DGRAM, IPPROTO_UDP, WSA_FLAG_OVERLAPPED); }
static SOCKET BoundDatagram(VOID)
{
    SOCKET Socket = Datagram();
    SOCKADDR_IN Name = Address4(0x0100007F, 0x5000);

    HOST_CHECK(WSPBind(Socket, (SOCKADDR *)&Name, sizeof(Name), &Error) == 0);
    Forget();
    return Socket;
}

static VOID Answer(NTSTATUS Status, ULONG_PTR Moved)
{
    Sim.Transfers = TRUE;
    Sim.TransferStatus = Status;
    Sim.Moved = Moved;
    Forget();
}

static INT Send(SOCKET Socket, DWORD SendFlags) { return WSPSend(Socket, Buffers, 2, &Bytes, SendFlags, NULL, NULL, NULL, &Error); }
static INT Receive(SOCKET Socket) { return WSPRecv(Socket, Buffers, 2, &Bytes, &Flags, NULL, NULL, NULL, &Error); }
static ULONG TdiFlags(ULONG Code) { CALL *Call = Find(Code); return Call ? ((PAFD_RECV_INFO)Call->Input)->TdiFlags : 0xBAD; }
static ULONG AfdFlags(ULONG Code) { CALL *Call = Find(Code); return Call ? ((PAFD_RECV_INFO)Call->Input)->AfdFlags : 0xBAD; }

static VOID SendFlags(VOID)
{
    SOCKET Socket = ConnectedSocket();
    PAFD_SEND_INFO Request;

    Answer(STATUS_SUCCESS, 7);
    EXPECT(NO_ERROR, Send(Socket, 0));
    HOST_CHECK(Bytes == 7 && Count(IOCTL_AFD_SEND) == 1 && TdiFlags(IOCTL_AFD_SEND) == 0 && AfdFlags(IOCTL_AFD_SEND) == 0);
    Request = (PAFD_SEND_INFO)Find(IOCTL_AFD_SEND)->Input;
    HOST_CHECK(Request->BufferArray == (PAFD_WSABUF)Buffers && Request->BufferCount == 2);
    EXPECT(NO_ERROR, Send(Socket, MSG_OOB));
    HOST_CHECK(TdiFlags(IOCTL_AFD_SEND) == TDI_SEND_EXPEDITED);
    EXPECT(NO_ERROR, Send(Socket, MSG_PARTIAL));
    HOST_CHECK(TdiFlags(IOCTL_AFD_SEND) == TDI_SEND_PARTIAL);
    EXPECT(NO_ERROR, Send(Socket, MSG_DONTROUTE));
    SharedOf(Socket)->NonBlocking = TRUE;
    EXPECT(NO_ERROR, Send(Socket, 0));
    HOST_CHECK(AfdFlags(IOCTL_AFD_SEND) == AFD_IMMEDIATE);
    Forget();
    EXPECT(WSAEOPNOTSUPP, Send(Socket, MSG_PEEK));
    EXPECT(WSAEOPNOTSUPP, Send(Socket, MSG_WAITALL));
    HOST_CHECK(!Count(IOCTL_AFD_SEND));
    EXPECT(WSAENOTSOCK, Send(0x4444, 0));
    Close(Socket);
    NothingLeft();
}

static VOID ReceiveFlags(VOID)
{
    static const struct { DWORD Flags; ULONG Tdi, Afd; } Good[] =
    {
        { 0, TDI_RECEIVE_NORMAL, 0 }, { MSG_PUSH_IMMEDIATE, TDI_RECEIVE_NORMAL, 0 },
        { MSG_WAITALL, TDI_RECEIVE_NORMAL, AFD_WAITALL },
    };
    static const DWORD Bad[] = { 4, 0x10, 0x100, MSG_WAITALL | MSG_OOB, MSG_WAITALL | MSG_PEEK, MSG_WAITALL | MSG_PARTIAL,
                                 MSG_WAITALL | MSG_PUSH_IMMEDIATE };
    static const struct { NTSTATUS Status; DWORD Flags; } Results[] =
    {
        { STATUS_SUCCESS, 0 }, { STATUS_RECEIVE_PARTIAL, MSG_PARTIAL }, { STATUS_RECEIVE_EXPEDITED, MSG_OOB },
        { STATUS_RECEIVE_PARTIAL_EXPEDITED, MSG_PARTIAL | MSG_OOB },
    };
    SOCKET Socket = ConnectedSocket(), Unbound = Datagram();
    ULONG i;

    Answer(STATUS_SUCCESS, 5);
    for (i = 0; i < ARRAYSIZE(Good); i++)
    {
        Flags = Good[i].Flags;
        EXPECT(NO_ERROR, Receive(Socket));
        HOST_CHECK_MSG(Bytes == 5 && !Flags && AfdFlags(IOCTL_AFD_RECV) == Good[i].Afd, "flags %#x: %#x", Good[i].Flags,
                       AfdFlags(IOCTL_AFD_RECV));
        HOST_CHECK_MSG(!(TdiFlags(IOCTL_AFD_RECV) & ~Good[i].Tdi), "flags %#x: %#x", Good[i].Flags, TdiFlags(IOCTL_AFD_RECV));
    }
    Flags = 0;
    EXPECT(NO_ERROR, Receive(Socket));
    HOST_CHECK(TdiFlags(IOCTL_AFD_RECV) == TDI_RECEIVE_NORMAL);
    Flags = MSG_PEEK;
    EXPECT(NO_ERROR, Receive(Socket));
    HOST_CHECK((TdiFlags(IOCTL_AFD_RECV) & TDI_RECEIVE_PEEK) && !Flags);
    Flags = MSG_OOB;
    EXPECT(NO_ERROR, Receive(Socket));
    HOST_CHECK((TdiFlags(IOCTL_AFD_RECV) & TDI_RECEIVE_EXPEDITED) && !(TdiFlags(IOCTL_AFD_RECV) & TDI_RECEIVE_NORMAL));
    Flags = MSG_PARTIAL;
    EXPECT(NO_ERROR, Receive(Socket));
    HOST_CHECK(TdiFlags(IOCTL_AFD_RECV) & TDI_RECEIVE_PARTIAL);
    for (i = 0; i < ARRAYSIZE(Results); i++)
    {
        Answer(Results[i].Status, 2);
        Flags = 0;
        Bytes = 77;
        EXPECT(NO_ERROR, Receive(Socket));
        HOST_CHECK_MSG(Flags == Results[i].Flags && Bytes == 2, "status %#x: flags %#x, %u bytes", Results[i].Status, Flags, Bytes);
    }

    Forget();
    for (i = 0; i < ARRAYSIZE(Bad); i++)
    {
        Flags = Bad[i];
        EXPECT(WSAEOPNOTSUPP, Receive(Socket));
        HOST_CHECK_MSG(Flags == Bad[i], "flags %#x became %#x", Bad[i], Flags);
    }
    SharedOf(Socket)->OobInline = TRUE;
    Flags = MSG_OOB;
    EXPECT(WSAEINVAL, Receive(Socket));
    HOST_CHECK(!Flags);
    SharedOf(Socket)->NonBlocking = TRUE;
    Flags = MSG_WAITALL;
    EXPECT(WSAEOPNOTSUPP, Receive(Socket));
    HOST_CHECK(!Flags);
    Flags = MSG_WAITALL;
    EXPECT(WSAEINVAL, Receive(Unbound));
    HOST_CHECK(!Flags && !Count(IOCTL_AFD_RECV));
    Close(Unbound);
    Close(Socket);
    NothingLeft();
}

static VOID Failures(VOID)
{
    static const struct { NTSTATUS Status; INT Error; } Statuses[] =
    {
        { STATUS_CANT_WAIT, WSAEWOULDBLOCK }, { STATUS_FILE_CLOSED, WSAECONNRESET }, { STATUS_END_OF_FILE, WSAESHUTDOWN },
        { STATUS_CANCELLED, WSAEINTR },
        { STATUS_INVALID_CONNECTION, WSAENOTCONN }, { STATUS_ACCESS_VIOLATION, WSAEFAULT }, { STATUS_LOCAL_DISCONNECT, WSAECONNABORTED },
    };
    SOCKET Socket = ConnectedSocket();
    ULONG i, Pend;

    for (i = 0; i < ARRAYSIZE(Statuses) * 2; i++)
    {
        Pend = i / ARRAYSIZE(Statuses);
        Answer(Statuses[i % ARRAYSIZE(Statuses)].Status, 3);
        Sim.TransferPends = Pend != 0;
        Bytes = 77;
        Flags = MSG_PEEK;
        EXPECT(Statuses[i % ARRAYSIZE(Statuses)].Error, Receive(Socket));
        HOST_CHECK_MSG(Bytes == 77 && !Flags, "%u bytes, flags %#x", Bytes, Flags);
        EXPECT(Statuses[i % ARRAYSIZE(Statuses)].Error, Send(Socket, 0));
        HOST_CHECK_MSG(Bytes == 77, "%u bytes", Bytes);
    }
    Answer(STATUS_BUFFER_OVERFLOW, 7);
    Sim.TransferPends = FALSE;
    Flags = 0;
    EXPECT(WSAEMSGSIZE, Receive(Socket));
    HOST_CHECK(Bytes == 7);

    Answer(STATUS_SUCCESS, 1);
    RunOutOfEvents();
    EXPECT(WSAENOBUFS, Receive(Socket));
    EXPECT(WSAENOBUFS, Send(Socket, 0));
    HOST_CHECK(!Count(IOCTL_AFD_RECV) && !Count(IOCTL_AFD_SEND));
    Sim.FailEvents = FALSE;
    Close(Socket);
    NothingLeft();
}

static VOID TimeLimits(VOID)
{
    SOCKET Socket = ConnectedSocket();

    SharedOf(Socket)->SendTimeout = 300;
    SharedOf(Socket)->RecvTimeout = 200;
    Answer(STATUS_SUCCESS, 7);
    Sim.TransferPends = Sim.NeverEnds = TRUE;
    Bytes = 77;
    EXPECT(WSAETIMEDOUT, Receive(Socket));
    HOST_CHECK_MSG(Sim.Now == 5000200 && Sim.Cancels == 1 && Bytes == 77, "waited %llu", Sim.Now - 5000000);
    Sim.NeverEnds = TRUE;
    EXPECT(WSAETIMEDOUT, Send(Socket, 0));
    HOST_CHECK_MSG(Sim.Now == 5000500 && Sim.Cancels == 2 && Bytes == 77, "waited %llu", Sim.Now - 5000000);
    Sim.NeverEnds = FALSE;
    EXPECT(NO_ERROR, Receive(Socket));
    HOST_CHECK(Bytes == 7 && Sim.Cancels == 2);
    Close(Socket);
    NothingLeft();
}

static WSAOVERLAPPED Overlapped;
static ULONG RoutineCalls;
static DWORD RoutineError, RoutineBytes, RoutineFlags;
static VOID CALLBACK Routine(DWORD Result, DWORD Moved, LPWSAOVERLAPPED Request, DWORD ResultFlags)
{
    HOST_CHECK(Request == &Overlapped);
    RoutineCalls++;
    RoutineError = Result;
    RoutineBytes = Moved;
    RoutineFlags = ResultFlags;
}
static INT Queue(SOCKET Socket, HANDLE Event, BOOL Sending, BOOL WithRoutine)
{
    LPWSAOVERLAPPED_COMPLETION_ROUTINE Used = WithRoutine ? Routine : NULL;

    Overlapped.hEvent = Event;
    return Sending ? WSPSend(Socket, Buffers, 2, &Bytes, 0, &Overlapped, Used, NULL, &Error)
                   : WSPRecv(Socket, Buffers, 2, &Bytes, &Flags, &Overlapped, Used, NULL, &Error);
}

static VOID Completions(VOID)
{
    SOCKET Socket = ConnectedSocket();
    BOOL Sending;

    Sim.UserEvent = USER_EVENT;
    for (Sending = FALSE; Sending <= TRUE; Sending++)
    {
        ULONG Code = Sending ? IOCTL_AFD_SEND : IOCTL_AFD_RECV;

        Answer(STATUS_SUCCESS, 7);
        Sim.TransferPends = FALSE;
        Sim.Packets = Sim.EventsSet = 0;
        Bytes = Flags = 0;
        EXPECT(NO_ERROR, Queue(Socket, NULL, Sending, FALSE));
        HOST_CHECK(Bytes == 7 && Sim.Packets == 1 && Sim.LastPacket == &Overlapped && AfdFlags(Code) == AFD_OVERLAPPED);
        EXPECT(NO_ERROR, Queue(Socket, USER_EVENT, Sending, FALSE));
        HOST_CHECK_MSG(Sim.Packets == 2 && Sim.EventsSet == 1, "%u packets, %u events", Sim.Packets, Sim.EventsSet);
        EXPECT(NO_ERROR, Queue(Socket, (HANDLE)((ULONG_PTR)USER_EVENT | 1), Sending, FALSE));
        HOST_CHECK_MSG(Sim.Packets == 2 && Sim.EventsSet == 2, "%u packets, %u events", Sim.Packets, Sim.EventsSet);

        Sim.TransferPends = TRUE;
        Bytes = 77;
        EXPECT(WSA_IO_PENDING, Queue(Socket, NULL, Sending, FALSE));
        HOST_CHECK(Bytes == 77 && (NTSTATUS)Overlapped.Internal == STATUS_PENDING);
        HOST_CHECK(!WSPGetOverlappedResult(Socket, &Overlapped, &Bytes, FALSE, &Flags, &Error) && Error == WSA_IO_INCOMPLETE);
        EndTransfer(STATUS_SUCCESS, 4);
        HOST_CHECK(WSPGetOverlappedResult(Socket, &Overlapped, &Bytes, FALSE, &Flags, &Error) && Bytes == 4 && !Flags);

        /* The event of a call with a routine belongs to the application */
        RoutineCalls = Sim.Packets = Sim.EventsSet = 0;
        EXPECT(WSA_IO_PENDING, Queue(Socket, USER_EVENT, Sending, TRUE));
        HOST_CHECK(!Sim.ApcCount && (AfdFlags(Code) & AFD_SKIP_FIO));
        EndTransfer(STATUS_SUCCESS, 6);
        RunApcs();
        HOST_CHECK_MSG(RoutineCalls == 1 && !RoutineError && RoutineBytes == 6 && !RoutineFlags, "%u calls", RoutineCalls);
        HOST_CHECK(!Sim.Packets && !Sim.EventsSet);
        EXPECT(WSA_IO_PENDING, Queue(Socket, NULL, Sending, TRUE));
        EndTransfer(STATUS_CANCELLED, 0);
        RunApcs();
        HOST_CHECK(RoutineCalls == 2 && RoutineError == WSA_OPERATION_ABORTED && !RoutineBytes);
        Sim.TransferPends = FALSE;
        EXPECT(NO_ERROR, Queue(Socket, NULL, Sending, TRUE));
        HOST_CHECK(RoutineCalls == 2);
        RunApcs();
        HOST_CHECK(RoutineCalls == 3 && RoutineBytes == 7);
        Answer(STATUS_CANT_WAIT, 0);
        EXPECT(WSAEWOULDBLOCK, Queue(Socket, NULL, Sending, TRUE));
        RunApcs();
        HOST_CHECK(RoutineCalls == 3);
    }

    Answer(STATUS_BUFFER_OVERFLOW, 7);
    EXPECT(WSA_IO_PENDING, Queue(Socket, NULL, FALSE, FALSE));
    HOST_CHECK(!WSPGetOverlappedResult(Socket, &Overlapped, &Bytes, FALSE, &Flags, &Error) && Error == WSAEMSGSIZE && Bytes == 7);
    EXPECT(WSA_IO_PENDING, Queue(Socket, NULL, FALSE, TRUE));
    RunApcs();
    HOST_CHECK(RoutineError == WSAEMSGSIZE && RoutineBytes == 7);
    Answer(STATUS_RECEIVE_PARTIAL_EXPEDITED, 3);
    EXPECT(NO_ERROR, Queue(Socket, NULL, FALSE, TRUE));
    RunApcs();
    HOST_CHECK_MSG(!RoutineError && RoutineFlags == (MSG_PARTIAL | MSG_OOB), "error %u, flags %#x", RoutineError, RoutineFlags);
    HOST_CHECK(WSPGetOverlappedResult(Socket, &Overlapped, &Bytes, FALSE, &Flags, &Error) && Flags == (MSG_PARTIAL | MSG_OOB));

    /* No event of the provider takes part, so none can be missing */
    Answer(STATUS_SUCCESS, 7);
    RunOutOfEvents();
    EXPECT(NO_ERROR, Queue(Socket, NULL, TRUE, FALSE));
    EXPECT(NO_ERROR, Queue(Socket, NULL, FALSE, FALSE));
    Sim.FailEvents = FALSE;
    Sim.BadEvent = (HANDLE)0xABC0;
    EXPECT(ERROR_INVALID_HANDLE, Queue(Socket, Sim.BadEvent, TRUE, FALSE));
    HOST_CHECK(GetSocketStructure(Socket)->RefCount == 1);
    Close(Socket);
    NothingLeft();
}

/* The translation of a request that has ended is not the one of a call that waits */
static VOID EndedErrors(VOID)
{
    static const struct { NTSTATUS Status; INT Error; } Statuses[] =
    {
        { STATUS_CANT_WAIT, WSAEINVAL }, { STATUS_FILE_CLOSED, WSAEINVAL }, { STATUS_END_OF_FILE, WSAEINVAL },
        { STATUS_BUFFER_TOO_SMALL, WSAEFAULT }, { STATUS_BUFFER_OVERFLOW, WSAEMSGSIZE }, { STATUS_CANCELLED, WSA_OPERATION_ABORTED },
        { STATUS_CONNECTION_RESET, WSAECONNRESET }, { STATUS_LOCAL_DISCONNECT, WSAECONNABORTED },
    };
    SOCKET Socket = ConnectedSocket();
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Statuses); i++)
    {
        Overlapped.Internal = (ULONG)Statuses[i].Status;
        Error = 0x5555;
        HOST_CHECK(!WSPGetOverlappedResult(Socket, &Overlapped, &Bytes, FALSE, &Flags, &Error));
        HOST_CHECK_MSG(Error == Statuses[i].Error, "status %#x: error %d, expected %d", (UINT)Statuses[i].Status, Error, Statuses[i].Error);
    }
    Close(Socket);
    NothingLeft();
}

/* Without the overlapped attribute the call returns when the request has ended */
static VOID WaitingSockets(VOID)
{
    SOCKET Socket = NewSocketOf(AF_INET, SOCK_STREAM, IPPROTO_TCP, 0);
    BOOL Sending;

    SharedOf(Socket)->State = SocketConnected;
    Sim.UserEvent = USER_EVENT;
    Sim.TransferWaits = TRUE;
    for (Sending = FALSE; Sending <= TRUE; Sending++)
    {
        Answer(STATUS_SUCCESS, 7);
        Sim.TransferPends = TRUE;
        Sim.Packets = Sim.EventsSet = 0;
        Bytes = Flags = 0;
        EXPECT(NO_ERROR, Queue(Socket, USER_EVENT, Sending, FALSE));
        HOST_CHECK_MSG(Bytes == 7 && Overlapped.Internal == STATUS_SUCCESS && Overlapped.InternalHigh == 7, "%u bytes, status %#llx", Bytes,
                       (ULONGLONG)Overlapped.Internal);
        HOST_CHECK_MSG(Sim.EventsSet == 1 && !Sim.Packets, "%u events, %u packets", Sim.EventsSet, Sim.Packets);
        EXPECT(NO_ERROR, Queue(Socket, (HANDLE)((ULONG_PTR)USER_EVENT | 1), Sending, FALSE));
        HOST_CHECK_MSG(Sim.EventsSet == 2 && !Sim.Packets, "%u events, %u packets", Sim.EventsSet, Sim.Packets);
        EXPECT(NO_ERROR, Queue(Socket, NULL, Sending, FALSE));
        HOST_CHECK(Bytes == 7 && Sim.EventsSet == 2);

        Answer(STATUS_CONNECTION_RESET, 0);
        EXPECT(WSAECONNRESET, Queue(Socket, USER_EVENT, Sending, FALSE));
        HOST_CHECK_MSG(Sim.EventsSet == 3, "%u events", Sim.EventsSet);
        Sim.TransferPends = FALSE;
        EXPECT(WSAECONNRESET, Queue(Socket, USER_EVENT, Sending, FALSE));
        HOST_CHECK_MSG(Sim.EventsSet == 3, "a refused request sets the event");

        Answer(STATUS_SUCCESS, 7);
        RoutineCalls = 0;
        EXPECT(NO_ERROR, Queue(Socket, USER_EVENT, Sending, TRUE));
        HOST_CHECK(!RoutineCalls);
        RunApcs();
        HOST_CHECK_MSG(RoutineCalls == 1 && RoutineBytes == 7 && Sim.EventsSet == 3, "%u calls, %u events", RoutineCalls, Sim.EventsSet);

        Forget();
        Sim.BadEvent = (HANDLE)0xABC0;
        EXPECT(ERROR_INVALID_HANDLE, Queue(Socket, Sim.BadEvent, Sending, FALSE));
        HOST_CHECK_MSG(!Count(Sending ? IOCTL_AFD_SEND : IOCTL_AFD_RECV), "data moved with a bad event");
        RunOutOfEvents();
        EXPECT(WSAENOBUFS, Queue(Socket, NULL, Sending, FALSE));
        Sim.FailEvents = FALSE;
    }
    Sim.TransferWaits = FALSE;
    Close(Socket);
    NothingLeft();
}

/* A datagram has no urgent data */
static VOID UrgentDatagrams(VOID)
{
    SOCKET Socket = BoundDatagram();

    Answer(STATUS_SUCCESS, 7);
    SharedOf(Socket)->NonBlocking = TRUE;
    Flags = MSG_OOB;
    EXPECT(WSAEOPNOTSUPP, Receive(Socket));
    HOST_CHECK_MSG(!Flags && !Count(IOCTL_AFD_RECV), "flags %#x", Flags);
    Close(Socket);
    NothingLeft();
}

static VOID BadPointers(VOID)
{
    SOCKET Socket = ConnectedSocket(), Other = BoundDatagram();
    SOCKADDR_IN Name = Address4(0x0100007F, PEER_PORT);

    Answer(STATUS_SUCCESS, 7);
    Flags = 0;
    EXPECT(WSAEFAULT, WSPSend(Socket, Buffers, 2, NULL, 0, NULL, NULL, NULL, &Error));
    HOST_CHECK_MSG(Count(IOCTL_AFD_SEND) == 1, "%u sends", Count(IOCTL_AFD_SEND));
    EXPECT(WSAEFAULT, WSPRecv(Socket, Buffers, 2, NULL, &Flags, NULL, NULL, NULL, &Error));
    HOST_CHECK_MSG(Count(IOCTL_AFD_RECV) == 1, "%u receives", Count(IOCTL_AFD_RECV));
    EXPECT(WSAEFAULT, WSPRecvFrom(Other, Buffers, 2, &Bytes, &Flags, (SOCKADDR *)&Name, NULL, NULL, NULL, NULL, &Error));
    EXPECT(WSAEFAULT, WSPSendTo(Other, Buffers, 2, &Bytes, 0, (SOCKADDR *)&Name, 4, NULL, NULL, NULL, &Error));
    EXPECT(WSAEFAULT, WSPSendTo(Other, Buffers, 2, &Bytes, 0, (SOCKADDR *)&Name, -1, NULL, NULL, NULL, &Error));
    HOST_CHECK(!Count(IOCTL_AFD_SEND_DATAGRAM) && !Count(IOCTL_AFD_RECV_DATAGRAM));
    HOST_CHECK(!WSPGetOverlappedResult(Socket, NULL, &Bytes, FALSE, &Flags, &Error) && Error == WSAEFAULT);
    Overlapped.Internal = STATUS_SUCCESS;
    HOST_CHECK(!WSPGetOverlappedResult(Socket, &Overlapped, NULL, FALSE, &Flags, &Error) && Error == WSAEFAULT);
    HOST_CHECK(!WSPGetOverlappedResult(Socket, &Overlapped, &Bytes, FALSE, NULL, &Error) && Error == WSAEFAULT);
    EXPECT(WSAEFAULT, WSPRecv(Socket, Buffers, 2, &Bytes, NULL, NULL, NULL, NULL, &Error));
    Close(Other);
    Close(Socket);
    NothingLeft();
}

static VOID SendBadCount(VOID)
{
    Answer(STATUS_SUCCESS, 7);
    EXPECT(WSAEFAULT, WSPSend(ConnectedSocket(), Buffers, 2, BAD, 0, NULL, NULL, NULL, &Error));
}
static VOID ReceiveBadFlags(VOID)
{
    Answer(STATUS_SUCCESS, 7);
    EXPECT(WSAEFAULT, WSPRecv(ConnectedSocket(), Buffers, 2, &Bytes, BAD, NULL, NULL, NULL, &Error));
    HOST_CHECK(!Count(IOCTL_AFD_RECV));
}
static VOID SendToBadAddress(VOID)
{
    Answer(STATUS_SUCCESS, 7);
    EXPECT(WSAEFAULT, WSPSendTo(BoundDatagram(), Buffers, 2, &Bytes, 0, BAD, 16, NULL, NULL, NULL, &Error));
}
static VOID BadOverlapped(VOID)
{
    Answer(STATUS_SUCCESS, 7);
    EXPECT(WSAEFAULT, WSPSend(ConnectedSocket(), Buffers, 2, &Bytes, 0, BAD, NULL, NULL, &Error));
    HOST_CHECK(!Count(IOCTL_AFD_SEND));
}
/* The completion has the result that the call could not store */
static VOID OverlappedBadCount(VOID)
{
    Answer(STATUS_SUCCESS, 7);
    EXPECT(WSA_IO_PENDING, WSPSend(ConnectedSocket(), Buffers, 2, BAD, 0, &Overlapped, NULL, NULL, &Error));
    HOST_CHECK(Overlapped.InternalHigh == 7);
}
static VOID BadMessage(VOID)
{
    HOST_CHECK(WSPSendMsg(BoundDatagram(), BAD, 0, &Bytes, NULL, NULL) == SOCKET_ERROR && Sim.LastError == WSAEFAULT);
}
static VOID BadReceivedMessage(VOID)
{
    HOST_CHECK(WSPRecvMsg(BoundDatagram(), BAD, &Bytes, NULL, NULL) == SOCKET_ERROR && Sim.LastError == WSAEFAULT);
}

static INT SendTo(SOCKET Socket, const VOID *Name, INT Length, DWORD Wanted)
{
    return WSPSendTo(Socket, Buffers, 2, &Bytes, Wanted, Name, Length, NULL, NULL, NULL, &Error);
}

static VOID SendToAddress(VOID)
{
    SOCKET Socket = Datagram(), Stream = ConnectedSocket(), Peer = Datagram();
    SOCKADDR_IN Name = Address4(0x0100007F, PEER_PORT), Broadcast = Address4(INADDR_BROADCAST, PEER_PORT);
    SOCKADDR_STORAGE Long = { 0 };
    PAFD_SEND_INFO_UDP Request;

    Answer(STATUS_SUCCESS, 7);
    EXPECT(WSAENOTCONN, SendTo(Socket, NULL, sizeof(Name), 0));
    EXPECT(WSAEOPNOTSUPP, SendTo(Socket, &Name, sizeof(Name), MSG_OOB));
    Long.ss_family = AF_INET6;
    EXPECT(WSAEAFNOSUPPORT, SendTo(Socket, &Long, sizeof(SOCKADDR_IN6), 0));
    EXPECT(WSAEACCES, SendTo(Socket, &Broadcast, sizeof(Broadcast), 0));
    HOST_CHECK(SharedOf(Socket)->State == SocketOpen && !Sim.CallCount);
    EXPECT(NO_ERROR, SendTo(Socket, &Name, sizeof(Name), MSG_DONTROUTE));
    HOST_CHECK(Bytes == 7 && SharedOf(Socket)->State == SocketBound && Count(IOCTL_AFD_BIND) == 1);
    Request = (PAFD_SEND_INFO_UDP)Find(IOCTL_AFD_SEND_DATAGRAM)->Input;
    HOST_CHECK(Request->BufferArray == (PAFD_WSABUF)Buffers && Request->BufferCount == 2 && Request->TdiConnection.RemoteAddress);
    SharedOf(Socket)->Broadcast = TRUE;
    EXPECT(NO_ERROR, SendTo(Socket, &Broadcast, sizeof(Broadcast), 0));
    memset(&Long, 0, sizeof(Long));
    memcpy(&Long, &Name, sizeof(Name));
    EXPECT(NO_ERROR, SendTo(Socket, &Long, sizeof(Long), 0));
    HOST_CHECK(Count(IOCTL_AFD_BIND) == 1 && Count(IOCTL_AFD_SEND_DATAGRAM) == 3);
    SharedOf(Socket)->SendShutdown = TRUE;
    EXPECT(WSAESHUTDOWN, SendTo(Socket, &Name, sizeof(Name), 0));

    Refuse(IOCTL_AFD_BIND, STATUS_ACCESS_DENIED, 1);
    EXPECT(WSAEINVAL, SendTo(Peer, &Name, sizeof(Name), 0));
    SharedOf(Peer)->State = SocketConnected;
    Forget();
    EXPECT(NO_ERROR, SendTo(Peer, &Name, 0, 0));
    EXPECT(NO_ERROR, SendTo(Peer, NULL, 0, 0));
    EXPECT(NO_ERROR, SendTo(Stream, &Name, sizeof(Name), 0));
    HOST_CHECK(Count(IOCTL_AFD_SEND) == 3 && !Count(IOCTL_AFD_SEND_DATAGRAM));
    EXPECT(WSAENOTSOCK, SendTo(0x4444, &Name, sizeof(Name), 0));
    SharedOf(Peer)->State = SocketBound;
    Close(Peer);
    Close(Stream);
    Close(Socket);
    NothingLeft();
}

static INT ReceiveFrom(SOCKET Socket, SOCKADDR_IN *Name, PINT Length)
{
    return WSPRecvFrom(Socket, Buffers, 2, &Bytes, &Flags, (SOCKADDR *)Name, Length, NULL, NULL, NULL, &Error);
}

static VOID ReceiveFromAddress(VOID)
{
    SOCKET Socket = BoundDatagram(), Unbound = Datagram(), Stream = ConnectedSocket(), Open = NewSocket();
    INT Length = sizeof(SOCKADDR_IN), Short = 4;
    PAFD_RECV_INFO_UDP Request;
    SOCKADDR_IN Name;

    Answer(STATUS_SUCCESS, 7);
    Flags = 0;
    EXPECT(WSAEINVAL, ReceiveFrom(Unbound, &Name, &Length));
    EXPECT(WSAEINVAL, ReceiveFrom(Open, NULL, NULL));
    EXPECT(WSAEFAULT, ReceiveFrom(Socket, NULL, &Length));
    EXPECT(WSAEFAULT, ReceiveFrom(Socket, &Name, &Short));
    Flags = MSG_OOB;
    EXPECT(WSAEOPNOTSUPP, ReceiveFrom(Socket, &Name, &Length));
    HOST_CHECK(!Count(IOCTL_AFD_RECV_DATAGRAM) && !Count(IOCTL_AFD_RECV));
    Flags = MSG_PEEK;
    EXPECT(NO_ERROR, ReceiveFrom(Socket, &Name, &Length));
    HOST_CHECK(Bytes == 7 && !Flags && (TdiFlags(IOCTL_AFD_RECV_DATAGRAM) & TDI_RECEIVE_PEEK));
    Request = (PAFD_RECV_INFO_UDP)Find(IOCTL_AFD_RECV_DATAGRAM)->Input;
    HOST_CHECK(Request->Address == &Name && Request->AddressLength == &Length);
    EXPECT(NO_ERROR, ReceiveFrom(Socket, NULL, NULL));
    EXPECT(NO_ERROR, ReceiveFrom(Stream, &Name, &Length));
    HOST_CHECK(Count(IOCTL_AFD_RECV) == 1 + (Count(IOCTL_AFD_RECV_DATAGRAM) == 1));
    SharedOf(Socket)->ReceiveShutdown = TRUE;
    EXPECT(WSAESHUTDOWN, ReceiveFrom(Socket, &Name, &Length));
    Close(Open);
    Close(Stream);
    Close(Unbound);
    Close(Socket);
    NothingLeft();
}

static INT MessageError(INT Result) { return Result == SOCKET_ERROR ? (INT)Sim.LastError : NO_ERROR; }

static VOID Messages(VOID)
{
    SOCKET Socket = BoundDatagram(), Stream = ConnectedSocket(), Unbound = Datagram(), Fresh = Datagram();
    SOCKADDR_IN Name = Address4(0x0100007F, PEER_PORT);
    CHAR Control[32];
    WSAMSG Message = { (SOCKADDR *)&Name, sizeof(Name), Buffers, 2 };
    PAFD_SEND_INFO_UDP Sent;
    PAFD_RECV_MSG_INFO Received;

    Answer(STATUS_SUCCESS, 7);
    HOST_CHECK(MessageError(WSPSendMsg(Stream, &Message, 0, &Bytes, NULL, NULL)) == WSAEINVAL);
    HOST_CHECK(MessageError(WSPSendMsg(0x4444, &Message, 0, &Bytes, NULL, NULL)) == WSAENOTSOCK);
    HOST_CHECK(MessageError(WSPSendMsg(Socket, NULL, 0, &Bytes, NULL, NULL)) == WSAEFAULT);
    HOST_CHECK(MessageError(WSPSendMsg(Socket, &Message, 0, &Bytes, NULL, NULL)) == NO_ERROR && Bytes == 7);
    Sent = (PAFD_SEND_INFO_UDP)Find(IOCTL_AFD_SEND_DATAGRAM)->Input;
    HOST_CHECK(Sent->TdiConnection.RemoteAddress && !Sent->TdiConnection.Options && !Sent->TdiConnection.OptionsLength);
    Message.Control.buf = Control;
    HOST_CHECK(MessageError(WSPSendMsg(Socket, &Message, 0, &Bytes, NULL, NULL)) == WSAEFAULT);
    Message.Control.len = sizeof(Control);
    HOST_CHECK(MessageError(WSPSendMsg(Socket, &Message, 0, &Bytes, NULL, NULL)) == NO_ERROR);
    Sent = (PAFD_SEND_INFO_UDP)Find(IOCTL_AFD_SEND_DATAGRAM)->Input;
    HOST_CHECK(Sent->TdiConnection.Options == Control && Sent->TdiConnection.OptionsLength == sizeof(Control));
    HOST_CHECK(MessageError(WSPSendMsg(Socket, &Message, MSG_PEEK, &Bytes, NULL, NULL)) == WSAEOPNOTSUPP);
    Message.namelen = 0;
    HOST_CHECK(MessageError(WSPSendMsg(Socket, &Message, 0, &Bytes, NULL, NULL)) == WSAEFAULT);
    Message.name = NULL;
    Answer(STATUS_ACCESS_VIOLATION, 0);
    HOST_CHECK(MessageError(WSPSendMsg(Unbound, &Message, 0, &Bytes, NULL, NULL)) == WSAEFAULT);
    HOST_CHECK(SharedOf(Unbound)->State == SocketBound);
    Answer(STATUS_INVALID_PARAMETER, 0);
    HOST_CHECK(MessageError(WSPSendMsg(Socket, &Message, 0, &Bytes, NULL, NULL)) == WSAEINVAL);
    Answer(STATUS_SUCCESS, 7);
    SharedOf(Socket)->State = SocketConnected;
    HOST_CHECK(MessageError(WSPSendMsg(Socket, &Message, 0, &Bytes, NULL, NULL)) == NO_ERROR);
    SharedOf(Socket)->State = SocketBound;

    Message.name = (SOCKADDR *)&Name;
    Message.namelen = sizeof(Name);
    HOST_CHECK(MessageError(WSPRecvMsg(Stream, &Message, &Bytes, NULL, NULL)) == WSAEINVAL);
    HOST_CHECK(MessageError(WSPRecvMsg(Fresh, &Message, &Bytes, NULL, NULL)) == WSAEINVAL);
    HOST_CHECK(MessageError(WSPRecvMsg(Socket, &Message, &Bytes, NULL, NULL)) == NO_ERROR);
    Received = (PAFD_RECV_MSG_INFO)Find(IOCTL_AFD_RECV_DATAGRAM)->Input;
    HOST_CHECK(Received->Datagram.Address == &Name && Received->Datagram.AddressLength == &Message.namelen);
    HOST_CHECK(Received->ControlBuffer == Control && Received->ControlLength == &Message.Control.len
               && Received->MsgFlags == &Message.dwFlags);
    Message.dwFlags = MSG_PEEK;
    HOST_CHECK(MessageError(WSPRecvMsg(Socket, &Message, &Bytes, NULL, NULL)) == NO_ERROR);
    HOST_CHECK(TdiFlags(IOCTL_AFD_RECV_DATAGRAM) & TDI_RECEIVE_PEEK);
    Message.dwFlags = MSG_TRUNC;
    HOST_CHECK(MessageError(WSPRecvMsg(Socket, &Message, &Bytes, NULL, NULL)) == WSAEOPNOTSUPP);

    /* Nobody asks who the sender is: the driver takes both parts of the place for the address, or none */
    Forget();
    Message.dwFlags = 0;
    Message.name = NULL;
    Message.namelen = 0;
    HOST_CHECK(MessageError(WSPRecvMsg(Socket, &Message, &Bytes, NULL, NULL)) == NO_ERROR);
    Received = (PAFD_RECV_MSG_INFO)Find(IOCTL_AFD_RECV_DATAGRAM)->Input;
    HOST_CHECK(!Received->Datagram.Address && !Received->Datagram.AddressLength);
    Close(Fresh);
    Close(Unbound);
    Close(Stream);
    Close(Socket);
    NothingLeft();
}

/* Which message each call arms again for the window */
static VOID Notifications(VOID)
{
    SOCKET Socket = ConnectedSocket();
    PSOCK_SHARED_INFO Shared = SharedOf(Socket);

    StartNotifications();
    Shared->hWnd = (HWND)0x77;
    Shared->AsyncEvents = FD_READ | FD_WRITE | FD_OOB;
    Shared->NonBlocking = TRUE;
#define ARMS(Expected, Call) \
    do \
    { \
        Shared->AsyncDisabledEvents = FD_READ | FD_WRITE | FD_OOB; \
        (VOID)(Call); \
        HOST_CHECK_MSG(((FD_READ | FD_WRITE | FD_OOB) & ~Shared->AsyncDisabledEvents) == (Expected), "%s: %#x is off", #Call, \
                       Shared->AsyncDisabledEvents); \
        Shared->AsyncDisabledEvents = FD_READ | FD_WRITE | FD_OOB; \
        RunQueue(); \
    } while (0)
    Answer(STATUS_SUCCESS, 7);
    Flags = 0;
    ARMS(FD_READ, Receive(Socket));
    ARMS(0, Send(Socket, 0));
    Flags = MSG_OOB;
    ARMS(FD_OOB, Receive(Socket));
    Answer(STATUS_SUCCESS, 3);
    ARMS(FD_WRITE, Send(Socket, 0));
    Answer(STATUS_CANT_WAIT, 0);
    ARMS(FD_WRITE, Send(Socket, 0));
    Flags = 0;
    ARMS(FD_READ, Receive(Socket));
    Answer(STATUS_FILE_CLOSED, 0);
    ARMS(0, Send(Socket, 0));
    Answer(STATUS_SUCCESS, 7);
    Sim.TransferPends = TRUE;
    ARMS(FD_READ, Queue(Socket, NULL, FALSE, FALSE));
    ARMS(0, Queue(Socket, NULL, TRUE, FALSE));
    EndTransfer(STATUS_SUCCESS, 7);
    ARMS(0, WSPGetOverlappedResult(Socket, &Overlapped, &Bytes, FALSE, &Flags, &Error));
    Shared->AsyncEvents = 0;
    Close(Socket);
}

static VOID Disconnects(VOID)
{
    SOCKET Socket = ConnectedSocket(), Open = NewSocket(), Other = BoundDatagram();
    CHAR Room[8] = "";
    WSABUF Buffer = { 3, First }, Bad = { 4, BAD }, Answered = { sizeof(Room), Room };
    CALL *Call;

    EXPECT(WSAENOTSOCK, WSPSendDisconnect(0x4444, NULL, &Error));
    EXPECT(WSAENOTCONN, WSPSendDisconnect(Open, NULL, &Error));
    EXPECT(WSAENOTCONN, WSPRecvDisconnect(Open, NULL, &Error));
    Forget();
    EXPECT(WSAEFAULT, WSPSendDisconnect(Socket, BAD, &Error));
    EXPECT(WSAEFAULT, WSPSendDisconnect(Socket, &Bad, &Error));
    HOST_CHECK(!Count(IOCTL_AFD_DISCONNECT) && !SharedOf(Socket)->SendShutdown);
    EXPECT(NO_ERROR, WSPSendDisconnect(Socket, &Buffer, &Error));
    Call = Find(IOCTL_AFD_SET_DISCONNECT_DATA);
    HOST_CHECK(Call && Call->InputLength == 3 && !memcmp(Call->Input, "abc", 3));
    Call = Find(IOCTL_AFD_DISCONNECT);
    HOST_CHECK(Call && ((PAFD_DISCONNECT_INFO)Call->Input)->DisconnectType == AFD_DISCONNECT_SEND);
    HOST_CHECK(SharedOf(Socket)->SendShutdown && !SharedOf(Socket)->ReceiveShutdown);
    EXPECT(NO_ERROR, WSPRecvDisconnect(Socket, &Answered, &Error));
    HOST_CHECK(SharedOf(Socket)->ReceiveShutdown && Answered.len == sizeof(Room) && !Room[0]);
    Sim.PeerData = "bye";
    EXPECT(NO_ERROR, WSPRecvDisconnect(Socket, &Answered, &Error));
    HOST_CHECK(!memcmp(Room, "bye", 3) && Answered.len == sizeof(Room));
    EXPECT(WSAEFAULT, WSPRecvDisconnect(Socket, BAD, &Error));
    EXPECT(NO_ERROR, WSPSendDisconnect(Other, NULL, &Error));
    HOST_CHECK(SharedOf(Other)->SendShutdown);
    Close(Other);
    Close(Open);
    Close(Socket);
    NothingLeft();
}

int main(void)
{
    RUN(SendFlags);
    RUN(ReceiveFlags);
    RUN(Failures);
    RUN(TimeLimits);
    RUN(Completions);
    RUN(EndedErrors);
    RUN(WaitingSockets);
    RUN(UrgentDatagrams);
    RUN(BadPointers);
    RUN(SendBadCount);
    RUN(ReceiveBadFlags);
    RUN(SendToBadAddress);
    RUN(BadOverlapped);
    RUN(OverlappedBadCount);
    RUN(BadMessage);
    RUN(BadReceivedMessage);
    RUN(SendToAddress);
    RUN(ReceiveFromAddress);
    RUN(Messages);
    RUN(Notifications);
    RUN(Disconnects);
    return HOST_CHECK_DONE();
}
