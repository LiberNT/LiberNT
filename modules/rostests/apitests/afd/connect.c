/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IOCTL_AFD_CONNECT, and the data that goes with the begin and the end of a connection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

/* The request is private to the driver and its library, both systems have the address behind a header of their own */
#define HEADER (is_reactos() ? FIELD_OFFSET(AFD_CONNECT_INFO, RemoteAddress) : 3 * sizeof(ULONG64))
#define ADDRESS_LENGTH (FIELD_OFFSET(TRANSPORT_ADDRESS, Address[0].Address) + TDI_ADDRESS_LENGTH_IP)

typedef struct _CONNECT_CALL
{
    UCHAR Request[96];
    ULONG Length;
    IO_STATUS_BLOCK IoStatus;
    HANDLE Event;
} CONNECT_CALL, *PCONNECT_CALL;

static
VOID
Fill(
    _Out_ PCONNECT_CALL Call,
    _In_ USHORT Port,
    _In_ ULONG Count)
{
    PTA_IP_ADDRESS Address = (PTA_IP_ADDRESS)(Call->Request + HEADER);

    ZeroMemory(Call, sizeof(*Call));
    Address->TAAddressCount = Count;
    Address->Address[0].AddressLength = TDI_ADDRESS_LENGTH_IP;
    Address->Address[0].AddressType = TDI_ADDRESS_TYPE_IP;
    Address->Address[0].Address[0].sin_port = htons(Port);
    Address->Address[0].Address[0].in_addr = htonl(INADDR_LOOPBACK);
    Call->Length = (ULONG)HEADER + ADDRESS_LENGTH;
}

static
NTSTATUS
Start(
    _Inout_ PCONNECT_CALL Call,
    _In_ HANDLE Socket,
    _In_ ULONG Code,
    _In_opt_ PVOID Input,
    _In_ ULONG InputLength,
    _Out_opt_ PVOID Output,
    _In_ ULONG OutputLength)
{
    NTSTATUS Status = NtCreateEvent(&Call->Event, EVENT_ALL_ACCESS, NULL, NotificationEvent, FALSE);

    if (!NT_SUCCESS(Status))
        return Status;
    Call->IoStatus.Information = 0x5a5a;
    return NtDeviceIoControlFile(Socket, Call->Event, NULL, NULL, &Call->IoStatus, Code, Input, InputLength, Output, OutputLength);
}

static
NTSTATUS
Finish(
    _Inout_ PCONNECT_CALL Call,
    _In_ NTSTATUS Status)
{
    if (Status == STATUS_PENDING)
    {
        NtWaitForSingleObject(Call->Event, FALSE, NULL);
        Status = Call->IoStatus.Status;
    }
    NtClose(Call->Event);
    return Status;
}

static
NTSTATUS
Connect(
    _In_ HANDLE Socket,
    _In_ USHORT Port,
    _In_ ULONG Count)
{
    CONNECT_CALL Call;

    Fill(&Call, Port, Count);
    return Finish(&Call, Start(&Call, Socket, IOCTL_AFD_CONNECT, Call.Request, Call.Length, NULL, 0));
}

static
HANDLE
NewSocket(
    _In_ int Type,
    _In_ BOOL Bound)
{
    struct sockaddr_in Address = { AF_INET };
    HANDLE Socket = NULL;
    NTSTATUS Status;

    Status = AfdCreateSocket(&Socket, AF_INET, Type, Type == SOCK_STREAM ? IPPROTO_TCP : IPPROTO_UDP);
    ok(Status == STATUS_SUCCESS, "AfdCreateSocket %lx\n", Status);
    if (NT_SUCCESS(Status) && Bound)
    {
        Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        Status = AfdBind(Socket, (const struct sockaddr *)&Address, sizeof(Address));
        ok(Status == STATUS_SUCCESS, "AfdBind %lx\n", Status);
    }
    return Socket;
}

/* A port with a listener, and one that nobody listens on */
static
SOCKET
Listen(
    _Out_ PUSHORT Port,
    _In_ BOOL Listens)
{
    struct sockaddr_in Address = { AF_INET };
    int Length = sizeof(Address);
    SOCKET Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)), "bind %d\n", WSAGetLastError());
    ok(!getsockname(Listener, (struct sockaddr *)&Address, &Length), "getsockname %d\n", WSAGetLastError());
    if (Listens)
        ok(!listen(Listener, 5), "listen %d\n", WSAGetLastError());
    *Port = ntohs(Address.sin_port);
    return Listener;
}

START_TEST(connect)
{
    USHORT Open, Closed;
    SOCKET Listener, Other;
    HANDLE Socket;
    CONNECT_CALL Call;
    IO_STATUS_BLOCK Cancelled;
    NTSTATUS Status;
    WSADATA Data;
    ULONG Index;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup\n");
    Listener = Listen(&Open, TRUE);
    Other = Listen(&Closed, FALSE);

    /* The driver does not bind a socket for a program */
    Socket = NewSocket(SOCK_STREAM, FALSE);
    Status = Connect(Socket, Open, 1);
    ok(Status == STATUS_INVALID_PARAMETER, "stream without an address: %lx\n", Status);
    NtClose(Socket);
    Socket = NewSocket(SOCK_DGRAM, FALSE);
    Status = Connect(Socket, Open, 1);
    ok(Status == STATUS_INVALID_PARAMETER, "datagrams without an address: %lx\n", Status);
    NtClose(Socket);

    Socket = NewSocket(SOCK_STREAM, TRUE);
    Fill(&Call, Open, 1);
    for (Index = 1; Index < HEADER + FIELD_OFFSET(TRANSPORT_ADDRESS, Address[0].Address); Index += 3)
    {
        Status = Finish(&Call, Start(&Call, Socket, IOCTL_AFD_CONNECT, Call.Request, Index, NULL, 0));
        ok(Status == STATUS_INVALID_PARAMETER, "%lu bytes: %lx\n", Index, Status);
    }
    Status = Finish(&Call, Start(&Call, Socket, IOCTL_AFD_CONNECT, (PVOID)(ULONG_PTR)0x1000, Call.Length, NULL, 0));
    ok(Status == STATUS_ACCESS_VIOLATION, "no memory: %lx\n", Status);
    Status = Connect(Socket, Open, 0);
    ok(Status == STATUS_INVALID_PARAMETER, "no address: %lx\n", Status);
    Status = Connect(Socket, Open, 3);
    ok(Status == STATUS_INVALID_PARAMETER, "3 addresses: %lx\n", Status);

    /* What fails leaves the socket as it was, and so does a program that gives up */
    for (Index = 0; Index < 2; Index++)
    {
        Status = Connect(Socket, Closed, 1);
        ok(Status == STATUS_CONNECTION_REFUSED, "nobody listens: %lx\n", Status);
    }
    Fill(&Call, Closed, 1);
    Status = Start(&Call, Socket, IOCTL_AFD_CONNECT, Call.Request, Call.Length, NULL, 0);
    if (Status == STATUS_PENDING && NT_SUCCESS(NtCancelIoFile(Socket, &Cancelled)))
    {
        Status = Finish(&Call, Status);
        ok(Status == STATUS_CANCELLED || Status == STATUS_CONNECTION_REFUSED, "given up: %lx\n", Status);
    }
    else
    {
        Status = Finish(&Call, Status);
        ok(Status == STATUS_CONNECTION_REFUSED, "too late to give up: %lx\n", Status);
    }
    Status = Connect(Socket, Open, 1);
    ok(Status == STATUS_SUCCESS, "somebody listens: %lx\n", Status);
    Status = AfdSend(Socket, "x", 1);
    ok(Status == STATUS_SUCCESS, "AfdSend %lx\n", Status);
    NtClose(Socket);

    Socket = NewSocket(SOCK_DGRAM, TRUE);
    for (Index = 0; Index < 2; Index++)
    {
        Status = Connect(Socket, Closed, 1);
        ok(Status == STATUS_SUCCESS, "datagrams: %lx\n", Status);
    }
    NtClose(Socket);
    closesocket(Listener);
    closesocket(Other);
    WSACleanup();
}

static
NTSTATUS
Bytes(
    _In_ HANDLE Socket,
    _In_ ULONG Code,
    _In_opt_ PVOID Input,
    _In_ ULONG InputLength,
    _Out_opt_ PVOID Output,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR Information)
{
    CONNECT_CALL Call;
    NTSTATUS Status = Finish(&Call, Start(&Call, Socket, Code, Input, InputLength, Output, OutputLength));

    *Information = Call.IoStatus.Information;
    return Status;
}

/* Private too: the bytes are in the input of the request on one system, and in its output on the other one */
static
NTSTATUS
Give(
    _In_ HANDLE Socket,
    _In_ ULONG Code,
    _In_ PVOID Data,
    _In_ ULONG Length)
{
    ULONG_PTR Information;

    if (is_reactos())
        return Bytes(Socket, Code, Data, Length, NULL, 0, &Information);
    return Bytes(Socket, Code, NULL, 0, Data, Length, &Information);
}

START_TEST(connectdata)
{
    static const ULONG Sets[] = { IOCTL_AFD_SET_CONNECT_DATA, IOCTL_AFD_SET_CONNECT_OPTIONS, IOCTL_AFD_SET_DISCONNECT_DATA,
                                  IOCTL_AFD_SET_DISCONNECT_OPTIONS };
    static const ULONG Gets[] = { IOCTL_AFD_GET_CONNECT_DATA, IOCTL_AFD_GET_CONNECT_OPTIONS, IOCTL_AFD_GET_DISCONNECT_DATA,
                                  IOCTL_AFD_GET_DISCONNECT_OPTIONS };
    static const ULONG Sizes[] = { IOCTL_AFD_SET_CONNECT_DATA_SIZE, IOCTL_AFD_SET_CONNECT_OPTIONS_SIZE, IOCTL_AFD_SET_DISCONNECT_DATA_SIZE,
                                   IOCTL_AFD_SET_DISCONNECT_OPTIONS_SIZE };
    HANDLE Stream = NewSocket(SOCK_STREAM, TRUE), Datagrams = NewSocket(SOCK_DGRAM, TRUE);
    CHAR Data[4] = "bye", Read[16];
    ULONG_PTR Information;
    ULONG Index, Size = 8;
    NTSTATUS Status;

    for (Index = 0; Index < RTL_NUMBER_OF(Sets); Index++)
    {
        Status = Bytes(Stream, Gets[Index], NULL, 0, Read, sizeof(Read), &Information);
        ok(Status == STATUS_SUCCESS && Information == 0,
           "kind %lu: nothing there: %lx, %Iu\n", Index, Status, (size_t)Information);
        Status = Give(Stream, Sizes[Index], &Size, sizeof(Size) - 1);
        ok(Status == STATUS_INVALID_PARAMETER, "kind %lu: short size: %lx\n", Index, Status);
        Status = Give(Stream, Sizes[Index], &Size, sizeof(Size));
        ok(Status == STATUS_SUCCESS, "kind %lu: size: %lx\n", Index, Status);

        Status = Give(Stream, Sets[Index], Data, 3);
        ok(Status == STATUS_SUCCESS, "kind %lu: data: %lx\n", Index, Status);
        Status = Give(Stream, Sets[Index], NULL, 0);
        ok(Status == STATUS_SUCCESS, "kind %lu: no data: %lx\n", Index, Status);
        Status = Give(Stream, Sets[Index], (PVOID)(ULONG_PTR)0x1000, 3);
        ok(Status == STATUS_ACCESS_VIOLATION, "kind %lu: no memory: %lx\n", Index, Status);
        Status = Bytes(Stream, Gets[Index], NULL, 0, Read, sizeof(Read), &Information);
        ok(Status == STATUS_SUCCESS && Information == Size,
           "kind %lu: own data: %lx, %Iu\n", Index, Status, (size_t)Information);

        Status = Bytes(Datagrams, Gets[Index], NULL, 0, Read, sizeof(Read), &Information);
        ok(Status == STATUS_SUCCESS && Information == 0,
           "kind %lu: datagrams have none: %lx, %Iu\n", Index, Status, (size_t)Information);
        Status = Give(Datagrams, Sets[Index], Data, 3);
        ok(Status == STATUS_INVALID_PARAMETER, "kind %lu: datagrams take none: %lx\n", Index, Status);
        Status = Give(Datagrams, Sizes[Index], &Size, sizeof(Size));
        ok(Status == STATUS_INVALID_PARAMETER, "kind %lu: datagrams take no size: %lx\n", Index, Status);
    }
    NtClose(Stream);
    NtClose(Datagrams);
}
