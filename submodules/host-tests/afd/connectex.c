/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A connect that brings the first data of the connection with it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"

#define HEADER FIELD_OFFSET(AFD_SUPER_CONNECT_INFO, RemoteAddress)

static UCHAR Big[0x90000];

static VOID
Start(PCALL Call, PTEST_SOCKET Socket, const VOID *Data, ULONG DataLength)
{
    union
    {
        AFD_SUPER_CONNECT_INFO Info;
        UCHAR Space[160];
    } Request = { 0 };
    ULONG Length = HEADER + MakeAddress(&Request.Info.RemoteAddress, TDI_ADDRESS_TYPE_IP, 5, FALSE);

    SubmitBuffers(Call, Socket, IOCTL_AFD_SUPER_CONNECT, &Request, Length, (PVOID)Data, DataLength);
}

static NTSTATUS
Try(PTEST_SOCKET Socket, const VOID *Data, ULONG DataLength)
{
    CALL Call;

    Start(&Call, Socket, Data, DataLength);
    HOST_CHECK(Call.Io.Information == 0);
    return Done(&Call);
}

static NTSTATUS
Connect2(PTEST_SOCKET Socket)
{
    union
    {
        AFD_CONNECT_INFO Info;
        UCHAR Space[160];
    } Request = { 0 };
    ULONG Length = FIELD_OFFSET(AFD_CONNECT_INFO, RemoteAddress) + MakeAddress(&Request.Info.RemoteAddress, TDI_ADDRESS_TYPE_IP, 6, FALSE);
    CALL Call;

    SubmitBuffers(&Call, Socket, IOCTL_AFD_CONNECT, &Request, Length, NULL, 0);
    return Done(&Call);
}

static VOID
Requests(VOID)
{
    PTEST_SOCKET Socket = BoundSocket(TDI_ADDRESS_TYPE_IP), Connection;
    UCHAR Bytes[64] = { 0 };
    ULONG Length = HEADER + MakeAddress((PTRANSPORT_ADDRESS)(Bytes + HEADER), TDI_ADDRESS_TYPE_IP, 5, FALSE), Index;
    CALL Call;

    for (Index = 0; Index < Length; Index++)
    {
        SubmitBuffers(&Call, Socket, IOCTL_AFD_SUPER_CONNECT, Bytes, Index, NULL, 0);
        HOST_CHECK_MSG(Done(&Call) == STATUS_INVALID_PARAMETER, "%u bytes", Index);
    }
    SubmitBuffers(&Call, Socket, IOCTL_AFD_SUPER_CONNECT, NOWHERE, Length, NULL, 0);
    HOST_CHECK(Done(&Call) == STATUS_ACCESS_VIOLATION);
    HOST_CHECK(Try(Socket, NOWHERE, 5) == STATUS_ACCESS_VIOLATION);
    HOST_CHECK(OpenConnections == 0 && Events(Socket) == 0);

    /* While it connects and afterwards. Without a buffer its length does not count */
    Start(&Call, Socket, NULL, 5);
    Connection = Attempt(Socket);
    HOST_CHECK(IsWaiting(&Call) && Connection);
    HOST_CHECK(Try(Socket, "x", 1) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Connect2(Socket) == STATUS_ADDRESS_ALREADY_ASSOCIATED);
    AnswerConnect(Connection, STATUS_SUCCESS);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 0 && Connection->SentLength == 0);
    HOST_CHECK(Events(Socket) == (AFD_EVENT_CONNECT | AFD_EVENT_SEND));
    HOST_CHECK(Try(Socket, "x", 1) == STATUS_CONNECTION_ACTIVE && Connection->SentLength == 0);
    CloseSocket(Socket);

    /* Sockets that cannot be connected this way */
    Socket = NewSocket(0);
    HOST_CHECK(Try(Socket, NULL, 0) == STATUS_INVALID_PARAMETER);
    CloseSocket(Socket);
    Socket = DatagramSocket();
    HOST_CHECK(Try(Socket, NULL, 0) == STATUS_INVALID_PARAMETER && !Socket->Fcb->RemoteAddress);
    CloseSocket(Socket);
    Socket = ListeningSocket(TDI_ADDRESS_TYPE_IP);
    HOST_CHECK(Try(Socket, "x", 1) == STATUS_INVALID_PARAMETER);
    CloseSocket(Socket);
    ForgetConnections();
}

/* The data goes out in front of everything that the program sends later, however much it is */
static VOID
FirstData(ULONG Length, BOOLEAN Hold)
{
    PTEST_SOCKET Socket = BoundSocket(TDI_ADDRESS_TYPE_IP), Connection;
    ULONG Index;
    CALL Call, Next;

    for (Index = 0; Index < Length; Index++)
        Big[Index] = (UCHAR)(Index * 7 + Index / 251);
    Start(&Call, Socket, Big, Length);
    Connection = Attempt(Socket);
    HOST_CHECK(IsWaiting(&Call) && Connection && Connection->SentLength == 0);
    HOST_CHECK(!Connection->Call->UserDataLength);
    Connection->HoldSends = Hold;
    AnswerConnect(Connection, STATUS_SUCCESS);
    Send(&Next, Socket, "end", 3, AFD_OVERLAPPED, 0);
    while (Connection->Send)
        FinishSend(Connection, STATUS_SUCCESS);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == Length && Done(&Next) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Connection->SentLength == Length + 3, "%u bytes were sent of %u", Connection->SentLength, Length + 3);
    HOST_CHECK(!memcmp(Connection->Sent, Big, Length) && !memcmp(Connection->Sent + Length, "end", 3));
    HOST_CHECK(Events(Socket) == (AFD_EVENT_CONNECT | AFD_EVENT_SEND));
    CloseSocket(Socket);
    ForgetConnections();
}

/* The data does not go anywhere then */
static VOID
Failures(VOID)
{
    PTEST_SOCKET Socket = BoundSocket(TDI_ADDRESS_TYPE_IP), Connection;
    BOOLEAN Connected = FALSE;
    ULONG Count = 0;
    CALL Call;

    Start(&Call, Socket, "hello", 5);
    AnswerConnect(Attempt(Socket), STATUS_CONNECTION_REFUSED);
    HOST_CHECK(Done(&Call) == STATUS_CONNECTION_REFUSED && Call.Io.Information == 0 && Events(Socket) == AFD_EVENT_CONNECT_FAIL);

    Start(&Call, Socket, "hello", 5);
    Connection = Attempt(Socket);
    HOST_CHECK(OpenConnections == 1);
    Cancel(&Call);
    HOST_CHECK(Done(&Call) == STATUS_CANCELLED && Connection->SentLength == 0);
    HOST_CHECK(Socket->Fcb->SharedData.State == SOCKET_STATE_BOUND);
    CancelledBefore = TRUE;
    HOST_CHECK(Try(Socket, "hello", 5) == STATUS_CANCELLED);
    CancelledBefore = FALSE;
    HOST_CHECK(OpenConnections == 1);
    CloseSocket(Socket);
    Socket = BoundSocket(TDI_ADDRESS_TYPE_IP);

    while (!Connected && Count < 100)
    {
        ConnectStatus = STATUS_SUCCESS;
        HostPoolFailAfter = ++Count;
        Start(&Call, Socket, "hello", 5);
        HostPoolFailAfter = -1;
        ConnectStatus = STATUS_PENDING;
        Connected = Socket->Fcb->SharedData.State == SOCKET_STATE_CONNECTED;
        HOST_CHECK(Done(&Call) == (Attempt(Socket) && Attempt(Socket)->SentLength ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES));
        HOST_CHECK(Call.Io.Information == (Call.Io.Status ? 0 : 5));
    }
    HOST_CHECK(Connected && Count > 5);
    CloseSocket(Socket);

    /* The connection breaks at once */
    Socket = BoundSocket(TDI_ADDRESS_TYPE_IP);
    Start(&Call, Socket, "hello", 5);
    Connection = Attempt(Socket);
    Connection->HoldSends = TRUE;
    AnswerConnect(Connection, STATUS_SUCCESS);
    if (IsWaiting(&Call))
        Cancel(&Call);
    if (Connection->Send)
        FinishSend(Connection, STATUS_CONNECTION_RESET);
    Done(&Call);
    HOST_CHECK(Events(Socket) & AFD_EVENT_ABORT);
    CloseSocket(Socket);
    ForgetConnections();
}

VOID
TestConnectEx(VOID)
{
    static const ULONG Lengths[] = { 1, 5, 0x10000, 0x10001, 0x20000, 0x20001, sizeof(Big) };
    ULONG Index;

    Requests();
    for (Index = 0; Index < RTL_NUMBER_OF(Lengths); Index++)
    {
        FirstData(Lengths[Index], FALSE);
        FirstData(Lengths[Index], TRUE);
    }
    Failures();
}
