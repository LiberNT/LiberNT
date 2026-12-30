/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Receiving from a local socket of the Linux subsystem, also by two threads at once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "unixhost.h"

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

int
main(void)
{
    ULONG Files;

    PrepareProcess();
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
