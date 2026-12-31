/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a socket reports and gives when its peer ends or resets the connection, or when it stops receiving itself
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"

#define ENDINGS (AFD_EVENT_DISCONNECT | AFD_EVENT_ABORT | AFD_EVENT_CLOSE)

/* The end is reported at once, and what came before it can still be received */
static VOID
EndWithUnreadData(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CHAR Data[16] = "";
    CALL Call;

    Arrive(Socket, "hello", 5);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_RECEIVE | AFD_EVENT_SEND));
    End(Socket, STATUS_SUCCESS);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_RECEIVE | AFD_EVENT_SEND | AFD_EVENT_DISCONNECT));
    HOST_CHECK(Unread(Socket) == 5);
    HOST_CHECK(Get(Socket, Data, 2, TDI_RECEIVE_NORMAL) == 2 && !strcmp(Data, "he"));
    HOST_CHECK(Events(Socket) == (AFD_EVENT_RECEIVE | AFD_EVENT_SEND | AFD_EVENT_DISCONNECT));
    Call.Buffers[0] = (AFD_WSABUF){ 1, Data + 8 };
    HOST_CHECK(FastReceive(&Call, Socket, 1, 0, TDI_RECEIVE_NORMAL) && Call.Io.Information == 1 && Data[8] == 'l');
    HOST_CHECK(Get(Socket, Data, 9, TDI_RECEIVE_NORMAL) == 2 && !memcmp(Data, "lo", 2));
    HOST_CHECK(!FastReceive(&Call, Socket, 1, 0, TDI_RECEIVE_NORMAL));
    HOST_CHECK(Events(Socket) == (AFD_EVENT_SEND | AFD_EVENT_DISCONNECT));
    HOST_CHECK(Get(Socket, Data, 9, TDI_RECEIVE_NORMAL) == 0);
    HOST_CHECK(Get(Socket, Data, 9, TDI_RECEIVE_NORMAL | TDI_RECEIVE_PEEK) == 0);
    HOST_CHECK(Get(Socket, Data, 0, TDI_RECEIVE_NORMAL) == 0);
    CloseSocket(Socket);
}

/* An event is recorded once for an end, and again for each receive that leaves data */
static VOID
EndRecorded(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    NTSTATUS Status = STATUS_UNSUCCESSFUL;
    CHAR Data[16];
    KEVENT Event;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    SelectEvents(Socket, &Event, AFD_EVENT_RECEIVE | ENDINGS);
    HOST_CHECK(!Event.Header.SignalState);
    Arrive(Socket, "hello", 5);
    HOST_CHECK(Event.Header.SignalState);
    HOST_CHECK(Enumerate(Socket, &Event, NULL) == AFD_EVENT_RECEIVE && !Event.Header.SignalState);
    End(Socket, STATUS_SUCCESS);
    HOST_CHECK(Event.Header.SignalState);
    HOST_CHECK(Enumerate(Socket, &Event, &Status) == AFD_EVENT_DISCONNECT && Status == STATUS_SUCCESS);
    HOST_CHECK(Enumerate(Socket, &Event, NULL) == 0);
    HOST_CHECK(Get(Socket, Data, 2, TDI_RECEIVE_NORMAL) == 2 && Event.Header.SignalState);
    HOST_CHECK(Enumerate(Socket, &Event, NULL) == AFD_EVENT_RECEIVE);
    HOST_CHECK(Get(Socket, Data, 9, TDI_RECEIVE_NORMAL) == 3 && !Event.Header.SignalState);
    HOST_CHECK(Get(Socket, Data, 9, TDI_RECEIVE_NORMAL) == 0 && !Event.Header.SignalState);
    HOST_CHECK(Enumerate(Socket, &Event, NULL) == 0);
    CloseSocket(Socket);
}

static VOID
ResetWithUnreadData(NTSTATUS Reset)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    NTSTATUS Status = STATUS_SUCCESS;
    CHAR Data[16];
    KEVENT Event;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    SelectEvents(Socket, &Event, ENDINGS);
    Arrive(Socket, "hello", 5);
    ArriveUrgent(Socket, '!');
    End(Socket, Reset);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_SEND | AFD_EVENT_ABORT));
    HOST_CHECK(Unread(Socket) == 0);
    HOST_CHECK(Event.Header.SignalState);
    HOST_CHECK(Enumerate(Socket, &Event, &Status) == AFD_EVENT_ABORT && Status == Reset);
    HOST_CHECK(Get(Socket, Data, 9, TDI_RECEIVE_NORMAL) == Reset);
    HOST_CHECK(Get(Socket, Data, 9, TDI_RECEIVE_NORMAL | TDI_RECEIVE_PEEK) == Reset);
    HOST_CHECK(Get(Socket, Data, 1, TDI_RECEIVE_EXPEDITED) == Reset);
    HOST_CHECK(Enumerate(Socket, &Event, NULL) == 0);
    CloseSocket(Socket);
}

/* An overlapped receive that has some of its bytes keeps them, however the stream ends */
static VOID
EndWhileWaiting(NTSTATUS Ending)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CHAR A[16] = "", B[16];
    CALL Whole, Plain, Peek, Empty, Urgent, Accept;

    WaitForAcceptData(&Accept, Socket, B, 2);
    Receive(&Whole, Socket, A, 10, AFD_OVERLAPPED | AFD_WAITALL, TDI_RECEIVE_NORMAL);
    Receive(&Plain, Socket, B, 10, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    Receive(&Peek, Socket, B, 10, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL | TDI_RECEIVE_PEEK);
    Receive(&Empty, Socket, B, 0, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    Receive(&Urgent, Socket, B, 1, AFD_OVERLAPPED, TDI_RECEIVE_EXPEDITED);
    Arrive(Socket, "xyhello", 7);
    HOST_CHECK(Done(&Accept) == STATUS_SUCCESS && Accept.Io.Information == 2);
    HOST_CHECK(IsWaiting(&Whole) && IsWaiting(&Plain) && IsWaiting(&Peek) && IsWaiting(&Empty) && IsWaiting(&Urgent));
    End(Socket, Ending);
    HOST_CHECK(Done(&Whole) == STATUS_SUCCESS && Whole.Io.Information == 5 && !strcmp(A, "hello"));
    HOST_CHECK(Done(&Plain) == Ending && Plain.Io.Information == 0);
    HOST_CHECK(Done(&Peek) == Ending && Peek.Io.Information == 0);
    HOST_CHECK(Done(&Empty) == Ending && Empty.Io.Information == 0);
    HOST_CHECK(Done(&Urgent) == Ending && Urgent.Io.Information == 0);
    CloseSocket(Socket);

    /* A caller that waits for it learns of the reset instead */
    Socket = ConnectedSocket(0);
    Receive(&Whole, Socket, A, 10, AFD_WAITALL, TDI_RECEIVE_NORMAL);
    Arrive(Socket, "HELLO", 5);
    HOST_CHECK(IsWaiting(&Whole));
    End(Socket, Ending);
    HOST_CHECK(Done(&Whole) == Ending && Whole.Io.Information == (Ending ? 0 : 5) && !strcmp(A, "HELLO"));
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    WaitForAcceptData(&Accept, Socket, B, 2);
    End(Socket, Ending);
    HOST_CHECK(Done(&Accept) == Ending && Accept.Io.Information == 0);
    CloseSocket(Socket);
}

/* A receive buffer without room does not hide the end */
static VOID
EndBehindFullWindow(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(16);
    CHAR Data[32] = "", *Next = Data;
    LONG Length;
    ULONG Asked;

    Arrive(Socket, "0123456789abcdef", 16);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_RECEIVE | AFD_EVENT_SEND) && Unread(Socket) == 16);
    End(Socket, STATUS_SUCCESS);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_RECEIVE | AFD_EVENT_SEND | AFD_EVENT_DISCONNECT) && Unread(Socket) == 16);
    HOST_CHECK(Get(Socket, Data, 32, TDI_RECEIVE_NORMAL) == 16 && !strcmp(Data, "0123456789abcdef"));
    HOST_CHECK(Get(Socket, Data, 32, TDI_RECEIVE_NORMAL) == 0);
    CloseSocket(Socket);

    /* The end came before the last data was taken */
    Socket = ConnectedSocket(16);
    Arrive(Socket, "0123456789abcde", 15);
    Socket->Ended = TRUE;
    Arrive(Socket, "f", 1);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_RECEIVE | AFD_EVENT_SEND | AFD_EVENT_DISCONNECT) && Unread(Socket) == 16);
    CloseSocket(Socket);

    Socket = ConnectedSocket(16);
    Arrive(Socket, "0123456789abcdef", 16);
    End(Socket, STATUS_CONNECTION_RESET);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_SEND | AFD_EVENT_ABORT) && Unread(Socket) == 0);
    HOST_CHECK(Get(Socket, Data, 32, TDI_RECEIVE_NORMAL) == STATUS_CONNECTION_RESET);
    CloseSocket(Socket);

    /* Data behind a full buffer comes first. The transport is not asked again and again meanwhile */
    Socket = ConnectedSocket(16);
    Arrive(Socket, "0123456789abcdef", 16);
    Arrive(Socket, "ghij", 4);
    Asked = Socket->Peeks + Socket->Receives;
    End(Socket, STATUS_SUCCESS);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_RECEIVE | AFD_EVENT_SEND) && Unread(Socket) == 16);
    HOST_CHECK(Get(Socket, Next, 1, TDI_RECEIVE_NORMAL) == 1);
    HOST_CHECK(Get(Socket, Data + 1, 1, TDI_RECEIVE_NORMAL | TDI_RECEIVE_PEEK) == 1);
    HOST_CHECK(Socket->Peeks + Socket->Receives == Asked);
    for (Next = Data + 1; (Length = Get(Socket, Next, 5, TDI_RECEIVE_NORMAL)) > 0; Next += Length)
        HOST_CHECK(Next < Data + 20);
    HOST_CHECK(Length == 0 && Next == Data + 20 && !strcmp(Data, "0123456789abcdefghij"));
    HOST_CHECK(Events(Socket) == (AFD_EVENT_SEND | AFD_EVENT_DISCONNECT));
    HOST_CHECK(Socket->Peeks + Socket->Receives <= Asked + 4);
    CloseSocket(Socket);

    /* The same when the window becomes full a second time */
    Socket = ConnectedSocket(4);
    Arrive(Socket, "abcdef", 6);
    HOST_CHECK(Get(Socket, Data, 32, TDI_RECEIVE_NORMAL) == 4 && Get(Socket, Data, 32, TDI_RECEIVE_NORMAL) == 2);
    Arrive(Socket, "ghij", 4);
    End(Socket, STATUS_SUCCESS);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_RECEIVE | AFD_EVENT_SEND | AFD_EVENT_DISCONNECT) && Unread(Socket) == 4);
    CloseSocket(Socket);

    /* A window that shall become smaller than what it holds */
    Socket = ConnectedSocket(16);
    Arrive(Socket, "0123456789", 10);
    SetSocket(Socket, AFD_INFO_RECEIVE_WINDOW_SIZE, 4);
    Arrive(Socket, "ab", 2);
    End(Socket, STATUS_SUCCESS);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_RECEIVE | AFD_EVENT_SEND | AFD_EVENT_DISCONNECT) && Unread(Socket) == 12);
    HOST_CHECK(Get(Socket, Data, 32, TDI_RECEIVE_NORMAL) == 12 && !memcmp(Data, "0123456789ab", 12));
    CloseSocket(Socket);
}

/* A socket that stops receiving still sends, and still hears that its peer ends */
static VOID
OwnReceiveShutdown(ULONG Type, NTSTATUS Ending)
{
    const ULONG Send = Type & AFD_DISCONNECT_SEND ? 0 : AFD_EVENT_SEND;
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CHAR A[16] = "", B[16] = "";
    CALL First, Whole;

    Socket->Fcb->SharedData.State = SOCKET_STATE_CONNECTED;
    HOST_CHECK(Disconnect(Socket, Type) == STATUS_SUCCESS);
    HOST_CHECK(Events(Socket) == Send);
    HOST_CHECK(Get(Socket, A, 4, TDI_RECEIVE_NORMAL) == STATUS_END_OF_FILE);
    Receive(&First, Socket, A, 4, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    HOST_CHECK(Done(&First) == STATUS_END_OF_FILE);
    End(Socket, Ending);
    HOST_CHECK(Events(Socket) == (Send | (Ending ? AFD_EVENT_ABORT : AFD_EVENT_DISCONNECT)));
    HOST_CHECK(Get(Socket, A, 4, TDI_RECEIVE_NORMAL) == STATUS_END_OF_FILE);
    CloseSocket(Socket);

    /* Receives that were waiting before go on */
    Socket = ConnectedSocket(0);
    Receive(&First, Socket, A, 4, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    Receive(&Whole, Socket, B, 4, AFD_OVERLAPPED | AFD_WAITALL, TDI_RECEIVE_NORMAL);
    HOST_CHECK(Disconnect(Socket, Type) == STATUS_SUCCESS);
    HOST_CHECK(IsWaiting(&First) && IsWaiting(&Whole) && Events(Socket) == Send);
    HOST_CHECK(Get(Socket, B + 8, 4, TDI_RECEIVE_NORMAL) == STATUS_END_OF_FILE);
    Arrive(Socket, "abcdef", 6);
    HOST_CHECK(Done(&First) == STATUS_SUCCESS && First.Io.Information == 4 && !strcmp(A, "abcd"));
    HOST_CHECK(IsWaiting(&Whole));
    End(Socket, Ending);
    HOST_CHECK(Done(&Whole) == STATUS_SUCCESS && Whole.Io.Information == 2 && !strcmp(B, "ef"));
    HOST_CHECK(Events(Socket) == (Send | (Ending ? AFD_EVENT_ABORT : AFD_EVENT_DISCONNECT)));
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    Receive(&First, Socket, A, 4, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    HOST_CHECK(Disconnect(Socket, Type) == STATUS_SUCCESS);
    End(Socket, Ending);
    HOST_CHECK(Done(&First) == Ending && First.Io.Information == 0);
    CloseSocket(Socket);

    /* With unread data, and closed while the transport is asked */
    Socket = ConnectedSocket(0);
    Arrive(Socket, "abc", 3);
    HOST_CHECK(Disconnect(Socket, Type) == STATUS_SUCCESS);
    HOST_CHECK(Unread(Socket) == 0 && !(Events(Socket) & AFD_EVENT_RECEIVE));
    HOST_CHECK(Get(Socket, A, 4, TDI_RECEIVE_NORMAL) == STATUS_END_OF_FILE);
    CloseSocket(Socket);
}

/* What comes for a socket that no longer receives stays with the transport, or is dropped with the last waiting receive */
static VOID
DataAfterShutdown(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CHAR Data[8];
    CALL Call;

    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_RECV) == STATUS_SUCCESS);
    Arrive(Socket, "abc", 3);
    HOST_CHECK(Socket->Tail - Socket->Head == 3 && Unread(Socket) == 0 && Events(Socket) == AFD_EVENT_SEND);
    HOST_CHECK(SendByte(Socket) == STATUS_SUCCESS);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    Receive(&Call, Socket, Data, 2, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_RECV) == STATUS_SUCCESS);
    Arrive(Socket, "abc", 3);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 2);
    HOST_CHECK(Unread(Socket) == 0 && Events(Socket) == AFD_EVENT_SEND);
    CloseSocket(Socket);
}

/* A send finds the connection broken before a receive does */
static VOID
BrokenSend(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CHAR Data[8];
    CALL Call;

    Arrive(Socket, "hello", 5);
    Socket->SendStatus = STATUS_CONNECTION_RESET;
    SendByte(Socket);
    HOST_CHECK(Events(Socket) & AFD_EVENT_ABORT);
    Call.Buffers[0] = (AFD_WSABUF){ 8, Data };
    HOST_CHECK(!FastReceive(&Call, Socket, 1, 0, TDI_RECEIVE_NORMAL));
    HOST_CHECK(Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == STATUS_CONNECTION_RESET && Unread(Socket) == 0);
    End(Socket, STATUS_SUCCESS);
    HOST_CHECK(!(Events(Socket) & AFD_EVENT_DISCONNECT));
    HOST_CHECK(Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == STATUS_CONNECTION_RESET);
    HOST_CHECK(SendByte(Socket) == STATUS_CONNECTION_RESET);
    CloseSocket(Socket);

    /* A transport that gives a receive back on its own has no connection any more */
    Socket = ConnectedSocket(0);
    CompleteWaiting(Socket, STATUS_CANCELLED, 0);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_SEND | AFD_EVENT_ABORT));
    HOST_CHECK(Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == STATUS_CONNECTION_ABORTED);
    CloseSocket(Socket);
}

/* The transport may bring the cancelled receive back later, with data or without */
static VOID
LateCancel(VOID)
{
    PTEST_SOCKET Socket;
    CHAR A[16] = "";
    CALL First;
    PIRP Irp;

    Socket = ConnectedSocket(0);
    Arrive(Socket, "ab", 2);
    HOST_CHECK(Get(Socket, A, 1, TDI_RECEIVE_NORMAL) == 1);
    Receive(&First, Socket, A, 4, AFD_OVERLAPPED | AFD_WAITALL, TDI_RECEIVE_NORMAL);
    Irp = Socket->Waiting;
    HOST_CHECK(Irp && IsWaiting(&First));
    if (Irp)
        IoSetCancelRoutine(Irp, NULL);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_RECV) == STATUS_SUCCESS);
    HOST_CHECK(Socket->Waiting == Irp && IsWaiting(&First));
    Arrive(Socket, "cde", 3);
    HOST_CHECK(Done(&First) == STATUS_SUCCESS && First.Io.Information == 4 && !strcmp(A, "bcde"));
    End(Socket, STATUS_SUCCESS);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_SEND | AFD_EVENT_DISCONNECT));
    CloseSocket(Socket);
}

VOID
TestEnding(VOID)
{
    static const NTSTATUS Resets[] = { STATUS_CONNECTION_RESET, STATUS_CONNECTION_ABORTED, STATUS_LOCAL_DISCONNECT };
    ULONG Index;

    EndWithUnreadData();
    EndRecorded();
    EndBehindFullWindow();
    EndWhileWaiting(STATUS_SUCCESS);
    OwnReceiveShutdown(AFD_DISCONNECT_RECV, STATUS_SUCCESS);
    OwnReceiveShutdown(AFD_DISCONNECT_RECV | AFD_DISCONNECT_SEND, STATUS_SUCCESS);
    for (Index = 0; Index < ARRAYSIZE(Resets); Index++)
    {
        ResetWithUnreadData(Resets[Index]);
        EndWhileWaiting(Resets[Index]);
        OwnReceiveShutdown(AFD_DISCONNECT_RECV, Resets[Index]);
        OwnReceiveShutdown(AFD_DISCONNECT_RECV | AFD_DISCONNECT_SEND, Resets[Index]);
    }
    LateCancel();
    DataAfterShutdown();
    BrokenSend();
}
