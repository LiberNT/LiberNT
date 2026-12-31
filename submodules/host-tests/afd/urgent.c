/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Urgent bytes of a stream, apart from the ordinary data and in line with it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"

#define URGENT (AFD_EVENT_SEND | AFD_EVENT_OOB_RECEIVE)

static BOOLEAN
GetUrgent(PTEST_SOCKET Socket, PCHAR Data, ULONG Length, ULONG Flags, ULONG Expected)
{
    CALL Call;

    Receive(&Call, Socket, Data, Length, AFD_IMMEDIATE, TDI_RECEIVE_EXPEDITED | Flags);
    return Done(&Call) == STATUS_RECEIVE_EXPEDITED && Call.Io.Information == Expected;
}

static VOID
Apart(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CHAR A[8] = "", B[8] = "";
    CALL First, Second, Plain;

    HOST_CHECK(Get(Socket, A, 1, TDI_RECEIVE_EXPEDITED) == STATUS_CANT_WAIT);
    Arrive(Socket, "ab", 2);
    ArriveUrgent(Socket, 'X');
    Arrive(Socket, "cd", 2);
    ArriveUrgent(Socket, 'Y');
    HOST_CHECK(Events(Socket) == (URGENT | AFD_EVENT_RECEIVE) && Unread(Socket) == 4);
    HOST_CHECK(GetUrgent(Socket, A, 8, TDI_RECEIVE_PEEK, 2) && !strcmp(A, "XY"));
    HOST_CHECK(GetUrgent(Socket, B, 1, 0, 1) && !strcmp(B, "X"));
    HOST_CHECK(Events(Socket) == (URGENT | AFD_EVENT_RECEIVE));
    HOST_CHECK(GetUrgent(Socket, B, 8, 0, 1) && !strcmp(B, "Y"));
    HOST_CHECK(Events(Socket) == (AFD_EVENT_SEND | AFD_EVENT_RECEIVE));
    HOST_CHECK(Get(Socket, A, 8, TDI_RECEIVE_EXPEDITED) == STATUS_CANT_WAIT);
    HOST_CHECK(Get(Socket, A, 8, TDI_RECEIVE_NORMAL) == 4 && !strcmp(A, "abcd"));

    /* Each waits for its own kind */
    Receive(&Plain, Socket, A, 8, AFD_OVERLAPPED, TDI_RECEIVE_NORMAL);
    First.Buffers[0] = (AFD_WSABUF){ 0, B };
    First.Buffers[1] = (AFD_WSABUF){ 1, B + 2 };
    ReceiveBuffers(&First, Socket, 2, AFD_OVERLAPPED, TDI_RECEIVE_EXPEDITED);
    Receive(&Second, Socket, B + 4, 2, AFD_OVERLAPPED, TDI_RECEIVE_EXPEDITED);
    ArriveUrgent(Socket, '1');
    HOST_CHECK(Done(&First) == STATUS_RECEIVE_EXPEDITED && First.Io.Information == 1 && B[2] == '1');
    HOST_CHECK(IsWaiting(&Second) && IsWaiting(&Plain) && Events(Socket) == AFD_EVENT_SEND);
    ArriveUrgent(Socket, '2');
    HOST_CHECK(Done(&Second) == STATUS_RECEIVE_EXPEDITED && Second.Io.Information == 1 && B[4] == '2');
    Receive(&Second, Socket, B, 2, AFD_OVERLAPPED, TDI_RECEIVE_EXPEDITED);
    Cancel(&Second);
    HOST_CHECK(Done(&Second) == STATUS_CANCELLED);
    Arrive(Socket, "z", 1);
    HOST_CHECK(Done(&Plain) == STATUS_SUCCESS && Plain.Io.Information == 1 && A[0] == 'z');
    CloseSocket(Socket);
}

static VOID
Ending(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CHAR Data[8] = "";

    ArriveUrgent(Socket, 'X');
    End(Socket, STATUS_SUCCESS);
    HOST_CHECK(Events(Socket) == (URGENT | AFD_EVENT_DISCONNECT));
    HOST_CHECK(GetUrgent(Socket, Data, 1, 0, 1) && Data[0] == 'X');
    HOST_CHECK(Get(Socket, Data, 1, TDI_RECEIVE_EXPEDITED) == 0);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_SEND | AFD_EVENT_DISCONNECT));
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    ArriveUrgent(Socket, 'X');
    End(Socket, STATUS_CONNECTION_RESET);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_SEND | AFD_EVENT_ABORT));
    HOST_CHECK(Get(Socket, Data, 1, TDI_RECEIVE_EXPEDITED) == STATUS_CONNECTION_RESET);
    CloseSocket(Socket);
}

/* An urgent byte is not held up by ordinary data that nobody receives */
static VOID
BehindFullWindow(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(4);
    CHAR Data[16] = "";
    CALL Call;

    Arrive(Socket, "abcd", 4);
    ArriveUrgent(Socket, 'X');
    HOST_CHECK(Events(Socket) == (URGENT | AFD_EVENT_RECEIVE) && Unread(Socket) == 4);
    ArriveUrgent(Socket, 'Y');
    Receive(&Call, Socket, Data + 8, 2, AFD_OVERLAPPED, TDI_RECEIVE_EXPEDITED);
    HOST_CHECK(Done(&Call) == STATUS_RECEIVE_EXPEDITED && Call.Io.Information == 2 && !strcmp(Data + 8, "XY"));
    Arrive(Socket, "ef", 2);
    ArriveUrgent(Socket, 'Z');
    End(Socket, STATUS_SUCCESS);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_SEND | AFD_EVENT_RECEIVE) && Unread(Socket) == 4);
    HOST_CHECK(Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == 4 && !strcmp(Data, "abcd"));
    HOST_CHECK(Events(Socket) == (URGENT | AFD_EVENT_RECEIVE | AFD_EVENT_DISCONNECT));
    HOST_CHECK(Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == 2 && !memcmp(Data, "ef", 2));
    HOST_CHECK(GetUrgent(Socket, Data, 8, 0, 1) && Data[0] == 'Z');
    CloseSocket(Socket);
}

/* A new urgent byte and a receive of urgent bytes record the event again, an ordinary receive does not */
static VOID
Recorded(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CHAR Data[8];
    KEVENT Event;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    SelectEvents(Socket, &Event, AFD_EVENT_OOB_RECEIVE | AFD_EVENT_RECEIVE);
    ArriveUrgent(Socket, 'X');
    HOST_CHECK(Event.Header.SignalState && Enumerate(Socket, &Event, NULL) == AFD_EVENT_OOB_RECEIVE);
    HOST_CHECK(Enumerate(Socket, &Event, NULL) == 0);
    ArriveUrgent(Socket, 'Y');
    HOST_CHECK(Event.Header.SignalState && Enumerate(Socket, &Event, NULL) == AFD_EVENT_OOB_RECEIVE);
    HOST_CHECK(GetUrgent(Socket, Data, 1, 0, 1));
    HOST_CHECK(Event.Header.SignalState && Enumerate(Socket, &Event, NULL) == AFD_EVENT_OOB_RECEIVE);
    Arrive(Socket, "abc", 3);
    HOST_CHECK(Event.Header.SignalState && Enumerate(Socket, &Event, NULL) == AFD_EVENT_RECEIVE);
    HOST_CHECK(Get(Socket, Data, 1, TDI_RECEIVE_NORMAL) == 1);
    HOST_CHECK(Event.Header.SignalState && Enumerate(Socket, &Event, NULL) == AFD_EVENT_RECEIVE);
    HOST_CHECK(GetUrgent(Socket, Data, 1, 0, 1));
    HOST_CHECK(!Event.Header.SignalState && Enumerate(Socket, &Event, NULL) == 0);
    CloseSocket(Socket);
}

static VOID
InLine(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(4);
    CHAR Data[8] = "";

    SetSocket(Socket, AFD_INFO_INLINING_MODE, TRUE);
    Arrive(Socket, "ab", 2);
    ArriveUrgent(Socket, 'X');
    HOST_CHECK(Events(Socket) == (AFD_EVENT_SEND | AFD_EVENT_RECEIVE) && Unread(Socket) == 3);
    Arrive(Socket, "c", 1);
    ArriveUrgent(Socket, 'Y');
    Arrive(Socket, "d", 1);
    HOST_CHECK(Unread(Socket) == 4);
    HOST_CHECK(Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == 4 && !strcmp(Data, "abXc"));
    HOST_CHECK(Get(Socket, Data, 8, TDI_RECEIVE_EXPEDITED) == 2 && !memcmp(Data, "Yd", 2));
    CloseSocket(Socket);
}

/* More than the driver keeps: the first ones stay in order and nothing behind them is damaged */
static VOID
Many(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(8);
    CHAR Data[128] = "";
    ULONG Index;

    Arrive(Socket, "abcdefgh", 8);
    for (Index = 0; Index < AFD_OOB_BUFFER_SIZE + 10; Index++)
        ArriveUrgent(Socket, (CHAR)(' ' + Index));
    HOST_CHECK(Socket->Fcb->OobLength <= AFD_OOB_BUFFER_SIZE);
    HOST_CHECK(Get(Socket, Data, 16, TDI_RECEIVE_NORMAL) == 8 && !memcmp(Data, "abcdefgh", 8));
    for (Index = 0; Index < AFD_OOB_BUFFER_SIZE; Index++)
        HOST_CHECK(GetUrgent(Socket, Data, 1, 0, 1) && Data[0] == (CHAR)(' ' + Index));
    Arrive(Socket, "ijk", 3);
    HOST_CHECK(Get(Socket, Data, 16, TDI_RECEIVE_NORMAL) == 3 && !memcmp(Data, "ijk", 3));
    CloseSocket(Socket);
}

/* Those for which there is no room wait with the transport as long as the ordinary data does not move */
static VOID
ManyBehindFullWindow(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(4);
    CHAR Data[8];
    ULONG Index;

    Arrive(Socket, "abcd", 4);
    for (Index = 0; Index < AFD_OOB_BUFFER_SIZE + 10; Index++)
        ArriveUrgent(Socket, (CHAR)(' ' + Index));
    for (Index = 0; Index < AFD_OOB_BUFFER_SIZE + 10; Index++)
        HOST_CHECK(GetUrgent(Socket, Data, 1, 0, 1) && Data[0] == (CHAR)(' ' + Index));
    HOST_CHECK(Get(Socket, Data, 8, TDI_RECEIVE_NORMAL) == 4 && !memcmp(Data, "abcd", 4));
    CloseSocket(Socket);
}

static VOID
OwnReceiveShutdown(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    CHAR Data[8] = "";
    CALL Call;

    ArriveUrgent(Socket, 'X');
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_RECV) == STATUS_SUCCESS);
    HOST_CHECK(Events(Socket) == AFD_EVENT_SEND);
    HOST_CHECK(Get(Socket, Data, 1, TDI_RECEIVE_EXPEDITED) == STATUS_END_OF_FILE);
    CloseSocket(Socket);

    Socket = ConnectedSocket(0);
    Receive(&Call, Socket, Data, 1, AFD_OVERLAPPED, TDI_RECEIVE_EXPEDITED);
    HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_RECV) == STATUS_SUCCESS);
    HOST_CHECK(IsWaiting(&Call));
    ArriveUrgent(Socket, 'X');
    HOST_CHECK(Done(&Call) == STATUS_RECEIVE_EXPEDITED && Call.Io.Information == 1 && Data[0] == 'X');
    ArriveUrgent(Socket, 'Y');
    HOST_CHECK(Events(Socket) == AFD_EVENT_SEND);
    CloseSocket(Socket);
}

VOID
TestUrgent(VOID)
{
    Apart();
    Ending();
    BehindFullWindow();
    Recorded();
    InLine();
    Many();
    ManyBehindFullWindow();
    OwnReceiveShutdown();
}
