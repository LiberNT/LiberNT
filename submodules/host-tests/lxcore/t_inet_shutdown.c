/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the Linux subsystem asks of the socket driver when directions of a socket are shut, and in polls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afdworld.h"

static UCHAR Data[16];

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

static LONG64
Create(ULONG Type)
{
    LONG64 Fd = SYSCALL(LxSysSocket, LX_AF_INET, Type, 0);

    HOST_CHECK(Fd >= 0);
    return Fd;
}

/* The connection goes on when only reading ends, whatever its peer has sent or still sends */
static void
Stream(int How)
{
    LONG64 Fd = Create(LX_SOCK_STREAM);
    PLX_INET_SOCKET Socket = Process.Fds[Fd]->Object;
    const BOOLEAN Sends = How == LX_SHUT_RD;
    ENDPOINT *Endpoint = &Endpoints[0];

    HOST_CHECK(SYSCALL(LxSysShutdown, Fd, How) == -LX_ENOTCONN && !Endpoint->Disconnects);
    Socket->State = LX_INET_CONNECTED;
    Endpoint->Connected = TRUE;
    Endpoint->Room = 100;
    Endpoint->Ready = 4;
    HOST_CHECK(SYSCALL(LxSysShutdown, Fd, 3) == -LX_EINVAL && !Endpoint->Disconnects);

    HOST_CHECK(SYSCALL(LxSysShutdown, Fd, How) == 0);
    HOST_CHECK_MSG(Endpoint->Disconnects == !Sends, "%u disconnects", Endpoint->Disconnects);
    HOST_CHECK_MSG(Endpoint->DisconnectType == (Sends ? 0 : AFD_DISCONNECT_SEND), "disconnect %#x", Endpoint->DisconnectType);
    HOST_CHECK(SYSCALL(LxSysSendto, Fd, (ULONG_PTR)Data, 4, LX_MSG_NOSIGNAL) == (Sends ? 4 : -LX_EPIPE));
    HOST_CHECK(SYSCALL(LxSysRecvfrom, Fd, (ULONG_PTR)Data, 4, LX_MSG_DONTWAIT) == (How == LX_SHUT_WR ? 4 : 0));
}

static void
Datagrams(int How)
{
    LONG64 Fd = Create(LX_SOCK_DGRAM);
    PLX_INET_SOCKET Socket = Process.Fds[Fd]->Object;

    HOST_CHECK(SYSCALL(LxSysShutdown, Fd, How) == -LX_ENOTCONN);
    Socket->PeerValid = TRUE;
    HOST_CHECK(SYSCALL(LxSysShutdown, Fd, How) == 0 && !Endpoints[0].Disconnects);
}

static ULONG Woken;

static VOID
Wake(PLX_POLL_ENTRY Entry, ULONG Events)
{
    Woken |= Events;
}

/* A poll that finds nothing answers without a socket and leaves the question where the answer would be */
static void
Readiness(int Type)
{
    LONG64 Fd = Create(Type);
    PLX_FILE File = Process.Fds[Fd];
    PLX_INET_SOCKET Socket = File->Object;
    LX_POLL_ENTRY Entry = { .Notify = Wake };
    ENDPOINT *Endpoint = &Endpoints[0];
    PAFD_POLL_INFO Info;
    PIRP Irp;

    Socket->State = Type == LX_SOCK_STREAM ? LX_INET_CONNECTED : LX_INET_BOUND;
    Endpoint->Connected = TRUE;
    HOST_CHECK(!(File->Ops->Poll(File, &Entry) & LX_POLLIN));
    HOST_CHECK(!Woken && Endpoint->Selects[0]);
    Irp = Endpoint->Selects[0];
    Endpoint->Selects[0] = NULL;
    if (Irp)
    {
        Info = Irp->AssociatedIrp.SystemBuffer;
        HOST_CHECK(Info->HandleCount == 1 && (Info->Handles[0].Events & AFD_EVENT_RECEIVE) && Info->Timeout.QuadPart < 0);
        Info->HandleCount = 0;
        Irp->IoStatus.Status = STATUS_TIMEOUT;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }
    HOST_CHECK_MSG(!(Woken & LX_POLLIN), "woken with %#x", Woken);

    /* The next poll is under way */
    HOST_CHECK(Endpoint->Selects[0]);
    Endpoint->Ready = Endpoint->Packets = 1;
    Notify(Endpoint);
    HOST_CHECK_MSG(Woken & LX_POLLIN, "woken with %#x", Woken);
    HOST_CHECK(File->Ops->Poll(File, NULL) & LX_POLLIN);
}

int
main(void)
{
    PrepareAfd();
    Run("a stream", Stream, LX_SHUT_RD, LX_SHUT_RDWR);
    Run("datagrams", Datagrams, LX_SHUT_RD, LX_SHUT_RDWR);
    Run("a poll", Readiness, LX_SOCK_STREAM, LX_SOCK_DGRAM);
    return HOST_CHECK_DONE();
}
