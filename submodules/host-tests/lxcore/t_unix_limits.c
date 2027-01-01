/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Time limits of local sockets of the Linux subsystem, and the limit of files under way
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "unixhost.h"

#define PIECE LX_UNIX_STREAM_CHUNK

static const ULONG Types[] = { LX_SOCK_STREAM, LX_SOCK_SEQPACKET, LX_SOCK_DGRAM };
static UCHAR Name[] = { LX_AF_UNIX, 0, 0, 'n', 'a', 'm', 'e' };
static UCHAR Data[4 * PIECE];
static PLX_PROCESS Owner = &Process;

NTSTATUS NTAPI
ZwClose(HANDLE Handle)
{
    HOST_CHECK(Handle != NULL);
    return STATUS_SUCCESS;
}

VOID
LxFlockRelease(PLX_FILE File)
{
}

#define SYSCALL(Function, ...) Function(&(LX_CALL){ .Process = Owner, .Args = { __VA_ARGS__ } })

static PLX_UNIX_SOCKET
SocketOf(LONG Fd)
{
    return Process.Fds[Fd]->Object;
}

static void
Pair(ULONG Type, LONG *Fds)
{
    HOST_CHECK(SYSCALL(LxSysSocketpair, LX_AF_UNIX, Type, 0, (ULONG_PTR)Fds) == 0);
}

static LONG64
Limit(LONG Fd, ULONG Option, LONG64 Seconds, LONG64 Microseconds)
{
    LX_TIMEVAL Time = { .Seconds = Seconds, .Microseconds = Microseconds };

    return SYSCALL(LxSysSetsockopt, Fd, LX_SOL_SOCKET, Option, (ULONG_PTR)&Time, sizeof(Time));
}

static BOOLEAN
LimitIs(LONG Fd, ULONG Option, LONG64 Seconds, LONG64 Microseconds)
{
    LX_TIMEVAL Time = { .Seconds = 77, .Microseconds = 77 };
    LONG Length = sizeof(Time);

    HOST_CHECK(SYSCALL(LxSysGetsockopt, Fd, LX_SOL_SOCKET, Option, (ULONG_PTR)&Time, (ULONG_PTR)&Length) == 0);
    return Time.Seconds == Seconds && Time.Microseconds == Microseconds;
}

static LONG64
Send(LONG Fd, ULONG Length)
{
    return SYSCALL(LxSysSendto, Fd, (ULONG_PTR)Data, Length, LX_MSG_NOSIGNAL | LX_MSG_DONTWAIT);
}

static LONG64
Receive(LONG Fd, ULONG Length)
{
    return SYSCALL(LxSysRecvfrom, Fd, (ULONG_PTR)Data, Length, LX_MSG_DONTWAIT);
}

static LONG
Open(ULONG Flags)
{
    LONG Fd = (LONG)SYSCALL(LxSysSocket, LX_AF_UNIX, LX_SOCK_STREAM | Flags, 0);

    HOST_CHECK(Fd >= 0);
    return Fd;
}

static LONG64
Connect(LONG Fd)
{
    return SYSCALL(LxSysConnect, Fd, (ULONG_PTR)Name, sizeof(Name));
}

static LONG
Listen(void)
{
    LONG Fd = Open(0);

    HOST_CHECK(SYSCALL(LxSysBind, Fd, (ULONG_PTR)Name, sizeof(Name)) == 0);
    HOST_CHECK(SYSCALL(LxSysListen, Fd, 1) == 0);
    return Fd;
}

static void
Close(LONG Fd)
{
    HOST_CHECK(LxFdClose(Owner, Fd) == 0);
}

/* What a call waits for, and how another thread uses it up again before the caller goes on */
typedef enum _WAIT_FOR
{
    WaitStreamRoom,
    WaitPacketRoom,
    WaitDatagramRoom,
    WaitBacklog,
    WaitConnection,
    WaitKinds
} WAIT_FOR;

static WAIT_FOR Kind;
static LONG Ends[2];
static LONG Listener;

static ULONG
Prepare(REQUEST *Request)
{
    HostSetInterruptTime(1000000000);
    memset(Request, 0, sizeof(*Request));
    if (Kind == WaitBacklog || Kind == WaitConnection)
    {
        Listener = Listen();
        Ends[0] = Kind == WaitBacklog ? Open(0) : Listener;
        if (Kind == WaitBacklog)
            HOST_CHECK(Connect(Open(0)) == 0);
        Request->Function = Kind == WaitBacklog ? LxSysConnect : LxSysAccept;
        Request->Call = (LX_CALL){ .Process = &Process, .Args = { Ends[0] } };
        if (Kind == WaitBacklog)
        {
            Request->Call.Args[1] = (ULONG_PTR)Name;
            Request->Call.Args[2] = sizeof(Name);
        }
        return Kind == WaitBacklog ? LX_SO_SNDTIMEO_OLD : LX_SO_RCVTIMEO_OLD;
    }
    Pair(Types[Kind], Ends);
    SocketOf(Ends[1])->RecvLimit = 4;
    HOST_CHECK(Send(Ends[0], 4) == 4);
    Request->Function = LxSysSendto;
    Request->Call = (LX_CALL){ .Process = &Process, .Args = { Ends[0], (ULONG_PTR)Data, 4, LX_MSG_NOSIGNAL } };
    return LX_SO_SNDTIMEO_OLD;
}

static void
Offer(void)
{
    if (Kind == WaitBacklog)
        Close((LONG)SYSCALL(LxSysAccept, Listener));
    else if (Kind == WaitConnection)
        HOST_CHECK(Connect(Open(LX_SOCK_NONBLOCK)) == 0);
    else
        HOST_CHECK(Receive(Ends[1], 4) == 4);
}

static void
Take(void)
{
    if (Kind == WaitBacklog)
        HOST_CHECK(Connect(Open(LX_SOCK_NONBLOCK)) == 0);
    else if (Kind == WaitConnection)
        Close((LONG)SYSCALL(LxSysAccept, Listener));
    else
        HOST_CHECK(Send(Ends[0], 4) == 4);
}

/* A limit of a second, and what the call waits for goes to somebody else a few times */
static void
Expires(int Taken)
{
    REQUEST Request;
    ULONG Option = Prepare(&Request);
    int i;

    HOST_CHECK(Limit(Ends[0], Option, 0, 999999) == 0 && Limit(Ends[0], Option, 1, 0) == 0);
    HOST_CHECK(LimitIs(Ends[0], Option, 1, 0));
    HOST_CHECK(Start(&Request));
    for (i = 0; i < Taken; i++)
    {
        PassTime(200);
        Hold(TRUE);
        Offer();
        HOST_CHECK(Waits(&Request, 0));
        Take();
        Hold(FALSE);
        HOST_CHECK(Waits(&Request, 1));
    }
    PassTime(999 - Taken * 200);
    usleep(20000);
    HOST_CHECK(!Request.Done);
    PassTime(1);
    HOST_CHECK(Finish(&Request) == -LX_EAGAIN);
}

/* No limit, one that is far away, and one that is still running when the wait ends */
static void
Arrives(int Which)
{
    REQUEST Request;
    ULONG Option = Prepare(&Request);
    LONG64 Result;

    if (Which == 1)
        HOST_CHECK(Limit(Ends[0], Option, MAXLONGLONG, 0) == 0 && LimitIs(Ends[0], Option, 0, 0));
    if (Which == 2)
        HOST_CHECK(Limit(Ends[0], Option, 4000, 0) == 0);
    if (Which == 3)
        HOST_CHECK(Limit(Ends[0], Option, 1, 0) == 0 && Limit(Ends[0], Option, 0, 0) == 0);
    HOST_CHECK(Start(&Request));
    PassTime(3999999);
    usleep(20000);
    HOST_CHECK(!Request.Done);
    Offer();
    Result = Finish(&Request);
    HOST_CHECK(Kind == WaitBacklog ? Result == 0 : Kind == WaitConnection ? Result > 0 : Result == 4);
}

/* A negative limit does not wait at all */
static void
Negative(int Unused)
{
    REQUEST Request;
    ULONG Option = Prepare(&Request);

    HOST_CHECK(Limit(Ends[0], Option, -1, 0) == 0);
    HOST_CHECK(LimitIs(Ends[0], Option, 0, 0));
    HOST_CHECK(Request.Function(&Request.Call) == -LX_EAGAIN);
}

static void
OutOfRange(int Option)
{
    LONG Fds[2];

    Pair(LX_SOCK_STREAM, Fds);
    HOST_CHECK(Limit(Fds[0], Option, 5, 250000) == 0);
    HOST_CHECK_MSG(Limit(Fds[0], Option, 0, 1000000) == -LX_EDOM, "a million microseconds");
    HOST_CHECK_MSG(Limit(Fds[0], Option, 0, -1) == -LX_EDOM, "minus one microsecond");
    HOST_CHECK(LimitIs(Fds[0], Option, 5, 250000));
}

/* The reader does not wait either */
static void
NegativeReceive(int Which)
{
    LONG Fds[2];

    Pair(Types[Which], Fds);
    HOST_CHECK(Limit(Fds[0], LX_SO_RCVTIMEO_OLD, -5, 0) == 0);
    HOST_CHECK(LimitIs(Fds[0], LX_SO_RCVTIMEO_OLD, 0, 0));
    HOST_CHECK(SYSCALL(LxSysRecvfrom, Fds[0], (ULONG_PTR)Data, 4, 0) == -LX_EAGAIN);
}

/* A long message goes in pieces: what has gone counts, and the limit is for each wait */
static void
Pieces(int Read)
{
    REQUEST Request = { .Function = LxSysSendto };
    LONG Fds[2];
    int i;

    HostSetInterruptTime(1000000000);
    Pair(LX_SOCK_STREAM, Fds);
    SocketOf(Fds[1])->RecvLimit = PIECE;
    HOST_CHECK(Limit(Fds[0], LX_SO_SNDTIMEO_OLD, 1, 0) == 0);
    Request.Call = (LX_CALL){ .Process = &Process, .Args = { Fds[0], (ULONG_PTR)Data, 4 * PIECE, LX_MSG_NOSIGNAL } };
    HOST_CHECK(Start(&Request));
    for (i = 0; i < Read; i++)
    {
        PassTime(900);
        HOST_CHECK(SYSCALL(LxSysRecvfrom, Fds[1], (ULONG_PTR)Data, PIECE, 0) == PIECE);
        while (!Request.Done && IsListEmpty(&SocketOf(Fds[1])->RecvQueue))
            usleep(1000);
        Waits(&Request, 1);
    }
    if (Read < 3)
    {
        PassTime(1000);
        HOST_CHECK_MSG(Finish(&Request) == (Read + 1) * PIECE, "%lld bytes", (long long)Request.Result);
    }
    else
    {
        HOST_CHECK(Finish(&Request) == 4 * PIECE);
    }
}

static LONG64
Pass(LONG Fd, ULONG Count, LONG File)
{
    ULONG64 Control[8] = { 0 };
    PLX_CMSGHDR Rights = (PLX_CMSGHDR)Control;
    LX_IOVEC Vector = { .Base = (ULONG_PTR)Data, .Length = 4 };
    LX_MSGHDR Header = { .Iov = (ULONG_PTR)&Vector, .IovLength = 1, .Control = (ULONG_PTR)Control };
    ULONG i;

    Rights->Length = sizeof(*Rights) + Count * sizeof(LONG);
    Rights->Level = LX_SOL_SOCKET;
    Rights->Type = LX_SCM_RIGHTS;
    for (i = 0; i < Count; i++)
        ((PLONG)(Rights + 1))[i] = File;
    Header.ControlLength = Count != 0 ? Rights->Length : 0;
    return SYSCALL(LxSysSendmsg, Fd, (ULONG_PTR)&Header, LX_MSG_NOSIGNAL | LX_MSG_DONTWAIT);
}

static const LX_FILE_OPS PlainOps;

/* A file under way counts until it is received or thrown away; one more than the limit is still taken */
static void
UnderWay(int Which)
{
    ULONG Type = Types[Which % 3], Held;
    LONG Fds[2], Others[2], File;
    PLX_FILE Object;

    Pair(Type, Fds);
    Pair(Type, Others);
    File = Fds[0];
    if (Which >= 3)
    {
        Object = LxFileAlloc(&PlainOps, LX_O_RDWR, 0100000);
        File = LxFdInstall(&Process, Object, 0, FALSE);
        LxFileDereference(Object);
    }
    Process.Limits[LX_RLIMIT_NOFILE].Cur = 5;
    for (Held = 0; Held < 5; Held++)
        HOST_CHECK(Pass(Fds[0], 1, File) == 4);
    HOST_CHECK(Pass(Fds[0], 1, File) == 4);
    HOST_CHECK_MSG(Pass(Fds[0], 1, File) == -LX_ETOOMANYREFS, "a seventh file");
    HOST_CHECK_MSG(Pass(Others[0], 1, File) == -LX_ETOOMANYREFS, "a seventh file, other sockets");
    HOST_CHECK(Process.Fds[File]->RefCount == 7);
    HOST_CHECK_MSG(SocketOf(Fds[1])->RecvCount == 6 && SocketOf(Others[1])->RecvCount == 0, "a refused message is queued");
    HOST_CHECK(Pass(Fds[0], 0, 0) == 4);

    /* A reader that does not ask for files throws them away */
    HOST_CHECK(Receive(Fds[1], 4) == 4 && Receive(Fds[1], 4) == 4);
    HOST_CHECK(Process.Fds[File]->RefCount == 5);
    HOST_CHECK(Pass(Others[0], 3, File) == 4);
    HOST_CHECK_MSG(Pass(Others[0], 1, File) == -LX_ETOOMANYREFS, "an eighth file");

    /* The queue of a socket that is closed */
    Close(Others[1]);
    HOST_CHECK(Process.Fds[File]->RefCount == 5);
    HOST_CHECK(Pass(Fds[0], 1, File) == 4 && Pass(Fds[0], 1, File) == 4);
    HOST_CHECK(Pass(Fds[0], 1, File) == -LX_ETOOMANYREFS);

    /* A reader that has gone away is told first */
    HOST_CHECK(Pass(Others[0], 1, File) == (Type == LX_SOCK_DGRAM ? -LX_ECONNREFUSED : -LX_EPIPE));

    Process.Limits[LX_RLIMIT_NOFILE].Cur = 16;
    HOST_CHECK(Pass(Fds[0], 1, File) == 4);
    if (Which >= 3)
        Close(File);
    Close(Fds[0]);
    Close(Fds[1]);
    Close(Others[0]);
    HOST_CHECK_MSG(Instance.RefCount == 1, "%d sockets are left", (int)Instance.RefCount - 1);
}

/* The files under way are those of a user, whichever process sends them, and CAP_SYS_RESOURCE lifts the limit */
static void
OfWhom(int Which)
{
    static LX_PROCESS Neighbour;
    LONG Fds[2], Theirs[2];
    ULONG i;

    Neighbour.Instance = &Instance;
    Neighbour.Ns[LxNsNet] = &NetNs;
    Neighbour.Limits[LX_RLIMIT_NOFILE].Cur = 16;
    Pair(LX_SOCK_STREAM, Fds);
    Owner = &Neighbour;
    Pair(LX_SOCK_STREAM, Theirs);
    Owner = &Process;
    for (i = 0; i < 10; i++)
        HOST_CHECK(Pass(Fds[0], 1, Fds[0]) == 4);
    Neighbour.Limits[LX_RLIMIT_NOFILE].Cur = 9;
    Owner = &Neighbour;
    switch (Which)
    {
        case 0:
            HOST_CHECK(Pass(Theirs[0], 1, Theirs[0]) == -LX_ETOOMANYREFS);
            Neighbour.Limits[LX_RLIMIT_NOFILE].Cur = 10;
            HOST_CHECK(Pass(Theirs[0], 1, Theirs[0]) == 4);
            break;
        case 1:
            Neighbour.Cred.Uid[0] = 1000;
            HOST_CHECK(Pass(Theirs[0], 1, Theirs[0]) == 4);
            break;
        case 2: /* The user is the real one */
            Neighbour.Cred.Uid[1] = Neighbour.Cred.Uid[2] = Neighbour.Cred.Fsuid = 1000;
            HOST_CHECK(Pass(Theirs[0], 1, Theirs[0]) == -LX_ETOOMANYREFS);
            break;
        case 3:
            Neighbour.Cred.CapEffective = 1ULL << LX_CAP_SYS_RESOURCE;
            HOST_CHECK(Pass(Theirs[0], 1, Theirs[0]) == 4);
            break;
    }
}

int
main(void)
{
    static const char *const Names[] = { "send, stream", "send, packets", "send, datagrams", "connect", "accept" };

    PrepareProcess();
    for (Kind = 0; Kind < WaitKinds; Kind++)
    {
        printf("%s\n", Names[Kind]);
        Run("the limit ends the wait", Expires, 0, 4);
        Run("the wait ends before the limit", Arrives, 0, 3);
        Run("a negative limit", Negative, 0, 0);
    }
    Run("receive with a negative limit", NegativeReceive, 0, 2);
    Run("a limit out of range", OutOfRange, LX_SO_RCVTIMEO_OLD, LX_SO_RCVTIMEO_OLD);
    Run("a limit out of range", OutOfRange, LX_SO_SNDTIMEO_OLD, LX_SO_SNDTIMEO_OLD);
    Run("pieces", Pieces, 0, 3);
    Run("files under way", UnderWay, 0, 5);
    Run("files under way of a user", OfWhom, 0, 3);
    return HOST_CHECK_DONE();
}
