/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check Winsock file-transfer data, events and completion packets
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <apitest.h>
#include <winsock2.h>
#include <mswsock.h>

#define TEST_OFFSET 1000

static BOOL
OpenLoopback(SOCKET *Sender, SOCKET *Peer)
{
    SOCKADDR_IN Local = {0};
    int Size = sizeof(Local);
    DWORD Timeout = 5000;
    SOCKET Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    *Sender = *Peer = INVALID_SOCKET;
    if (Listener == INVALID_SOCKET)
        return FALSE;
    Local.sin_family = AF_INET;
    Local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(Listener, (SOCKADDR *)&Local, Size) || listen(Listener, 1) ||
        getsockname(Listener, (SOCKADDR *)&Local, &Size))
        goto Done;
    *Sender = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED);
    if (*Sender == INVALID_SOCKET || connect(*Sender, (SOCKADDR *)&Local, Size))
        goto Done;
    *Peer = accept(Listener, NULL, NULL);
    if (*Peer != INVALID_SOCKET &&
        setsockopt(*Peer, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout)))
    {
        closesocket(*Peer);
        *Peer = INVALID_SOCKET;
    }
Done:
    closesocket(Listener);
    if (*Peer == INVALID_SOCKET && *Sender != INVALID_SOCKET)
    {
        closesocket(*Sender);
        *Sender = INVALID_SOCKET;
    }
    return *Peer != INVALID_SOCKET;
}

static DWORD
ReceiveBytes(SOCKET Peer, BYTE *Output, DWORD Count)
{
    DWORD Left = Count;
    while (Left)
    {
        int Got = recv(Peer, (char *)Output, Left, 0);
        if (Got <= 0)
            break;
        Output += Got;
        Left -= Got;
    }
    return Count - Left;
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
        Bytes = ReceiveBytes(Server, Received, sizeof(Received));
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
               "Unexpected port completion %d, key %Iu, context %p, bytes %lu\n", Ret, (size_t)Key, Completed, Bytes);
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
        if (!OpenLoopback(&Client, &Server))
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
                ok(!Ret && Error == ERROR_OPERATION_ABORTED && Bytes == 0 && Key == 0x81 && Completed == &Overlapped,
                   "Mode %lu completion %d, error %lu, key %Iu, overlapped %p\n",
                   Mode, Ret, Error, (size_t)Key, Completed);
                Ret = GetQueuedCompletionStatus(Port, &Bytes, &Key, &Completed, 0);
                ok(!Ret && GetLastError() == WAIT_TIMEOUT && Completed == NULL, "Duplicate completion\n");
            }
            CloseHandle(Port);
        }
        if (Client != INVALID_SOCKET) closesocket(Client);
        closesocket(Server);
    }
    CloseHandle(File);
    if (!OpenLoopback(&Client, &Server))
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

static HANDLE
CreatePayload(BYTE *Data, DWORD Length)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    DWORD Index, Written;
    DWORD Chars = GetTempPathW(ARRAYSIZE(Directory), Directory);
    HANDLE File;

    if (!Chars || Chars >= ARRAYSIZE(Directory) || !GetTempFileNameW(Directory, L"wtx", 0, Path))
        return INVALID_HANDLE_VALUE;
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                       FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        DeleteFileW(Path);
        return INVALID_HANDLE_VALUE;
    }
    for (Index = 0; Index < Length; ++Index)
        Data[Index] = (BYTE)((Index >> 8) ^ (Index * 37));
    if (!WriteFile(File, Data, Length, &Written, NULL) || Written != Length)
    {
        CloseHandle(File);
        return INVALID_HANDLE_VALUE;
    }
    return File;
}

static void
CheckFileRange(LPFN_TRANSMITFILE Transmit, HANDLE File, SOCKET Sender, SOCKET Peer,
               HANDLE Queue, const BYTE *Data)
{
    static BYTE Delivered[69000];
    static OVERLAPPED Request;
    OVERLAPPED *Packet = NULL;
    ULONG_PTR Key = 0;
    DWORD Received, Sent = 0, Error;
    BOOL Success;

    Request.Offset = TEST_OFFSET;
    Success = Transmit(Sender, File, sizeof(Delivered), 0, &Request, NULL, 0);
    Error = Success ? ERROR_SUCCESS : WSAGetLastError();
    ok(Success || Error == WSA_IO_PENDING, "Submitting file range failed, error %lu\n", Error);
    if (!Success && Error != WSA_IO_PENDING)
        return;

    Received = ReceiveBytes(Peer, Delivered, sizeof(Delivered));
    ok(Received == sizeof(Delivered), "Peer received %lu of %Iu bytes\n", Received, sizeof(Delivered));
    ok(Received == sizeof(Delivered) && !memcmp(Delivered, Data + Request.Offset, sizeof(Delivered)),
       "File range differs from the requested contents\n");
    Success = GetQueuedCompletionStatus(Queue, &Sent, &Key, &Packet, 5000);
    ok(Success, "File transfer completion failed, error %lu\n", GetLastError());
    ok(Key == 0x55 && Packet == &Request, "Completion identity was %Ix, %p\n", (size_t)Key, Packet);
    ok(Sent == sizeof(Delivered), "Completion reported %lu bytes\n", Sent);
    if (!Packet)
    {
        CancelIoEx((HANDLE)Sender, &Request);
        GetQueuedCompletionStatus(Queue, &Sent, &Key, &Packet, 5000);
        return;
    }
    Success = GetQueuedCompletionStatus(Queue, &Sent, &Key, &Packet, 0);
    ok(!Success && !Packet && GetLastError() == WAIT_TIMEOUT, "Unexpected extra completion\n");
}

START_TEST(TransmitFile)
{
    static BYTE Data[TEST_OFFSET + 69000 + 27];
    WSADATA Wsa;
    SOCKET Sender, Peer;
    HANDLE Queue, File;
    GUID FileGuid = WSAID_TRANSMITFILE;
    LPFN_TRANSMITFILE Transmit = NULL;
    DWORD Size = 0;
    INT Result;

    Result = WSAStartup(MAKEWORD(2, 2), &Wsa);
    ok(!Result, "WSAStartup returned %d\n", Result);
    if (Result)
        return;
    if (!OpenLoopback(&Sender, &Peer))
    {
        ok(0, "Creating transfer endpoints failed, error %d\n", WSAGetLastError());
        WSACleanup();
        return;
    }
    Result = WSAIoctl(Sender, SIO_GET_EXTENSION_FUNCTION_POINTER, &FileGuid, sizeof(FileGuid),
                      &Transmit, sizeof(Transmit), &Size, NULL, NULL);
    ok(!Result && Transmit && Size == sizeof(Transmit), "TransmitFile lookup returned %d, size %lu\n", Result, Size);
    Queue = CreateIoCompletionPort((HANDLE)Sender, NULL, 0x55, 1);
    ok(Queue != NULL, "Port association failed, error %lu\n", GetLastError());
    File = CreatePayload(Data, sizeof(Data));
    ok(File != INVALID_HANDLE_VALUE, "Creating transfer input failed, error %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        if (Queue)
        {
            if (!Result && Transmit)
                CheckFileRange(Transmit, File, Sender, Peer, Queue, Data);
            CheckTransmitPackets(Sender, Peer, Queue, File, Data);
        }
        CloseHandle(File);
    }
    if (Queue)
        CloseHandle(Queue);
    closesocket(Peer);
    closesocket(Sender);
    if (!Result && Transmit)
        CheckCancelledTransmitFile(Transmit);
    WSACleanup();
}
