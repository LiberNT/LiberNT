/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the TransmitPackets extension function
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"
#include <mswsock.h>

#define FILE_LENGTH (64 * 1024 + 123)

typedef struct _RECEIVER
{
    SOCKET Socket;
    PUCHAR Buffer;
    ULONG Expected;
    ULONG Received;
    int LastResult;
} RECEIVER, *PRECEIVER;

static UCHAR FileData[FILE_LENGTH];
static UCHAR Received[FILE_LENGTH + 256];
static CHAR MemoryPart[] = "memory element of the transfer";
static CHAR MemoryPart2[] = "-second memory-";

static DWORD WINAPI
ReceiverThread(PVOID Parameter)
{
    PRECEIVER Receiver = Parameter;
    int Result;

    while (Receiver->Received < Receiver->Expected)
    {
        Result = recv(Receiver->Socket, (char *)Receiver->Buffer + Receiver->Received,
                      Receiver->Expected - Receiver->Received, 0);
        if (Result <= 0)
        {
            Receiver->LastResult = Result;
            return 0;
        }
        Receiver->Received += Result;
    }
    Receiver->LastResult = 1;
    return 0;
}

static HANDLE
StartReceiver(PRECEIVER Receiver, SOCKET Socket, ULONG Expected)
{
    HANDLE Thread;

    ZeroMemory(Receiver, sizeof(*Receiver));
    ZeroMemory(Received, sizeof(Received));
    Receiver->Socket = Socket;
    Receiver->Buffer = Received;
    Receiver->Expected = Expected;
    Thread = CreateThread(NULL, 0, ReceiverThread, Receiver, 0, NULL);
    ok(Thread != NULL, "CreateThread failed, error %lu\n", GetLastError());
    return Thread;
}

static BOOL
ConnectedPair(SOCKET *Client, SOCKET *Server)
{
    struct sockaddr_in Address;
    int Length = sizeof(Address);
    SOCKET Listener;

    *Client = *Server = INVALID_SOCKET;
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Listener != INVALID_SOCKET, "socket failed, error %d\n", WSAGetLastError());
    if (Listener == INVALID_SOCKET)
        return FALSE;

    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)), "bind failed, error %d\n", WSAGetLastError());
    ok(!listen(Listener, 1), "listen failed, error %d\n", WSAGetLastError());
    ok(!getsockname(Listener, (struct sockaddr *)&Address, &Length), "getsockname failed, error %d\n", WSAGetLastError());

    *Client = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED);
    ok(*Client != INVALID_SOCKET, "WSASocket failed, error %d\n", WSAGetLastError());
    ok(!connect(*Client, (struct sockaddr *)&Address, sizeof(Address)), "connect failed, error %d\n", WSAGetLastError());
    *Server = accept(Listener, NULL, NULL);
    ok(*Server != INVALID_SOCKET, "accept failed, error %d\n", WSAGetLastError());
    closesocket(Listener);
    return *Client != INVALID_SOCKET && *Server != INVALID_SOCKET;
}

static LPFN_TRANSMITPACKETS
GetTransmitPackets(SOCKET Socket)
{
    GUID TransmitPacketsGuid = WSAID_TRANSMITPACKETS;
    LPFN_TRANSMITPACKETS TransmitPackets = NULL;
    DWORD Bytes = 0xdeadbeef;
    int Result;

    Result = WSAIoctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, &TransmitPacketsGuid, sizeof(TransmitPacketsGuid),
                      &TransmitPackets, sizeof(TransmitPackets), &Bytes, NULL, NULL);
    ok(Result == 0, "WSAIoctl returned %d, error %d\n", Result, WSAGetLastError());
    ok(TransmitPackets != NULL, "TransmitPackets pointer is NULL\n");
    ok(Bytes == sizeof(TransmitPackets), "WSAIoctl returned %lu bytes\n", Bytes);
    return Result == 0 ? TransmitPackets : NULL;
}

static HANDLE
CreateDataFile(VOID)
{
    CHAR Directory[MAX_PATH], Path[MAX_PATH];
    HANDLE File;
    DWORD Written = 0;
    ULONG i;

    for (i = 0; i < FILE_LENGTH; i++)
        FileData[i] = (UCHAR)(i * 7 + i / 251);

    GetTempPathA(sizeof(Directory), Directory);
    GetTempFileNameA(Directory, "tp", 0, Path);
    File = CreateFileA(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile failed, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return NULL;
    ok(WriteFile(File, FileData, FILE_LENGTH, &Written, NULL), "WriteFile failed, error %lu\n", GetLastError());
    ok(Written == FILE_LENGTH, "Written %lu\n", Written);
    return File;
}

/* memory + file element ordering on a stream socket, file element covering the whole file */
static VOID
TestMemoryAndFile(LPFN_TRANSMITPACKETS TransmitPackets, HANDLE File)
{
    TRANSMIT_PACKETS_ELEMENT Elements[2];
    const ULONG Expected = sizeof(MemoryPart) - 1 + FILE_LENGTH;
    SOCKET Client, Server;
    RECEIVER Receiver;
    HANDLE Thread;
    DWORD Position;
    BOOL Result;

    if (!ConnectedPair(&Client, &Server))
        return;

    ZeroMemory(Elements, sizeof(Elements));
    Elements[0].dwElFlags = TP_ELEMENT_MEMORY;
    Elements[0].cLength = sizeof(MemoryPart) - 1;
    Elements[0].pBuffer = MemoryPart;
    Elements[1].dwElFlags = TP_ELEMENT_FILE;
    Elements[1].cLength = 0; /* whole file */
    Elements[1].hFile = File;
    Elements[1].nFileOffset.QuadPart = 0;

    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    Thread = StartReceiver(&Receiver, Server, Expected);
    Result = TransmitPackets(Client, Elements, 2, 0, NULL, 0);
    ok(Result, "TransmitPackets failed, error %d\n", WSAGetLastError());
    if (!Result)
        closesocket(Client);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);

    ok(Receiver.Received == Expected, "Received %lu of %lu bytes\n", Receiver.Received, Expected);
    ok(!memcmp(Received, MemoryPart, sizeof(MemoryPart) - 1), "Memory part differs\n");
    ok(!memcmp(Received + sizeof(MemoryPart) - 1, FileData, FILE_LENGTH), "File data differs\n");
    Position = SetFilePointer(File, 0, NULL, FILE_CURRENT);
    ok(Position == 0, "File pointer moved to %lu\n", Position);

    if (Result)
        closesocket(Client);
    closesocket(Server);
}

/* file element with explicit offset and length, then a second memory element */
static VOID
TestFileOffsetThenMemory(LPFN_TRANSMITPACKETS TransmitPackets, HANDLE File, ULONG Offset)
{
    TRANSMIT_PACKETS_ELEMENT Elements[2];
    const ULONG FileChunk = 3000;
    const DWORD Initial = 7;
    const ULONG Expected = FileChunk + sizeof(MemoryPart2) - 1;
    SOCKET Client, Server;
    RECEIVER Receiver;
    HANDLE Thread;
    DWORD Position;
    BOOL Result;

    if (!ConnectedPair(&Client, &Server))
        return;

    ZeroMemory(Elements, sizeof(Elements));
    Elements[0].dwElFlags = TP_ELEMENT_FILE;
    Elements[0].cLength = FileChunk;
    Elements[0].hFile = File;
    Elements[0].nFileOffset.QuadPart = Offset;
    Elements[1].dwElFlags = TP_ELEMENT_MEMORY;
    Elements[1].cLength = sizeof(MemoryPart2) - 1;
    Elements[1].pBuffer = MemoryPart2;

    Position = SetFilePointer(File, Initial, NULL, FILE_BEGIN);
    ok(Position == Initial, "Could not seek to %lu, error %lu\n", Initial, GetLastError());
    Thread = StartReceiver(&Receiver, Server, Expected);
    Result = TransmitPackets(Client, Elements, 2, 0, NULL, 0);
    ok(Result, "TransmitPackets failed, error %d\n", WSAGetLastError());
    if (!Result)
        closesocket(Client);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);

    ok(Receiver.Received == Expected, "Received %lu of %lu bytes\n", Receiver.Received, Expected);
    ok(!memcmp(Received, FileData + (Offset ? Offset : Initial), FileChunk),
       "File chunk differs for offset %lu\n", Offset);
    ok(!memcmp(Received + FileChunk, MemoryPart2, sizeof(MemoryPart2) - 1), "Memory part differs\n");
    Position = SetFilePointer(File, 0, NULL, FILE_CURRENT);
    ok(Position == Initial, "File pointer moved to %lu for offset %lu\n", Position, Offset);

    if (Result)
        closesocket(Client);
    closesocket(Server);
}

/* Windows 11 rejects a file element with offset -1, despite the documentation
 * promising transmission from the current position: pin the observed behavior. */
static VOID
TestNegativeOffset(LPFN_TRANSMITPACKETS TransmitPackets, HANDLE File)
{
    TRANSMIT_PACKETS_ELEMENT Element;
    SOCKET Client, Server;
    BOOL Result;

    if (!ConnectedPair(&Client, &Server))
        return;

    ZeroMemory(&Element, sizeof(Element));
    Element.dwElFlags = TP_ELEMENT_FILE;
    Element.cLength = 100;
    Element.hFile = File;
    Element.nFileOffset.QuadPart = -1;

    SetFilePointer(File, 500, NULL, FILE_BEGIN);
    SetLastError(0xdeadbeef);
    Result = TransmitPackets(Client, &Element, 1, 0, NULL, 0);
    ok(!Result, "TransmitPackets succeeded for offset -1\n");
    ok(WSAGetLastError() == ERROR_INVALID_PARAMETER, "Error %d\n", WSAGetLastError());

    closesocket(Client);
    closesocket(Server);
}

static VOID
TestOverlapped(LPFN_TRANSMITPACKETS TransmitPackets, HANDLE File)
{
    TRANSMIT_PACKETS_ELEMENT Element;
    const ULONG Length = 40000;
    SOCKET Client, Server;
    OVERLAPPED Overlapped;
    RECEIVER Receiver;
    HANDLE Event, Thread;
    DWORD Bytes = 0;
    BOOL Result;

    if (!ConnectedPair(&Client, &Server))
        return;

    ZeroMemory(&Element, sizeof(Element));
    Element.dwElFlags = TP_ELEMENT_FILE;
    Element.cLength = Length;
    Element.hFile = File;
    Element.nFileOffset.QuadPart = 0;

    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Event != NULL, "CreateEvent failed, error %lu\n", GetLastError());
    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.hEvent = Event;

    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    Thread = StartReceiver(&Receiver, Server, Length);
    Result = TransmitPackets(Client, &Element, 1, 0, &Overlapped, 0);
    if (!Result)
        ok(WSAGetLastError() == WSA_IO_PENDING, "TransmitPackets failed, error %d\n", WSAGetLastError());
    if (Result || WSAGetLastError() == WSA_IO_PENDING)
    {
        ok(GetOverlappedResult((HANDLE)Client, &Overlapped, &Bytes, TRUE), "GetOverlappedResult failed, error %lu\n", GetLastError());
        ok(Bytes == Length, "Overlapped reported %lu of %lu bytes\n", Bytes, Length);
    }
    closesocket(Client);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    closesocket(Server);
    CloseHandle(Event);

    ok(Receiver.Received == Length, "Received %lu bytes\n", Receiver.Received);
    ok(!memcmp(Received, FileData, Length), "File data differs\n");
}

static VOID
TestErrors(LPFN_TRANSMITPACKETS TransmitPackets, HANDLE File)
{
    TRANSMIT_PACKETS_ELEMENT Element;
    SOCKET Socket;

    ZeroMemory(&Element, sizeof(Element));
    Element.dwElFlags = TP_ELEMENT_MEMORY;
    Element.cLength = 1;
    Element.pBuffer = MemoryPart;

    SetLastError(0xdeadbeef);
    ok(!TransmitPackets(INVALID_SOCKET, &Element, 1, 0, NULL, 0), "TransmitPackets succeeded\n");
    ok(WSAGetLastError() == WSAENOTSOCK, "Error %d\n", WSAGetLastError());

    Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    SetLastError(0xdeadbeef);
    ok(!TransmitPackets(Socket, &Element, 1, 0, NULL, 0), "TransmitPackets succeeded\n");
    ok(WSAGetLastError() == WSAENOTCONN, "Error %d\n", WSAGetLastError());
    closesocket(Socket);
}

/* datagram socket: memory elements without EOP merge into one datagram, EOP splits */
static VOID
TestDatagramEop(LPFN_TRANSMITPACKETS TransmitPackets)
{
    TRANSMIT_PACKETS_ELEMENT Elements[3];
    SOCKET Sender = INVALID_SOCKET, ReceiverSock = INVALID_SOCKET;
    struct sockaddr_in Address;
    int Length = sizeof(Address);
    UCHAR Datagram[256];
    int Result;
    BOOL Ok;
    int Timeout = 2000;

    ReceiverSock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    Sender = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(ReceiverSock != INVALID_SOCKET && Sender != INVALID_SOCKET, "socket failed, error %d\n", WSAGetLastError());
    if (ReceiverSock == INVALID_SOCKET || Sender == INVALID_SOCKET)
        goto Cleanup;

    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(ReceiverSock, (struct sockaddr *)&Address, sizeof(Address)), "bind failed, error %d\n", WSAGetLastError());
    ok(!getsockname(ReceiverSock, (struct sockaddr *)&Address, &Length), "getsockname failed\n");
    ok(!connect(Sender, (struct sockaddr *)&Address, sizeof(Address)), "connect failed, error %d\n", WSAGetLastError());
    setsockopt(ReceiverSock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout));

    /* "mem" + "ory" merge into one datagram, then EOP; "end" follows in a second datagram */
    ZeroMemory(Elements, sizeof(Elements));
    Elements[0].dwElFlags = TP_ELEMENT_MEMORY;
    Elements[0].cLength = 3;
    Elements[0].pBuffer = (PVOID)"mem";
    Elements[1].dwElFlags = TP_ELEMENT_MEMORY | TP_ELEMENT_EOP;
    Elements[1].cLength = 3;
    Elements[1].pBuffer = (PVOID)"ory";
    Elements[2].dwElFlags = TP_ELEMENT_MEMORY | TP_ELEMENT_EOP;
    Elements[2].cLength = 3;
    Elements[2].pBuffer = (PVOID)"end";

    Ok = TransmitPackets(Sender, Elements, 3, 0, NULL, 0);
    ok(Ok, "TransmitPackets failed, error %d\n", WSAGetLastError());
    if (!Ok)
        goto Cleanup;

    Result = recv(ReceiverSock, (char *)Datagram, sizeof(Datagram), 0);
    ok(Result == 6, "First datagram %d bytes, error %d\n", Result, WSAGetLastError());
    if (Result == 6)
        ok(!memcmp(Datagram, "memory", 6), "First datagram differs\n");
    Result = recv(ReceiverSock, (char *)Datagram, sizeof(Datagram), 0);
    ok(Result == 3, "Second datagram %d bytes, error %d\n", Result, WSAGetLastError());
    if (Result == 3)
        ok(!memcmp(Datagram, "end", 3), "Second datagram differs\n");

Cleanup:
    if (Sender != INVALID_SOCKET)
        closesocket(Sender);
    if (ReceiverSock != INVALID_SOCKET)
        closesocket(ReceiverSock);
}

START_TEST(TransmitPackets)
{
    LPFN_TRANSMITPACKETS TransmitPackets;
    WSADATA WsaData;
    SOCKET Socket;
    HANDLE File;

    ok(WSAStartup(MAKEWORD(2, 2), &WsaData) == 0, "WSAStartup failed\n");

    Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Socket != INVALID_SOCKET, "socket failed, error %d\n", WSAGetLastError());
    if (Socket == INVALID_SOCKET)
    {
        WSACleanup();
        return;
    }

    TransmitPackets = GetTransmitPackets(Socket);
    closesocket(Socket);
    if (!TransmitPackets)
    {
        WSACleanup();
        return;
    }

    File = CreateDataFile();
    if (!File)
    {
        WSACleanup();
        return;
    }

    TestErrors(TransmitPackets, File);
    TestMemoryAndFile(TransmitPackets, File);
    TestFileOffsetThenMemory(TransmitPackets, File, 1000);
    TestFileOffsetThenMemory(TransmitPackets, File, 0);
    TestNegativeOffset(TransmitPackets, File);
    TestOverlapped(TransmitPackets, File);
    TestDatagramEop(TransmitPackets);

    CloseHandle(File);
    WSACleanup();
}
