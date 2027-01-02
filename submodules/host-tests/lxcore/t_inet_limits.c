/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Time limits of IP and netlink sockets of the Linux subsystem, and calls that go on after a wait
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afdworld.h"

static UCHAR Data[4 * LX_INET_CHUNK];
static LX_SOCKADDR_IN Remote = { .Family = LX_AF_INET, .Port = 7, .Address = 0x0200000A };

VOID
LxInstanceReference(PLX_INSTANCE Target)
{
}

VOID
LxInstanceDereference(PLX_INSTANCE Target)
{
}

PSTR
LxStrPrintf(PCSTR Format, ...)
{
    return LxStrDup("socket");
}

PLX_CLIENT
LxCurrentClient(VOID)
{
    return NULL;
}

#define SYSCALL(Function, ...) Function(&(LX_CALL){ .Process = &Process, .Args = { __VA_ARGS__ } })

typedef enum _WAIT_FOR
{
    WaitRoom,
    WaitBytes,
    WaitDatagram,
    WaitPeerDatagram, /* Only those of the peer count */
    WaitConnection,
    WaitConnected,
    WaitNetlink,
    WaitKinds
} WAIT_FOR;

static WAIT_FOR Kind;
static LONG Fd;
static ENDPOINT *Endpoint;

static PLX_INET_SOCKET
SocketOf(LONG Descriptor)
{
    return Process.Fds[Descriptor]->Object;
}

static LONG64
Limit(ULONG Option, LONG64 Seconds, LONG64 Microseconds)
{
    LX_TIMEVAL Time = { .Seconds = Seconds, .Microseconds = Microseconds };

    return SYSCALL(LxSysSetsockopt, Fd, LX_SOL_SOCKET, Option, (ULONG_PTR)&Time, sizeof(Time));
}

static BOOLEAN
LimitIs(ULONG Option, LONG64 Seconds, LONG64 Microseconds)
{
    LX_TIMEVAL Time = { .Seconds = 77, .Microseconds = 77 };
    LONG Length = sizeof(Time);

    if (Kind == WaitNetlink)
        return TRUE;
    HOST_CHECK(SYSCALL(LxSysGetsockopt, Fd, LX_SOL_SOCKET, Option, (ULONG_PTR)&Time, (ULONG_PTR)&Length) == 0);
    return Time.Seconds == Seconds && Time.Microseconds == Microseconds;
}

static void
Create(ULONG Family, ULONG Type)
{
    HostSetInterruptTime(1000000000);
    Fd = (LONG)SYSCALL(LxSysSocket, Family, Type, 0);
    HOST_CHECK(Fd >= 0);
    Endpoint = &Endpoints[0];
}

static void
CreateConnected(void)
{
    Create(LX_AF_INET, LX_SOCK_STREAM);
    SocketOf(Fd)->State = LX_INET_CONNECTED;
    Endpoint->Connected = TRUE;
}

static ULONG
Prepare(REQUEST *Request, ULONG Length, ULONG Flags)
{
    memset(Request, 0, sizeof(*Request));
    Request->Function = LxSysRecvfrom;
    switch (Kind)
    {
        case WaitRoom:
            CreateConnected();
            Request->Function = LxSysSendto;
            Flags |= LX_MSG_NOSIGNAL;
            break;
        case WaitBytes:
            CreateConnected();
            break;
        case WaitDatagram:
        case WaitPeerDatagram:
            Create(LX_AF_INET, LX_SOCK_DGRAM);
            HOST_CHECK(SYSCALL(LxSysBind, Fd, (ULONG_PTR)&(LX_SOCKADDR_IN){ .Family = LX_AF_INET, .Port = 9 },
                               sizeof(LX_SOCKADDR_IN)) == 0);
            Endpoint->Source = Remote.Address;
            if (Kind == WaitPeerDatagram)
            {
                SocketOf(Fd)->PeerValid = TRUE;
                SocketOf(Fd)->PeerAddress = Remote.Address;
                SocketOf(Fd)->PeerPort = Remote.Port;
            }
            break;
        case WaitConnection:
            Create(LX_AF_INET, LX_SOCK_STREAM);
            HOST_CHECK(SYSCALL(LxSysListen, Fd, 5) == 0);
            Request->Function = LxSysAccept;
            break;
        case WaitConnected:
            Create(LX_AF_INET, LX_SOCK_STREAM);
            Request->Function = LxSysConnect;
            break;
        case WaitNetlink:
            Create(LX_AF_NETLINK, LX_SOCK_RAW);
            break;
        default:
            break;
    }
    Request->Call = (LX_CALL){ .Process = &Process, .Args = { Fd } };
    if (Kind == WaitConnected)
    {
        Request->Call.Args[1] = (ULONG_PTR)&Remote;
        Request->Call.Args[2] = sizeof(Remote);
    }
    else if (Kind != WaitConnection)
    {
        Request->Call.Args[1] = (ULONG_PTR)Data;
        Request->Call.Args[2] = Length;
        Request->Call.Args[3] = Flags;
    }
    return Kind == WaitRoom || Kind == WaitConnected ? LX_SO_SNDTIMEO_OLD : LX_SO_RCVTIMEO_OLD;
}

static void
Offer(ULONG Bytes)
{
    pthread_mutex_lock(&EndpointLock);
    switch (Kind)
    {
        case WaitRoom:
            Endpoint->Room += Bytes;
            break;
        case WaitBytes:
            Endpoint->Ready += Bytes;
            break;
        case WaitDatagram:
        case WaitPeerDatagram:
            Endpoint->Packets++;
            break;
        case WaitConnection:
            Endpoint->Connections++;
            break;
        default:
            break;
    }
    pthread_mutex_unlock(&EndpointLock);
    if (Kind == WaitNetlink)
        HOST_CHECK(LxNetlinkDeliver(Process.Fds[Fd], Data, Bytes) == 0);
    else if (Kind == WaitConnected)
        LxPollWake(&SocketOf(Fd)->Poll, LX_POLLOUT);
    else
        Notify(Endpoint);
}

/* Somebody else uses it up before the caller goes on */
static void
Take(void)
{
    if (Kind == WaitNetlink)
        HOST_CHECK(SYSCALL(LxSysRecvfrom, Fd, (ULONG_PTR)Data, 4, LX_MSG_DONTWAIT) == 4);
    if (Kind == WaitPeerDatagram)
        return; /* The caller takes and drops it, as it is not from the peer */
    pthread_mutex_lock(&EndpointLock);
    Endpoint->Room = Endpoint->Ready = Endpoint->Packets = Endpoint->Connections = 0;
    pthread_mutex_unlock(&EndpointLock);
}

static LONG64
Expired(void)
{
    return Kind == WaitConnected ? -LX_EINPROGRESS : -LX_EAGAIN;
}

/* A limit of a second, and wake-ups in between that bring nothing for the caller */
static void
Expires(int Taken)
{
    REQUEST Request;
    ULONG Option = Prepare(&Request, 4, 0);
    int i;

    HOST_CHECK(Limit(Option, 1, 0) == 0);
    HOST_CHECK(LimitIs(Option, 1, 0));
    HOST_CHECK(Start(&Request));
    if (Kind == WaitPeerDatagram)
        Endpoint->Source = 0x0300000A;
    for (i = 0; i < Taken; i++)
    {
        PassTime(200);
        Hold(TRUE);
        Offer(4);
        HOST_CHECK(Waits(&Request, 0));
        Take();
        Hold(FALSE);
        HOST_CHECK(Waits(&Request, 1));
    }
    PassTime(999 - Taken * 200);
    usleep(20000);
    HOST_CHECK(!Request.Done);
    PassTime(1);
    HOST_CHECK(Finish(&Request) == Expired());
}

/* No limit, one that is far away, and one that is still running when the wait ends */
static void
Arrives(int Which)
{
    REQUEST Request;
    ULONG Option = Prepare(&Request, 4, 0);
    LONG64 Result;
    PIRP Irp;

    if (Which == 1)
        HOST_CHECK(Limit(Option, MAXLONGLONG, 0) == 0 && LimitIs(Option, 0, 0));
    if (Which == 2)
        HOST_CHECK(Limit(Option, 4000, 0) == 0);
    if (Which == 3)
        HOST_CHECK(Limit(Option, 1, 0) == 0 && Limit(Option, 0, 0) == 0);
    HOST_CHECK(Start(&Request));
    PassTime(3999999);
    usleep(20000);
    HOST_CHECK(!Request.Done);
    if (Kind == WaitConnected)
    {
        Irp = Endpoint->Connect;
        Endpoint->Connected = TRUE;
        Irp->IoStatus.Status = STATUS_SUCCESS;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }
    else
    {
        Offer(4);
    }
    Result = Finish(&Request);
    HOST_CHECK(Kind == WaitConnected ? Result == 0 : Kind == WaitConnection ? Result > 0 : Result == 4);
}

/* A negative limit does not wait at all */
static void
Negative(int Unused)
{
    REQUEST Request;
    ULONG Option = Prepare(&Request, 4, 0);

    HOST_CHECK(Limit(Option, -1, 0) == 0);
    HOST_CHECK(LimitIs(Option, 0, 0));
    HOST_CHECK(Request.Function(&Request.Call) == Expired());
}

static void
OutOfRange(int Unused)
{
    REQUEST Request;
    ULONG Option = Prepare(&Request, 4, 0);

    HOST_CHECK(Limit(Option, 5, 250000) == 0);
    HOST_CHECK_MSG(Limit(Option, 0, 1000000) == -LX_EDOM, "a million microseconds");
    HOST_CHECK_MSG(Limit(Option, 0, -1) == -LX_EDOM, "minus one microsecond");
    HOST_CHECK(LimitIs(Option, 5, 250000));
}

/* The bytes come one part after the other, and the limit is for all of them */
static void
Parts(int Limited)
{
    REQUEST Request;
    ULONG Option = Prepare(&Request, 20, LX_MSG_WAITALL);
    int i;

    if (Limited)
        HOST_CHECK(Limit(Option, 1, 0) == 0);
    HOST_CHECK(Start(&Request));
    for (i = 0; i < (Limited ? 3 : 4); i++)
    {
        PassTime(300);
        Offer(4);
        while (Kind == WaitRoom ? Endpoint->Room != 0 : Endpoint->Ready != 0)
            usleep(1000);
        HOST_CHECK(Waits(&Request, 1));
    }
    PassTime(100);
    if (!Limited)
        Offer(100);
    HOST_CHECK_MSG(Finish(&Request) == (Limited ? 12 : 20), "%lld bytes", (long long)Request.Result);
    HOST_CHECK(Kind != WaitRoom || Endpoint->Sent == (ULONG64)Request.Result);
}

/* A send that may wait ends when all is sent, whatever fits at once */
static void
LongSend(int Which)
{
    REQUEST Request;
    ULONG i;

    Kind = WaitRoom;
    Prepare(&Request, sizeof(Data), Which == 1 ? LX_MSG_DONTWAIT : 0);
    if (Which == 2)
        Process.Fds[Fd]->Flags |= LX_O_NONBLOCK;
    Endpoint->Room = 100000;
    if (Which != 0)
    {
        HOST_CHECK(Request.Function(&Request.Call) == 100000);
        return;
    }
    HOST_CHECK_MSG(Start(&Request), "%lld of %u bytes sent", (long long)Request.Result, (unsigned)sizeof(Data));
    for (i = 0; !Request.Done && i < 2; i++)
    {
        Offer(1000);
        while (Endpoint->Room != 0)
            usleep(1000);
        HOST_CHECK(Waits(&Request, 1));
    }
    Offer(sizeof(Data));
    HOST_CHECK(Finish(&Request) == sizeof(Data) && Endpoint->Sent == sizeof(Data));
}

/* Another thread accepts the connection that this one has been shown */
static void
Stolen(int Which)
{
    REQUEST Request;

    Kind = WaitConnection;
    Prepare(&Request, 0, 0);
    if (Which == 1)
        Process.Fds[Fd]->Flags |= LX_O_NONBLOCK;
    if (Which == 3)
        HOST_CHECK(Limit(LX_SO_RCVTIMEO_OLD, 1, 0) == 0);
    Endpoint->Connections = Which == 2 ? 2 : 1;
    Endpoint->StolenConnections = 1;
    if (Which == 1 || Which == 2)
    {
        LONG64 Result = Request.Function(&Request.Call);

        HOST_CHECK_MSG(Which == 1 ? Result == -LX_EAGAIN : Result > 0, "%lld", (long long)Result);
        return;
    }
    HOST_CHECK_MSG(Start(&Request), "ends with %lld", (long long)Request.Result);
    if (Which == 3)
        PassTime(1000);
    else if (!Request.Done)
        Offer(0);
    HOST_CHECK(Which == 3 ? Finish(&Request) == -LX_EAGAIN : Finish(&Request) > 0);
}

int
main(void)
{
    static const char *const Names[] = { "send", "receive", "receive, datagrams", "receive, datagrams of the peer",
                                         "accept", "connect", "receive, netlink" };

    PrepareAfd();
    for (Kind = 0; Kind < WaitKinds; Kind++)
    {
        printf("%s\n", Names[Kind]);
        Run("the limit ends the wait", Expires, 0, 4);
        Run("the wait ends before the limit", Arrives, 0, 3);
        Run("a negative limit", Negative, 0, 0);
        Run("a limit out of range", OutOfRange, 0, 0);
        if (Kind == WaitRoom || Kind == WaitBytes)
            Run("part by part", Parts, 0, 1);
    }
    Run("a long send", LongSend, 0, 2);
    Run("a connection accepted by another thread", Stolen, 0, 3);
    return HOST_CHECK_DONE();
}
