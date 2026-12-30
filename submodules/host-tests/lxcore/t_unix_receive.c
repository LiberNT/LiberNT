/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Receiving from a local socket of the Linux subsystem, also by two threads at once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "unixhost.h"
#include <sys/wait.h>
#include <unistd.h>

#define FIRST_PASSED 2 /* The descriptors 0 and 1 are the two ends */

typedef struct _MESSAGE
{
    LX_CALL Call;
    LX_MSGHDR Header;
    LX_IOVEC Vector;
    UCHAR Data[16];
    ULONG64 Control[12];
    LONG64 Result;
    BOOLEAN Done;
    pthread_t Thread;
} MESSAGE;

static MESSAGE *First, *Second;

static void *
ReceiveThread(void *Context)
{
    MESSAGE *Message = Context;
    LONG64 Result = LxSysRecvmsg(&Message->Call);

    pthread_mutex_lock(&State);
    Message->Result = Result;
    Message->Done = TRUE;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&State);
    return NULL;
}

/* Returns when the thread has received, or waits for another one */
static void
StartReceiver(MESSAGE *Message)
{
    HOST_CHECK(pthread_create(&Message->Thread, NULL, ReceiveThread, Message) == 0);
    pthread_mutex_lock(&State);
    while (!Message->Done && Blocked == 0)
        pthread_cond_wait(&Changed, &State);
    pthread_mutex_unlock(&State);
}

/* The thread is asked for between the data of a message and its end */
BOOLEAN NTAPI
PsIsSystemThread(PETHREAD Thread)
{
    MESSAGE *Message = Second;

    if (Message != NULL && First->Data[0] != 0)
    {
        Second = NULL;
        StartReceiver(Message);
    }
    return TRUE;
}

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

static void
Prepare(MESSAGE *Message, ULONG Fd, ULONG Length, ULONG Flags)
{
    memset(Message, 0, sizeof(*Message));
    Message->Vector.Base = (ULONG_PTR)Message->Data;
    Message->Vector.Length = Length;
    Message->Header.Iov = (ULONG_PTR)&Message->Vector;
    Message->Header.IovLength = 1;
    Message->Call.Process = &Process;
    Message->Call.Args[0] = Fd;
    Message->Call.Args[1] = (ULONG_PTR)&Message->Header;
    Message->Call.Args[2] = Flags;
}

static void
PrepareReceive(MESSAGE *Message, ULONG Length, ULONG Flags)
{
    Prepare(Message, 1, Length, Flags);
    memset(Message->Control, 0xEE, sizeof(Message->Control));
    Message->Header.Control = (ULONG_PTR)Message->Control;
    Message->Header.ControlLength = sizeof(Message->Control);
}

static void
Send(PCSTR Text, ULONG Files)
{
    PLX_CMSGHDR Control;
    MESSAGE Message;
    ULONG Index;

    Prepare(&Message, 0, (ULONG)strlen(Text), 0);
    memcpy(Message.Data, Text, strlen(Text));
    if (Files != 0)
    {
        Control = (PLX_CMSGHDR)Message.Control;
        Control->Length = sizeof(*Control) + Files * sizeof(LONG);
        Control->Level = LX_SOL_SOCKET;
        Control->Type = LX_SCM_RIGHTS;
        for (Index = 0; Index < Files; Index++)
            ((PLONG)(Control + 1))[Index] = 0;
        Message.Header.Control = (ULONG_PTR)Control;
        Message.Header.ControlLength = Control->Length;
    }
    HOST_CHECK(LxSysSendmsg(&Message.Call) == (LONG64)strlen(Text));
}

static PLX_UNIX_SOCKET
Open(ULONG Type, BOOLEAN WantsCredentials)
{
    LONG Fds[2] = { -1, -1 };
    LX_CALL Call = { .Process = &Process, .Args = { LX_AF_UNIX, Type, 0, (ULONG_PTR)Fds } };
    PLX_UNIX_SOCKET Socket;

    memset(Process.Fds, 0, sizeof(Process.Fds));
    HOST_CHECK(LxSysSocketpair(&Call) == 0);
    HOST_CHECK(Fds[0] == 0 && Fds[1] == 1);
    Socket = Process.Fds[1]->Object;
    Socket->PassCred = WantsCredentials;
    return Socket;
}

static ULONG
Close(void)
{
    ULONG Passed = 0, Index;

    for (Index = 0; Index < 16; Index++)
    {
        if (Process.Fds[Index] == NULL)
            continue;
        Passed += Index >= FIRST_PASSED;
        HOST_CHECK(LxFdClose(&Process, (LONG)Index) == 0);
    }
    return Passed;
}

static ULONG
CountFiles(const MESSAGE *Message)
{
    ULONG64 Offset = 0;
    ULONG Count = 0;

    while (Offset + sizeof(LX_CMSGHDR) <= Message->Header.ControlLength)
    {
        PLX_CMSGHDR Control = (PLX_CMSGHDR)((PUCHAR)Message->Control + Offset);

        if (Control->Length < sizeof(*Control))
            break;
        if (Control->Type == LX_SCM_RIGHTS)
            Count += (ULONG)((Control->Length - sizeof(*Control)) / sizeof(LONG));
        Offset += LX_ALIGN_UP(Control->Length, 8);
    }
    return Count;
}

/* Two threads read four bytes each: every byte arrives once, and a file goes with the message it was sent with */
static void
TwoReaders(PCSTR Text1, PCSTR Text2, ULONG Files)
{
    PLX_UNIX_SOCKET Socket = Open(LX_SOCK_STREAM, TRUE);
    MESSAGE One, Other;
    BOOLEAN InOrder;

    Send(Text1, Files);
    if (Text2 != NULL)
        Send(Text2, 0);
    PrepareReceive(&One, 4, 0);
    PrepareReceive(&Other, 4, 0);
    First = &One;
    Second = &Other;
    ReceiveThread(&One);
    HOST_CHECK(Second == NULL);
    pthread_join(Other.Thread, NULL);

    HOST_CHECK_MSG(One.Result == 4, "the first reader gets %lld", (long long)One.Result);
    HOST_CHECK_MSG(Other.Result == 4, "the second reader gets %lld", (long long)Other.Result);
    InOrder = !memcmp(One.Data, "abcd", 4) && !memcmp(Other.Data, "efgh", 4);
    HOST_CHECK_MSG(InOrder, "'%.4s' and '%.4s' arrive", (char *)One.Data, (char *)Other.Data);
    HOST_CHECK_MSG(CountFiles(&One) == Files, "%u files with the first bytes", (unsigned)CountFiles(&One));
    HOST_CHECK_MSG(CountFiles(&Other) == 0, "%u files with the later bytes", (unsigned)CountFiles(&Other));
    HOST_CHECK_MSG(Process.Fds[0]->RefCount == (LONG)(1 + Files), "%d references", (int)Process.Fds[0]->RefCount);
    HOST_CHECK_MSG(Socket->RecvBytes == 0, "%u bytes are left", (unsigned)Socket->RecvBytes);
    HOST_CHECK_MSG(Socket->RecvCount == 0, "%u messages are left", (unsigned)Socket->RecvCount);
    HOST_CHECK(IsListEmpty(&Socket->RecvQueue));
    HOST_CHECK(Close() == Files);
}

/* One thread looks at a message while the other one takes it */
static void
LookAndTake(ULONG Type)
{
    PLX_UNIX_SOCKET Socket = Open(Type, TRUE);
    MESSAGE Look, Take;

    Send("abcd", 0);
    PrepareReceive(&Look, 4, LX_MSG_PEEK);
    PrepareReceive(&Take, 4, 0);
    First = &Look;
    Second = &Take;
    ReceiveThread(&Look);
    pthread_join(Take.Thread, NULL);
    HOST_CHECK(Look.Result == 4 && !memcmp(Look.Data, "abcd", 4));
    HOST_CHECK(Take.Result == 4 && !memcmp(Take.Data, "abcd", 4));
    HOST_CHECK(Socket->RecvBytes == 0 && Socket->RecvCount == 0 && IsListEmpty(&Socket->RecvQueue));
    HOST_CHECK(Close() == 0);
}

/* A thread that waits for data does not keep another one from asking */
static void
AskWhileWaiting(ULONG Type)
{
    MESSAGE Waits, Asks;

    Open(Type, FALSE);
    PrepareReceive(&Waits, 4, 0);
    StartReceiver(&Waits);
    HOST_CHECK(!Waits.Done);
    PrepareReceive(&Asks, 4, LX_MSG_DONTWAIT);
    HOST_CHECK(pthread_create(&Asks.Thread, NULL, ReceiveThread, &Asks) == 0);
    pthread_mutex_lock(&State);
    while (!Asks.Done && Blocked < 2)
        pthread_cond_wait(&Changed, &State);
    HOST_CHECK(Asks.Done);
    pthread_mutex_unlock(&State);
    Send("abcd", 0);
    pthread_join(Waits.Thread, NULL);
    pthread_join(Asks.Thread, NULL);
    HOST_CHECK(Waits.Result == 4 && !memcmp(Waits.Data, "abcd", 4));
    HOST_CHECK(Asks.Result == -LX_EAGAIN);
    HOST_CHECK(Close() == 0);
}

static void
PassFiles(ULONG Files, BOOLEAN WantsCredentials)
{
    ULONG Offset = WantsCredentials ? 32 : 0;
    PLX_CMSGHDR Control;
    MESSAGE Message;
    ULONG Index;

    Open(LX_SOCK_STREAM, WantsCredentials);
    Send("abcd", Files);
    PrepareReceive(&Message, 4, 0);
    HOST_CHECK(LxSysRecvmsg(&Message.Call) == 4);
    Control = (PLX_CMSGHDR)((PUCHAR)Message.Control + Offset);
    HOST_CHECK(Control->Length == sizeof(*Control) + Files * sizeof(LONG));
    HOST_CHECK(Control->Level == LX_SOL_SOCKET && Control->Type == LX_SCM_RIGHTS);
    HOST_CHECK(Message.Header.ControlLength == Offset + LX_ALIGN_UP(Control->Length, 8));
    for (Index = 0; Index < Files; Index++)
        HOST_CHECK(((PLONG)(Control + 1))[Index] == (LONG)(FIRST_PASSED + Index));
    if (Files & 1)
    {
        HOST_CHECK_MSG(((PLONG)(Control + 1))[Files] == 0, "%u files: 0x%x from the kernel stack behind the last one",
                       (unsigned)Files, (unsigned)((PLONG)(Control + 1))[Files]);
    }
    HOST_CHECK(Close() == Files);
}

/* The cases from here on have a process of their own, and one that hangs is ended */
static __thread PLX_PROCESS Owner = &Process;

static void
Run(PCSTR What, void (*Case)(int), int First, int Last)
{
    int i, Status;
    pid_t Child;

    for (i = First; i <= Last; i++)
    {
        fflush(NULL);
        Child = fork();
        if (Child == 0)
        {
            HostCheckFailures = 0;
            alarm(10);
            Case(i);
            _exit(HostCheckFailures != 0);
        }
        HOST_CHECK(Child > 0 && waitpid(Child, &Status, 0) == Child);
        HOST_CHECK_MSG(!WIFSIGNALED(Status) || WTERMSIG(Status) != SIGALRM, "%s, %d: hangs", What, i);
        HOST_CHECK_MSG(WIFEXITED(Status) && WEXITSTATUS(Status) == 0, "%s, %d", What, i);
    }
}

static const ULONG Types[] = { LX_SOCK_STREAM, LX_SOCK_SEQPACKET, LX_SOCK_DGRAM };

static void
Pair(ULONG Type, LONG *Fds)
{
    LX_CALL Call = { .Process = Owner, .Args = { LX_AF_UNIX, Type, 0, (ULONG_PTR)Fds } };

    HOST_CHECK(LxSysSocketpair(&Call) == 0);
}

static void
CloseFd(LONG Fd)
{
    HOST_CHECK(LxFdClose(Owner, Fd) == 0);
}

static LONG64
SendTo(LONG Fd, PCSTR Text, ULONG Count, const LONG *Files)
{
    MESSAGE Message;
    PLX_CMSGHDR Control = (PLX_CMSGHDR)Message.Control;

    Prepare(&Message, Fd, (ULONG)strlen(Text), LX_MSG_NOSIGNAL);
    Message.Call.Process = Owner;
    memcpy(Message.Data, Text, strlen(Text));
    if (Count != 0)
    {
        Control->Length = sizeof(*Control) + Count * sizeof(LONG);
        Control->Level = LX_SOL_SOCKET;
        Control->Type = LX_SCM_RIGHTS;
        memcpy(Control + 1, Files, Count * sizeof(LONG));
        Message.Header.Control = (ULONG_PTR)Control;
        Message.Header.ControlLength = Control->Length;
    }
    return LxSysSendmsg(&Message.Call);
}

static void
SendFile(LONG Fd, LONG File)
{
    HOST_CHECK(SendTo(Fd, "file", 1, &File) == 4);
}

static void
PrepareFrom(MESSAGE *Message, LONG Fd, ULONG Length, ULONG Flags)
{
    PrepareReceive(Message, Length, Flags);
    Message->Call.Process = Owner;
    Message->Call.Args[0] = Fd;
}

static LONG
ReceiveFile(LONG Fd)
{
    MESSAGE Message;

    PrepareFrom(&Message, Fd, 4, 0);
    HOST_CHECK(LxSysRecvmsg(&Message.Call) == 4 && !memcmp(Message.Data, "file", 4) && CountFiles(&Message) == 1);
    return *(PLONG)((PLX_CMSGHDR)Message.Control + 1);
}

static void
ReceiveText(LONG Fd, PCSTR Text)
{
    MESSAGE Message;

    PrepareFrom(&Message, Fd, (ULONG)strlen(Text), LX_MSG_DONTWAIT);
    HOST_CHECK_MSG(LxSysRecvmsg(&Message.Call) == (LONG64)strlen(Text) && !memcmp(Message.Data, Text, strlen(Text)), "%s", Text);
}

static BOOLEAN
IsDone(const MESSAGE *Message)
{
    BOOLEAN Done;

    pthread_mutex_lock(&State);
    Done = Message->Done;
    pthread_mutex_unlock(&State);
    return Done;
}

static BOOLEAN
Ends(const MESSAGE *Message)
{
    int i;

    for (i = 0; i < 300 && !IsDone(Message); i++)
        usleep(10000);
    return IsDone(Message);
}

static void
WaitBlocked(ULONG Threads)
{
    pthread_mutex_lock(&State);
    while (Blocked != Threads)
        pthread_cond_wait(&Changed, &State);
    pthread_mutex_unlock(&State);
}

static void
ExpectNothingLeft(void)
{
    HOST_CHECK_MSG(Instance.RefCount == 1, "%d sockets are left", (int)Instance.RefCount - 1);
}

/* A socket is sent through itself and closed, and the reader does not ask for files: the reader releases its own peer */
static void
OwnPeer(int Which)
{
    LONG Fds[2], File;
    MESSAGE Message;

    Pair(Types[Which], Fds);
    File = Fds[0];
    HOST_CHECK(SendTo(Fds[0], "abcd", 1, &File) == 4);
    CloseFd(Fds[0]);
    PrepareFrom(&Message, Fds[1], 4, 0);
    Message.Header.Control = Message.Header.ControlLength = 0;
    HOST_CHECK(LxSysRecvmsg(&Message.Call) == 4 && !memcmp(Message.Data, "abcd", 4) && (Message.Header.Flags & LX_MSG_CTRUNC));
    HOST_CHECK(((PLX_UNIX_SOCKET)Process.Fds[Fds[1]]->Object)->Peer->Closed);
    PrepareFrom(&Message, Fds[1], 4, LX_MSG_DONTWAIT);
    HOST_CHECK(LxSysRecvmsg(&Message.Call) == (Types[Which] == LX_SOCK_DGRAM ? -LX_EAGAIN : 0));
    CloseFd(Fds[1]);
    ExpectNothingLeft();
}

/* SO_RCVTIMEO of a second, and another thread takes what arrives in the meantime */
static void
TimeLimit(int Taken)
{
    MESSAGE Waits;
    LONG Fds[2];
    int i;

    HostSetInterruptTime(1000000000);
    Pair(LX_SOCK_STREAM, Fds);
    ((PLX_UNIX_SOCKET)Process.Fds[Fds[1]]->Object)->RecvTimeout = 10000000;
    PrepareFrom(&Waits, Fds[1], 4, 0);
    StartReceiver(&Waits);
    for (i = 0; i < Taken; i++)
    {
        PassTime(200);
        HoldWoken = TRUE;
        HOST_CHECK(SendTo(Fds[0], "abcd", 0, NULL) == 4);
        WaitBlocked(0);
        ReceiveText(Fds[1], "abcd");
        pthread_mutex_lock(&State);
        HoldWoken = FALSE;
        pthread_cond_broadcast(&Changed);
        pthread_mutex_unlock(&State);
        WaitBlocked(1);
    }
    PassTime(999 - Taken * 200);
    usleep(20000);
    HOST_CHECK(!IsDone(&Waits));
    PassTime(1);
    HOST_CHECK_MSG(Ends(&Waits), "the reader still waits after its time");
    PassTime(1000);
    pthread_join(Waits.Thread, NULL);
    HOST_CHECK(Waits.Result == -LX_EAGAIN);
}

/* MSG_WAITALL ends before all bytes are there only for the reasons that recv(2) names */
static void
AllBytes(int Which)
{
    LONG64 Expected = 2;
    MESSAGE Waits, Asks;
    LONG Fds[2];

    HostSetInterruptTime(1000000000);
    Pair(LX_SOCK_STREAM, Fds);
    HOST_CHECK(SendTo(Fds[0], "ab", 0, NULL) == 2);
    PrepareFrom(&Waits, Fds[1], 6, LX_MSG_WAITALL | (Which == 0 ? LX_MSG_DONTWAIT : 0));
    if (Which == 1)
        ((PLX_UNIX_SOCKET)Process.Fds[Fds[1]]->Object)->RecvTimeout = 10000000;
    StartReceiver(&Waits);
    HOST_CHECK(IsDone(&Waits) == (Which == 0));
    switch (Which)
    {
        case 1:
            PassTime(1000);
            break;
        case 2:
            CloseFd(Fds[0]);
            break;
        case 3:
            SendFile(Fds[0], Fds[0]);
            break;
        case 4:
            PrepareFrom(&Asks, Fds[1], 4, LX_MSG_DONTWAIT);
            HOST_CHECK(LxSysRecvmsg(&Asks.Call) == -LX_EAGAIN);
            HOST_CHECK(SendTo(Fds[0], "cd", 0, NULL) == 2);
            HOST_CHECK(SendTo(Fds[0], "efgh", 0, NULL) == 4);
            Expected = 6;
            break;
    }
    pthread_join(Waits.Thread, NULL);
    HOST_CHECK_MSG(Waits.Result == Expected, "%lld bytes, not %lld", (long long)Waits.Result, (long long)Expected);
    HOST_CHECK(!memcmp(Waits.Data, "abcdef", (size_t)Expected));
    if (Which == 3)
        CloseFd(ReceiveFile(Fds[1]));
    if (Which == 4)
        ReceiveText(Fds[1], "gh");
}

static void *
SendThread(void *Context)
{
    MESSAGE *Message = Context;
    LONG64 Result = LxSysSendmsg(&Message->Call);

    pthread_mutex_lock(&State);
    Message->Result = Result;
    Message->Done = TRUE;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&State);
    return NULL;
}

/* A thread waits for room at a reader that goes away */
static void
ReaderCloses(int Which)
{
    MESSAGE Message;
    LONG Fds[2];

    Pair(Types[Which], Fds);
    ((PLX_UNIX_SOCKET)Process.Fds[Fds[1]]->Object)->RecvLimit = 4;
    HOST_CHECK(SendTo(Fds[0], "abcd", 0, NULL) == 4);
    Prepare(&Message, Fds[0], 4, LX_MSG_NOSIGNAL);
    pthread_create(&Message.Thread, NULL, SendThread, &Message);
    WaitBlocked(1);
    CloseFd(Fds[1]);
    pthread_join(Message.Thread, NULL);
    HOST_CHECK(Message.Result == (Types[Which] == LX_SOCK_DGRAM ? -LX_ECONNREFUSED : -LX_EPIPE));
}

static LONG ClosedOnSend = -1;

/* The memory of a message is asked for behind the look at the reader and before the message is in its queue */
PVOID NTAPI
ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag)
{
    LONG Fd = ClosedOnSend;

    if (Fd >= 0 && Size == FIELD_OFFSET(LX_UNIX_MSG, Data) + 4)
    {
        ClosedOnSend = -1;
        CloseFd(Fd);
    }
    return malloc(Size);
}

VOID NTAPI
ExFreePoolWithTag(PVOID Memory, ULONG Tag)
{
    free(Memory);
}

/* The reader is closed while a message is on its way to it: it carries the other end, or the reader itself */
static void
ClosedWhileSending(int Which)
{
    LONG Fds[2];

    Pair(Types[Which / 2], Fds);
    ClosedOnSend = Fds[1];
    if (Which & 1)
        HOST_CHECK(SendTo(Fds[0], "file", 1, &Fds[1]) == 4);
    else
        HOST_CHECK(SendTo(Fds[0], "file", 1, &Fds[0]) == (Types[Which / 2] == LX_SOCK_DGRAM ? -LX_ECONNREFUSED : -LX_EPIPE));
    HOST_CHECK(ClosedOnSend == -1);
    HOST_CHECK(((PLX_UNIX_SOCKET)Process.Fds[Fds[0]]->Object)->Peer->Closed);
    CloseFd(Fds[0]);
    ExpectNothingLeft();
}

static LX_CALL
Named(LONG Fd)
{
    static UCHAR Address[] = { LX_AF_UNIX, 0, 0, 'n', 'a', 'm', 'e' };
    LX_CALL Call = { .Process = &Process, .Args = { Fd, (ULONG_PTR)Address, sizeof(Address) } };

    return Call;
}

/* Sockets that only their own messages still hold are released, in whatever order the descriptors are closed */
static void
Unreachable(int Which)
{
    LONG A[2], B[2], C[2], Listener, Order = Which & 1;
    LX_CALL Call;

    Pair(LX_SOCK_STREAM, A);
    switch (Which / 2)
    {
        case 0: /* An end that waits in the queue of the other one */
            SendFile(A[0], A[0]);
            break;
        case 1: /* An end in its own queue */
            SendFile(A[0], A[1]);
            break;
        case 2: /* Twice in one message, and once more */
            HOST_CHECK(SendTo(A[0], "file", 2, (LONG[]){ A[1], A[1] }) == 4);
            SendFile(A[0], A[1]);
            break;
        case 3: /* Two that hold each other */
            Pair(LX_SOCK_DGRAM, B);
            SendFile(A[0], B[1]);
            SendFile(B[0], A[1]);
            CloseFd(B[Order]);
            CloseFd(B[!Order]);
            break;
        case 4: /* Three in a circle, and one that hangs on it */
            Pair(LX_SOCK_SEQPACKET, B);
            Pair(LX_SOCK_STREAM, C);
            SendFile(A[0], B[1]);
            SendFile(B[0], C[1]);
            SendFile(C[0], A[1]);
            SendFile(C[0], C[0]);
            CloseFd(C[Order]);
            CloseFd(B[Order]);
            CloseFd(B[!Order]);
            CloseFd(C[!Order]);
            break;
        case 5: /* A listener that a connection nobody has accepted holds, and that connection itself */
            Call = (LX_CALL){ .Process = &Process, .Args = { LX_AF_UNIX, LX_SOCK_STREAM } };
            Listener = (LONG)LxSysSocket(&Call);
            Call = Named(Listener);
            HOST_CHECK(LxSysBind(&Call) == 0);
            Call = (LX_CALL){ .Process = &Process, .Args = { Listener, 4 } };
            HOST_CHECK(LxSysListen(&Call) == 0);
            Call = (LX_CALL){ .Process = &Process, .Args = { LX_AF_UNIX, LX_SOCK_STREAM } };
            B[0] = (LONG)LxSysSocket(&Call);
            Call = Named(B[0]);
            HOST_CHECK(LxSysConnect(&Call) == 0);
            SendFile(B[0], Listener);
            SendFile(B[0], B[0]);
            CloseFd(Order ? Listener : B[0]);
            CloseFd(Order ? B[0] : Listener);
            break;
    }
    CloseFd(A[Order]);
    CloseFd(A[!Order]);
    ExpectNothingLeft();
}

/* The last descriptor goes away in another way than by close */
static void
UnreachableByCall(int Which)
{
    LONG A[2], B[2];

    Pair(LX_SOCK_STREAM, A);
    SendFile(A[0], A[1]);
    CloseFd(A[0]);
    if (Which == 0)
    {
        Process.FdFlags[A[1]] = LX_FD_CLOEXEC;
        LxFdCloseOnExec(&Process);
    }
    else
    {
        PLX_FILE File = LxFdGet(&Process, A[1]);

        CloseFd(A[1]);
        HOST_CHECK(Instance.RefCount == 3);
        LxFileDereference(File);
    }
    Pair(LX_SOCK_DGRAM, B);
    HOST_CHECK(Instance.RefCount == 3);
}

/* Sockets under way that somebody can still receive keep their messages */
static void
Reachable(int Which)
{
    LONG A[2], B[2], C[2], File, Other;

    Pair(LX_SOCK_STREAM, A);
    Pair(Which & 1 ? LX_SOCK_DGRAM : LX_SOCK_STREAM, B);
    Pair(LX_SOCK_STREAM, C);
    HOST_CHECK(SendTo(A[0], "data", 0, NULL) == 4);
    if (Which < 2)
    {
        /* B holds A, A holds B, and B still has a descriptor */
        SendFile(B[0], A[1]);
        SendFile(A[0], B[1]);
        CloseFd(A[1]);
        CloseFd(C[1]);
        CloseFd(C[0]);
        File = ReceiveFile(B[1]);
        ReceiveText(File, "data");
        Other = ReceiveFile(File);
        HOST_CHECK(Process.Fds[Other] == Process.Fds[B[1]]);
        CloseFd(Other);
    }
    else
    {
        /* C holds B, which holds A and itself */
        SendFile(B[0], A[1]);
        SendFile(B[0], B[1]);
        SendFile(C[0], B[1]);
        CloseFd(A[1]);
        CloseFd(B[1]);
        CloseFd(C[0]);
        Other = ReceiveFile(C[1]);
        File = ReceiveFile(Other);
        ReceiveText(File, "data");
        B[1] = Other;
    }
    HOST_CHECK(SendTo(A[0], "more", 0, NULL) == 4);
    ReceiveText(File, "more");
    CloseFd(File);
    CloseFd(A[0]);
    CloseFd(B[0]);
    CloseFd(B[1]);
    if (Which >= 2)
        CloseFd(C[1]);
    ExpectNothingLeft();
}

static void *
CloseThread(void *Context)
{
    CloseFd(*(PLONG)Context);
    return NULL;
}

/* Every socket waits in the queue of the next one; the stack of a thread does not grow with their number */
static void
LongChain(int Length)
{
    LONG Fds[2], Held = -1;
    pthread_attr_t Attributes;
    pthread_t Thread;
    int i;

    for (i = 0; i < Length; i++)
    {
        Pair(LX_SOCK_STREAM, Fds);
        if (Held >= 0)
        {
            SendFile(Fds[0], Held);
            CloseFd(Held);
        }
        CloseFd(Fds[0]);
        Held = Fds[1];
    }
    pthread_attr_init(&Attributes);
    HOST_CHECK(pthread_attr_setstacksize(&Attributes, 256 * 1024) == 0);
    HOST_CHECK(pthread_create(&Thread, &Attributes, CloseThread, &Held) == 0);
    pthread_join(Thread, NULL);
    ExpectNothingLeft();
}

/* One thread leaves unreachable sockets behind while another one hands sockets on and uses them */
static void *
LeaveThread(void *Context)
{
    LONG Fds[2];
    int i;

    Owner = Context;
    for (i = 0; i < 300; i++)
    {
        Pair(LX_SOCK_STREAM, Fds);
        SendFile(Fds[0], Fds[1]);
        CloseFd(Fds[i & 1]);
        CloseFd(Fds[!(i & 1)]);
    }
    return NULL;
}

static void
TwoThreads(int Unused)
{
    static LX_PROCESS Neighbour;
    LONG A[2], B[2], File;
    pthread_t Thread;
    int i;

    Neighbour.Instance = &Instance;
    Neighbour.Ns[LxNsNet] = &NetNs;
    Neighbour.Limits[LX_RLIMIT_NOFILE].Cur = 16;
    pthread_create(&Thread, NULL, LeaveThread, &Neighbour);
    for (i = 0; i < 300; i++)
    {
        Pair(LX_SOCK_STREAM, A);
        Pair(LX_SOCK_STREAM, B);
        HOST_CHECK(SendTo(A[0], "data", 0, NULL) == 4);
        SendFile(B[0], A[1]);
        CloseFd(A[1]);
        File = ReceiveFile(B[1]);
        ReceiveText(File, "data");
        CloseFd(File);
        CloseFd(A[0]);
        CloseFd(B[0]);
        CloseFd(B[1]);
    }
    pthread_join(Thread, NULL);
    ExpectNothingLeft();
}

int
main(void)
{
    ULONG Files;

    PrepareProcess();
    Run("a reader releases its own peer", OwnPeer, 0, 2);
    Run("time limit, other reads in between", TimeLimit, 0, 4);
    Run("all bytes", AllBytes, 0, 4);
    Run("a reader closes", ReaderCloses, 0, 2);
    Run("closed while a message is sent", ClosedWhileSending, 0, 5);
    Run("unreachable sockets", Unreachable, 0, 11);
    Run("unreachable sockets, no close", UnreachableByCall, 0, 1);
    Run("reachable sockets", Reachable, 0, 3);
    Run("chain of this length", LongChain, 2, 2);
    Run("chain of this length", LongChain, 3000, 3000);
    Run("two threads", TwoThreads, 0, 0);
    for (Files = 1; Files <= 5; Files++)
    {
        PassFiles(Files, FALSE);
        PassFiles(Files, TRUE);
    }
    TwoReaders("abcdefgh", NULL, 0);
    TwoReaders("abcd", "efgh", 0);
    TwoReaders("abcd", "efgh", 1);
    TwoReaders("abcdefgh", NULL, 1);
    LookAndTake(LX_SOCK_STREAM);
    LookAndTake(LX_SOCK_DGRAM);
    LookAndTake(LX_SOCK_SEQPACKET);
    AskWhileWaiting(LX_SOCK_STREAM);
    AskWhileWaiting(LX_SOCK_DGRAM);
    return HOST_CHECK_DONE();
}
