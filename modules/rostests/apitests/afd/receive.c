/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IOCTL_AFD_RECV, IOCTL_AFD_RECV_DATAGRAM and reads of the file: requests that are wrong, and those that wait
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define NOWHERE ((PVOID)(ULONG_PTR)0x1000)

typedef struct _PENDING_CALL
{
    HANDLE Socket;
    HANDLE Event;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Returned;
} PENDING_CALL, *PPENDING_CALL;

static
VOID
Begin(
    _Out_ PPENDING_CALL Call,
    _In_ HANDLE Socket)
{
    Call->Socket = Socket;
    Call->Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    Call->IoStatus.Status = STATUS_PENDING;
    Call->IoStatus.Information = 0;
}

/* A call that does not come back is cancelled */
static
NTSTATUS
End(
    _Inout_ PPENDING_CALL Call,
    _Out_opt_ PULONG_PTR Information)
{
    NTSTATUS Status = Call->Returned;
    IO_STATUS_BLOCK Cancelled;

    if (Status == STATUS_PENDING)
    {
        if (WaitForSingleObject(Call->Event, 2000) != WAIT_OBJECT_0)
        {
            NtCancelIoFile(Call->Socket, &Cancelled);
            WaitForSingleObject(Call->Event, INFINITE);
        }
        Status = Call->IoStatus.Status;
    }
    if (Information)
        *Information = NT_ERROR(Status) ? 0 : Call->IoStatus.Information;
    CloseHandle(Call->Event);
    return Status;
}

static
NTSTATUS
Ask(
    _In_ SOCKET Socket,
    _In_ ULONG Code,
    _In_opt_ PVOID Input,
    _In_ ULONG Length,
    _Out_opt_ PULONG_PTR Information)
{
    PENDING_CALL Call;

    Begin(&Call, (HANDLE)Socket);
    Call.Returned = NtDeviceIoControlFile(Call.Socket, Call.Event, NULL, NULL, &Call.IoStatus, Code, Input, Length, NULL, 0);
    return End(&Call, Information);
}

static
NTSTATUS
Take(
    _In_ SOCKET Socket,
    _In_opt_ PVOID Buffers,
    _In_ ULONG Count,
    _In_ ULONG TdiFlags,
    _Out_opt_ PULONG_PTR Information)
{
    AFD_RECV_INFO Request = { Buffers, Count, 0, TdiFlags };

    return Ask(Socket, IOCTL_AFD_RECV, &Request, sizeof(Request), Information);
}

static
NTSTATUS
TakeFrom(
    _In_ SOCKET Socket,
    _In_ ULONG TdiFlags,
    _In_opt_ PVOID Address,
    _In_opt_ PINT AddressLength)
{
    static CHAR Data[8];
    AFD_WSABUF Buffer = { sizeof(Data), Data };
    AFD_RECV_INFO_UDP Request = { &Buffer, 1, 0, TdiFlags, Address, AddressLength };

    return Ask(Socket, IOCTL_AFD_RECV_DATAGRAM, &Request, sizeof(Request), NULL);
}

static
BOOL
Connected(
    _Out_ SOCKET *Client,
    _Out_ SOCKET *Server)
{
    SOCKET Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    struct sockaddr_in Address = { AF_INET };
    int Length = sizeof(Address);

    *Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    *Server = INVALID_SOCKET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) && !listen(Listener, 1) &&
        !getsockname(Listener, (struct sockaddr *)&Address, &Length) && !connect(*Client, (struct sockaddr *)&Address, sizeof(Address)))
        *Server = accept(Listener, NULL, NULL);
    closesocket(Listener);
    return *Server != INVALID_SOCKET;
}

/* A datagram socket that sends to itself */
static
SOCKET
Datagram(VOID)
{
    SOCKET Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in Address = { AF_INET };
    int Length = sizeof(Address);

    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Socket, (struct sockaddr *)&Address, sizeof(Address)), "bind %d\n", WSAGetLastError());
    ok(!getsockname(Socket, (struct sockaddr *)&Address, &Length), "getsockname %d\n", WSAGetLastError());
    ok(!connect(Socket, (struct sockaddr *)&Address, sizeof(Address)), "connect %d\n", WSAGetLastError());
    return Socket;
}

static
VOID
Unreadable(
    _In_ SOCKET Socket,
    _In_ ULONG Code,
    _In_ ULONG Length)
{
    static UCHAR Zero[256];
    NTSTATUS Status;

    Status = Ask(Socket, Code, Zero, Length - 1, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "%lx, short: %lx\n", Code, Status);
    Status = Ask(Socket, Code, NOWHERE, Length, NULL);
    ok(Status == STATUS_ACCESS_VIOLATION, "%lx, nowhere: %lx\n", Code, Status);
    Status = Ask(Socket, Code, NULL, Length, NULL);
    ok(Status == STATUS_ACCESS_VIOLATION, "%lx, NULL: %lx\n", Code, Status);
}

static
VOID
TestStream(
    _In_ SOCKET Socket,
    _In_ SOCKET Peer)
{
    CHAR Data[8] = "";
    AFD_WSABUF One = { sizeof(Data), Data }, Two[2] = { { sizeof(Data), Data }, { 0xfffffff8, Data } };
    AFD_WSABUF Empty[3] = { { 0, NOWHERE }, { sizeof(Data), Data }, { 0, NULL } };
    ULONG_PTR Information;
    NTSTATUS Status;
    u_long Unread = 0;
    BOOL Inline;

    Unreadable(Socket, IOCTL_AFD_RECV, sizeof(AFD_RECV_INFO));
    Unreadable(Socket, IOCTL_AFD_SEND, sizeof(AFD_SEND_INFO));
    Unreadable(Socket, IOCTL_AFD_DISCONNECT, sizeof(AFD_DISCONNECT_INFO));
    Unreadable(Socket, IOCTL_AFD_EVENT_SELECT, sizeof(AFD_EVENT_SELECT_INFO));

    /* Windows gives the connection up if it finds out only while it copies data */
    One.buf = NOWHERE;
    Status = Take(Socket, &One, 1, TDI_RECEIVE_NORMAL, NULL);
    ok(Status == STATUS_ACCESS_VIOLATION, "buffer nowhere: %lx\n", Status);
    One.buf = Data;

    ok(send(Peer, "abc", 3, 0) == 3, "send %d\n", WSAGetLastError());
    Status = Take(Socket, &One, 1, 0, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "no kind of data: %lx\n", Status);
    Status = Take(Socket, &One, 1, TDI_RECEIVE_NORMAL | TDI_RECEIVE_EXPEDITED, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "both kinds of data: %lx\n", Status);
    Status = Take(Socket, &One, 0, TDI_RECEIVE_NORMAL, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "no buffers: %lx\n", Status);
    Status = Take(Socket, &One, 0x10000000, TDI_RECEIVE_NORMAL, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "too many buffers: %lx\n", Status);
    Status = Take(Socket, NULL, 1, TDI_RECEIVE_NORMAL, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "no list: %lx\n", Status);
    Status = Take(Socket, NOWHERE, 1, TDI_RECEIVE_NORMAL, NULL);
    ok(Status == STATUS_ACCESS_VIOLATION, "list nowhere: %lx\n", Status);
    Status = Take(Socket, Two, 2, TDI_RECEIVE_NORMAL, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "too much room: %lx\n", Status);

    Inline = TRUE;
    ok(!setsockopt(Socket, SOL_SOCKET, SO_OOBINLINE, (char *)&Inline, sizeof(Inline)), "SO_OOBINLINE %d\n", WSAGetLastError());
    Status = Take(Socket, &One, 1, TDI_RECEIVE_EXPEDITED, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "urgent although in line: %lx\n", Status);
    Inline = FALSE;
    ok(!setsockopt(Socket, SOL_SOCKET, SO_OOBINLINE, (char *)&Inline, sizeof(Inline)), "SO_OOBINLINE %d\n", WSAGetLastError());

    ok(!ioctlsocket(Socket, FIONREAD, &Unread) && Unread == 3, "%lu bytes are left\n", Unread);
    Status = Take(Socket, Empty, 3, TDI_RECEIVE_NORMAL, &Information);
    ok(Status == STATUS_SUCCESS && Information == 3 && !strcmp(Data,
       "abc"), "empty buffers: %lx, %Iu\n", Status, (size_t)Information);
}

/* The mode of the socket is for the calls of the library, a read of the file waits in any case */
static
VOID
TestRead(
    _In_ SOCKET Socket,
    _In_ SOCKET Peer)
{
    LARGE_INTEGER Offset = { { 0 } };
    u_long NonBlocking = 1;
    CHAR Data[8] = "";
    ULONG_PTR Information;
    PENDING_CALL Call;
    NTSTATUS Status;

    ok(!ioctlsocket(Socket, FIONBIO, &NonBlocking), "FIONBIO %d\n", WSAGetLastError());
    ok(recv(Socket, Data, sizeof(Data), 0) == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK, "recv %d\n", WSAGetLastError());

    Begin(&Call, (HANDLE)Socket);
    Call.Returned = NtReadFile(Call.Socket, Call.Event, NULL, NULL, &Call.IoStatus, Data, sizeof(Data), &Offset, NULL);
    ok(Call.Returned == STATUS_PENDING, "NtReadFile %lx\n", Call.Returned);
    ok(send(Peer, "def", 3, 0) == 3, "send %d\n", WSAGetLastError());
    Status = End(&Call, &Information);
    ok(Status == STATUS_SUCCESS && Information == 3 && !strcmp(Data,
       "def"), "read: %lx, %Iu\n", Status, (size_t)Information);

    NonBlocking = 0;
    ok(!ioctlsocket(Socket, FIONBIO, &NonBlocking), "FIONBIO %d\n", WSAGetLastError());
}

/* A datagram comes a moment after it was sent, also from the same computer */
static
BOOL
WaitForData(
    _In_ SOCKET Socket)
{
    struct timeval Limit = { 5, 0 };
    fd_set Sockets;

    FD_ZERO(&Sockets);
    FD_SET(Socket, &Sockets);
    return select(0, &Sockets, NULL, NULL, &Limit) == 1;
}

static
VOID
TestDatagram(
    _In_ SOCKET Socket)
{
    static UCHAR Address[0x100];
    AFD_RECV_INFO_UDP Request = { NULL, 0, 0, TDI_RECEIVE_NORMAL };
    AFD_WSABUF Buffer = { sizeof(Address), (PCHAR)Address };
    ULONG_PTR Information;
    u_long Unread = 0;
    NTSTATUS Status;
    INT Length = 16;

    Unreadable(Socket, IOCTL_AFD_RECV, sizeof(AFD_RECV_INFO));
    Unreadable(Socket, IOCTL_AFD_RECV_DATAGRAM, sizeof(AFD_RECV_INFO_UDP));
    Unreadable(Socket, IOCTL_AFD_SEND_DATAGRAM, sizeof(AFD_SEND_INFO_UDP));

    ok(send(Socket, "abc", 3, 0) == 3, "send %d\n", WSAGetLastError());
    Status = Take(Socket, &Buffer, 1, TDI_RECEIVE_EXPEDITED, NULL);
    ok(Status == STATUS_NOT_SUPPORTED, "urgent: %lx\n", Status);
    Status = TakeFrom(Socket, 0, Address, &Length);
    ok(Status == STATUS_NOT_SUPPORTED, "no kind of data: %lx\n", Status);
    Status = TakeFrom(Socket, TDI_RECEIVE_NORMAL | TDI_RECEIVE_EXPEDITED, Address, &Length);
    ok(Status == STATUS_NOT_SUPPORTED, "both kinds of data: %lx\n", Status);
    Status = TakeFrom(Socket, TDI_RECEIVE_NORMAL, Address, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "no place for the length: %lx\n", Status);
    Status = TakeFrom(Socket, TDI_RECEIVE_NORMAL, NULL, &Length);
    ok(Status == STATUS_INVALID_PARAMETER, "no place for the address: %lx\n", Status);
    Status = TakeFrom(Socket, TDI_RECEIVE_NORMAL, NOWHERE, &Length);
    ok(Status == STATUS_ACCESS_VIOLATION, "address nowhere: %lx\n", Status);
    Status = TakeFrom(Socket, TDI_RECEIVE_NORMAL, Address, NOWHERE);
    ok(Status == STATUS_ACCESS_VIOLATION, "length nowhere: %lx\n", Status);
    Length = 0;
    Status = TakeFrom(Socket, TDI_RECEIVE_NORMAL, Address, &Length);
    ok(Status == STATUS_INVALID_PARAMETER, "no room for the address: %lx\n", Status);

    ok(WaitForData(Socket), "no datagram came\n");
    ok(!ioctlsocket(Socket, FIONREAD, &Unread) && Unread == 3, "%lu bytes are left\n", Unread);
    Length = MAXLONG;
    Status = TakeFrom(Socket, TDI_RECEIVE_NORMAL, Address, &Length);
    ok(Status == STATUS_SUCCESS && Length == sizeof(struct sockaddr_in), "more room than there is: %lx, %d\n", Status, Length);

    ok(send(Socket, "abc", 3, 0) == 3, "send %d\n", WSAGetLastError());
    Status = Ask(Socket, IOCTL_AFD_RECV_DATAGRAM, &Request, sizeof(Request), &Information);
    ok(Status == STATUS_BUFFER_OVERFLOW && !Information, "no buffers: %lx, %Iu\n", Status, (size_t)Information);
    ok(!ioctlsocket(Socket, FIONREAD, &Unread) && !Unread, "%lu bytes are left\n", Unread);
}

START_TEST(receive)
{
    SOCKET Client, Server, Socket;
    WSADATA Data;

    if (WSAStartup(MAKEWORD(2, 2), &Data))
    {
        skip("no sockets\n");
        return;
    }
    if (Connected(&Client, &Server))
    {
        TestStream(Client, Server);
        TestRead(Client, Server);
        closesocket(Server);
    }
    else
    {
        skip("no connection\n");
    }
    closesocket(Client);
    Socket = Datagram();
    TestDatagram(Socket);
    closesocket(Socket);
    WSACleanup();
}
