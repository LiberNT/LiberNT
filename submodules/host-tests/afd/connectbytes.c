/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Data and options that go with the begin and the end of a connection, and those of the peer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"

typedef struct _KIND
{
    ULONG Set, SetSize, Get;
    BOOLEAN End, Options;
} KIND;

static const KIND Kinds[] =
{
    { IOCTL_AFD_SET_CONNECT_DATA, IOCTL_AFD_SET_CONNECT_DATA_SIZE, IOCTL_AFD_GET_CONNECT_DATA, FALSE, FALSE },
    { IOCTL_AFD_SET_CONNECT_OPTIONS, IOCTL_AFD_SET_CONNECT_OPTIONS_SIZE, IOCTL_AFD_GET_CONNECT_OPTIONS, FALSE, TRUE },
    { IOCTL_AFD_SET_DISCONNECT_DATA, IOCTL_AFD_SET_DISCONNECT_DATA_SIZE, IOCTL_AFD_GET_DISCONNECT_DATA, TRUE, FALSE },
    { IOCTL_AFD_SET_DISCONNECT_OPTIONS, IOCTL_AFD_SET_DISCONNECT_OPTIONS_SIZE, IOCTL_AFD_GET_DISCONNECT_OPTIONS, TRUE, TRUE },
};

static NTSTATUS
Ask(PTEST_SOCKET Socket, ULONG Code, const VOID *Input, ULONG InputLength, PVOID Output, ULONG OutputLength, PULONG_PTR Information)
{
    CALL Call;

    SubmitBuffers(&Call, Socket, Code, (PVOID)Input, InputLength, Output, OutputLength);
    *Information = Call.Io.Information;
    return Done(&Call);
}

static VOID
Connect3(PCALL Call, PTEST_SOCKET Socket)
{
    union
    {
        AFD_CONNECT_INFO Info;
        UCHAR Space[160];
    } Request = { 0 };
    ULONG Length = FIELD_OFFSET(AFD_CONNECT_INFO, RemoteAddress) + MakeAddress(&Request.Info.RemoteAddress, TDI_ADDRESS_TYPE_IP, 6, FALSE);

    SubmitBuffers(Call, Socket, IOCTL_AFD_CONNECT, &Request, Length, NULL, 0);
}

/* What the driver has given to the transport */
static BOOLEAN
Offered(PTEST_SOCKET Connection, const KIND *Kind, const CHAR *Expected)
{
    PTDI_CONNECTION_INFORMATION Info = Connection->Call;
    const LONG Length = Kind->Options ? Info->OptionsLength : Info->UserDataLength;

    return Length == (LONG)strlen(Expected) && (!Length || !memcmp(Kind->Options ? Info->Options : Info->UserData, Expected, Length)) &&
           !(Kind->Options ? Info->UserDataLength : Info->OptionsLength);
}

static VOID
Bytes(const KIND *Kind)
{
    PTEST_SOCKET Socket = BoundSocket(TDI_ADDRESS_TYPE_IP), Connection;
    ULONG_PTR Information = 5;
    CHAR Data[40] = "";
    ULONG Size = 8, None = 0, Count;
    CALL Call;

    HOST_CHECK(Ask(Socket, Kind->Get, NULL, 0, Data, sizeof(Data), &Information) == STATUS_SUCCESS && Information == 0);
    HOST_CHECK(Ask(Socket, Kind->SetSize, &Size, 3, NULL, 0, &Information) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Ask(Socket, Kind->SetSize, NOWHERE, sizeof(Size), NULL, 0, &Information) == STATUS_ACCESS_VIOLATION);
    HOST_CHECK(Ask(Socket, Kind->Set, NOWHERE, 3, NULL, 0, &Information) == STATUS_ACCESS_VIOLATION);
    HOST_CHECK(Ask(Socket, Kind->Set, "good bye", 8, NULL, 0, &Information) == STATUS_SUCCESS && Information == 0);
    HOST_CHECK(Ask(Socket, Kind->Set, NULL, 0, NULL, 0, &Information) == STATUS_SUCCESS);
    HOST_CHECK(Ask(Socket, Kind->Set, "bye", 3, NULL, 0, &Information) == STATUS_SUCCESS);
    HostPoolFailAfter = 1;
    HOST_CHECK(Ask(Socket, Kind->Set, "x", 1, NULL, 0, &Information) == STATUS_INSUFFICIENT_RESOURCES);
    HostPoolFailAfter = -1;

    /* The room for the answer has nothing to do with what is sent */
    HOST_CHECK(Ask(Socket, Kind->SetSize, &Size, sizeof(Size), NULL, 0, &Information) == STATUS_SUCCESS && Information == 0);
    memset(Data, 'x', sizeof(Data) - 1);
    HOST_CHECK(Ask(Socket, Kind->Get, NULL, 0, Data, sizeof(Data), &Information) == STATUS_SUCCESS && Information == Size);
    HOST_CHECK(!Data[0] && !memcmp(Data, Data + 1, Size - 1) && Data[Size] == 'x');
    for (Count = 1; Count < 3; Count++)
    {
        HostPoolFailAfter = Count;
        HOST_CHECK(Ask(Socket, Kind->SetSize, &Size, sizeof(Size), NULL, 0, &Information) == STATUS_INSUFFICIENT_RESOURCES);
        HostPoolFailAfter = -1;
    }
    if (Kind->Options)
        HOST_CHECK(Ask(Socket, Kind->SetSize, &None, sizeof(None), NULL, 0, &Information) == STATUS_SUCCESS);
    HOST_CHECK(Ask(Socket, Kind->Get, NULL, 0, Data, sizeof(Data), &Information) == STATUS_SUCCESS);
    HOST_CHECK(Information == (Kind->Options ? 0 : Size));
    memset(Data, 0, sizeof(Data));

    Connect3(&Call, Socket);
    Connection = Attempt(Socket);
    if (!Connection)
        HostFail("the driver does not connect");
    HOST_CHECK(Offered(Connection, Kind, Kind->End ? "" : "bye"));
    HOST_CHECK(Ask(Socket, Kind->Set, "late", 4, NULL, 0, &Information) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Ask(Socket, Kind->SetSize, &Size, sizeof(Size), NULL, 0, &Information) == STATUS_INVALID_PARAMETER);
    if (!Kind->End)
        Connection->PeerBytes = "0123456789";
    AnswerConnect(Connection, STATUS_SUCCESS);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS);
    if (Kind->End)
    {
        Connection->PeerBytes = "0123456789";
        Connection->HoldDisconnects = TRUE;
        HOST_CHECK(Disconnect(Socket, AFD_DISCONNECT_SEND) == STATUS_SUCCESS);
        HOST_CHECK(Offered(Connection, Kind, "bye"));
        HOST_CHECK(Ask(Socket, Kind->Set, "late", 4, NULL, 0, &Information) == STATUS_INVALID_PARAMETER);
        FinishDisconnect(Connection, STATUS_SUCCESS);
    }

    HOST_CHECK(Ask(Socket, Kind->Get, NULL, 0, Data, 4, &Information) == STATUS_BUFFER_TOO_SMALL && Information == 0 && !Data[0]);
    HOST_CHECK(Ask(Socket, Kind->Get, NULL, 0, NOWHERE, 16, &Information) == STATUS_ACCESS_VIOLATION && Information == 0);
    HOST_CHECK(Ask(Socket, Kind->Get, NULL, 0, Data, 16, &Information) == STATUS_SUCCESS && Information == 10);
    HOST_CHECK(!strcmp(Data, "0123456789"));
    CloseSocket(Socket);
    ForgetConnections();

    /* Datagrams have neither */
    Socket = DatagramSocket();
    HOST_CHECK(Ask(Socket, Kind->Set, "bye", 3, NULL, 0, &Information) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Ask(Socket, Kind->SetSize, &Size, sizeof(Size), NULL, 0, &Information) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Ask(Socket, Kind->Get, NULL, 0, Data, 16, &Information) == STATUS_SUCCESS && Information == 0);
    CloseSocket(Socket);
}

VOID
TestConnectBytes(VOID)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Kinds); Index++)
        Bytes(&Kinds[Index]);
}
