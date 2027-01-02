/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a program sends, on streams and as datagrams, and what happens to its memory meanwhile
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"
#include <sys/mman.h>
#include <tdikrnl.h>
#include <ws2ipdef.h>

#define BROKEN (AFD_EVENT_SEND | AFD_EVENT_ABORT)

static const ULONG Kinds[] = { 0, AFD_IMMEDIATE, AFD_OVERLAPPED };
static CHAR Memory[16][0x1000];
static ULONG Seed = 1;

static ULONG
Random(ULONG Limit)
{
    Seed = Seed * 1103515245 + 12345;
    return (Seed >> 8) % Limit;
}

static VOID
SendBuffers(PCALL Call, PTEST_SOCKET Socket, ULONG Count, ULONG AfdFlags, ULONG TdiFlags)
{
    Call->Request.Send = (AFD_SEND_INFO){ Call->Buffers, Count, AfdFlags, TdiFlags };
    Submit(Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SEND, sizeof(Call->Request.Send));
}

static AFD_WSABUF
Text(ULONG Place, const CHAR *String)
{
    strcpy(Memory[Place], String);
    return (AFD_WSABUF){ (ULONG)strlen(String), Memory[Place] };
}

static BOOLEAN
Ended(PCALL Call, NTSTATUS Status, ULONG_PTR Information)
{
    const NTSTATUS Got = Done(Call);

    HOST_CHECK_MSG(Got == Status, "status %#x, expected %#x", (UINT)Got, (UINT)Status);
    HOST_CHECK_MSG(Call->Io.Information == Information, "%u bytes, expected %u", (UINT)Call->Io.Information, (UINT)Information);
    return Got == Status && Call->Io.Information == Information;
}

static VOID
FinishAll(PTEST_SOCKET Socket)
{
    while (Socket->Send)
        FinishSend(Socket, STATUS_SUCCESS);
}

/* All buffers in their order. An empty one may point anywhere */
static VOID
Gathering(VOID)
{
    PTEST_SOCKET Socket;
    ULONG Index;
    CALL Call;

    for (Index = 0; Index < 2 * ARRAYSIZE(Kinds); Index++)
    {
        Socket = ConnectedSocket(0);
        MovePages = Index >= ARRAYSIZE(Kinds);
        Call.Buffers[0] = Text(0, "ab");
        Call.Buffers[1] = (AFD_WSABUF){ 0, (PCHAR)8 };
        Call.Buffers[2] = Text(1, "cde");
        Call.Buffers[3] = (AFD_WSABUF){ 0, NULL };
        Call.Buffers[4] = Text(2, "f");
        SendBuffers(&Call, Socket, 5, Kinds[Index % ARRAYSIZE(Kinds)], 0);
        MovePages = FALSE;
        HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 6) && SentIs(Socket, "abcdef"));

        Call.Buffers[0] = (AFD_WSABUF){ 0, NULL };
        SendBuffers(&Call, Socket, 1, Kinds[Index % ARRAYSIZE(Kinds)], 0);
        HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 0) && Socket->SentLength == 6);
        CloseSocket(Socket);
    }
}

/* Nothing is sent, and the connection lives on */
static VOID
Refused(PCALL Call, PTEST_SOCKET Socket, NTSTATUS Status)
{
    const ULONG Before = Socket->SentLength;

    HOST_CHECK(Ended(Call, Status, 0));
    HOST_CHECK(Socket->SentLength == Before && !Held(Socket) && IsListEmpty(&Socket->Fcb->PendingIrpList[AfdSends]));
    HOST_CHECK(Events(Socket) == AFD_EVENT_SEND);
    HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS && Socket->SentLength == Before + 1);
}

static VOID
BadBuffers(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    ULONG Index, Kind;
    CALL Call;

    BadPage = Memory[9];
    for (Kind = 0; Kind < ARRAYSIZE(Kinds); Kind++)
    {
        for (Index = 0; Index < 2; Index++)
        {
            Call.Buffers[0] = Call.Buffers[3] = Text(0, "good");
            Call.Buffers[1] = Text(1, "too");
            Call.Buffers[2] = (AFD_WSABUF){ 4, Index ? BadPage : NULL };
            Call.Request.Send = (AFD_SEND_INFO){ Call.Buffers + 2, 1, Kinds[Kind], 0 };
            Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SEND, sizeof(Call.Request.Send));
            Refused(&Call, Socket, STATUS_ACCESS_VIOLATION);
            SendBuffers(&Call, Socket, 4, Kinds[Kind], 0);
            Refused(&Call, Socket, STATUS_ACCESS_VIOLATION);
        }
        Call.Buffers[0] = Text(0, "good");
        SendBuffers(&Call, Socket, 0, Kinds[Kind], 0);
        Refused(&Call, Socket, STATUS_INVALID_PARAMETER);
        SendBuffers(&Call, Socket, 0x10000000, Kinds[Kind], 0);
        Refused(&Call, Socket, STATUS_INVALID_PARAMETER);
        Call.Request.Send = (AFD_SEND_INFO){ NULL, 1, Kinds[Kind], 0 };
        Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SEND, sizeof(Call.Request.Send));
        Refused(&Call, Socket, STATUS_INVALID_PARAMETER);
        Call.Request.Send = (AFD_SEND_INFO){ (PAFD_WSABUF)0x10, 1, Kinds[Kind], 0 };
        Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SEND, sizeof(Call.Request.Send));
        Refused(&Call, Socket, STATUS_ACCESS_VIOLATION);
        Call.Request.Send = (AFD_SEND_INFO){ Call.Buffers, 1, Kinds[Kind], 0 };
        Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SEND, sizeof(Call.Request.Send) - 1);
        Refused(&Call, Socket, STATUS_INVALID_PARAMETER);

        /* The lengths together do not fit into 32 bits */
        Call.Buffers[1] = (AFD_WSABUF){ MAXULONG - 3, Memory[1] };
        SendBuffers(&Call, Socket, 2, Kinds[Kind], 0);
        Refused(&Call, Socket, STATUS_INVALID_PARAMETER);
    }
    CloseSocket(Socket);
    BadPage = NULL;
}

static NTSTATUS
SendNothing(PTEST_SOCKET Socket)
{
    CALL Call;

    Send(&Call, Socket, NULL, 4, 0, 0);
    HOST_CHECK(!Call.Io.Information);
    return Done(&Call);
}

/* The state of the socket comes before the buffers, a reset by the peer behind them */
static VOID
OrderOfChecks(VOID)
{
    PTEST_SOCKET Socket = NewSocket(0);

    HOST_CHECK(SendNothing(Socket) == STATUS_INVALID_CONNECTION && SendByte(Socket) == STATUS_INVALID_CONNECTION);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS);
    HOST_CHECK(SendNothing(Socket) == STATUS_END_OF_FILE && SendByte(Socket) == STATUS_END_OF_FILE);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    End(Socket, STATUS_CONNECTION_RESET);
    HOST_CHECK(SendNothing(Socket) == STATUS_ACCESS_VIOLATION && SendByte(Socket) == STATUS_CONNECTION_RESET);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    Socket->SendStatus = STATUS_CONNECTION_ABORTED;
    HOST_CHECK(SendByte(Socket) == STATUS_CONNECTION_ABORTED);
    HOST_CHECK(SendNothing(Socket) == STATUS_CONNECTION_ABORTED);
    CloseSocket(Socket);
}

static PTEST_SOCKET
SmallWindow(ULONG Size)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);

    SetSocket(Socket, AFD_INFO_SEND_WINDOW_SIZE, Size);
    HOST_CHECK(Socket->Fcb->Send.Size == Size);
    return Socket;
}

static BOOLEAN
SentRun(PTEST_SOCKET Socket, ULONG Offset, CHAR Byte, ULONG Length)
{
    ULONG Index;

    if (Socket->SentLength < Offset + Length)
        return FALSE;
    for (Index = 0; Index < Length; Index++)
    {
        if (Socket->Sent[Offset + Index] != Byte)
            return FALSE;
    }
    return TRUE;
}

static VOID
FillingTheWindow(VOID)
{
    PTEST_SOCKET Socket = SmallWindow(100);
    CALL First, Second, Third;
    KEVENT Event;
    ULONG Index, Length;
    PCHAR Large;

    /* A send that finds room is taken as a whole */
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Socket->HoldSends = TRUE;
    memset(Memory[0], 'a', 1000);
    Send(&First, Socket, Memory[0], 60, AFD_OVERLAPPED, 0);
    HOST_CHECK(Ended(&First, STATUS_SUCCESS, 60) && Events(Socket) == AFD_EVENT_SEND);
    Send(&First, Socket, Memory[0], 100, AFD_IMMEDIATE, 0);
    HOST_CHECK(Ended(&First, STATUS_SUCCESS, 100) && Events(Socket) == 0);

    /* Without room one that does not wait is refused, and the program learns when there is some again */
    SelectEvents(Socket, &Event, AFD_EVENT_SEND);
    Enumerate(Socket, &Event, NULL);
    Send(&First, Socket, Memory[0], 1, AFD_IMMEDIATE, 0);
    HOST_CHECK(Ended(&First, STATUS_CANT_WAIT, 0) && !Event.Header.SignalState);
    SetSocket(Socket, AFD_INFO_BLOCKING_MODE, TRUE);
    Send(&First, Socket, Memory[0], 1, 0, 0);
    HOST_CHECK(Ended(&First, STATUS_CANT_WAIT, 0));
    SetSocket(Socket, AFD_INFO_BLOCKING_MODE, FALSE);

    /* Others wait for it in their order, and nobody overtakes them. Their memory may go away meanwhile */
    memset(Memory[1], 'b', 1000);
    memset(Memory[2], 'c', 1000);
    memset(Memory[3], 'd', 1000);
    MovePages = TRUE;
    Send(&First, Socket, Memory[1], 70, 0, 0);
    Send(&Second, Socket, Memory[2], 350, AFD_OVERLAPPED, 0);
    Send(&Third, Socket, Memory[3], 5, 0, 0);
    MovePages = FALSE;
    HOST_CHECK(IsWaiting(&First) && IsWaiting(&Second) && IsWaiting(&Third) && !Event.Header.SignalState);
    FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(Socket->SentLength == 160 && Events(Socket) == 0);
    FinishAll(Socket);
    HOST_CHECK(Ended(&First, STATUS_SUCCESS, 70) && Ended(&Second, STATUS_SUCCESS, 350) && Ended(&Third, STATUS_SUCCESS, 5));
    HOST_CHECK(Events(Socket) == AFD_EVENT_SEND && Event.Header.SignalState);
    HOST_CHECK(Socket->SentLength == 585 && SentRun(Socket, 0, 'a', 160) && SentRun(Socket, 160, 'b', 70));
    HOST_CHECK(SentRun(Socket, 230, 'c', 350) && SentRun(Socket, 580, 'd', 5));
    SelectEvents(Socket, NULL, 0);
    CloseSocket(Socket);

    /* Any room is enough for a send of any length. What comes next waits until the window has got all of it */
    Socket = SmallWindow(100);
    Socket->HoldSends = TRUE;
    Send(&First, Socket, Memory[0], 30, AFD_IMMEDIATE, 0);
    HOST_CHECK(Ended(&First, STATUS_SUCCESS, 30));
    Send(&First, Socket, Memory[0], 101, AFD_IMMEDIATE, 0);
    HOST_CHECK(Ended(&First, STATUS_SUCCESS, 101) && Events(Socket) == 0 && Socket->Fcb->Send.BytesUsed == 100);
    memset(Memory[1], 'b', 1000);
    memset(Memory[2], 'c', 1000);
    Send(&First, Socket, Memory[1], 1, AFD_IMMEDIATE, 0);
    HOST_CHECK(Ended(&First, STATUS_CANT_WAIT, 0));
    Send(&First, Socket, Memory[1], 1, AFD_OVERLAPPED, 0);
    HOST_CHECK(IsWaiting(&First));
    FinishAll(Socket);
    HOST_CHECK(Ended(&First, STATUS_SUCCESS, 1) && Events(Socket) == AFD_EVENT_SEND);
    HOST_CHECK(Socket->SentLength == 132 && SentRun(Socket, 0, 'a', 131) && SentRun(Socket, 131, 'b', 1));
    for (Index = 0; Index < ARRAYSIZE(Kinds); Index++)
    {
        Socket->SentLength = 0;
        Send(&First, Socket, Memory[2], 1000, Kinds[Index], 0);
        HOST_CHECK(Ended(&First, STATUS_SUCCESS, 1000) && Events(Socket) == 0);
        FinishAll(Socket);
        HOST_CHECK(SentRun(Socket, 0, 'c', 1000) && Socket->SentLength == 1000 && Events(Socket) == AFD_EVENT_SEND);
    }
    CloseSocket(Socket);

    /* A program that wants no buffer keeps its data until the peer has it */
    Socket = ConnectedSocket(0);
    SetSocket(Socket, AFD_INFO_SEND_WINDOW_SIZE, 0);
    Socket->HoldSends = TRUE;
    Length = Socket->Fcb->Send.Size + 1;
    Large = malloc(Length);
    memset(Large, 'c', Length);
    Send(&First, Socket, Large, Length, AFD_OVERLAPPED, 0);
    HOST_CHECK(IsWaiting(&First));
    FinishAll(Socket);
    HOST_CHECK(Ended(&First, STATUS_SUCCESS, Length) && SentRun(Socket, 0, 'c', Length));
    CloseSocket(Socket);
    free(Large);
}

/* The program is told of room once, and again only after a send that did not get all it wanted */
static VOID
ToldOfRoom(VOID)
{
    PTEST_SOCKET Socket = SmallWindow(100);
    KEVENT Event;
    CALL Call;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    SelectEvents(Socket, &Event, AFD_EVENT_SEND);
    HOST_CHECK(Event.Header.SignalState && Enumerate(Socket, &Event, NULL) == AFD_EVENT_SEND);
    Socket->HoldSends = TRUE;
    Send(&Call, Socket, Memory[0], 100, AFD_IMMEDIATE, 0);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 100));
    FinishAll(Socket);
    HOST_CHECK(Events(Socket) == AFD_EVENT_SEND && !Event.Header.SignalState);

    Send(&Call, Socket, Memory[0], 100, AFD_IMMEDIATE, 0);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 100));
    Send(&Call, Socket, Memory[0], 1, AFD_IMMEDIATE, 0);
    HOST_CHECK(Ended(&Call, STATUS_CANT_WAIT, 0) && !Event.Header.SignalState);
    FinishAll(Socket);
    HOST_CHECK(Event.Header.SignalState && Enumerate(Socket, &Event, NULL) == AFD_EVENT_SEND);

    Send(&Call, Socket, Memory[0], 101, AFD_IMMEDIATE, 0);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 101));
    FinishAll(Socket);
    HOST_CHECK(Events(Socket) == AFD_EVENT_SEND && !Event.Header.SignalState);

    /* An overlapped send waits on a socket that does not */
    SetSocket(Socket, AFD_INFO_BLOCKING_MODE, TRUE);
    Send(&Call, Socket, Memory[0], 100, 0, 0);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 100));
    Send(&Call, Socket, Memory[0], 1, AFD_OVERLAPPED, 0);
    HOST_CHECK(IsWaiting(&Call));
    FinishAll(Socket);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 1));
    SelectEvents(Socket, NULL, 0);
    CloseSocket(Socket);
}

/* The transport gets the urgent byte as the last one of a send of its own kind */
static VOID
UrgentSends(VOID)
{
    PTEST_SOCKET Socket = SmallWindow(100);
    CALL Urgent, Call;

    Socket->HoldSends = TRUE;
    Send(&Call, Socket, "ab", 2, 0, 0);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 2) && SentIs(Socket, "ab"));
    Send(&Urgent, Socket, "c!", 2, AFD_OVERLAPPED, TDI_SEND_EXPEDITED);
    HOST_CHECK(IsWaiting(&Urgent));

    /* It is in the window, but another send does not pass it */
    Send(&Call, Socket, "no", 2, AFD_IMMEDIATE, 0);
    HOST_CHECK(Ended(&Call, STATUS_CANT_WAIT, 0) && Events(Socket) == 0);
    Send(&Call, Socket, "de", 2, AFD_OVERLAPPED, 0);
    HOST_CHECK(IsWaiting(&Call) && Socket->UrgentSends == 0);
    FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(Socket->UrgentSends == 1 && SentIs(Socket, "abc!") && IsWaiting(&Urgent));
    FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(Ended(&Urgent, STATUS_SUCCESS, 2) && Socket->UrgentSends == 1 && SentIs(Socket, "abc!de"));
    FinishAll(Socket);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 2) && Events(Socket) == AFD_EVENT_SEND);

    /* Data behind the urgent byte is not sent with it */
    HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS);
    Send(&Call, Socket, "?", 1, AFD_IMMEDIATE, TDI_SEND_EXPEDITED);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 1));
    Send(&Call, Socket, "fg", 2, AFD_IMMEDIATE, 0);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 2) && Socket->SentLength == 7);
    FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(Socket->UrgentSends == 2 && Socket->SentLength == 8 && Socket->Sent[7] == '?');
    FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(Socket->UrgentSends == 2 && Socket->SentLength == 10 && !memcmp(Socket->Sent + 8, "fg", 2));
    FinishAll(Socket);
    CloseSocket(Socket);
}

/* The socket stays until the peer has what a send had not put into the window yet */
static VOID
RestBehindClose(VOID)
{
    PTEST_SOCKET Socket;
    ULONG Index, Kind, Filled;
    CALL Call, Large;

    for (Index = 0; Index < 1000; Index++)
        Memory[0][Index] = (CHAR)(Index * 7 + Index / 256);
    memset(Memory[1], 'f', 1000);

    /* The send itself waits, behind a full window or behind one that was taken as a whole, or nothing waits but the rest of one */
    for (Kind = 0; Kind < 3; Kind++)
    {
        Socket = SmallWindow(100);
        Socket->HoldSends = TRUE;
        Filled = 0;
        if (Kind == 0)
            Filled = FillWindow(Socket);
        if (Kind == 1)
        {
            Filled = 1000;
            Send(&Large, Socket, Memory[1], Filled, 0, 0);
            HOST_CHECK(Ended(&Large, STATUS_SUCCESS, Filled));
        }
        Send(&Call, Socket, Memory[0], 1000, AFD_OVERLAPPED, 0);
        FinishSend(Socket, STATUS_SUCCESS);
        HOST_CHECK(IsWaiting(&Call) == (Kind != 2) && Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS);
        CleanUp(Socket);
        HOST_CHECK(Kind == 2 ? Ended(&Call, STATUS_SUCCESS, 1000) : Ended(&Call, STATUS_CANCELLED, 0));
        HOST_CHECK(Held(Socket));
        FinishAll(Socket);
        HOST_CHECK(Socket->SentLength == Filled + 1000 && SentRun(Socket, 0, 'f', Filled) && !memcmp(Socket->Sent + Filled, Memory[0], 1000));
        HOST_CHECK(Socket->Disconnects == 1 && Socket->DisconnectFlags == TDI_DISCONNECT_RELEASE);
        CloseSocket(Socket);
    }
}

/* Whatever the sizes and the order of events are, the peer gets the bytes that the program was told to be sent */
static VOID
RandomSends(ULONG Start)
{
    static UCHAR Expected[0x40000];
    PTEST_SOCKET Socket = SmallWindow(1 + Random(200));
    ULONG Lengths[4] = { 0 }, Used = 0, Step, Slot, Index, Byte, Count, Accepted;
    CALL Calls[4];

    Seed = Start;
    for (Slot = 0; Slot < ARRAYSIZE(Calls); Slot++)
        Calls[Slot].Irp = NULL;
    for (Step = 0; Step < 400; Step++)
    {
        Socket->HoldSends = Random(4) != 0;
        Slot = Random(ARRAYSIZE(Calls));
        if (Calls[Slot].Irp && !IsWaiting(&Calls[Slot]))
            Ended(&Calls[Slot], STATUS_SUCCESS, Lengths[Slot]);
        if (!Calls[Slot].Irp)
        {
            Count = 1 + Random(3);
            for (Index = Lengths[Slot] = 0; Index < Count; Index++)
            {
                Calls[Slot].Buffers[Index] = (AFD_WSABUF){ Random(5) ? Random(150) : 0, Memory[Slot * 4 + Index] };
                for (Byte = 0; Byte < Calls[Slot].Buffers[Index].len; Byte++)
                {
                    Memory[Slot * 4 + Index][Byte] = (CHAR)Random(256);
                    Expected[Used + Lengths[Slot]++] = (UCHAR)Memory[Slot * 4 + Index][Byte];
                }
            }
            MovePages = TRUE;
            SendBuffers(&Calls[Slot], Socket, Count, Kinds[Random(ARRAYSIZE(Kinds))], Random(6) ? 0 : TDI_SEND_EXPEDITED);
            MovePages = FALSE;
            Accepted = Lengths[Slot];
            if (!IsWaiting(&Calls[Slot]) && Calls[Slot].Io.Status == STATUS_CANT_WAIT)
            {
                HOST_CHECK(Ended(&Calls[Slot], STATUS_CANT_WAIT, 0));
                Accepted = 0;
            }
            else if (!IsWaiting(&Calls[Slot]))
            {
                Accepted = (ULONG)Calls[Slot].Io.Information;
                HOST_CHECK(Done(&Calls[Slot]) == STATUS_SUCCESS && Accepted <= Lengths[Slot] && (Accepted || !Lengths[Slot]));
            }
            Used += Accepted;
        }
        if (Socket->Send && Random(2))
            FinishSend(Socket, STATUS_SUCCESS);
        if (!Random(50))
            SetSocket(Socket, AFD_INFO_SEND_WINDOW_SIZE, 1 + Random(200));
    }
    FinishAll(Socket);
    for (Slot = 0; Slot < ARRAYSIZE(Calls); Slot++)
    {
        if (Calls[Slot].Irp)
            Ended(&Calls[Slot], STATUS_SUCCESS, Lengths[Slot]);
    }
    HOST_CHECK_MSG(Socket->SentLength == Used && !memcmp(Socket->Sent, Expected, Used), "seed %u", Start);
    HOST_CHECK(Events(Socket) == AFD_EVENT_SEND);
    CloseSocket(Socket);
}

static PTEST_SOCKET Sender;

static VOID
SendMeanwhile(VOID)
{
    FinishAll(Sender);
}

static VOID
CancelledSends(VOID)
{
    PTEST_SOCKET Socket = SmallWindow(100);
    CALL First, Second, Third;

    /* What the window has got of it is sent, those behind it go on */
    Socket->HoldSends = TRUE;
    memset(Memory[0], 'a', 1000);
    memset(Memory[1], 'b', 1000);
    memset(Memory[2], 'c', 1000);
    FillWindow(Socket);
    MovePages = TRUE;
    Send(&First, Socket, Memory[0], 250, AFD_OVERLAPPED, 0);
    Send(&Second, Socket, Memory[1], 50, AFD_OVERLAPPED, 0);
    Send(&Third, Socket, Memory[2], 50, AFD_OVERLAPPED, 0);
    MovePages = FALSE;
    FinishSend(Socket, STATUS_SUCCESS);
    Cancel(&First);
    HOST_CHECK(Ended(&First, STATUS_CANCELLED, 0) && IsWaiting(&Second));
    FinishAll(Socket);
    HOST_CHECK(Ended(&Second, STATUS_SUCCESS, 50) && Ended(&Third, STATUS_SUCCESS, 50));
    HOST_CHECK(Socket->SentLength == 300 && SentRun(Socket, 0, 'f', 100) && SentRun(Socket, 100, 'a', 100));
    HOST_CHECK(SentRun(Socket, 200, 'b', 50) && SentRun(Socket, 250, 'c', 50));

    /* The urgent byte was the last that waited */
    HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS);
    Send(&First, Socket, "!", 1, AFD_OVERLAPPED, TDI_SEND_EXPEDITED);
    FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(IsWaiting(&First) && Events(Socket) == 0);
    Cancel(&First);
    HOST_CHECK(Ended(&First, STATUS_CANCELLED, 0) && Events(Socket) == AFD_EVENT_SEND);
    FinishAll(Socket);
    CloseSocket(Socket);

    /* Its place in the queue is empty when the transport is done with the rest, and the end follows */
    Socket = SmallWindow(100);
    Socket->HoldSends = TRUE;
    Send(&First, Socket, Memory[0], 100, AFD_OVERLAPPED, 0);
    HOST_CHECK(Ended(&First, STATUS_SUCCESS, 100));
    Send(&Second, Socket, Memory[1], 50, AFD_OVERLAPPED, 0);
    HOST_CHECK(IsWaiting(&Second) && Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS && !Socket->Disconnects);
    Sender = Socket;
    OnLock = SendMeanwhile;
    Cancel(&Second);
    HOST_CHECK(!OnLock && Ended(&Second, STATUS_CANCELLED, 0));
    HOST_CHECK(Socket->SentLength == 100 && Socket->Disconnects == 1 && Socket->DisconnectFlags == TDI_DISCONNECT_RELEASE);
    CloseSocket(Socket);

    /* One that was cancelled before it came */
    Socket = SmallWindow(100);
    Socket->HoldSends = TRUE;
    FillWindow(Socket);
    CancelledBefore = TRUE;
    Send(&First, Socket, Memory[0], 250, AFD_OVERLAPPED, 0);
    CancelledBefore = FALSE;
    HOST_CHECK(Ended(&First, STATUS_CANCELLED, 0));
    FinishAll(Socket);
    HOST_CHECK(Socket->SentLength == 100 && Events(Socket) == AFD_EVENT_SEND);
    CloseSocket(Socket);
}

/* No memory: the send fails alone if the peer has nothing of it. Else the connection is gone, because the stream would have a hole */
static VOID
WithoutMemory(VOID)
{
    static const ULONG Sizes[] = { 40, 100, 125 };
    ULONG Kind, Size, Fail, Failures, Shared;
    PTEST_SOCKET Socket;
    NTSTATUS Status;
    CALL Call;

    for (Kind = 0; Kind < ARRAYSIZE(Kinds) * ARRAYSIZE(Sizes); Kind++)
    {
        Size = Sizes[Kind / ARRAYSIZE(Kinds)];
        for (Fail = 1, Failures = Shared = 0; ; Fail++)
        {
            Socket = SmallWindow(100);
            Call.Buffers[0] = (AFD_WSABUF){ Size, Memory[0] };
            Call.Buffers[1] = (AFD_WSABUF){ Size, Memory[1] };
            HostPoolFailAfter = Fail;
            SendBuffers(&Call, Socket, 2, Kinds[Kind % ARRAYSIZE(Kinds)], 0);
            if (HostPoolFailAfter != -1)
                break;
            Failures++;
            if (!Socket->SentLength)
            {
                Refused(&Call, Socket, STATUS_INSUFFICIENT_RESOURCES);
            }
            else if (Events(Socket) == BROKEN)
            {
                HOST_CHECK(Ended(&Call, STATUS_INSUFFICIENT_RESOURCES, 0));
                HOST_CHECK(SendByte(Socket) == STATUS_INSUFFICIENT_RESOURCES);
            }
            else
            {
                /* It was too long to be kept as a whole, so the window takes as much as there is room for */
                Status = Done(&Call);
                HOST_CHECK(Status == STATUS_SUCCESS && Size > 50 && Socket->SentLength == Call.Io.Information);
                HOST_CHECK(Socket->SentLength == (Kinds[Kind % ARRAYSIZE(Kinds)] == AFD_IMMEDIATE ? 100 : 2 * Size));
                Shared++;
            }
            CloseSocket(Socket);
        }
        HostPoolFailAfter = -1;
        Status = Done(&Call);
        HOST_CHECK(Status == STATUS_SUCCESS && Socket->SentLength == Call.Io.Information && Failures >= 5);
        HOST_CHECK(Shared == (2 * Size > 100));
        CloseSocket(Socket);
    }

    for (Fail = 0; Fail < 2; Fail++)
    {
        Socket = ConnectedSocket(0);
        Call.Buffers[0] = Text(0, "one");
        Call.Buffers[1] = Text(1, "two");
        MapFailAfter = Fail;
        SendBuffers(&Call, Socket, 2, 0, 0);
        MapFailAfter = -1;
        Refused(&Call, Socket, STATUS_INSUFFICIENT_RESOURCES);
        CloseSocket(Socket);
    }

    /* The program was told already that the rest is sent */
    Socket = SmallWindow(100);
    Socket->HoldSends = TRUE;
    HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS && SendByte(Socket) == STATUS_SUCCESS);
    HostPoolFailAfter = 0;
    FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(HostPoolFailAfter == -1 && Socket->SentLength == 1 && Events(Socket) == BROKEN);
    HOST_CHECK(SendByte(Socket) == STATUS_INSUFFICIENT_RESOURCES);
    CloseSocket(Socket);
}

/* The first reason stays, and everything that waits gets it */
static VOID
TransportErrors(NTSTATUS Status, NTSTATUS Told)
{
    CALL First, Second;
    PTEST_SOCKET Socket;
    ULONG Kind;

    for (Kind = 0; Kind < ARRAYSIZE(Kinds); Kind++)
    {
        Socket = ConnectedSocket(0);
        Socket->SendStatus = Status;
        Send(&First, Socket, "x", 1, Kinds[Kind], 0);
        HOST_CHECK(Ended(&First, Told, 0) && Events(Socket) == BROKEN);
        Socket->SendStatus = STATUS_IO_TIMEOUT;
        HOST_CHECK(SendByte(Socket) == Told && !Held(Socket));
        CloseSocket(Socket);
    }

    Socket = SmallWindow(100);
    Socket->HoldSends = TRUE;
    FillWindow(Socket);
    Send(&First, Socket, Memory[0], 300, AFD_OVERLAPPED, 0);
    Send(&Second, Socket, Memory[1], 10, 0, 0);
    HOST_CHECK(IsWaiting(&First) && IsWaiting(&Second));
    FinishSend(Socket, Status);
    HOST_CHECK(Ended(&First, Told, 0) && Ended(&Second, Told, 0) && Events(Socket) == BROKEN);
    HOST_CHECK(SendByte(Socket) == Told && !Socket->Fcb->Send.BytesUsed);
    CloseSocket(Socket);

    /* The program was told already that all of it is sent */
    Socket = SmallWindow(100);
    Socket->HoldSends = TRUE;
    Send(&First, Socket, Memory[0], 300, AFD_OVERLAPPED, 0);
    HOST_CHECK(Ended(&First, STATUS_SUCCESS, 300));
    FinishSend(Socket, Status);
    HOST_CHECK(Events(Socket) == BROKEN && SendByte(Socket) == Told);
    HOST_CHECK(!Socket->Fcb->Send.BytesUsed && !Socket->Fcb->SendRest && Socket->SentLength == 100);
    CloseSocket(Socket);

    /* The peer resets the connection while a send is under way, whatever becomes of that */
    for (Kind = 0; Kind < 2; Kind++)
    {
        Socket = SmallWindow(100);
        Socket->HoldSends = TRUE;
        FillWindow(Socket);
        Send(&First, Socket, Memory[0], 300, AFD_OVERLAPPED, 0);
        End(Socket, STATUS_CONNECTION_RESET);
        HOST_CHECK(IsWaiting(&First));
        FinishSend(Socket, Kind ? Status : STATUS_SUCCESS);
        HOST_CHECK(!Socket->Send && Done(&First) == (Kind ? Told : STATUS_CONNECTION_RESET) && !First.Io.Information);
        HOST_CHECK(SendByte(Socket) == STATUS_CONNECTION_RESET && Get(Socket, Memory[1], 8, TDI_RECEIVE_NORMAL) == STATUS_CONNECTION_RESET);
        HOST_CHECK(!Socket->Fcb->Send.BytesUsed && Events(Socket) == BROKEN);
        CloseSocket(Socket);
    }
}

/* A socket whose sending side is shut down has no room for anybody, before its end is sent */
static VOID
NoRoomBehindEnd(VOID)
{
    PTEST_SOCKET Socket = SmallWindow(100);
    CALL Call;

    Socket->HoldSends = TRUE;
    Send(&Call, Socket, Memory[0], 60, 0, 0);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 60));
    Send(&Call, Socket, Memory[0], 50, 0, 0);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 50) && Events(Socket) == 0);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS && !Socket->Disconnects);
    FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(Events(Socket) == 0 && !Socket->Disconnects);
    FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(Events(Socket) == AFD_EVENT_SEND && Socket->Disconnects == 1);
    CloseSocket(Socket);
}

static VOID
Writing(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CALL Call;

    MovePages = TRUE;
    Call.Buffers[0] = Text(0, "written");
    Submit(&Call, Socket, IRP_MJ_WRITE, 0, 7);
    MovePages = FALSE;
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 7) && SentIs(Socket, "written"));
    Call.Buffers[0].buf = NULL;
    Submit(&Call, Socket, IRP_MJ_WRITE, 0, 0);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 0));
    Submit(&Call, Socket, IRP_MJ_WRITE, 0, 4);
    Refused(&Call, Socket, STATUS_ACCESS_VIOLATION);
    BadPage = Call.Buffers[0].buf = Memory[9];
    Submit(&Call, Socket, IRP_MJ_WRITE, 0, 4);
    BadPage = NULL;
    Refused(&Call, Socket, STATUS_ACCESS_VIOLATION);
    CloseSocket(Socket);

    /* From the kernel */
    Socket = ConnectedSocket(0);
    CallerMode = KernelMode;
    Send(&Call, Socket, "kernel", 6, AFD_IMMEDIATE, 0);
    CallerMode = UserMode;
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 6) && SentIs(Socket, "kernel"));
    CloseSocket(Socket);
}

static BOOLEAN
FastSend(PCALL Call, PTEST_SOCKET Socket, PVOID Data, ULONG Length, ULONG AfdFlags, ULONG TdiFlags, ULONG Count, ULONG RequestLength)
{
    Call->Buffers[0] = Call->Buffers[1] = (AFD_WSABUF){ Length, Data };
    Call->Request.Send = (AFD_SEND_INFO){ Call->Buffers, Count, AfdFlags, TdiFlags };
    Call->Io.Status = STATUS_PENDING;
    Call->Io.Information = 999;
    return Fast(IOCTL_AFD_SEND, TRUE, Call, Socket, RequestLength);
}

/* The rest is left to the packet, and nothing of it is in the window */
static VOID
NotFast(PTEST_SOCKET Socket, PVOID Data, ULONG Length, ULONG AfdFlags, ULONG TdiFlags, ULONG Count, ULONG RequestLength)
{
    const ULONG Before = Socket->Fcb->Send.BytesUsed;
    CALL Call;

    HOST_CHECK(!FastSend(&Call, Socket, Data, Length, AfdFlags, TdiFlags, Count, RequestLength));
    HOST_CHECK(Call.Io.Status == STATUS_PENDING && Call.Io.Information == 999 && Socket->Fcb->Send.BytesUsed == Before);
}

static VOID
FastSends(VOID)
{
    const ULONG Size = sizeof(AFD_SEND_INFO);
    PTEST_SOCKET Socket = SmallWindow(8);
    PCHAR Pages;
    CALL Call, Waiting;

    strcpy(Memory[0], "abcdefghijkl");
    Socket->HoldSends = TRUE;
    HOST_CHECK(FastSend(&Call, Socket, Memory[0], 4, AFD_IMMEDIATE, 0, 1, Size));
    HOST_CHECK(Call.Io.Status == STATUS_SUCCESS && Call.Io.Information == 4 && Events(Socket) == AFD_EVENT_SEND);
    HOST_CHECK(FastSend(&Call, Socket, Memory[0] + 4, 4, 0, 0, 1, Size) && Call.Io.Information == 4);
    HOST_CHECK(Events(Socket) == 0 && Socket->SentLength == 4);
    NotFast(Socket, Memory[0], 1, 0, 0, 1, Size);
    Send(&Waiting, Socket, Memory[0] + 8, 1, 0, 0);
    HOST_CHECK(IsWaiting(&Waiting));
    NotFast(Socket, Memory[0], 1, 0, 0, 1, Size);
    FinishAll(Socket);
    HOST_CHECK(Ended(&Waiting, STATUS_SUCCESS, 1) && SentIs(Socket, "abcdefghi"));

    NotFast(Socket, Memory[0], 9, 0, 0, 1, Size);
    NotFast(Socket, Memory[0], 0, 0, 0, 1, Size);
    NotFast(Socket, NULL, 4, 0, 0, 1, Size);
    NotFast(Socket, Memory[0], 4, 0, 0, 2, Size);
    NotFast(Socket, Memory[0], 4, 0, 0, 0, Size);
    NotFast(Socket, Memory[0], 4, 0, 0, 1, Size - 1);
    NotFast(Socket, Memory[0], 4, AFD_OVERLAPPED, 0, 1, Size);
    NotFast(Socket, Memory[0], 4, 0, TDI_SEND_EXPEDITED, 1, Size);

    /* The memory ends in the middle */
    Pages = mmap(NULL, 0x2000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    memset(Pages, 'z', 0x2000);
    mprotect(Pages + 0x1000, 0x1000, PROT_NONE);
    NotFast(Socket, Pages + 0xffe, 6, 0, 0, 1, Size);
    munmap(Pages, 0x2000);
    HOST_CHECK(Events(Socket) == AFD_EVENT_SEND && FastSend(&Call, Socket, Memory[0] + 9, 3, 0, 0, 1, Size));
    FinishAll(Socket);
    HOST_CHECK(SentIs(Socket, "abcdefghijkl"));

    /* No memory for the packet to the transport */
    HostPoolFailAfter = 0;
    HOST_CHECK(FastSend(&Call, Socket, Memory[0], 4, 0, 0, 1, Size) && HostPoolFailAfter == -1);
    HOST_CHECK(Call.Io.Status == STATUS_INSUFFICIENT_RESOURCES && Call.Io.Information == 0 && Socket->SentLength == 12);
    HOST_CHECK(Events(Socket) == AFD_EVENT_SEND && FastSend(&Call, Socket, Memory[0], 4, 0, 0, 1, Size));
    HOST_CHECK(Call.Io.Status == STATUS_SUCCESS);
    FinishAll(Socket);

    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS);
    NotFast(Socket, Memory[0], 4, 0, 0, 1, Size);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    End(Socket, STATUS_CONNECTION_RESET);
    NotFast(Socket, Memory[0], 4, 0, 0, 1, Size);
    CleanUp(Socket);
    NotFast(Socket, Memory[0], 4, 0, 0, 1, Size);
    CloseSocket(Socket);

    Socket = NewSocket(0);
    NotFast(Socket, Memory[0], 4, 0, 0, 1, Size);
    CloseSocket(Socket);
    Socket = DatagramSocket();
    NotFast(Socket, Memory[0], 4, 0, 0, 1, Size);
    CloseSocket(Socket);
}

static VOID
SendTo(PCALL Call, PTEST_SOCKET Socket, PTA_IP_ADDRESS Address, ULONG Count, ULONG AfdFlags, PVOID Control, LONG ControlLength)
{
    PAFD_SEND_INFO_UDP Request = &Call->Request.SendTo;

    RtlZeroMemory(Request, sizeof(*Request));
    Request->BufferArray = Call->Buffers;
    Request->BufferCount = Count;
    Request->AfdFlags = AfdFlags;
    Request->TdiConnection.RemoteAddress = Address;
    Request->TdiConnection.RemoteAddressLength = Address ? sizeof(*Address) : 0;
    Request->TdiConnection.Options = Control;
    Request->TdiConnection.OptionsLength = ControlLength;
    Submit(Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SEND_DATAGRAM, sizeof(*Request));
}

static VOID
ConnectDatagrams(PTEST_SOCKET Socket, USHORT Port)
{
    Socket->Fcb->RemoteAddress = TaBuildNullTransportAddress(TDI_ADDRESS_TYPE_IP);
    SetAddress((PTA_IP_ADDRESS)Socket->Fcb->RemoteAddress, Port);
}

/* The socket stays writable, and the next datagram goes out */
static VOID
RefusedDatagram(PCALL Call, PTEST_SOCKET Socket, NTSTATUS Status)
{
    const ULONG Before = Socket->Datagrams;
    TA_IP_ADDRESS Address;

    HOST_CHECK(Ended(Call, Status, 0) && Socket->Datagrams == Before && Events(Socket) == AFD_EVENT_SEND);
    SetAddress(&Address, 7);
    Call->Buffers[0] = Text(8, "next");
    SendTo(Call, Socket, &Address, 1, 0, NULL, 0);
    HOST_CHECK(Ended(Call, STATUS_SUCCESS, 4) && Socket->Datagrams == Before + 1 && Socket->SentPort == 7 && SentIs(Socket, "next"));
}

static VOID
Datagrams(VOID)
{
    static CHAR Long[0x18000];
    PTEST_SOCKET Socket = DatagramSocket();
    TA_IP_ADDRESS Address;
    ULONG Index, Fail;
    CALL Call;

    SetAddress(&Address, 5);
    for (Index = 0; Index < 2 * ARRAYSIZE(Kinds); Index++)
    {
        MovePages = Index >= ARRAYSIZE(Kinds);
        Call.Buffers[0] = Text(0, "one");
        SendTo(&Call, Socket, &Address, 1, Kinds[Index % ARRAYSIZE(Kinds)], NULL, 0);
        HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 3) && SentIs(Socket, "one") && Socket->SentPort == 5 && !Socket->SentControlLength);
        Call.Buffers[0] = Text(0, "one");
        Call.Buffers[1] = (AFD_WSABUF){ 0, (PCHAR)8 };
        Call.Buffers[2] = Text(1, "two");
        SendTo(&Call, Socket, &Address, 3, Kinds[Index % ARRAYSIZE(Kinds)], NULL, 0);
        HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 6) && SentIs(Socket, "onetwo"));
        MovePages = FALSE;
        Call.Buffers[0] = (AFD_WSABUF){ 0, NULL };
        SendTo(&Call, Socket, &Address, 1, Kinds[Index % ARRAYSIZE(Kinds)], NULL, 0);
        HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 0) && Socket->SentLength == 0);
        HOST_CHECK(Socket->Datagrams == 3 * (Index + 1) && Events(Socket) == AFD_EVENT_SEND);
    }

    BadPage = Memory[9];
    for (Index = 0; Index < 2; Index++)
    {
        Call.Buffers[0] = (AFD_WSABUF){ 4, Index ? BadPage : NULL };
        SendTo(&Call, Socket, &Address, 1, 0, NULL, 0);
        RefusedDatagram(&Call, Socket, STATUS_ACCESS_VIOLATION);
        Call.Buffers[0] = Text(0, "good");
        Call.Buffers[1] = (AFD_WSABUF){ 4, Index ? BadPage : NULL };
        SendTo(&Call, Socket, &Address, 2, 0, NULL, 0);
        RefusedDatagram(&Call, Socket, STATUS_ACCESS_VIOLATION);
    }
    BadPage = NULL;
    Call.Buffers[0] = Text(0, "good");
    SendTo(&Call, Socket, (PTA_IP_ADDRESS)0x10, 1, 0, NULL, 0);
    RefusedDatagram(&Call, Socket, STATUS_ACCESS_VIOLATION);
    SendTo(&Call, Socket, &Address, 1, 0, NULL, 16);
    RefusedDatagram(&Call, Socket, STATUS_ACCESS_VIOLATION);
    SendTo(&Call, Socket, &Address, 1, 0, (PVOID)0x10, 16);
    RefusedDatagram(&Call, Socket, STATUS_ACCESS_VIOLATION);
    SendTo(&Call, Socket, &Address, 1, 0, Memory[1], -1);
    RefusedDatagram(&Call, Socket, STATUS_INVALID_PARAMETER);
    SendTo(&Call, Socket, &Address, 0, 0, NULL, 0);
    RefusedDatagram(&Call, Socket, STATUS_INVALID_PARAMETER);
    SendTo(&Call, Socket, NULL, 1, 0, NULL, 0);
    RefusedDatagram(&Call, Socket, STATUS_INVALID_PARAMETER);
    SendTo(&Call, Socket, NULL, 1, 0, (PVOID)0x10, 16);
    RefusedDatagram(&Call, Socket, STATUS_ACCESS_VIOLATION);
    Address.Address[0].AddressType = 0x7777;
    SendTo(&Call, Socket, &Address, 1, 0, NULL, 0);
    RefusedDatagram(&Call, Socket, STATUS_INVALID_PARAMETER);
    SetAddress(&Address, 5);

    /* Nothing that is this long fits into a datagram. A single buffer is left to the transport */
    Call.Buffers[0] = Call.Buffers[1] = (AFD_WSABUF){ 0x8000, Long };
    SendTo(&Call, Socket, &Address, 2, 0, NULL, 0);
    RefusedDatagram(&Call, Socket, STATUS_BUFFER_OVERFLOW);
    Socket->SendStatus = STATUS_INVALID_BUFFER_SIZE;
    Call.Buffers[0] = (AFD_WSABUF){ sizeof(Long), Long };
    SendTo(&Call, Socket, &Address, 1, 0, NULL, 0);
    Socket->SendStatus = STATUS_SUCCESS;
    RefusedDatagram(&Call, Socket, STATUS_INVALID_BUFFER_SIZE);

    for (Fail = 1; ; Fail++)
    {
        Call.Buffers[0] = Text(0, "one");
        Call.Buffers[1] = Text(1, "two");
        HostPoolFailAfter = Fail;
        SendTo(&Call, Socket, &Address, 2, 0, NULL, 0);
        if (HostPoolFailAfter != -1)
            break;
        HOST_CHECK(Call.Io.Status == STATUS_INSUFFICIENT_RESOURCES || Call.Io.Status == STATUS_NO_MEMORY);
        RefusedDatagram(&Call, Socket, Call.Io.Status);
    }
    HostPoolFailAfter = -1;
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 6) && Fail > 7);

    /* To the peer of a connected socket, with every kind of request */
    ConnectDatagrams(Socket, 9);
    Send(&Call, Socket, "peer", 4, 0, 0);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 4) && SentIs(Socket, "peer") && Socket->SentPort == 9);
    Call.Buffers[0] = Text(0, "file");
    Submit(&Call, Socket, IRP_MJ_WRITE, 0, 4);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 4) && SentIs(Socket, "file") && Socket->SentPort == 9);
    SendTo(&Call, Socket, NULL, 1, 0, NULL, 0);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 4) && SentIs(Socket, "file") && Socket->SentPort == 9);
    SendTo(&Call, Socket, &Address, 1, 0, NULL, 0);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 4) && Socket->SentPort == 5);
    Send(&Call, Socket, NULL, 4, 0, 0);
    RefusedDatagram(&Call, Socket, STATUS_ACCESS_VIOLATION);

    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS);
    Send(&Call, Socket, NULL, 4, 0, 0);
    HOST_CHECK(Ended(&Call, STATUS_END_OF_FILE, 0));
    Call.Buffers[0] = (AFD_WSABUF){ 4, NULL };
    SendTo(&Call, Socket, &Address, 1, 0, NULL, 0);
    HOST_CHECK(Ended(&Call, STATUS_END_OF_FILE, 0));
    CloseSocket(Socket);

    /* The first datagram binds the socket */
    Socket = NewSocket(AFD_ENDPOINT_CONNECTIONLESS | AFD_ENDPOINT_MESSAGE_ORIENTED);
    Binding = Socket;
    Call.Buffers[0] = Text(0, "first");
    SendTo(&Call, Socket, &Address, 1, 0, NULL, 0);
    Binding = NULL;
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 5) && SentIs(Socket, "first") && Socket->Fcb->SharedData.State == AFD_STATE_BOUND);
    CloseSocket(Socket);

    /* A stream has no receivers */
    Socket = ConnectedSocket(0);
    SendTo(&Call, Socket, &Address, 1, 0, NULL, 0);
    HOST_CHECK(Ended(&Call, STATUS_INVALID_PARAMETER, 0));
    CloseSocket(Socket);
}

static TA_IP_ADDRESS Changing;

static VOID
ChangeType(const VOID *Address, SIZE_T Length)
{
    if (Address == &Changing && Length >= sizeof(Changing))
        Changing.Address[0].AddressType = TDI_ADDRESS_TYPE_IP6;
}

/* Another thread writes to the address while the driver reads it */
static VOID
ChangingReceiver(VOID)
{
    PTEST_SOCKET Socket = DatagramSocket();
    CALL Call;

    SetAddress(&Changing, 5);
    Call.Buffers[0] = Text(0, "data");
    OnProbe = ChangeType;
    SendTo(&Call, Socket, &Changing, 1, 0, NULL, 0);
    OnProbe = NULL;
    HOST_CHECK(Changing.Address[0].AddressType == TDI_ADDRESS_TYPE_IP6);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 4) && Socket->SentPort == 5);

    /* Lengths that lead behind the address */
    SetAddress(&Changing, 5);
    Changing.TAAddressCount = 2;
    Changing.Address[0].AddressLength = 0xfff0;
    SendTo(&Call, Socket, &Changing, 1, 0, NULL, 0);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 4) && Socket->SentPort == 5);
    CloseSocket(Socket);
}

static ULONG
AddControl(PUCHAR Control, ULONG Offset, LONG Level, LONG Type, const VOID *Data, ULONG Length)
{
    PTDI_CMSGHDR Header = (PTDI_CMSGHDR)(Control + Offset);

    TDI_INIT_CMSGHDR(Header, Level, Type, Length);
    RtlCopyMemory(TDI_CMSG_DATA(Header), Data, Length);
    return Offset + (ULONG)TDI_CMSG_SPACE(Length);
}

static VOID
ControlData(VOID)
{
    PTEST_SOCKET Socket = DatagramSocket();
    UCHAR Control[128] __attribute__((aligned(16))) = { 0 }, Kept[128] __attribute__((aligned(16))) = { 0 };
    const ULONG Info[2] = { 0x0100007f, 3 };
    ULONG Length, KeptLength;
    TA_IP_ADDRESS Address;
    CALL Call;

    SetAddress(&Address, 5);
    KeptLength = AddControl(Kept, 0, IPPROTO_IP, IP_TTL, "\1\0\0", 4);
    Length = AddControl(Control, 0, IPPROTO_IP, IP_TTL, "\1\0\0", 4);
    Length = AddControl(Control, Length, IPPROTO_IP, IP_PKTINFO, Info, sizeof(Info));
    Call.Buffers[0] = Text(0, "data");
    SendTo(&Call, Socket, &Address, 1, 0, Control, Length);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 4) && Socket->SentControlLength == Length && !memcmp(Socket->SentControl, Control, Length));

    /* The peer of a connected socket has its interface already */
    ConnectDatagrams(Socket, 9);
    SendTo(&Call, Socket, NULL, 1, 0, Control, Length);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 4) && Socket->SentPort == 9);
    HOST_CHECK(Socket->SentControlLength == KeptLength && !memcmp(Socket->SentControl, Kept, KeptLength));

    /* An element that is longer than the rest, or shorter than its header */
    ((PTDI_CMSGHDR)Control)->cmsg_len = Length + 1;
    SendTo(&Call, Socket, &Address, 1, AFD_OVERLAPPED, Control, Length);
    HOST_CHECK(Call.Returned == STATUS_PENDING);
    RefusedDatagram(&Call, Socket, STATUS_INVALID_PARAMETER);
    ((PTDI_CMSGHDR)Control)->cmsg_len = TDI_CMSG_LEN(0) - 1;
    SendTo(&Call, Socket, &Address, 1, 0, Control, Length);
    RefusedDatagram(&Call, Socket, STATUS_INVALID_PARAMETER);
    ((PTDI_CMSGHDR)Control)->cmsg_len = (SIZE_T)-1;
    SendTo(&Call, Socket, &Address, 1, 0, Control, Length);
    RefusedDatagram(&Call, Socket, STATUS_INVALID_PARAMETER);
    CloseSocket(Socket);
}

/* As a 32-bit program does it */
static VOID
Requests32(VOID)
{
    static struct { ULONG Length, Buffer; } Buffers[2];
    static struct { ULONG Buffers, Count, AfdFlags, TdiFlags; } Stream;
    static struct
    {
        ULONG Buffers, Count, AfdFlags, Request[5];
        LONG DataLength;
        ULONG Data;
        LONG ControlLength;
        ULONG Control;
        LONG AddressLength;
        ULONG Address;
    } Datagram;
    static ULONG Control[8] = { 16, IPPROTO_IP, IP_TTL, 1, 13, IPPROTO_IP, 77, 9 };
    static TA_IP_ADDRESS Address;
    UCHAR Expected[128] __attribute__((aligned(16))) = { 0 };
    PTEST_SOCKET Socket = ConnectedSocket(0);
    ULONG Length;
    CALL Call;

    strcpy(Memory[0], "thirty");
    strcpy(Memory[1], "two");
    Buffers[0].Length = 6;
    Buffers[0].Buffer = PtrToUlong(Memory[0]);
    Buffers[1].Length = 3;
    Buffers[1].Buffer = PtrToUlong(Memory[1]);
    Stream.Buffers = Datagram.Buffers = PtrToUlong(Buffers);
    Stream.Count = Datagram.Count = 2;
    RtlCopyMemory(&Call.Request, &Stream, sizeof(Stream));
    Caller32 = TRUE;
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SEND, sizeof(Stream));
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 9) && SentIs(Socket, "thirtytwo"));
    HOST_CHECK(Fast(IOCTL_AFD_SEND, TRUE, &Call, Socket, sizeof(Stream)) == FALSE);
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SEND, sizeof(Stream) - 1);
    HOST_CHECK(Ended(&Call, STATUS_INVALID_PARAMETER, 0));
    Buffers[1].Buffer = 0;
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SEND, sizeof(Stream));
    HOST_CHECK(Ended(&Call, STATUS_ACCESS_VIOLATION, 0) && Socket->SentLength == 9);
    Buffers[1].Buffer = PtrToUlong(Memory[1]);
    CloseSocket(Socket);

    Socket = DatagramSocket();
    SetAddress(&Address, 5);
    Datagram.Address = PtrToUlong(&Address);
    Datagram.AddressLength = sizeof(Address);
    Datagram.Control = PtrToUlong(Control);
    Datagram.ControlLength = sizeof(Control);
    RtlCopyMemory(&Call.Request, &Datagram, sizeof(Datagram));
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SEND_DATAGRAM, sizeof(Datagram));
    Length = AddControl(Expected, 0, IPPROTO_IP, IP_TTL, "\1\0\0", 4);
    Length = AddControl(Expected, Length, IPPROTO_IP, 77, "\11", 1);
    HOST_CHECK(Ended(&Call, STATUS_SUCCESS, 9) && SentIs(Socket, "thirtytwo") && Socket->SentPort == 5);
    HOST_CHECK(Socket->SentControlLength == Length && !memcmp(Socket->SentControl, Expected, Length));
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SEND_DATAGRAM, sizeof(Datagram) - 1);
    HOST_CHECK(Ended(&Call, STATUS_INVALID_PARAMETER, 0));
    Caller32 = FALSE;
    CloseSocket(Socket);
}

VOID
TestSending(VOID)
{
    ULONG Start;

    Gathering();
    BadBuffers();
    OrderOfChecks();
    FillingTheWindow();
    ToldOfRoom();
    UrgentSends();
    RestBehindClose();
    NoRoomBehindEnd();
    for (Start = 1; Start <= 100; Start++)
        RandomSends(Start);
    CancelledSends();
    WithoutMemory();
    TransportErrors(STATUS_CONNECTION_RESET, STATUS_CONNECTION_RESET);
    TransportErrors(STATUS_CANCELLED, STATUS_CONNECTION_ABORTED);
    Writing();
    FastSends();
    Datagrams();
    ChangingReceiver();
    ControlData();
    Requests32();
}
