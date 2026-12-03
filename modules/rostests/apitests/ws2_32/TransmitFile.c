/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     TransmitFile through its extension pointer, on a socket bound to a completion port
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winsock2.h>
#include <mswsock.h>

#define TEST_FILE_BYTES 70000
#define TEST_OFFSET 1000

static BOOL
Connect(SOCKET *Client, SOCKET *Server)
{
    struct sockaddr_in Address = { 0 };
    int Length = sizeof(Address);
    SOCKET Listener;

    *Server = INVALID_SOCKET;
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    *Client = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED);
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (Listener == INVALID_SOCKET || *Client == INVALID_SOCKET ||
        bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) != 0 ||
        getsockname(Listener, (struct sockaddr *)&Address, &Length) != 0 ||
        listen(Listener, 1) != 0 ||
        connect(*Client, (struct sockaddr *)&Address, sizeof(Address)) != 0)
    {
        if (Listener != INVALID_SOCKET) closesocket(Listener);
        if (*Client != INVALID_SOCKET) closesocket(*Client);
        return FALSE;
    }
    *Server = accept(Listener, NULL, NULL);
    closesocket(Listener);
    if (*Server == INVALID_SOCKET) closesocket(*Client);
    return *Server != INVALID_SOCKET;
}

static DWORD
ReceiveAll(SOCKET Server, PUCHAR Buffer, DWORD Length)
{
    DWORD Total = 0;
    int Got;

    while (Total < Length && (Got = recv(Server, (char *)Buffer + Total, (int)(Length - Total), 0)) > 0)
        Total += (DWORD)Got;
    return Total;
}

static void
CheckTransmitPackets(SOCKET Client, SOCKET Server, HANDLE Port, HANDLE File, PUCHAR Data)
{
    GUID Guid = WSAID_TRANSMITPACKETS;
    LPFN_TRANSMITPACKETS TransmitPackets = NULL;
    TRANSMIT_PACKETS_ELEMENT Elements[3] = { 0 };
    OVERLAPPED Overlapped;
    LPOVERLAPPED Completed;
    HANDLE Event;
    ULONG_PTR Key;
    DWORD Bytes, Flags, i;
    BOOL Ret;
    CHAR Head[] = "before", Tail[] = "after";
    UCHAR Received[sizeof(Head) + 37 + sizeof(Tail)];

    Ret = WSAIoctl(Client, SIO_GET_EXTENSION_FUNCTION_POINTER, &Guid, sizeof(Guid),
                   &TransmitPackets, sizeof(TransmitPackets), &Bytes, NULL, NULL) == 0;
    ok(Ret && TransmitPackets != NULL, "No TransmitPackets pointer, error %d\n", WSAGetLastError());
    if (!Ret || !TransmitPackets) return;
    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Event != NULL, "Event creation failed, error %lu\n", GetLastError());
    if (!Event) return;
    Elements[0].dwElFlags = TP_ELEMENT_MEMORY | TP_ELEMENT_EOP;
    Elements[0].pBuffer = Head;
    Elements[0].cLength = sizeof(Head);
    Elements[1].dwElFlags = TP_ELEMENT_FILE;
    Elements[1].nFileOffset.QuadPart = 16383;
    Elements[1].hFile = File;
    Elements[1].cLength = 37;
    Elements[2].dwElFlags = TP_ELEMENT_MEMORY;
    Elements[2].pBuffer = Tail;
    Elements[2].cLength = sizeof(Tail);
    for (i = 0; i < 2; ++i)
    {
        ZeroMemory(&Overlapped, sizeof(Overlapped));
        ResetEvent(Event);
        Overlapped.hEvent = (HANDLE)((ULONG_PTR)Event | i);
        Ret = TransmitPackets(Client, Elements, 3, 0, &Overlapped, 0);
        ok(Ret || WSAGetLastError() == WSA_IO_PENDING, "TransmitPackets error %d\n", WSAGetLastError());
        if (!Ret && WSAGetLastError() != WSA_IO_PENDING) break;
        Bytes = ReceiveAll(Server, Received, sizeof(Received));
        ok(Bytes == sizeof(Received), "Received %lu bytes\n", Bytes);
        if (Bytes == sizeof(Received))
        {
            ok(!memcmp(Received, Head, sizeof(Head)) &&
               !memcmp(Received + sizeof(Head), Data + 16383, 37) &&
               !memcmp(Received + sizeof(Head) + 37, Tail, sizeof(Tail)),
               "Memory and file elements were delivered out of order or with incorrect contents\n");
        }
        ok_int(WaitForSingleObject(Event, 5000), WAIT_OBJECT_0);
        Flags = 0;
        Bytes = 0;
        Ret = WSAGetOverlappedResult(Client, &Overlapped, &Bytes, FALSE, &Flags);
        ok(Ret && Bytes == sizeof(Received), "Overlapped result %d, bytes %lu\n", Ret, Bytes);
        Completed = NULL;
        Key = 0;
        Ret = GetQueuedCompletionStatus(Port, &Bytes, &Key, &Completed, i ? 0 : 5000);
        if (!i)
            ok(Ret && Key == 0x55 && Completed == &Overlapped && Bytes == sizeof(Received),
               "Unexpected port completion %d, key %Iu, context %p, bytes %lu\n", Ret, Key, Completed, Bytes);
        else
            ok(!Ret && Completed == NULL && GetLastError() == WAIT_TIMEOUT,
               "Port completion was not suppressed: result %d, context %p\n", Ret, Completed);
    }
    CloseHandle(Event);
}

static void
CheckCancelledTransmitFile(LPFN_TRANSMITFILE TransmitFile)
{
    LARGE_INTEGER End, Position, Start;
    OVERLAPPED Overlapped;
    LPOVERLAPPED Completed;
    SOCKET Client, Server;
    DWORD Error, Bytes, Mode, i, Flags, Timeout = 5000;
    static CHAR Block[8192];
    int BufferSize = sizeof(Block), Count;
    u_long Nonblocking = 1;
    ULONG_PTR Key;
    HANDLE Port, File;
    WCHAR Dir[MAX_PATH], Path[MAX_PATH];
    BOOL Ret;
    CHAR Byte;

    GetTempPathW(MAX_PATH, Dir);
    if (!GetTempFileNameW(Dir, L"txc", 0, Path))
    {
        ok(0, "Could not create test file, error %lu\n", GetLastError());
        return;
    }
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    memset(Block, 0xa5, sizeof(Block));
    Ret = File != INVALID_HANDLE_VALUE;
    for (i = 0; Ret && i < 512; ++i)
        Ret = WriteFile(File, Block, sizeof(Block), &Bytes, NULL) && Bytes == sizeof(Block);
    if (File != INVALID_HANDLE_VALUE) CloseHandle(File);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                       FILE_FLAG_DELETE_ON_CLOSE, NULL);
    Ret = Ret && File != INVALID_HANDLE_VALUE && GetFileSizeEx(File, &End) &&
          End.QuadPart == 512 * sizeof(Block);
    ok(Ret, "Could not reopen verified file, error %lu\n", GetLastError());
    if (!Ret)
    {
        if (File != INVALID_HANDLE_VALUE) CloseHandle(File);
        DeleteFileW(Path);
        return;
    }
    for (Mode = 0; Mode < 2; ++Mode)
    {
        if (!Connect(&Client, &Server))
        {
            ok(0, "Loopback connection failed, error %d\n", WSAGetLastError());
            CloseHandle(File);
            return;
        }
        setsockopt(Server, SOL_SOCKET, SO_RCVBUF, (const char *)&BufferSize, sizeof(BufferSize));
        setsockopt(Client, SOL_SOCKET, SO_SNDBUF, (const char *)&BufferSize, sizeof(BufferSize));
        ioctlsocket(Client, FIONBIO, &Nonblocking);
        for (i = 0; i != 2048; ++i)
        {
            Count = send(Client, Block, sizeof(Block), 0);
            if (Count == SOCKET_ERROR)
                break;
        }
        ok(i < 2048 && WSAGetLastError() == WSAEWOULDBLOCK,
           "Could not establish send backpressure, error %d\n", WSAGetLastError());
        Port = CreateIoCompletionPort((HANDLE)Client, NULL, 0x81, 0);
        ok(Port != NULL, "Could not associate port, error %lu\n", GetLastError());
        if (Port)
        {
            ZeroMemory(&Overlapped, sizeof(Overlapped));
            Start.QuadPart = TEST_OFFSET;
            Ret = SetFilePointerEx(File, Start, NULL, FILE_BEGIN) &&
                  ReadFile(File, &Byte, 1, &Bytes, NULL) && Bytes == 1 && (BYTE)Byte == 0xa5;
            Start.QuadPart = 0;
            Ret = Ret && SetFilePointerEx(File, Start, &Position, FILE_BEGIN) && Position.QuadPart == 0;
            ok(Ret, "File offset or sampled data invalid before mode %lu\n", Mode);
            Overlapped.Offset = TEST_OFFSET;
            Ret = TransmitFile(Client, File, End.LowPart / 2, 0, &Overlapped, NULL, 0);
            Error = WSAGetLastError();
            ok(!Ret && Error == ERROR_IO_PENDING, "Mode %lu did not pend, error %lu\n", Mode, Error);
            if (!Ret && Error == ERROR_IO_PENDING)
            {
                Flags = 0;
                Ret = WSAGetOverlappedResult(Client, &Overlapped, &Bytes, FALSE, &Flags);
                Error = WSAGetLastError();
                ok(!Ret && Error == WSA_IO_INCOMPLETE, "Mode %lu already completed: %d, error %lu, bytes %lu\n",
                   Mode, Ret, Error, Bytes);
                if (Mode == 0 && !Ret && Error == WSA_IO_INCOMPLETE)
                {
                    Ret = CancelIoEx((HANDLE)Client, &Overlapped);
                    ok(Ret, "CancelIoEx failed, error %lu\n", GetLastError());
                }
                else if (Mode == 1 && !Ret && Error == WSA_IO_INCOMPLETE)
                {
                    ok_int(closesocket(Client), 0);
                    Client = INVALID_SOCKET;
                }
                Completed = NULL;
                Key = 0;
                Ret = GetQueuedCompletionStatus(Port, &Bytes, &Key, &Completed, 5000);
                Error = GetLastError();
                trace("TransmitFile mode %lu completion error %lu, bytes %lu\n", Mode, Error, Bytes);
                ok(!Ret && (Error == ERROR_OPERATION_ABORTED || Error == ERROR_NETNAME_DELETED ||
                            Error == ERROR_CONNECTION_ABORTED) && Key == 0x81 && Completed == &Overlapped,
                   "Mode %lu completion %d, error %lu, key %Iu, overlapped %p\n",
                   Mode, Ret, Error, Key, Completed);
                Ret = GetQueuedCompletionStatus(Port, &Bytes, &Key, &Completed, 0);
                ok(!Ret && GetLastError() == WAIT_TIMEOUT && Completed == NULL, "Duplicate completion\n");
            }
            CloseHandle(Port);
        }
        if (Client != INVALID_SOCKET) closesocket(Client);
        closesocket(Server);
    }
    CloseHandle(File);
    if (!Connect(&Client, &Server))
    {
        ok(0, "Follow-up loopback connection failed, error %d\n", WSAGetLastError());
        return;
    }
    setsockopt(Server, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout));
    ok_int(send(Client, "q", 1, 0), 1);
    ok(recv(Server, &Byte, 1, 0) == 1 && Byte == 'q', "Follow-up socket did not transfer data\n");
    closesocket(Client);
    closesocket(Server);
}

START_TEST(TransmitFile)
{
    GUID Guid = WSAID_TRANSMITFILE;
    LPFN_TRANSMITFILE pTransmitFile = NULL;
    WCHAR Path[MAX_PATH], Dir[MAX_PATH];
    PUCHAR Data, Received;
    SOCKET Client, Server;
    OVERLAPPED Overlapped = { 0 };
    LPOVERLAPPED Completed = NULL;
    ULONG_PTR Key = 0;
    HANDLE File, Port;
    WSADATA WsaData;
    DWORD Bytes = 0, Index, Got, Timeout = 5000;
    BOOL Ret;
    int Error;

    ok_int(WSAStartup(MAKEWORD(2, 2), &WsaData), 0);
    if (!Connect(&Client, &Server))
    {
        skip("No loopback connection: %d\n", WSAGetLastError());
        WSACleanup();
        return;
    }

    setsockopt(Server, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout));
    setsockopt(Client, SOL_SOCKET, SO_SNDTIMEO, (const char *)&Timeout, sizeof(Timeout));
    Error = WSAIoctl(Client, SIO_GET_EXTENSION_FUNCTION_POINTER, &Guid, sizeof(Guid),
                     &pTransmitFile, sizeof(pTransmitFile), &Bytes, NULL, NULL);
    ok(Error == 0, "WSAIoctl(WSAID_TRANSMITFILE) failed: %d\n", WSAGetLastError());
    ok(pTransmitFile != NULL, "No TransmitFile pointer\n");
    if (pTransmitFile == NULL)
        goto Close;

    Data = HeapAlloc(GetProcessHeap(), 0, TEST_FILE_BYTES);
    Received = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, TEST_FILE_BYTES);
    if (!Data || !Received)
    {
        skip("Out of memory\n");
        goto Free;
    }
    for (Index = 0; Index < TEST_FILE_BYTES; Index++)
        Data[Index] = (UCHAR)(Index * 7 + 3);
    GetTempPathW(MAX_PATH, Dir);
    GetTempFileNameW(Dir, L"tfx", 0, Path);
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        goto Free;
    ok(WriteFile(File, Data, TEST_FILE_BYTES, &Bytes, NULL) && Bytes == TEST_FILE_BYTES, "WriteFile failed\n");

    Port = CreateIoCompletionPort((HANDLE)Client, NULL, 0x55, 0);
    ok(Port != NULL, "CreateIoCompletionPort failed: %lu\n", GetLastError());

    Overlapped.Offset = TEST_OFFSET;
    SetLastError(0xdeadbeef);
    Ret = pTransmitFile(Client, File, TEST_FILE_BYTES - TEST_OFFSET, 0, &Overlapped, NULL, 0);
    Error = WSAGetLastError();
    ok(Ret || Error == ERROR_IO_PENDING, "TransmitFile returned %d, error %d\n", Ret, Error);

    Got = ReceiveAll(Server, Received, TEST_FILE_BYTES - TEST_OFFSET);
    ok(Got == TEST_FILE_BYTES - TEST_OFFSET, "Received %lu bytes\n", Got);
    ok(memcmp(Received, Data + TEST_OFFSET, Got) == 0, "The data does not start at the overlapped offset\n");

    if (Port != NULL)
    {
        Bytes = 0;
        Ret = GetQueuedCompletionStatus(Port, &Bytes, &Key, &Completed, 5000);
        ok(Ret, "No completion packet: %lu\n", GetLastError());
        ok(Completed == &Overlapped, "Completed %p, expected %p\n", Completed, &Overlapped);
        ok(Key == 0x55, "Key %Iu\n", Key);
        ok(Bytes == TEST_FILE_BYTES - TEST_OFFSET, "Completion reports %lu bytes\n", Bytes);
        Completed = &Overlapped;
        Ret = GetQueuedCompletionStatus(Port, &Bytes, &Key, &Completed, 0);
        ok(!Ret && GetLastError() == WAIT_TIMEOUT && Completed == NULL,
           "Unexpected second completion, result %d error %lu overlapped %p\n",
           Ret, GetLastError(), Completed);
        if (Got == TEST_FILE_BYTES - TEST_OFFSET)
            CheckTransmitPackets(Client, Server, Port, File, Data);
        CloseHandle(Port);
    }
    if (Got == TEST_FILE_BYTES - TEST_OFFSET)
        CheckCancelledTransmitFile(pTransmitFile);
    CloseHandle(File);

Free:
    HeapFree(GetProcessHeap(), 0, Data);
    HeapFree(GetProcessHeap(), 0, Received);
Close:
    closesocket(Client);
    closesocket(Server);
    WSACleanup();
}
