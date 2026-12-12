/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IOCTL_AFD_ACCEPT takes only a new socket and keeps the connection when it refuses the handle
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static
NTSTATUS
SocketIoctl(
    _In_ SOCKET Socket,
    _In_ ULONG Code,
    _In_opt_ PVOID Input,
    _In_ ULONG InputLength,
    _Out_opt_ PVOID Output,
    _In_ ULONG OutputLength)
{
    IO_STATUS_BLOCK IoStatus;
    HANDLE Event;
    NTSTATUS Status;

    Status = NtCreateEvent(&Event, EVENT_ALL_ACCESS, NULL, NotificationEvent, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtDeviceIoControlFile((HANDLE)Socket, Event, NULL, NULL, &IoStatus, Code, Input, InputLength, Output,
                                   OutputLength);
    if (Status == STATUS_PENDING)
    {
        NtWaitForSingleObject(Event, FALSE, NULL);
        Status = IoStatus.Status;
    }
    NtClose(Event);
    return Status;
}

static
NTSTATUS
AcceptInto(
    _In_ SOCKET Listener,
    _In_ ULONG SequenceNumber,
    _In_ HANDLE Handle)
{
    AFD_ACCEPT_DATA Data = { 0 };

    Data.SequenceNumber = SequenceNumber;
    Data.ListenHandle = Handle;
    return SocketIoctl(Listener, IOCTL_AFD_ACCEPT, &Data, sizeof(Data), NULL, 0);
}

static
VOID
TestHandle(
    _In_ SOCKET Listener,
    _In_ const struct sockaddr_in *Address,
    _In_ HANDLE Handle,
    _In_ NTSTATUS Expected,
    _In_ PCSTR Name)
{
    ULONG_PTR Received[64];
    PAFD_RECEIVED_ACCEPT_DATA Pending = (PAFD_RECEIVED_ACCEPT_DATA)Received;
    SOCKET Client, Server;
    NTSTATUS Status;
    int Result;

    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Server = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Client != INVALID_SOCKET && Server != INVALID_SOCKET, "socket failed: %d\n", WSAGetLastError());
    Result = connect(Client, (const struct sockaddr *)Address, sizeof(*Address));
    ok(Result == 0, "%s: connect failed: %d\n", Name, WSAGetLastError());
    if (Result == 0)
    {
        Status = SocketIoctl(Listener, IOCTL_AFD_WAIT_FOR_LISTEN, NULL, 0, Received, sizeof(Received));
        ok(Status == STATUS_SUCCESS, "%s: waiting for the connection returned 0x%lx\n", Name, Status);
        Status = AcceptInto(Listener, Pending->SequenceNumber, Handle);
        ok(Status == Expected, "%s: the accept returned 0x%lx\n", Name, Status);
        if (!NT_SUCCESS(Status))
        {
            Status = AcceptInto(Listener, Pending->SequenceNumber, (HANDLE)Server);
            ok(Status == STATUS_SUCCESS, "%s: accepting into a new socket afterwards returned 0x%lx\n", Name, Status);
        }
    }
    closesocket(Server);
    closesocket(Client);
}

START_TEST(accepthandle)
{
    struct sockaddr_in Address = { 0 }, Any = { 0 };
    WCHAR FileName[MAX_PATH];
    HANDLE Event, File, Limited = NULL;
    SOCKET Listener, Client, Server, Bound, Datagram, Fresh;
    char Buffer[4] = { 0 };
    WSADATA WsaData;
    int Length = sizeof(Address), Result;

    Result = WSAStartup(MAKEWORD(2, 2), &WsaData);
    ok(Result == 0, "WSAStartup failed: %d\n", Result);
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Result = bind(Listener, (struct sockaddr *)&Address, sizeof(Address));
    ok(Result == 0, "bind failed: %d\n", WSAGetLastError());
    Result = listen(Listener, 5);
    ok(Result == 0, "listen failed: %d\n", WSAGetLastError());
    Result = getsockname(Listener, (struct sockaddr *)&Address, &Length);
    ok(Result == 0, "getsockname failed: %d\n", WSAGetLastError());

    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Result = connect(Client, (struct sockaddr *)&Address, sizeof(Address));
    ok(Result == 0, "connect failed: %d\n", WSAGetLastError());
    Server = Result == 0 ? accept(Listener, NULL, NULL) : INVALID_SOCKET;
    ok(Server != INVALID_SOCKET, "accept failed: %d\n", WSAGetLastError());
    if (Server != INVALID_SOCKET)
    {
        ok(send(Client, "abc", 4, 0) == 4, "send failed: %d\n", WSAGetLastError());
        ok(recv(Server, Buffer, sizeof(Buffer), MSG_WAITALL) == 4 && !strcmp(Buffer, "abc"),
           "the accepted socket received '%.3s', error %d\n", Buffer, WSAGetLastError());
        TestHandle(Listener, &Address, (HANDLE)Server, STATUS_INVALID_PARAMETER, "a connected socket");
        closesocket(Server);
    }
    closesocket(Client);

    GetModuleFileNameW(NULL, FileName, ARRAYSIZE(FileName));
    File = CreateFileW(FileName, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Event != NULL, "CreateEventW failed: %lu\n", GetLastError());

    Any.sin_family = AF_INET;
    Bound = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Result = bind(Bound, (struct sockaddr *)&Any, sizeof(Any));
    ok(Result == 0, "bind failed: %d\n", WSAGetLastError());
    Datagram = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(Datagram != INVALID_SOCKET, "socket failed: %d\n", WSAGetLastError());
    Fresh = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(DuplicateHandle(GetCurrentProcess(), (HANDLE)Fresh, GetCurrentProcess(), &Limited, SYNCHRONIZE, FALSE, 0),
       "DuplicateHandle failed: %lu\n", GetLastError());

    TestHandle(Listener, &Address, UlongToHandle(0xdeadbee0), STATUS_INVALID_HANDLE, "an invalid handle");
    TestHandle(Listener, &Address, File, STATUS_INVALID_HANDLE, "a file");
    TestHandle(Listener, &Address, Event, STATUS_OBJECT_TYPE_MISMATCH, "an event");
    TestHandle(Listener, &Address, (HANDLE)Listener, STATUS_INVALID_PARAMETER, "the listening socket");
    TestHandle(Listener, &Address, (HANDLE)Bound, STATUS_INVALID_PARAMETER, "a bound socket");
    TestHandle(Listener, &Address, (HANDLE)Datagram, STATUS_INVALID_PARAMETER, "a datagram socket");
    TestHandle(Listener, &Address, Limited, STATUS_SUCCESS, "a new socket without data access");

    CloseHandle(Limited);
    closesocket(Fresh);
    closesocket(Datagram);
    closesocket(Bound);
    CloseHandle(Event);
    CloseHandle(File);
    closesocket(Listener);
    WSACleanup();
}
