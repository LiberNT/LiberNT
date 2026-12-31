/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Receiving from a stream: buffers, order, flags, the receive window and lack of memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"

#define MOST_CALLS 4

static ULONG Seed = 1;

static ULONG
Random(ULONG Limit)
{
    Seed = Seed * 1103515245 + 12345;
    return (Seed >> 8) % Limit;
}

static CHAR
ByteAt(ULONG Position)
{
    return (CHAR)(Position * 7 + (Position >> 8) * 13);
}

static VOID
ArriveBytes(PTEST_SOCKET Socket, PULONG Sent, ULONG Length)
{
    static CHAR Data[0x4000];
    ULONG Index;

    for (Index = 0; Index < Length; Index++)
        Data[Index] = ByteAt(*Sent + Index);
    *Sent += Length;
    Arrive(Socket, Data, Length);
}

static VOID
Scattering(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CHAR A[4] = "...", B[4] = "...", C[8] = ".......";
    CALL Call;

    Arrive(Socket, "abcdefgh", 8);
    HOST_CHECK(Unread(Socket) == 8);
    Call.Buffers[0] = (AFD_WSABUF){ 3, A };
    Call.Buffers[1] = (AFD_WSABUF){ 0, B };
    Call.Buffers[2] = (AFD_WSABUF){ 2, B };
    Call.Buffers[3] = (AFD_WSABUF){ 7, C };
    ReceiveBuffers(&Call, Socket, 4, 0, TDI_RECEIVE_NORMAL);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 8);
    HOST_CHECK(!memcmp(A, "abc", 4) && !memcmp(B, "de.", 4) && !memcmp(C, "fgh....", 8));

    /* The same buffers while nothing is there */
    ReceiveBuffers(&Call, Socket, 4, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    HOST_CHECK(IsWaiting(&Call));
    Arrive(Socket, "1234", 4);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 4);
    HOST_CHECK(!memcmp(A, "123", 4) && !memcmp(B, "4e.", 4) && !memcmp(C, "fgh....", 8));

    /* A receive without room waits for data and leaves it there */
    Receive(&Call, Socket, C, 0, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    HOST_CHECK(IsWaiting(&Call));
    Arrive(Socket, "xy", 2);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 0);
    HOST_CHECK(Get(Socket, C, 0, TDI_RECEIVE_NORMAL) == 0);
    HOST_CHECK(Unread(Socket) == 2);

    /* ReadFile */
    Call.Buffers[0].buf = C;
    Submit(&Call, Socket, IRP_MJ_READ, 0, 1);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 1 && C[0] == 'x');
    HOST_CHECK(Unread(Socket) == 1);
    CloseSocket(Socket);
}

static VOID
Refusals(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0), Fresh = NewSocket(0);
    CHAR Data[8];
    CALL Call;

    HOST_CHECK(Get(Fresh, Data, 1, TDI_RECEIVE_NORMAL) == STATUS_INVALID_CONNECTION);
    CloseSocket(Fresh);

    Arrive(Socket, "abc", 3);
    BadPage = Data + 4;
    Call.Buffers[0] = (AFD_WSABUF){ 2, Data };
    Call.Buffers[1] = (AFD_WSABUF){ 2, BadPage };
    ReceiveBuffers(&Call, Socket, 2, 0, TDI_RECEIVE_NORMAL);
    HOST_CHECK(Done(&Call) == STATUS_ACCESS_VIOLATION);
    BadPage = NULL;
    ReceiveBuffers(&Call, Socket, 0, 0, TDI_RECEIVE_NORMAL);
    HOST_CHECK(Done(&Call) == STATUS_INVALID_PARAMETER);
    Call.Request.Stream.BufferCount = 1;
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_RECV, sizeof(AFD_RECV_INFO) - 1);
    HOST_CHECK(Done(&Call) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Unread(Socket) == 3);

    HOST_CHECK(Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == 3);
    HOST_CHECK(Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == STATUS_CANT_WAIT);

    /* A socket that does not block refuses to wait unless the program lets the system wait */
    SetSocket(Socket, AFD_INFO_BLOCKING_MODE, TRUE);
    Receive(&Call, Socket, Data, 1, 0, TDI_RECEIVE_NORMAL);
    HOST_CHECK(Done(&Call) == STATUS_CANT_WAIT);
    Receive(&Call, Socket, Data, 1, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    HOST_CHECK(IsWaiting(&Call));
    Cancel(&Call);
    HOST_CHECK(Done(&Call) == STATUS_CANCELLED && Call.Io.Information == 0);
    CloseSocket(Socket);
}

static VOID
Order(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CHAR Data[4][16] = { "" };
    CALL Calls[4];
    ULONG Index;

    for (Index = 0; Index < 3; Index++)
        Receive(&Calls[Index], Socket, Data[Index], 4, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    HOST_CHECK(Get(Socket, Data[3], 1, TDI_RECEIVE_NORMAL) == STATUS_CANT_WAIT);
    Arrive(Socket, "abcdef", 6);
    HOST_CHECK(Done(&Calls[0]) == STATUS_SUCCESS && Calls[0].Io.Information == 4 && !memcmp(Data[0], "abcd", 5));
    HOST_CHECK(Done(&Calls[1]) == STATUS_SUCCESS && Calls[1].Io.Information == 2 && !memcmp(Data[1], "ef", 3));
    HOST_CHECK(IsWaiting(&Calls[2]) && !(Events(Socket) & AFD_EVENT_RECEIVE));
    Cancel(&Calls[2]);
    HOST_CHECK(Done(&Calls[2]) == STATUS_CANCELLED);

    /* Looks at the same data, then the receive that takes it */
    Receive(&Calls[0], Socket, Data[0], 10, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL | TDI_RECEIVE_PEEK);
    Receive(&Calls[1], Socket, Data[1], 10, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL | TDI_RECEIVE_PEEK);
    Receive(&Calls[2], Socket, Data[2], 3, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    Arrive(Socket, "vwxyz", 5);
    HOST_CHECK(Done(&Calls[0]) == STATUS_SUCCESS && Calls[0].Io.Information == 5 && !memcmp(Data[0], "vwxyz", 6));
    HOST_CHECK(Done(&Calls[1]) == STATUS_SUCCESS && Calls[1].Io.Information == 5 && !memcmp(Data[1], "vwxyz", 6));
    HOST_CHECK(Done(&Calls[2]) == STATUS_SUCCESS && Calls[2].Io.Information == 3 && !memcmp(Data[2], "vwx", 4));
    HOST_CHECK(Unread(Socket) == 2 && (Events(Socket) & AFD_EVENT_RECEIVE));
    HOST_CHECK(Get(Socket, Data[0], 10, TDI_RECEIVE_NORMAL | TDI_RECEIVE_PEEK) == 2 && Unread(Socket) == 2);
    Receive(&Calls[0], Socket, Data[0], 10, AFD_WAITALL, TDI_RECEIVE_NORMAL | TDI_RECEIVE_PEEK);
    HOST_CHECK(Done(&Calls[0]) == STATUS_SUCCESS && Calls[0].Io.Information == 2 && Unread(Socket) == 2);
    HOST_CHECK(Get(Socket, Data[0], 10, TDI_RECEIVE_NORMAL) == 2 && !(Events(Socket) & AFD_EVENT_RECEIVE));
    CloseSocket(Socket);
}

/* An accept that wants data comes before the receives */
static VOID
AcceptData(VOID)
{
    CHAR A[4 + REMOTE_ROOM] = "", B[8] = "";
    PTEST_SOCKET Socket, Connection;
    CALL First, Second;

    Socket = AcceptingSocket(&First, A, 4, "", &Connection);
    Receive(&Second, Socket, B, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    HOST_CHECK(IsWaiting(&First) && IsWaiting(&Second));
    Arrive(Connection, "abcdef", 6);
    HOST_CHECK(Done(&First) == STATUS_SUCCESS && First.Io.Information == 4 && !memcmp(A, "abcd", 4));
    HOST_CHECK(Done(&Second) == STATUS_SUCCESS && Second.Io.Information == 2 && !strcmp(B, "ef"));
    CloseSocket(Socket);

    Socket = AcceptingSocket(&First, A, 4, "xy", &Connection);
    HOST_CHECK(Done(&First) == STATUS_SUCCESS && First.Io.Information == 2 && !memcmp(A, "xycd", 4));
    HOST_CHECK(!Unread(Socket) && !(Events(Socket) & AFD_EVENT_RECEIVE));
    CloseSocket(Socket);

    /* The connection stays */
    Socket = AcceptingSocket(&First, A, 4, "", &Connection);
    Cancel(&First);
    HOST_CHECK(Done(&First) == STATUS_CANCELLED);
    Arrive(Connection, "abc", 3);
    HOST_CHECK(Get(Socket, B, 8, TDI_RECEIVE_NORMAL) == 3);
    CloseSocket(Socket);
}

static VOID
WholeAmounts(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CHAR A[16] = "", B[16] = "";
    CALL First, Second;

    Receive(&First, Socket, A, 10, AFD_OVERLAPPED | AFD_WAITALL, TDI_RECEIVE_NORMAL);
    Receive(&Second, Socket, B, 10, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    Arrive(Socket, "abcde", 5);
    HOST_CHECK(IsWaiting(&First) && IsWaiting(&Second) && !Unread(Socket) && !(Events(Socket) & AFD_EVENT_RECEIVE));
    Arrive(Socket, "fghijKLM", 8);
    HOST_CHECK(Done(&First) == STATUS_SUCCESS && First.Io.Information == 10 && !strcmp(A, "abcdefghij"));
    HOST_CHECK(Done(&Second) == STATUS_SUCCESS && Second.Io.Information == 3 && !strcmp(B, "KLM"));

    /* Over several buffers, the first part being there already */
    Arrive(Socket, "123", 3);
    First.Buffers[0] = (AFD_WSABUF){ 2, A };
    First.Buffers[1] = (AFD_WSABUF){ 2, A + 4 };
    First.Buffers[2] = (AFD_WSABUF){ 3, A + 8 };
    ReceiveBuffers(&First, Socket, 3, AFD_WAITALL, TDI_RECEIVE_NORMAL);
    HOST_CHECK(IsWaiting(&First));
    Arrive(Socket, "45", 2);
    HOST_CHECK(IsWaiting(&First));
    Arrive(Socket, "678", 3);
    HOST_CHECK(Done(&First) == STATUS_SUCCESS && First.Io.Information == 7);
    HOST_CHECK(!memcmp(A, "12", 2) && !memcmp(A + 4, "34", 2) && !memcmp(A + 8, "567", 3) && Unread(Socket) == 1);
    CloseSocket(Socket);
}

/* The cancel routine of a receive has been taken but waits for the socket, while data comes */
static VOID
CancelMeanwhile(ULONG AfdFlags, ULONG TdiFlags)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CHAR A[8] = "", B[8] = "";
    PDRIVER_CANCEL Routine;
    CALL First, Second;

    Receive(&First, Socket, A, 4, AFD_OVERLAPPED | AfdFlags, TdiFlags);
    Receive(&Second, Socket, B, 4, AFD_OVERLAPPED, TdiFlags);
    First.Irp->Cancel = TRUE;
    Routine = IoSetCancelRoutine(First.Irp, NULL);
    HOST_CHECK(Routine != NULL);
    if (TdiFlags & TDI_RECEIVE_EXPEDITED)
        ArriveUrgent(Socket, 'a');
    else
        Arrive(Socket, "a", 1);
    HOST_CHECK(IsWaiting(&First));
    HOST_CHECK(NT_SUCCESS(Done(&Second)) && Second.Io.Information == 1 && !strcmp(B, "a"));
    IoAcquireCancelSpinLock(&First.Irp->CancelIrql);
    Routine(Afd, First.Irp);
    HOST_CHECK(Done(&First) == STATUS_CANCELLED && First.Io.Information == 0 && !A[0]);
    CloseSocket(Socket);
}

static VOID
Cancelling(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CHAR A[8] = "";
    CALL Call;

    /* What an overlapped receive for a whole amount has got is not taken away by cancelling it */
    Receive(&Call, Socket, A, 8, AFD_OVERLAPPED | AFD_WAITALL, TDI_RECEIVE_NORMAL);
    Arrive(Socket, "hello", 5);
    Cancel(&Call);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 5 && !strcmp(A, "hello"));

    /* A caller that waits for it learns nothing of the part */
    Receive(&Call, Socket, A, 8, AFD_WAITALL, TDI_RECEIVE_NORMAL);
    Arrive(Socket, "HELLO", 5);
    Cancel(&Call);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 0 && !strcmp(A, "HELLO") && Unread(Socket) == 0);
    Receive(&Call, Socket, A, 8, AFD_WAITALL, TDI_RECEIVE_NORMAL);
    Cancel(&Call);
    HOST_CHECK(Done(&Call) == STATUS_CANCELLED && Call.Io.Information == 0);

    CancelledBefore = TRUE;
    Receive(&Call, Socket, A, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    CancelledBefore = FALSE;
    HOST_CHECK(Done(&Call) == STATUS_CANCELLED);
    Arrive(Socket, "abc", 3);
    HOST_CHECK(Unread(Socket) == 3);
    CloseSocket(Socket);
    CancelMeanwhile(0, TDI_RECEIVE_NORMAL);
    CancelMeanwhile(AFD_WAITALL, TDI_RECEIVE_NORMAL);
    CancelMeanwhile(0, TDI_RECEIVE_EXPEDITED);
}

/* A receive that is made while an older one completes comes behind those that wait */
static LONG Nested;
static CHAR NestedData[8];

static NTSTATUS NTAPI
ReceiveAgain(PDEVICE_OBJECT Device, PIRP Irp, PVOID Context)
{
    Nested = Get(Context, NestedData, 2, TDI_RECEIVE_NORMAL);
    return STATUS_SUCCESS;
}

static VOID
Reentered(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CHAR A[8] = "", B[8] = "";
    CALL First, Second;

    OnCompletion = ReceiveAgain;
    Receive(&First, Socket, A, 2, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    Receive(&Second, Socket, B, 2, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    Arrive(Socket, "abcdef", 6);
    HOST_CHECK(Done(&First) == STATUS_SUCCESS && !strcmp(A, "ab") && Done(&Second) == STATUS_SUCCESS && !strcmp(B, "cd"));
    HOST_CHECK(Nested == STATUS_CANT_WAIT && Unread(Socket) == 2);

    OnCompletion = ReceiveAgain;
    Receive(&First, Socket, A, 1, 0, TDI_RECEIVE_NORMAL);
    HOST_CHECK(Done(&First) == STATUS_SUCCESS && !strcmp(A, "eb") && Nested == 1 && NestedData[0] == 'f' && !Unread(Socket));

    OnCompletion = ReceiveAgain;
    Receive(&First, Socket, A, 2, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    Arrive(Socket, "1234567", 7);
    HOST_CHECK(Done(&First) == STATUS_SUCCESS && !strcmp(A, "12") && Nested == 2 && !strcmp(NestedData, "34") && Unread(Socket) == 3);
    HOST_CHECK(Events(Socket) & AFD_EVENT_RECEIVE);
    CloseSocket(Socket);
}

/* More than the window holds, while the transport has all of it */
static VOID
LargeAmount(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(16);
    ULONG Sent = 0, Index;
    CHAR Data[100], Rest[8];
    CALL First, Second;
    BOOLEAN Fine = TRUE;

    ArriveBytes(Socket, &Sent, 60);
    Receive(&First, Socket, Data, sizeof(Data), AFD_OVERLAPPED | AFD_WAITALL, TDI_RECEIVE_NORMAL);
    Receive(&Second, Socket, Rest, sizeof(Rest), AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    HOST_CHECK(IsWaiting(&First) && Unread(Socket) == 0);
    ArriveBytes(Socket, &Sent, 44);
    HOST_CHECK(Done(&First) == STATUS_SUCCESS && First.Io.Information == sizeof(Data));
    HOST_CHECK(Done(&Second) == STATUS_SUCCESS && Second.Io.Information == 4);
    for (Index = 0; Index < sizeof(Data); Index++)
        Fine = Fine && Data[Index] == ByteAt(Index);
    HOST_CHECK(Fine && Rest[0] == ByteAt(100) && Rest[3] == ByteAt(103));
    CloseSocket(Socket);
}

/* A full window is filled again when half of it is free, so that small receives do not move it each time */
static VOID
FullWindow(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(16);
    ULONG Sent = 0, Position = 0, Index, Receives;
    CHAR Data[64];
    LONG Length;

    HOST_CHECK(Socket->Receives == 1 && Socket->LongestReceive == 16);
    ArriveBytes(Socket, &Sent, 50);
    HOST_CHECK(Unread(Socket) == 16 && Socket->Tail - Socket->Head == 34);
    Receives = Socket->Receives;
    for (Index = 0; Index < 7; Index++)
        HOST_CHECK(Get(Socket, Data, 1, TDI_RECEIVE_NORMAL) == 1 && Data[0] == ByteAt(Position++));
    HOST_CHECK(Unread(Socket) == 9 && Socket->Receives == Receives);
    HOST_CHECK(Get(Socket, Data, 1, TDI_RECEIVE_NORMAL) == 1 && Data[0] == ByteAt(Position++));
    HOST_CHECK(Unread(Socket) == 16 && Socket->Receives == Receives + 1 && Socket->Tail - Socket->Head == 26);
    while ((Length = Get(Socket, Data, sizeof(Data), TDI_RECEIVE_NORMAL)) > 0)
    {
        HOST_CHECK(Length <= 16);
        for (Index = 0; Index < (ULONG)Length; Index++)
            HOST_CHECK(Data[Index] == ByteAt(Position++));
    }
    HOST_CHECK(Length == STATUS_CANT_WAIT && Position == Sent && Socket->Waiting);
    CloseSocket(Socket);
}

/* Programs with any mixture of receives get the bytes of the peer once and in order */
static VOID
Mixture(ULONG Start, ULONG Rounds, BOOLEAN Whole)
{
    static CHAR Space[MOST_CALLS + 1][4][600];
    PTEST_SOCKET Socket;
    CALL Calls[MOST_CALLS + 1];
    ULONG Wanted[MOST_CALLS + 1], Flags[MOST_CALLS + 1], Tdi[MOST_CALLS + 1];
    ULONG Count = 0, Sent = 0, Got = 0, Round, Index, Slot, Buffers, Position, Length, Part, Left;
    ULONG Order[MOST_CALLS + 1];
    BOOLEAN Fast, Fine;

    Seed = Start;
    Socket = ConnectedSocket(Random(3) ? 1 + Random(700) : 0);
    for (Round = 0; Round < Rounds && !HostCheckFailures; Round++)
    {
        Fast = FALSE;
        switch (Random(6))
        {
            case 0:
            case 1:
                if (Socket->Tail - Socket->Head < 0x4000 && Socket->Tail < QUEUE_SIZE - 0x1000)
                    ArriveBytes(Socket, &Sent, 1 + Random(Random(2) ? 20 : 1200));
                break;
            case 2:
                if (!Random(8))
                    SetSocket(Socket, AFD_INFO_RECEIVE_WINDOW_SIZE, 1 + Random(900));
                else if (Count && Flags[Order[Count - 1]] != (AFD_OVERLAPPED | AFD_WAITALL))
                {
                    Cancel(&Calls[Order[--Count]]);
                    HOST_CHECK(Done(&Calls[Order[Count]]) == STATUS_CANCELLED);
                    Calls[Order[Count]].Socket = NULL;
                }
                break;
            default:
                if (Count == MOST_CALLS)
                    break;
                for (Slot = 0, Index = 0; Index < Count; Index++)
                    if (Order[Index] == Slot)
                        Slot++, Index = (ULONG)-1;
                Buffers = 1 + Random(4);
                for (Index = Wanted[Slot] = 0; Index < Buffers; Index++)
                {
                    Calls[Slot].Buffers[Index] = (AFD_WSABUF){ Random(5) ? 1 + Random(Random(2) ? 8 : 600) : 0, Space[Slot][Index] };
                    Wanted[Slot] += Calls[Slot].Buffers[Index].len;
                }
                Tdi[Slot] = TDI_RECEIVE_NORMAL | (Random(6) ? 0 : TDI_RECEIVE_PEEK);
                Flags[Slot] = Random(3) ? AFD_OVERLAPPED : AFD_IMMEDIATE;
                if (Flags[Slot] == AFD_OVERLAPPED && !(Tdi[Slot] & TDI_RECEIVE_PEEK) && Whole && !Random(3))
                    Flags[Slot] |= AFD_WAITALL;
                Fast = FastReceive(&Calls[Slot], Socket, Buffers, Flags[Slot], Tdi[Slot]);
                if (Fast)
                {
                    HOST_CHECK(!Count && Flags[Slot] == AFD_IMMEDIATE && Tdi[Slot] == TDI_RECEIVE_NORMAL);
                    HOST_CHECK(Calls[Slot].Io.Status == STATUS_SUCCESS && Calls[Slot].Io.Information);
                }
                else
                {
                    ReceiveBuffers(&Calls[Slot], Socket, Buffers, Flags[Slot], Tdi[Slot]);
                }
                if (!Fast && Calls[Slot].Io.Status == STATUS_CANT_WAIT)
                {
                    HOST_CHECK(Flags[Slot] == AFD_IMMEDIATE && (Count || Got == Sent));
                    Done(&Calls[Slot]);
                    break;
                }
                HOST_CHECK(Flags[Slot] != AFD_IMMEDIATE || !IsWaiting(&Calls[Slot]));
                Order[Count++] = Slot;
                break;
        }

        /* Whatever came back did so from the oldest on */
        while (Count && !IsWaiting(&Calls[Order[0]]))
        {
            Slot = Order[0];
            Count--;
            RtlMoveMemory(Order, Order + 1, Count * sizeof(Order[0]));
            if (!Fast || Count)
                HOST_CHECK(Done(&Calls[Slot]) == STATUS_SUCCESS);
            Length = (ULONG)Calls[Slot].Io.Information;
            HOST_CHECK(Flags[Slot] & AFD_WAITALL ? Length == Wanted[Slot] : Length <= Wanted[Slot] && (Length || !Wanted[Slot]));
            Position = Got;
            Fine = TRUE;
            for (Index = 0, Left = Length; Left && Fine; Index++)
            {
                for (Part = 0; Part < Calls[Slot].Buffers[Index].len && Left; Part++, Left--)
                    Fine = Fine && Calls[Slot].Buffers[Index].buf[Part] == ByteAt(Position++);
            }
            HOST_CHECK_MSG(Fine, "start %u, round %u: wrong bytes at %u", Start, Round, Got);
            if (!(Tdi[Slot] & TDI_RECEIVE_PEEK))
                Got += Length;
        }
        for (Index = 0; Index < Count; Index++)
            HOST_CHECK_MSG(IsWaiting(&Calls[Order[Index]]), "start %u, round %u: overtaken", Start, Round);

        Length = Unread(Socket);
        HOST_CHECK(!Count || !Length);
        HOST_CHECK(Length <= Sent - Got && (Length || Count || Got == Sent));
        HOST_CHECK(!!(Events(Socket) & AFD_EVENT_RECEIVE) == (Length != 0));
        HOST_CHECK(Socket->Waiting || Length);
    }
    while (Count)
    {
        Cancel(&Calls[Order[--Count]]);
        Done(&Calls[Order[Count]]);
    }
    CloseSocket(Socket);
}

/* Every allocation of a receive fails once: the call says so, or it is served, and no byte is lost */
static VOID
NoMemory(VOID)
{
    ULONG Index, Waits;
    LONG Fail;
    CHAR Data[16];
    CALL Call;

    for (Waits = 0; Waits < 2; Waits++)
    {
        for (Fail = 0; Fail < 14; Fail++)
        {
            PTEST_SOCKET Socket = ConnectedSocket(4);

            if (!Waits)
                Arrive(Socket, "abcdefgh", 8);
            HostPoolFailAfter = Fail + 1;
            Receive(&Call, Socket, Data, 4, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
            if (Waits)
                Arrive(Socket, "abcdefgh", 8);
            HostPoolFailAfter = -1;
            HOST_CHECK(!IsWaiting(&Call));
            Index = 0;
            if (NT_SUCCESS(Done(&Call)))
            {
                HOST_CHECK(Call.Io.Information == 4 && !memcmp(Data, "abcd", 4));
                Index = 4;
            }
            else
            {
                HOST_CHECK(Call.Io.Information == 0);
            }

            /* The next receives get what is left */
            while (Index < 8)
            {
                Receive(&Call, Socket, Data, 4, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
                if (IsWaiting(&Call))
                {
                    HOST_CHECK_MSG(FALSE, "%d: %u bytes, then nothing", Fail, Index);
                    Cancel(&Call);
                    Done(&Call);
                    break;
                }
                HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information && !memcmp(Data, "abcdefgh" + Index, Call.Io.Information));
                if (!NT_SUCCESS(Call.Io.Status) || !Call.Io.Information)
                    break;
                Index += (ULONG)Call.Io.Information;
            }
            CloseSocket(Socket);
        }
    }

    /* The transport cannot be asked for the rest of a whole amount */
    for (Fail = 1; Fail < 6; Fail++)
    {
        PTEST_SOCKET Socket = ConnectedSocket(4);

        Receive(&Call, Socket, Data, 4, AFD_OVERLAPPED | AFD_WAITALL, TDI_RECEIVE_NORMAL);
        HostPoolFailAfter = Fail;
        Arrive(Socket, "ab", 2);
        HostPoolFailAfter = -1;
        if (IsWaiting(&Call))
        {
            HOST_CHECK_MSG(Socket->Waiting != NULL, "%d: nothing can come any more", Fail);
            Cancel(&Call);
        }
        HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 2 && !memcmp(Data, "ab", 2));
        CloseSocket(Socket);
    }

    /* The buffers of the program cannot be mapped */
    for (Fail = 0; Fail < 3; Fail++)
    {
        PTEST_SOCKET Socket = ConnectedSocket(0);

        Arrive(Socket, "abcd", 4);
        Call.Buffers[0] = (AFD_WSABUF){ 2, Data };
        Call.Buffers[1] = (AFD_WSABUF){ 2, Data + 2 };
        MapFailAfter = Fail;
        ReceiveBuffers(&Call, Socket, 2, 0, TDI_RECEIVE_NORMAL);
        MapFailAfter = -1;
        if (!NT_SUCCESS(Done(&Call)))
            HOST_CHECK(Call.Io.Information == 0 && Unread(Socket) == 4);
        else
            HOST_CHECK(Call.Io.Information == 4 && !memcmp(Data, "abcd", 4));
        CloseSocket(Socket);
    }

    /* The transport is out of memory itself: the connection goes on */
    {
        PTEST_SOCKET Socket = ConnectedSocket(4);

        Socket->Refuse = STATUS_INSUFFICIENT_RESOURCES;
        Receive(&Call, Socket, Data, 4, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
        Arrive(Socket, "abcd", 4);
        HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 4);
        HOST_CHECK(!Socket->Waiting && !(Events(Socket) & (AFD_EVENT_DISCONNECT | AFD_EVENT_ABORT | AFD_EVENT_CLOSE)));
        Receive(&Call, Socket, Data, 4, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
        HOST_CHECK(IsWaiting(&Call) && Socket->Waiting);
        Arrive(Socket, "ef", 2);
        HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 2);
        CloseSocket(Socket);
    }
}

static VOID
Closing(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(4);
    CHAR Data[8];
    CALL Calls[3];

    Receive(&Calls[0], Socket, Data, 8, AFD_OVERLAPPED | AFD_WAITALL, TDI_RECEIVE_NORMAL);
    Receive(&Calls[1], Socket, Data, 4, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    Receive(&Calls[2], Socket, Data, 1, AFD_OVERLAPPED, TDI_RECEIVE_EXPEDITED);
    Arrive(Socket, "ab", 2);
    CloseSocket(Socket);

    /* What a receive has got already is its own */
    HOST_CHECK(Done(&Calls[0]) == STATUS_SUCCESS && Calls[0].Io.Information == 2 && !memcmp(Data, "ab", 2));
    HOST_CHECK(Done(&Calls[1]) == STATUS_CONNECTION_ABORTED && Calls[1].Io.Information == 0);
    HOST_CHECK(Done(&Calls[2]) == STATUS_LOCAL_DISCONNECT && Calls[2].Io.Information == 0);
}

VOID
TestStream(VOID)
{
    ULONG Index;

    Scattering();
    Refusals();
    Order();
    AcceptData();
    WholeAmounts();
    FullWindow();
    Closing();
    Reentered();
    for (Index = 1; Index <= 400 && !HostCheckFailures; Index++)
        Mixture(Index, 300, Index > 200);
    LargeAmount();
    NoMemory();
    Cancelling();
}
