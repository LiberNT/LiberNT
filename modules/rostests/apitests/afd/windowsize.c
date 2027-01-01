/*
 * PROJECT:     ReactOS API Tests
 * LICENSE:     LGPL-2.1+ (https://spdx.org/licenses/LGPL-2.1+)
 * PURPOSE:     Test for AFD_INFO_RECEIVE_WINDOW_SIZE/AFD_INFO_SEND_WINDOW_SIZE
 * COPYRIGHT:   Copyright 2019 Pierre Schweitzer (pierre@reactos.org)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define INFO_LENGTH 16

static NTSTATUS
Request(HANDLE Socket, ULONG Code, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength, ULONG_PTR *Information)
{
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    HANDLE Event;

    *Information = 0;
    Status = NtCreateEvent(&Event, EVENT_ALL_ACCESS, NULL, NotificationEvent, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;
    Io.Status = STATUS_PENDING;
    Io.Information = 0;
    Status = NtDeviceIoControlFile(Socket, Event, NULL, NULL, &Io, Code, Input, InputLength, Output, OutputLength);
    if (Status == STATUS_PENDING)
    {
        NtWaitForSingleObject(Event, FALSE, NULL);
        Status = Io.Status;
    }
    if (NT_SUCCESS(Status))
        *Information = Io.Information;
    NtClose(Event);
    return Status;
}

static ULONG
Told(HANDLE Socket, ULONG Class)
{
    ULONG Size = 0xdeadbeef;
    NTSTATUS Status = AfdGetInformation(Socket, Class, NULL, &Size, NULL);

    ok(Status == STATUS_SUCCESS, "Class %lu cannot be asked: %lx\n", Class, Status);
    return Size;
}

static NTSTATUS
SetSize(HANDLE Socket, ULONG Class, ULONG Size)
{
    return AfdSetInformation(Socket, Class, NULL, &Size, NULL);
}

/* Only a connection has a send window of its own and tells what it was given. Everything else tells the default */
static void
CheckSizes(HANDLE Socket, const char *Kind, BOOL Connected)
{
    static const ULONG Sizes[] = { 0, 1, 8192, 65535, 65536, 65537, 1048576, 1048577, 16 * 1048576, 0xffffffff, 65536 };
    NTSTATUS Status;
    ULONG Index, Size;

    Size = Told(Socket, AFD_INFO_SEND_WINDOW_SIZE);
    ok(Size == 65536, "%s: the send window is %lu\n", Kind, Size);
    for (Index = 0; Index < ARRAYSIZE(Sizes); Index++)
    {
        Status = SetSize(Socket, AFD_INFO_SEND_WINDOW_SIZE, Sizes[Index]);
        ok(Status == STATUS_SUCCESS, "%s: send window %lu: %lx\n", Kind, Sizes[Index], Status);
        Size = Told(Socket, AFD_INFO_SEND_WINDOW_SIZE);
        ok(Size == (Connected ? Sizes[Index] : 65536), "%s: the send window is %lu after %lu\n", Kind, Size, Sizes[Index]);
        Status = SetSize(Socket, AFD_INFO_RECEIVE_WINDOW_SIZE, Sizes[Index]);
        ok(Status == STATUS_SUCCESS, "%s: receive window %lu: %lx\n", Kind, Sizes[Index], Status);
        Size = Told(Socket, AFD_INFO_RECEIVE_WINDOW_SIZE);
        ok(Size == 65536, "%s: the receive window is %lu after %lu\n", Kind, Size, Sizes[Index]);
    }
}

static void
CheckNewSocket(int Type, int Protocol, const char *Kind)
{
    SOCKADDR_IN Address = { AF_INET };
    NTSTATUS Status;
    HANDLE Socket;

    Status = AfdCreateSocket(&Socket, AF_INET, Type, Protocol);
    ok(Status == STATUS_SUCCESS, "%s: AfdCreateSocket failed with %lx\n", Kind, Status);
    if (Status != STATUS_SUCCESS)
        return;
    CheckSizes(Socket, Kind, FALSE);
    Status = AfdBind(Socket, (const struct sockaddr *)&Address, sizeof(Address));
    ok(Status == STATUS_SUCCESS, "%s: AfdBind failed with %lx\n", Kind, Status);
    CheckSizes(Socket, Kind, FALSE);
    NtClose(Socket);
}

/* A window of 0 or of more than there is memory for still sends */
static void
CheckSend(SOCKET From, SOCKET To, ULONG Size)
{
    char Data[8] = "";
    NTSTATUS Status = SetSize((HANDLE)From, AFD_INFO_SEND_WINDOW_SIZE, Size);
    int Sent, Received;

    Sent = send(From, "abc", 3, 0);
    Received = Sent == 3 ? recv(To, Data, 3, MSG_WAITALL) : 0;
    ok(Status == STATUS_SUCCESS && Sent == 3 && Received == 3 && !memcmp(Data, "abc", 3), "Window %lu: %lx, sent %d, received %d\n", Size,
       Status, Sent, Received);
}

static void
CheckConnections(void)
{
    SOCKET Listener, Client, Server = INVALID_SOCKET, Refused;
    SOCKADDR_IN Address = { AF_INET };
    LINGER Linger = { 1, 0 };
    int Length = sizeof(Address);
    ULONG Size;
    char Byte;

    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Refused = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Listener != INVALID_SOCKET && Client != INVALID_SOCKET && Refused != INVALID_SOCKET, "socket failed with %d\n", WSAGetLastError());
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Listener, (SOCKADDR *)&Address, sizeof(Address)) && !getsockname(Listener, (SOCKADDR *)&Address, &Length),
       "bind failed with %d\n", WSAGetLastError());

    /* Nobody listens yet */
    ok(connect(Refused, (SOCKADDR *)&Address, sizeof(Address)) == SOCKET_ERROR, "The connection was not refused\n");
    CheckSizes((HANDLE)Refused, "Refused", FALSE);
    closesocket(Refused);

    ok(!listen(Listener, 1), "listen failed with %d\n", WSAGetLastError());
    CheckSizes((HANDLE)Listener, "Listener", FALSE);

    /* What was set before is not kept for the connection */
    ok(SetSize((HANDLE)Client, AFD_INFO_SEND_WINDOW_SIZE, 12345) == STATUS_SUCCESS, "The size cannot be set\n");
    if (!connect(Client, (SOCKADDR *)&Address, sizeof(Address)))
        Server = accept(Listener, NULL, NULL);
    ok(Server != INVALID_SOCKET, "No connection: %d\n", WSAGetLastError());
    if (Server == INVALID_SOCKET)
        goto End;
    CheckSizes((HANDLE)Client, "Client", TRUE);
    CheckSizes((HANDLE)Server, "Server", TRUE);
    CheckSend(Client, Server, 0);
    CheckSend(Client, Server, 0xffffffff);
    CheckSend(Client, Server, 1);
    CheckSend(Client, Server, 65536);

    /* Neither end of the stream takes the size away */
    ok(SetSize((HANDLE)Client, AFD_INFO_SEND_WINDOW_SIZE, 4097) == STATUS_SUCCESS, "The size cannot be set\n");
    ok(!shutdown(Client, SD_SEND), "shutdown failed with %d\n", WSAGetLastError());
    Size = Told((HANDLE)Client, AFD_INFO_SEND_WINDOW_SIZE);
    ok(Size == 4097, "The send window is %lu after the shutdown\n", Size);
    ok(SetSize((HANDLE)Client, AFD_INFO_SEND_WINDOW_SIZE, 4098) == STATUS_SUCCESS, "The size cannot be set\n");
    Size = Told((HANDLE)Client, AFD_INFO_SEND_WINDOW_SIZE);
    ok(Size == 4098, "The send window is %lu when set after the shutdown\n", Size);
    ok(!setsockopt(Server, SOL_SOCKET, SO_LINGER, (const char *)&Linger, sizeof(Linger)), "SO_LINGER failed with %d\n", WSAGetLastError());
    closesocket(Server);
    ok(recv(Client, &Byte, 1, 0) == SOCKET_ERROR, "The connection was not reset\n");
    Size = Told((HANDLE)Client, AFD_INFO_SEND_WINDOW_SIZE);
    ok(Size == 4098, "The send window is %lu after the reset\n", Size);
    ok(SetSize((HANDLE)Client, AFD_INFO_SEND_WINDOW_SIZE, 4099) == STATUS_SUCCESS, "The size cannot be set\n");
    Size = Told((HANDLE)Client, AFD_INFO_SEND_WINDOW_SIZE);
    ok(Size == 4099, "The send window is %lu when set after the reset\n", Size);
End:
    closesocket(Client);
    closesocket(Listener);
}

static void
CheckClasses(HANDLE Socket)
{
    static const ULONG NotSet[] = { 0, 3, 5, 8, 99 }, NotAsked[] = { 0, 1, 2, 9, 11, 99 };
    NTSTATUS Status;
    ULONG Index, Value;

    for (Index = 0; Index < ARRAYSIZE(NotSet); Index++)
    {
        Status = SetSize(Socket, NotSet[Index], 0);
        ok(Status == STATUS_INVALID_PARAMETER, "Class %lu can be set: %lx\n", NotSet[Index], Status);
    }
    for (Index = 0; Index < ARRAYSIZE(NotAsked); Index++)
    {
        Status = AfdGetInformation(Socket, NotAsked[Index], NULL, &Value, NULL);
        ok(Status == STATUS_INVALID_PARAMETER, "Class %lu can be asked: %lx\n", NotAsked[Index], Status);
    }
}

/* Both buffers must hold a whole request, and the answer goes only to the output */
static void
CheckBuffers(HANDLE Socket)
{
    AFD_INFO Input = { AFD_INFO_SEND_WINDOW_SIZE }, Output;
    ULONG_PTR Information;
    NTSTATUS Status, Expected;
    ULONG Length;
    DWORD Old;
    PUCHAR Page;

    for (Length = 0; Length <= INFO_LENGTH + 1; Length++)
    {
        Expected = Length < INFO_LENGTH ? STATUS_BUFFER_TOO_SMALL : STATUS_SUCCESS;
        memset(&Output, 0xcc, sizeof(Output));
        Status = Request(Socket, IOCTL_AFD_GET_INFO, &Input, Length, &Output, INFO_LENGTH, &Information);
        ok(Status == Expected, "%lu bytes of input: %lx\n", Length, Status);
        ok(Information == (Status ? 0 : INFO_LENGTH), "%lu bytes of input: %lu came back\n", Length, (ULONG)Information);
        ok(Output.Information.Ulong == (Status ? 0xcccccccc : 65536) && Input.Information.Ulong == 0,
           "%lu bytes of input: the output is %lx, the input %lx\n", Length, Output.Information.Ulong, Input.Information.Ulong);
        memset(&Output, 0xcc, sizeof(Output));
        Status = Request(Socket, IOCTL_AFD_GET_INFO, &Input, INFO_LENGTH, &Output, Length, &Information);
        ok(Status == Expected, "%lu bytes of output: %lx\n", Length, Status);
        ok(Output.Information.Ulong == (Status ? 0xcccccccc : 65536), "%lu bytes of output: %lx\n", Length, Output.Information.Ulong);
        Status = Request(Socket, IOCTL_AFD_SET_INFO, &Input, Length, NULL, 0, &Information);
        ok(Status == Expected, "Set with %lu bytes: %lx\n", Length, Status);
    }

    Page = VirtualAlloc(NULL, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok(Page != NULL, "VirtualAlloc failed with %lu\n", GetLastError());
    if (!Page)
        return;
    for (Length = 1; Length <= sizeof(ULONG); Length++)
    {
        memcpy(Page + Length, &Input, INFO_LENGTH);
        Status = Request(Socket, IOCTL_AFD_GET_INFO, Page + Length, INFO_LENGTH, &Output, INFO_LENGTH, &Information);
        ok(Status == (Length % sizeof(ULONG) ? STATUS_DATATYPE_MISALIGNMENT_ERROR : STATUS_SUCCESS), "Input at %lu: %lx\n", Length, Status);
    }
    memcpy(Page, &Input, INFO_LENGTH);
    VirtualProtect(Page, 0x1000, PAGE_READONLY, &Old);
    memset(&Output, 0xcc, sizeof(Output));
    Status = Request(Socket, IOCTL_AFD_GET_INFO, Page, INFO_LENGTH, &Output, INFO_LENGTH, &Information);
    ok(Status == STATUS_SUCCESS && Output.Information.Ulong == 65536, "Input that cannot be written: %lx, %lx\n", Status,
       Output.Information.Ulong);
    Status = Request(Socket, IOCTL_AFD_SET_INFO, Page, INFO_LENGTH, NULL, 0, &Information);
    ok(Status == STATUS_SUCCESS, "Set with input that cannot be written: %lx\n", Status);
    Status = Request(Socket, IOCTL_AFD_GET_INFO, &Input, INFO_LENGTH, Page, INFO_LENGTH, &Information);
    ok(Status == STATUS_ACCESS_VIOLATION, "Output that cannot be written: %lx\n", Status);
    VirtualFree(Page, 0, MEM_RELEASE);
    Status = Request(Socket, IOCTL_AFD_SET_INFO, Page, INFO_LENGTH, NULL, 0, &Information);
    ok(Status == STATUS_ACCESS_VIOLATION, "Set without memory: %lx\n", Status);
}

START_TEST(windowsize)
{
    WSADATA Data;
    SOCKET Socket;
    int Error = WSAStartup(MAKEWORD(2, 2), &Data);

    ok(!Error, "WSAStartup returned %d\n", Error);
    if (Error)
        return;
    CheckNewSocket(SOCK_STREAM, IPPROTO_TCP, "Stream");
    CheckNewSocket(SOCK_DGRAM, IPPROTO_UDP, "Datagram");
    CheckConnections();
    Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Socket != INVALID_SOCKET, "socket failed with %d\n", WSAGetLastError());
    CheckClasses((HANDLE)Socket);
    CheckBuffers((HANDLE)Socket);
    closesocket(Socket);
    WSACleanup();
}

/* getsockopt alone can return the provider's cached value. Query AFD too. */
static void
CheckTcpBuffer(SOCKET Socket, ULONG Size)
{
    ULONG Actual = 0;
    NTSTATUS Status;
    int Length = sizeof(Actual);
    int Result = setsockopt(Socket, SOL_SOCKET, SO_RCVBUF, (const char *)&Size, sizeof(Size));

    ok(!Result, "setsockopt(SO_RCVBUF, %lu) failed with %d\n", Size, WSAGetLastError());
    Result = getsockopt(Socket, SOL_SOCKET, SO_RCVBUF, (char *)&Actual, &Length);
    ok(!Result && Actual == Size, "SO_RCVBUF returned %lu, expected %lu\n", Actual, Size);
    Actual = 0;
    Status = AfdGetInformation((HANDLE)Socket, AFD_INFO_RECEIVE_WINDOW_SIZE, NULL, &Actual, NULL);
    ok(Status == STATUS_SUCCESS, "AFD receive query failed with %lx\n", Status);
    ok(Actual == 65536, "AFD reported %lu after SO_RCVBUF %lu, expected 65536\n", Actual, Size);
    Status = AfdSetInformation((HANDLE)Socket, AFD_INFO_RECEIVE_WINDOW_SIZE, NULL, &Size, NULL);
    ok(Status == STATUS_SUCCESS, "AFD receive set failed with %lx\n", Status);
    Status = AfdGetInformation((HANDLE)Socket, AFD_INFO_RECEIVE_WINDOW_SIZE, NULL, &Actual, NULL);
    ok(Status == STATUS_SUCCESS, "AFD receive query failed with %lx\n", Status);
    ok(Actual == 65536, "AFD reported %lu after a direct request for %lu\n", Actual, Size);
}

static void
CheckLoopbackData(SOCKET Source, SOCKET Destination)
{
    static char Input[256 * 1024 + 1], Output[sizeof(Input)];
    ULONG Size = 1024 * 1024, Actual = 0;
    NTSTATUS Status;
    int Result, Offset;

    Result = setsockopt(Source, SOL_SOCKET, SO_SNDBUF, (const char *)&Size, sizeof(Size));
    ok(!Result, "SO_SNDBUF failed with %d\n", WSAGetLastError());
    Status = AfdGetInformation((HANDLE)Source, AFD_INFO_SEND_WINDOW_SIZE, NULL, &Actual, NULL);
    ok(Status == STATUS_SUCCESS && Actual == Size, "Connected send window %lu, status %lx\n", Actual, Status);

    for (Offset = 0; Offset < sizeof(Input); ++Offset)
        Input[Offset] = (char)(Offset ^ (Offset >> 8) ^ (Offset >> 16));
    for (Offset = 0; Offset < sizeof(Input); Offset += Result)
    {
        Result = send(Source, Input + Offset, sizeof(Input) - Offset, 0);
        if (Result <= 0)
        {
            ok(FALSE, "send failed at %d with %d\n", Offset, WSAGetLastError());
            return;
        }
    }
    Result = shutdown(Source, SD_SEND);
    ok(!Result, "shutdown failed with %d\n", WSAGetLastError());
    for (Offset = 0; Offset < sizeof(Output); Offset += Result)
    {
        Result = recv(Destination, Output + Offset, sizeof(Output) - Offset, 0);
        if (Result <= 0)
        {
            ok(FALSE, "recv returned %d at %d with %d\n", Result, Offset, WSAGetLastError());
            return;
        }
    }
    ok(!memcmp(Input, Output, sizeof(Input)), "Loopback payload changed\n");
    Result = recv(Destination, Output, 1, 0);
    ok(!Result, "Expected EOF, got %d\n", Result);
}

/* Cross the socket windows repeatedly. Use different read and write sizes
 * so a missing, duplicated or reordered byte cannot hide at a boundary. */
static char BulkData[8 * 1024 * 1024 + 17];

static DWORD WINAPI
SendBulk(void *Context)
{
    SOCKET Source = (SOCKET)Context;
    int Offset, Sent;

    for (Offset = 0; Offset < sizeof(BulkData); Offset += Sent)
    {
        int Size = min(256 * 1024 + 3, sizeof(BulkData) - Offset);
        Sent = send(Source, BulkData + Offset, Size, 0);
        if (Sent <= 0)
            break;
    }
    if (shutdown(Source, SD_SEND))
        return 0;
    return Offset;
}

static void
CheckBulk(SOCKET Source, SOCKET Destination)
{
    char Buffer[16381];
    DWORD Sent = 0, State = 1;
    int Offset, Received;
    BOOL Match = TRUE;
    HANDLE Thread;

    for (Offset = 0; Offset < sizeof(BulkData); ++Offset)
    {
        State = State * 1664525u + 1013904223u;
        BulkData[Offset] = (char)(State >> 24);
    }
    Thread = CreateThread(NULL, 0, SendBulk, (void *)Source, 0, NULL);
    ok(!!Thread, "CreateThread failed with %lu\n", GetLastError());
    if (!Thread)
        return;
    for (Offset = 0; ; Offset += Received)
    {
        Received = recv(Destination, Buffer, sizeof(Buffer), 0);
        if (Received <= 0)
            break;
        if (Received > sizeof(BulkData) - Offset)
        {
            Match = FALSE;
            break;
        }
        if (memcmp(Buffer, BulkData + Offset, Received))
            Match = FALSE;
    }
    if (Received)
        shutdown(Source, SD_BOTH);
    ok(!Received, "Expected EOF, got %d at %d\n", Received, Offset);
    ok(WaitForSingleObject(Thread, INFINITE) == WAIT_OBJECT_0, "Sender wait failed\n");
    ok(GetExitCodeThread(Thread, &Sent) && Sent == sizeof(BulkData), "Sender wrote %lu bytes\n", Sent);
    ok(Offset == sizeof(BulkData), "Received %d bytes\n", Offset);
    ok(Match, "Bulk loopback data changed\n");
    CloseHandle(Thread);
}

START_TEST(tcpbuffers)
{
    WSADATA Data;
    SOCKET Listener, Client, Server = INVALID_SOCKET;
    SOCKADDR_IN Address = {0};
    int Length = sizeof(Address);
    int Error = WSAStartup(MAKEWORD(2, 2), &Data);

    ok(!Error, "WSAStartup returned %d\n", Error);
    if (Error)
        return;
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Listener != INVALID_SOCKET && Client != INVALID_SOCKET, "socket failed with %d\n", WSAGetLastError());
    if (Listener == INVALID_SOCKET || Client == INVALID_SOCKET)
        goto End;
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CheckTcpBuffer(Client, 32768);
    CheckTcpBuffer(Client, 1048576);
    if (bind(Listener, (SOCKADDR *)&Address, Length) || listen(Listener, 1) ||
        getsockname(Listener, (SOCKADDR *)&Address, &Length) ||
        connect(Client, (SOCKADDR *)&Address, Length))
    {
        ok(FALSE, "Loopback setup failed with %d\n", WSAGetLastError());
        goto End;
    }
    Server = accept(Listener, NULL, NULL);
    ok(Server != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());
    if (Server != INVALID_SOCKET)
    {
        CheckTcpBuffer(Server, 32768);
        CheckTcpBuffer(Server, 1048576);
        CheckBulk(Client, Server);
        CheckLoopbackData(Server, Client);
    }
End:
    if (Server != INVALID_SOCKET)
        closesocket(Server);
    if (Client != INVALID_SOCKET)
        closesocket(Client);
    if (Listener != INVALID_SOCKET)
        closesocket(Listener);
    WSACleanup();
}
