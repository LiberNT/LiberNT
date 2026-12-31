/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Giving a socket its address
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"

#define DATAGRAMS (AFD_ENDPOINT_CONNECTIONLESS | AFD_ENDPOINT_MESSAGE_ORIENTED)
#define HEADER    FIELD_OFFSET(AFD_BIND_DATA, Address)

typedef union _BIND_REQUEST
{
    AFD_BIND_DATA Bind;
    UCHAR Space[160];
} BIND_REQUEST, *PBIND_REQUEST;

static const USHORT Types[] = { TDI_ADDRESS_TYPE_IP, TDI_ADDRESS_TYPE_IP6 };

static ULONG
Fill(PBIND_REQUEST Request, USHORT Type, ULONG ShareType)
{
    RtlZeroMemory(Request, sizeof(*Request));
    Request->Bind.ShareType = ShareType;
    return HEADER + MakeAddress(&Request->Bind.Address, Type, 0, TRUE);
}

static NTSTATUS
Bind(PTEST_SOCKET Socket, PVOID Request, ULONG Length, PULONG_PTR Information)
{
    NTSTATUS Status;
    CALL Call;

    Binding = Socket;
    SubmitBuffers(&Call, Socket, IOCTL_AFD_BIND, Request, Length, Request, Length);
    Binding = NULL;
    Status = Done(&Call);
    if (Information)
        *Information = Call.Io.Information;
    else
        HOST_CHECK(NT_SUCCESS(Status) || Call.Io.Information == 0);
    return Status;
}

static ULONG
State(PTEST_SOCKET Socket)
{
    SOCK_SHARED_INFO Shared;
    CALL Call;

    SubmitBuffers(&Call, Socket, IOCTL_AFD_GET_CONTEXT, NULL, 0, &Shared, sizeof(Shared));
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == sizeof(Shared));
    return Shared.State;
}

/* The library gets the address as a handle of the program, a driver gets none */
static VOID
Handles(VOID)
{
    PTEST_SOCKET Socket;
    ULONG_PTR Information;
    BIND_REQUEST Request;
    ULONG Kind, Length;

    for (Kind = 0; Kind < 2 * RTL_NUMBER_OF(Types); Kind++)
    {
        Socket = NewSocket(Kind & 1 ? DATAGRAMS : 0);
        Length = Fill(&Request, Types[Kind / 2], AFD_SHARE_UNIQUE);
        HOST_CHECK(State(Socket) == SOCKET_STATE_CREATED);
        HandleAttributes = MAXULONG;
        HOST_CHECK(Bind(Socket, &Request, Length, &Information) == STATUS_SUCCESS);
        HOST_CHECK((ULONG)Information == (ULONG)(ULONG_PTR)&Socket->Transport && HandleAttributes == 0);
        HOST_CHECK(OpenedLength == Length - HEADER && !memcmp(OpenedName, &Request.Bind.Address, OpenedLength));
        HOST_CHECK(State(Socket) == SOCKET_STATE_BOUND && !!Socket->Waiting == (Kind & 1));
        CloseSocket(Socket);

        Socket = NewSocket(Kind & 1 ? DATAGRAMS : 0);
        CallerMode = KernelMode;
        HandleAttributes = MAXULONG;
        HOST_CHECK(Bind(Socket, &Request, Length, &Information) == STATUS_SUCCESS && Information == 0 && HandleAttributes == MAXULONG);
        CallerMode = UserMode;
        HOST_CHECK(State(Socket) == SOCKET_STATE_BOUND && !!Socket->Waiting == (Kind & 1));
        CloseSocket(Socket);
    }
}

static VOID
Sharing(VOID)
{
    static const ULONG Access[] = { FILE_SHARE_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SHARE_READ, 0 };
    PTEST_SOCKET Socket;
    BIND_REQUEST Request;
    ULONG Type, Length;

    for (Type = AFD_SHARE_UNIQUE; Type <= AFD_SHARE_EXCLUSIVE; Type++)
    {
        Socket = NewSocket(0);
        Length = Fill(&Request, TDI_ADDRESS_TYPE_IP, Type);
        HOST_CHECK(Bind(Socket, &Request, Length, NULL) == STATUS_SUCCESS && OpenedShare == Access[Type]);
        CloseSocket(Socket);
    }
    Socket = NewSocket(0);
    for (Type = AFD_SHARE_EXCLUSIVE + 1; Type; Type <<= 1)
    {
        Length = Fill(&Request, TDI_ADDRESS_TYPE_IP, Type);
        HOST_CHECK(Bind(Socket, &Request, Length, NULL) == STATUS_INVALID_PARAMETER && State(Socket) == SOCKET_STATE_CREATED);
    }
    CloseSocket(Socket);
}

/* An IPv6 socket for both families names its IPv4 port behind its own address */
static VOID
TwoAddresses(VOID)
{
    PTEST_SOCKET Socket = NewSocket(0);
    ULONG Length, Shorter;
    BIND_REQUEST Request;
    PTA_ADDRESS Second;

    Length = Fill(&Request, TDI_ADDRESS_TYPE_IP6, AFD_SHARE_WILDCARD);
    Second = (PTA_ADDRESS)(Request.Space + Length);
    Request.Bind.Address.TAAddressCount = 2;
    Second->AddressType = TDI_ADDRESS_TYPE_IP;
    Second->AddressLength = TDI_ADDRESS_LENGTH_IP;
    Shorter = Length;
    Length += FIELD_OFFSET(TA_ADDRESS, Address) + TDI_ADDRESS_LENGTH_IP;
    for (; Shorter < Length; Shorter++)
        HOST_CHECK(Bind(Socket, &Request, Shorter, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Bind(Socket, &Request, Length, NULL) == STATUS_SUCCESS);
    HOST_CHECK(OpenedLength == Length - HEADER && !memcmp(OpenedName, &Request.Bind.Address, OpenedLength));
    CloseSocket(Socket);
}

static VOID
BadRequests(VOID)
{
    PTEST_SOCKET Socket = NewSocket(0);
    BIND_REQUEST Request;
    ULONG Length, Index;

    Length = Fill(&Request, TDI_ADDRESS_TYPE_IP, AFD_SHARE_UNIQUE);
    for (Index = 1; Index < Length; Index++)
        HOST_CHECK_MSG(Bind(Socket, &Request, Index, NULL) == STATUS_INVALID_PARAMETER, "%u bytes", Index);
    Request.Bind.Address.Address[0].AddressLength = MAXUSHORT;
    HOST_CHECK(Bind(Socket, &Request, Length, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(State(Socket) == SOCKET_STATE_CREATED);
    CloseSocket(Socket);
}

/* What the transport refuses leaves the socket as it was, and the next address may work */
static VOID
Refused(VOID)
{
    PTEST_SOCKET Socket;
    BIND_REQUEST Request;
    LONG References;
    ULONG Kind, Length;

    for (Kind = 0; Kind < 2; Kind++)
    {
        Socket = NewSocket(Kind ? DATAGRAMS : 0);
        References = HostObjectReferences;
        Length = Fill(&Request, TDI_ADDRESS_TYPE_IP, AFD_SHARE_UNIQUE);
        BindStatus = STATUS_ADDRESS_ALREADY_EXISTS;
        HOST_CHECK(Bind(Socket, &Request, Length, NULL) == STATUS_ADDRESS_ALREADY_EXISTS && State(Socket) == SOCKET_STATE_CREATED);
        HOST_CHECK(Bind(Socket, &Request, Length, NULL) == STATUS_ADDRESS_ALREADY_EXISTS && State(Socket) == SOCKET_STATE_CREATED);
        BindStatus = STATUS_SUCCESS;
        HOST_CHECK(HostObjectReferences == References && !Socket->Waiting);
        HOST_CHECK(Bind(Socket, &Request, Length, NULL) == STATUS_SUCCESS && State(Socket) == SOCKET_STATE_BOUND);
        CloseSocket(Socket);
    }
}

/* A socket has one address */
static VOID
Twice(VOID)
{
    PTEST_SOCKET Sockets[] = { BoundSocket(TDI_ADDRESS_TYPE_IP), ListeningSocket(TDI_ADDRESS_TYPE_IP), DatagramSocket() };
    BIND_REQUEST Request;
    ULONG Index, Length, Before;

    OpenAddresses = 0;
    for (Index = 0; Index < RTL_NUMBER_OF(Sockets); Index++)
    {
        Before = State(Sockets[Index]);
        Length = Fill(&Request, TDI_ADDRESS_TYPE_IP, AFD_SHARE_REUSE);
        HOST_CHECK(Bind(Sockets[Index], &Request, Length, NULL) == STATUS_ADDRESS_ALREADY_ASSOCIATED);
        HOST_CHECK(OpenAddresses == 0 && State(Sockets[Index]) == Before);
        CloseSocket(Sockets[Index]);
    }
    ForgetConnections();
}

static VOID
NoHandle(VOID)
{
    PTEST_SOCKET Socket;
    BIND_REQUEST Request;
    LONG References;
    ULONG Kind, Length;

    for (Kind = 0; Kind < 2; Kind++)
    {
        Socket = NewSocket(Kind ? DATAGRAMS : 0);
        References = HostObjectReferences;
        OpenAddresses = 0;
        Length = Fill(&Request, TDI_ADDRESS_TYPE_IP, AFD_SHARE_UNIQUE);
        HandleStatus = STATUS_INSUFFICIENT_RESOURCES;
        HOST_CHECK(Bind(Socket, &Request, Length, NULL) == STATUS_INSUFFICIENT_RESOURCES && State(Socket) == SOCKET_STATE_CREATED);
        HandleStatus = STATUS_SUCCESS;
        HOST_CHECK(OpenAddresses == 0 && HostObjectReferences == References && !Socket->Waiting);
        HOST_CHECK(Bind(Socket, &Request, Length, NULL) == STATUS_SUCCESS && OpenAddresses == 2);
        HOST_CHECK(State(Socket) == SOCKET_STATE_BOUND && !!Socket->Waiting == Kind);
        CloseSocket(Socket);
    }
}

static VOID
NoMemory(VOID)
{
    PTEST_SOCKET Socket;
    BIND_REQUEST Request;
    ULONG Kind, Length;
    LONG References, Fail;
    NTSTATUS Status;

    for (Kind = 0; Kind < 2; Kind++)
    {
        for (Fail = 1, Status = STATUS_NO_MEMORY; !NT_SUCCESS(Status); Fail++)
        {
            Socket = NewSocket(Kind ? DATAGRAMS : 0);
            References = HostObjectReferences;
            OpenAddresses = 0;
            Length = Fill(&Request, TDI_ADDRESS_TYPE_IP, AFD_SHARE_UNIQUE);
            HostPoolFailAfter = Fail;
            Status = Bind(Socket, &Request, Length, NULL);
            HostPoolFailAfter = -1;
            if (!NT_SUCCESS(Status))
            {
                HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "allocation %d: %x", Fail, Status);
                HOST_CHECK(State(Socket) == SOCKET_STATE_CREATED && !Socket->Waiting);
                HOST_CHECK_MSG(OpenAddresses == 0 && HostObjectReferences == References, "allocation %d: %d open", Fail, OpenAddresses);
                HOST_CHECK(Bind(Socket, &Request, Length, NULL) == STATUS_SUCCESS && !!Socket->Waiting == Kind);
            }
            CloseSocket(Socket);
            if (Fail > 20)
                HostFail("no bind works");
        }
        HOST_CHECK(Fail > 2);
    }
}

/* Every socket with an address receives */
static VOID
ReceivesAfterSend(VOID)
{
    PTEST_SOCKET Socket = NewSocket(DATAGRAMS);
    AFD_WSABUF Buffer = { 1, "x" };
    TA_IP_ADDRESS Address;
    CALL Call;

    SetAddress(&Address, 7);
    RtlZeroMemory(&Call.Request.SendTo, sizeof(Call.Request.SendTo));
    Call.Request.SendTo.BufferArray = &Buffer;
    Call.Request.SendTo.BufferCount = 1;
    Call.Request.SendTo.TdiConnection.RemoteAddress = &Address;
    Call.Request.SendTo.TdiConnection.RemoteAddressLength = sizeof(Address);
    Binding = Socket;
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SEND_DATAGRAM, sizeof(Call.Request.SendTo));
    Binding = NULL;
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && State(Socket) == SOCKET_STATE_BOUND);
    HOST_CHECK(Socket->Waiting != NULL);
    if (Socket->Waiting)
    {
        ArriveDatagram(Socket, STATUS_SUCCESS, 9, "answer", 6, NULL, 0);
        HOST_CHECK(Events(Socket) & AFD_EVENT_RECEIVE);
    }
    CloseSocket(Socket);
}

static VOID
BadAddresses(VOID)
{
    PTEST_SOCKET Socket = NewSocket(0);
    BIND_REQUEST Request;
    ULONG Length, Count;

    Length = Fill(&Request, TDI_ADDRESS_TYPE_IP, AFD_SHARE_UNIQUE);
    for (Count = 3; Count; Count <<= 1)
    {
        Request.Bind.Address.TAAddressCount = Count;
        HOST_CHECK(Bind(Socket, &Request, Length, NULL) == STATUS_INVALID_PARAMETER);
    }
    Request.Bind.Address.TAAddressCount = 0;
    HOST_CHECK(Bind(Socket, &Request, Length, NULL) == STATUS_INVALID_PARAMETER);

    OnProbe = ProbeSystem;
    Request.Bind.Address.TAAddressCount = 1;
    RtlCopyMemory(KernelBytes, &Request, Length);
    HOST_CHECK(Bind(Socket, KernelBytes, Length, NULL) == STATUS_ACCESS_VIOLATION);
    CallerMode = KernelMode;
    HOST_CHECK(Bind(Socket, KernelBytes, Length, NULL) == STATUS_SUCCESS);
    CallerMode = UserMode;
    OnProbe = NULL;
    CloseSocket(Socket);

    Socket = NewSocket(0);
    HOST_CHECK(Bind(Socket, NULL, 0, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Bind(Socket, NOWHERE, Length, NULL) == STATUS_ACCESS_VIOLATION);
    HOST_CHECK(State(Socket) == SOCKET_STATE_CREATED);
    CloseSocket(Socket);
}

VOID
TestBinding(VOID)
{
    Handles();
    Sharing();
    TwoAddresses();
    BadRequests();
    Refused();
    ReceivesAfterSend();
    Twice();
    NoHandle();
    NoMemory();
    BadAddresses();
}
