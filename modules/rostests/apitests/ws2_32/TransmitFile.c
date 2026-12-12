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

/* Progress markers land in the kernel log over the serial console even when
 * the run dies later, unlike the flushed-at-exit stdout result file. */
static void
mark(const char *Text)
{
    OutputDebugStringA("TFXMARK ");
    OutputDebugStringA(Text);
    OutputDebugStringA("\n");
}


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

static SOCKET
ConnectToListener(SOCKET Listener, SOCKADDR_IN *Address)
{
    int Size = sizeof(*Address);
    SOCKET Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    if (Client == INVALID_SOCKET)
        return INVALID_SOCKET;
    if (!getsockname(Listener, (SOCKADDR *)Address, &Size) &&
        !connect(Client, (SOCKADDR *)Address, Size))
        return Client;
    closesocket(Client);
    return INVALID_SOCKET;
}

static SOCKET
OpenListener(SOCKADDR_IN *Address)
{
    int Size = sizeof(*Address);
    SOCKET Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    if (Listener == INVALID_SOCKET)
        return INVALID_SOCKET;
    ZeroMemory(Address, sizeof(*Address));
    Address->sin_family = AF_INET;
    Address->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (!bind(Listener, (SOCKADDR *)Address, sizeof(*Address)) &&
        !listen(Listener, 4) &&
        !getsockname(Listener, (SOCKADDR *)Address, &Size))
        return Listener;
    closesocket(Listener);
    return INVALID_SOCKET;
}

static LPFN_TRANSMITFILE
GetTransmitFile(SOCKET Socket)
{
    GUID Guid = WSAID_TRANSMITFILE;
    LPFN_TRANSMITFILE Transmit = NULL;
    DWORD Size = 0;

    if (WSAIoctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, &Guid, sizeof(Guid),
                 &Transmit, sizeof(Transmit), &Size, NULL, NULL) ||
        Size != sizeof(Transmit))
        return NULL;
    return Transmit;
}

static LPFN_TRANSMITPACKETS
GetTransmitPackets(SOCKET Socket)
{
    GUID Guid = WSAID_TRANSMITPACKETS;
    LPFN_TRANSMITPACKETS Transmit = NULL;
    DWORD Size = 0;

    if (WSAIoctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, &Guid, sizeof(Guid),
                 &Transmit, sizeof(Transmit), &Size, NULL, NULL) ||
        Size != sizeof(Transmit))
        return NULL;
    return Transmit;
}

static LPFN_ACCEPTEX
GetAcceptEx(SOCKET Socket)
{
    GUID Guid = WSAID_ACCEPTEX;
    LPFN_ACCEPTEX Accept = NULL;
    DWORD Size = 0;

    if (WSAIoctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, &Guid, sizeof(Guid),
                 &Accept, sizeof(Accept), &Size, NULL, NULL) ||
        Size != sizeof(Accept))
        return NULL;
    return Accept;
}

static LPFN_CONNECTEX
GetConnectEx(SOCKET Socket)
{
    GUID Guid = WSAID_CONNECTEX;
    LPFN_CONNECTEX Connect = NULL;
    DWORD Size = 0;

    if (WSAIoctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, &Guid, sizeof(Guid),
                 &Connect, sizeof(Connect), &Size, NULL, NULL) ||
        Size != sizeof(Connect))
        return NULL;
    return Connect;
}

/* Issue one overlapped TransmitFile and report how the submit itself went. */
static int
SubmitTransmit(LPFN_TRANSMITFILE Transmit, SOCKET Socket, HANDLE File, DWORD Length,
               OVERLAPPED *Overlapped, DWORD Flags)
{
    BOOL Ret;

    ZeroMemory(Overlapped, sizeof(*Overlapped));
    Overlapped->hEvent = WSACreateEvent();
    if (!Overlapped->hEvent)
        return -1;
    Ret = Transmit(Socket, File, Length, 0, Overlapped, NULL, Flags);
    if (Ret)
        return 0;
    return WSAGetLastError();
}

/* Wait for an overlapped operation, reporting the WSAGetOverlappedResult error. */
static int
AwaitTransmit(SOCKET Socket, OVERLAPPED *Overlapped, DWORD *Bytes, DWORD Timeout)
{
    DWORD Flags = 0;
    BOOL Ret;

    if (WaitForSingleObject(Overlapped->hEvent, Timeout) != WAIT_OBJECT_0)
        return -1;
    *Bytes = 0;
    Ret = WSAGetOverlappedResult(Socket, Overlapped, Bytes, FALSE, &Flags);
    if (Ret)
        return 0;
    return WSAGetLastError();
}

static void
CloseOverlapped(OVERLAPPED *Overlapped)
{
    if (Overlapped->hEvent)
        WSACloseEvent(Overlapped->hEvent);
    Overlapped->hEvent = NULL;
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

/* Probe how the flags-only error cases are reported at submit time. Each case
 * uses a fresh loopback pair so an unexpected success cannot corrupt later probes. */
static void
CheckTransmitMisuse(LPFN_TRANSMITFILE Transmit)
{
    static const struct {
        DWORD Flags;
        const char *Name;
    } Cases[] = {
        { TF_REUSE_SOCKET, "reuse-alone" },
        { TF_WRITE_BEHIND | TF_DISCONNECT, "writebehind-disconnect" },
        { TF_WRITE_BEHIND | TF_DISCONNECT | TF_REUSE_SOCKET, "writebehind-reuse" },
        { 0x40, "unknown-bit" },
        { TF_USE_SYSTEM_THREAD, "system-thread" },
    };
    OVERLAPPED Overlapped;
    HANDLE File;
    SOCKET Client, Server;
    DWORD Bytes;
    BYTE Data[64];
    int Error, Wait;
    UINT i;

    File = CreatePayload(Data, sizeof(Data));
    ok(File != INVALID_HANDLE_VALUE, "Creating misuse input failed, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        if (!OpenLoopback(&Client, &Server))
        {
            ok(0, "Misuse loopback connection failed, error %d\n", WSAGetLastError());
            break;
        }
        Error = SubmitTransmit(Transmit, Client, File, sizeof(Data), &Overlapped, Cases[i].Flags);
        if (Error == ERROR_IO_PENDING || Error == 0)
        {
            /* A valid combination: drain the peer and let it complete normally */
            BYTE Sink[sizeof(Data)];
            ReceiveBytes(Server, Sink, sizeof(Sink));
            Wait = AwaitTransmit(Client, &Overlapped, &Bytes, 5000);
            trace("misuse %s: pended, completion %d bytes %lu\n", Cases[i].Name, Wait, Bytes);
        }
        else
            trace("misuse %s: submit error %d\n", Cases[i].Name, Error);
        CloseOverlapped(&Overlapped);
        closesocket(Client);
        closesocket(Server);
    }
    /* A disconnect request on a socket that never connected */
    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (Client != INVALID_SOCKET)
    {
        Error = SubmitTransmit(Transmit, Client, File, sizeof(Data), &Overlapped, TF_DISCONNECT);
        trace("misuse disconnect-unconnected: submit error %d\n", Error);
        if (Error == ERROR_IO_PENDING || Error == 0)
        {
            CancelIoEx((HANDLE)Client, &Overlapped);
            Wait = AwaitTransmit(Client, &Overlapped, &Bytes, 5000);
            trace("misuse disconnect-unconnected: completion %d bytes %lu\n", Wait, Bytes);
        }
        CloseOverlapped(&Overlapped);
        closesocket(Client);
    }
    CloseHandle(File);
}

/* Probe the TF_DISCONNECT lifecycle on a connected TCP socket: when the
 * transmit completes relative to the peer closing, and what state the socket
 * is left in. */
static void
CheckTcpDisconnect(LPFN_TRANSMITFILE Transmit)
{
    UCHAR Contents[256], Received[sizeof(Contents)];
    OVERLAPPED Overlapped;
    SOCKADDR_IN Before, After;
    SOCKET Client, Server;
    DWORD Bytes, Timeout = 4000;
    HANDLE File;
    int Error, Got, Size;
    BOOL Same;

    File = CreatePayload(Contents, sizeof(Contents));
    ok(File != INVALID_HANDLE_VALUE, "Creating disconnect input failed, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    if (!OpenLoopback(&Client, &Server))
    {
        ok(0, "Disconnect loopback connection failed, error %d\n", WSAGetLastError());
        CloseHandle(File);
        return;
    }
    setsockopt(Server, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout));
    setsockopt(Client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout));
    Size = sizeof(Before);
    if (getsockname(Client, (SOCKADDR *)&Before, &Size))
        Before.sin_port = 0;

    Error = SubmitTransmit(Transmit, Client, File, sizeof(Contents), &Overlapped, TF_DISCONNECT);
    trace("disconnect: submit error %d\n", Error);
    mark("dsc-submit");
    if (Error == 0 || Error == ERROR_IO_PENDING)
    {
        Bytes = ReceiveBytes(Server, Received, sizeof(Received));
        mark("dsc-rx");
        ok(Bytes == sizeof(Received) && !memcmp(Received, Contents, sizeof(Contents)),
           "disconnect: peer received %lu bytes, content match %d\n", Bytes,
           Bytes == sizeof(Received) && !memcmp(Received, Contents, sizeof(Contents)));

        /* Poll for completion while the peer stays open */
        Error = AwaitTransmit(Client, &Overlapped, &Bytes, 1500);
        mark("dsc-await1");
        trace("disconnect: completion before peer close: error %d bytes %lu\n", Error, Bytes);
        if (Error == -1)
        {
            closesocket(Server);
            Server = INVALID_SOCKET;
            Error = AwaitTransmit(Client, &Overlapped, &Bytes, 5000);
            trace("disconnect: completion after peer close: error %d bytes %lu\n", Error, Bytes);
        }

        /* The peer must observe a graceful end of stream once the data is consumed */
        if (Server != INVALID_SOCKET)
        {
            Got = recv(Server, (char *)Received, sizeof(Received), 0);
            mark("dsc-postrecv");
            trace("disconnect: peer post-data recv %d error %d\n", Got, Got < 0 ? WSAGetLastError() : 0);
        }

        Error = send(Client, "x", 1, 0);
        mark("dsc-send");
        trace("disconnect: send after completion %d error %d\n", Error, Error < 0 ? WSAGetLastError() : 0);
        Error = recv(Client, (char *)Received, sizeof(Received), 0);
        mark("dsc-recv");
        trace("disconnect: recv after completion %d error %d\n", Error, Error < 0 ? WSAGetLastError() : 0);
        Size = sizeof(After);
        Error = getsockname(Client, (SOCKADDR *)&After, &Size);
        Same = !Error && After.sin_port == Before.sin_port && After.sin_addr.s_addr == Before.sin_addr.s_addr;
        trace("disconnect: getsockname after completion %d error %d same-address %d\n",
              Error, Error ? WSAGetLastError() : 0, Same);
        Size = sizeof(After);
        Error = getpeername(Client, (SOCKADDR *)&After, &Size);
        trace("disconnect: getpeername after completion %d error %d\n", Error, Error ? WSAGetLastError() : 0);
        Error = shutdown(Client, SD_SEND);
        mark("dsc-shutdown");
        trace("disconnect: shutdown after completion %d error %d\n", Error, Error ? WSAGetLastError() : 0);
    }
    CloseOverlapped(&Overlapped);
    if (Server != INVALID_SOCKET)
        closesocket(Server);
    mark("dsc-closepeer");
    closesocket(Client);
    mark("dsc-closeclient");
    CloseHandle(File);
}

/* Probe the TF_DISCONNECT | TF_REUSE_SOCKET lifecycle on an accepted socket:
 * completion relative to the peer close, unread receive data, and reuse of the
 * socket through AcceptEx. With UseAcceptEx the connection arrives through
 * AcceptEx first, the combination the documentation describes for recycling. */
static void
CheckTcpReuse(LPFN_TRANSMITFILE Transmit, BOOL UseAcceptEx)
{
    UCHAR Contents[128], Received[256];
    CHAR AcceptBuffer[2 * (sizeof(SOCKADDR_IN) + 16)];
    OVERLAPPED Overlapped, AcceptOverlapped;
    SOCKADDR_IN Address;
    SOCKET Listener, Client, Server, Client2;
    LPFN_ACCEPTEX AcceptEx;
    DWORD Bytes, Timeout = 4000;
    HANDLE File;
    BOOL Ret;
    int Error, Got;
    const char *Tag = UseAcceptEx ? "reusex" : "reuse";

    File = CreatePayload(Contents, sizeof(Contents));
    ok(File != INVALID_HANDLE_VALUE, "Creating reuse input failed, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    Listener = OpenListener(&Address);
    ok(Listener != INVALID_SOCKET, "%s: listener failed, error %d\n", Tag, WSAGetLastError());
    if (Listener == INVALID_SOCKET)
    {
        CloseHandle(File);
        return;
    }
    if (UseAcceptEx)
    {
        Server = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        AcceptEx = GetAcceptEx(Listener);
        ZeroMemory(&AcceptOverlapped, sizeof(AcceptOverlapped));
        AcceptOverlapped.hEvent = WSACreateEvent();
        Bytes = 0;
        Ret = AcceptEx && Server != INVALID_SOCKET &&
              AcceptEx(Listener, Server, AcceptBuffer, 0,
                       sizeof(SOCKADDR_IN) + 16, sizeof(SOCKADDR_IN) + 16, &Bytes, &AcceptOverlapped);
        Error = Ret ? 0 : WSAGetLastError();
        Client = ConnectToListener(Listener, &Address);
        if (!Ret && Error == ERROR_IO_PENDING)
            Error = AwaitTransmit(Listener, &AcceptOverlapped, &Bytes, 5000);
        trace("%s: initial AcceptEx error %d\n", Tag, Error);
        if (!Error)
        {
            Error = setsockopt(Server, SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT,
                               (const char *)&Listener, sizeof(Listener));
            trace("%s: initial update accept context %d error %d\n", Tag, Error, Error ? WSAGetLastError() : 0);
        }
        CloseOverlapped(&AcceptOverlapped);
        if (Error)
            goto Cleanup;
    }
    else
    {
        Client = ConnectToListener(Listener, &Address);
        Server = accept(Listener, NULL, NULL);
    }
    ok(Client != INVALID_SOCKET && Server != INVALID_SOCKET,
       "%s: connection failed, error %d\n", Tag, WSAGetLastError());
    if (Client == INVALID_SOCKET || Server == INVALID_SOCKET)
        goto Cleanup;
    setsockopt(Client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout));
    setsockopt(Server, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout));

    Error = SubmitTransmit(Transmit, Server, File, sizeof(Contents), &Overlapped,
                           TF_DISCONNECT | TF_REUSE_SOCKET);
    trace("%s: submit error %d\n", Tag, Error);    mark("reuse-submit\n");

    if (Error != 0 && Error != ERROR_IO_PENDING)
        goto Cleanup;

    Bytes = ReceiveBytes(Client, Received, sizeof(Contents));    mark("reuse-rxbytes\n");

    ok(Bytes == sizeof(Contents) && !memcmp(Received, Contents, sizeof(Contents)),
       "%s: client received %lu bytes, content match %d\n", Tag, Bytes,
       Bytes == sizeof(Contents) && !memcmp(Received, Contents, sizeof(Contents)));

    Error = AwaitTransmit(Server, &Overlapped, &Bytes, 1500);
    trace("%s: completion before peer close: error %d bytes %lu\n", Tag, Error, Bytes);    mark("reuse-await1\n");

    if (Error == -1)
    {
        closesocket(Client);
        Client = INVALID_SOCKET;
        Error = AwaitTransmit(Server, &Overlapped, &Bytes, 5000);
        trace("%s: completion after peer close: error %d bytes %lu\n", Tag, Error, Bytes);
    }
    if (Client != INVALID_SOCKET)
    {
        closesocket(Client);
        Client = INVALID_SOCKET;
    }

    Error = send(Server, "x", 1, 0);    mark("reuse-presend\n");

    trace("%s: send after completion %d error %d\n", Tag, Error, Error < 0 ? WSAGetLastError() : 0);
    Error = recv(Server, (char *)Received, sizeof(Received), 0);
    trace("%s: recv after completion %d error %d\n", Tag, Error, Error < 0 ? WSAGetLastError() : 0);    mark("reuse-recv\n");

    {
        SOCKADDR_IN Name;
        int Size = sizeof(Name);
        Error = getsockname(Server, (SOCKADDR *)&Name, &Size);
        trace("%s: getsockname after completion %d error %d port-zero %d\n", Tag,
              Error, Error ? WSAGetLastError() : 0, !Error && Name.sin_port == 0);
    }

    /* The documented reuse: hand the socket back to AcceptEx */
    AcceptEx = GetAcceptEx(Listener);
    ok(AcceptEx != NULL, "%s: no AcceptEx pointer, error %d\n", Tag, WSAGetLastError());
    if (!AcceptEx)
        goto Cleanup;
    ZeroMemory(&AcceptOverlapped, sizeof(AcceptOverlapped));
    AcceptOverlapped.hEvent = WSACreateEvent();
    Bytes = 0;
    Ret = AcceptEx(Listener, Server, AcceptBuffer, 0,
                   sizeof(SOCKADDR_IN) + 16, sizeof(SOCKADDR_IN) + 16, &Bytes, &AcceptOverlapped);
    Error = Ret ? 0 : WSAGetLastError();
    trace("%s: AcceptEx submit %d error %d\n", Tag, Ret, Error);    mark("reuse-acceptex\n");

    if (Ret || Error == ERROR_IO_PENDING)
    {
        Client2 = ConnectToListener(Listener, &Address);
        ok(Client2 != INVALID_SOCKET, "%s: second connect failed, error %d\n", Tag, WSAGetLastError());
        if (Client2 != INVALID_SOCKET)
        {
            Error = AwaitTransmit(Listener, &AcceptOverlapped, &Bytes, 5000);
            trace("%s: AcceptEx completion error %d bytes %lu\n", Tag, Error, Bytes);    mark("reuse-acceptdone\n");

            if (Error == 0)
            {
                Error = setsockopt(Server, SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT,
                                   (const char *)&Listener, sizeof(Listener));
                trace("%s: update accept context %d error %d\n", Tag, Error, Error ? WSAGetLastError() : 0);
                Error = send(Client2, "abc", 3, 0);
                ok(Error == 3, "%s: client2 send %d error %d\n", Tag, Error, Error < 0 ? WSAGetLastError() : 0);
                Got = recv(Server, (char *)Received, sizeof(Received), 0);
                trace("%s: reused socket recv %d error %d content %d\n", Tag,
                      Got, Got < 0 ? WSAGetLastError() : 0, Got == 3 && !memcmp(Received, "abc", 3));
                Error = send(Server, "de", 2, 0);
                trace("%s: reused socket send %d error %d\n", Tag, Error, Error < 0 ? WSAGetLastError() : 0);
                setsockopt(Client2, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout));
                Got = recv(Client2, (char *)Received, sizeof(Received), 0);
                trace("%s: client2 recv %d error %d content %d\n", Tag,
                      Got, Got < 0 ? WSAGetLastError() : 0, Got == 2 && !memcmp(Received, "de", 2));
            }
            closesocket(Client2);
        }
    }
    CloseOverlapped(&AcceptOverlapped);
Cleanup:
    CloseOverlapped(&Overlapped);    mark("reuse-precleanup\n");

    if (Client != INVALID_SOCKET)
        closesocket(Client);
    if (Server != INVALID_SOCKET)
        closesocket(Server);
    closesocket(Listener);
    CloseHandle(File);
}

/* Probe reuse of an outbound ConnectEx-established socket: after a disconnecting
 * reuse transmit, the documented recycling target is ConnectEx again. */
static void
CheckTcpReuseConnect(LPFN_TRANSMITFILE Transmit)
{
    UCHAR Contents[64], Received[128];
    OVERLAPPED Overlapped, ConnectOverlapped;
    SOCKADDR_IN Address, Any;
    SOCKET Listener, Client, Server;
    LPFN_CONNECTEX ConnectEx;
    DWORD Bytes, Timeout = 4000;
    HANDLE File;
    BOOL Ret;
    int Error, Got;

    File = CreatePayload(Contents, sizeof(Contents));
    if (File == INVALID_HANDLE_VALUE)
        return;
    Listener = OpenListener(&Address);
    if (Listener == INVALID_SOCKET)
    {
        CloseHandle(File);
        return;
    }
    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (Client == INVALID_SOCKET)
        goto Cleanup;
    ConnectEx = GetConnectEx(Client);
    if (!ConnectEx)
    {
        trace("reuse-connect: no ConnectEx pointer, error %d\n", WSAGetLastError());
        goto Cleanup;
    }
    ZeroMemory(&Any, sizeof(Any));
    Any.sin_family = AF_INET;
    if (bind(Client, (SOCKADDR *)&Any, sizeof(Any)))
    {
        trace("reuse-connect: bind failed, error %d\n", WSAGetLastError());
        goto Cleanup;
    }
    ZeroMemory(&ConnectOverlapped, sizeof(ConnectOverlapped));
    ConnectOverlapped.hEvent = WSACreateEvent();
    Ret = ConnectEx(Client, (SOCKADDR *)&Address, sizeof(Address), NULL, 0, NULL, &ConnectOverlapped);
    Error = Ret ? 0 : WSAGetLastError();
    if (!Ret && Error == ERROR_IO_PENDING)
        Error = AwaitTransmit(Client, &ConnectOverlapped, &Bytes, 5000);
    trace("reuse-connect: initial ConnectEx error %d\n", Error);
    if (Error)
    {
        CloseOverlapped(&ConnectOverlapped);
        goto Cleanup;
    }
    setsockopt(Client, SOL_SOCKET, SO_UPDATE_CONNECT_CONTEXT, NULL, 0);
    Server = accept(Listener, NULL, NULL);
    if (Server == INVALID_SOCKET)
    {
        CloseOverlapped(&ConnectOverlapped);
        goto Cleanup;
    }
    setsockopt(Server, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout));

    Error = SubmitTransmit(Transmit, Client, File, sizeof(Contents), &Overlapped,
                           TF_DISCONNECT | TF_REUSE_SOCKET);
    trace("reuse-connect: submit error %d\n", Error);
    if (Error == 0 || Error == ERROR_IO_PENDING)
    {
        Bytes = ReceiveBytes(Server, Received, sizeof(Contents));
        ok(Bytes == sizeof(Contents), "reuse-connect: server received %lu bytes\n", Bytes);
        Error = AwaitTransmit(Client, &Overlapped, &Bytes, 1500);
        trace("reuse-connect: completion before peer close: error %d bytes %lu\n", Error, Bytes);
        if (Error == -1)
        {
            closesocket(Server);
            Server = INVALID_SOCKET;
            Error = AwaitTransmit(Client, &Overlapped, &Bytes, 5000);
            trace("reuse-connect: completion after peer close: error %d bytes %lu\n", Error, Bytes);
        }

        /* The documented recycling target for a ConnectEx socket is ConnectEx */
        ZeroMemory(&ConnectOverlapped, sizeof(ConnectOverlapped));
        ConnectOverlapped.hEvent = WSACreateEvent();
        Ret = ConnectEx(Client, (SOCKADDR *)&Address, sizeof(Address), NULL, 0, NULL, &ConnectOverlapped);
        Error = Ret ? 0 : WSAGetLastError();
        if (!Ret && Error == ERROR_IO_PENDING)
        {
            fd_set Readfds;
            struct timeval AcceptTimeout;

            FD_ZERO(&Readfds);
            FD_SET(Listener, &Readfds);
            AcceptTimeout.tv_sec = 5;
            AcceptTimeout.tv_usec = 0;
            if (select(0, &Readfds, NULL, NULL, &AcceptTimeout) == 1)
                Server = accept(Listener, NULL, NULL);
            else
                trace("reuse-connect: accept timed out\n");
            Error = AwaitTransmit(Client, &ConnectOverlapped, &Bytes, 5000);
        }
        trace("reuse-connect: recycled ConnectEx error %d\n", Error);
        if (!Error)
        {
            Error = setsockopt(Client, SOL_SOCKET, SO_UPDATE_CONNECT_CONTEXT, NULL, 0);
            trace("reuse-connect: update connect context %d error %d\n", Error, Error ? WSAGetLastError() : 0);
            if (Server != INVALID_SOCKET)
            {
                Error = send(Client, "xy", 2, 0);
                trace("reuse-connect: recycled send %d error %d\n", Error, Error < 0 ? WSAGetLastError() : 0);
                Got = recv(Server, (char *)Received, sizeof(Received), 0);
                trace("reuse-connect: server recv %d error %d content %d\n",
                      Got, Got < 0 ? WSAGetLastError() : 0, Got == 2 && !memcmp(Received, "xy", 2));
            }
        }
    }
    CloseOverlapped(&ConnectOverlapped);
    CloseOverlapped(&Overlapped);
    if (Server != INVALID_SOCKET)
        closesocket(Server);
Cleanup:
    if (Client != INVALID_SOCKET)
        closesocket(Client);
    closesocket(Listener);
    CloseHandle(File);
}

/* Probe the documented drain condition: unread receive data plus the peer's
 * close must both be consumed before a reuse transmit completes. */
static void
CheckReuseDrain(LPFN_TRANSMITFILE Transmit)
{
    UCHAR Contents[64], Received[128];
    OVERLAPPED Overlapped;
    SOCKET Client, Server;
    DWORD Bytes, Timeout = 4000;
    HANDLE File;
    int Error, Got;

    File = CreatePayload(Contents, sizeof(Contents));
    if (File == INVALID_HANDLE_VALUE || !OpenLoopback(&Client, &Server))
    {
        ok(0, "drain: setup failed, error %lu\n", GetLastError());
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);
        return;
    }
    setsockopt(Server, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout));

    Error = SubmitTransmit(Transmit, Server, File, sizeof(Contents), &Overlapped,
                           TF_DISCONNECT | TF_REUSE_SOCKET);
    trace("drain: submit error %d\n", Error);
    if (Error != 0 && Error != ERROR_IO_PENDING)
        goto Cleanup;
    Bytes = ReceiveBytes(Client, Received, sizeof(Contents));
    ok(Bytes == sizeof(Contents), "drain: client received %lu bytes\n", Bytes);

    /* Extra unread data ahead of the peer's close */
    Error = send(Client, "xy", 2, 0);
    ok(Error == 2, "drain: client extra send %d error %d\n", Error, Error < 0 ? WSAGetLastError() : 0);
    closesocket(Client);
    Client = INVALID_SOCKET;

    Error = AwaitTransmit(Server, &Overlapped, &Bytes, 2000);
    trace("drain: completion with unread data: error %d bytes %lu\n", Error, Bytes);
    if (Error == -1)
    {
        Got = recv(Server, (char *)Received, sizeof(Received), 0);
        trace("drain: server recv of extra data %d error %d content %d\n",
              Got, Got < 0 ? WSAGetLastError() : 0, Got == 2 && !memcmp(Received, "xy", 2));
        Error = AwaitTransmit(Server, &Overlapped, &Bytes, 5000);
        trace("drain: completion after drain: error %d bytes %lu\n", Error, Bytes);
    }
Cleanup:
    CloseOverlapped(&Overlapped);
    if (Client != INVALID_SOCKET)
        closesocket(Client);
    closesocket(Server);
    CloseHandle(File);
}

/* Probe datagram TransmitPackets: how elements pack into datagrams, the EOP
 * boundary control, file elements, and misuse errors. */
static void
CheckDatagramTransmit(LPFN_TRANSMITPACKETS TransmitPackets, LPFN_TRANSMITFILE TransmitFile, HANDLE File)
{
    static CHAR Alpha[] = "alpha", Beta[] = "beta", Gamma[] = "gamma", Tail[] = "tail";
    TRANSMIT_PACKETS_ELEMENT Elements[4];
    OVERLAPPED Overlapped;
    SOCKADDR_IN Address;
    SOCKET Receiver, Sender;
    DWORD Bytes, Timeout = 700;
    UCHAR Buffer[256];
    int Error, Size, Got, Index;
    BOOL Ret;

    if (!TransmitPackets)
    {
        ok(0, "No TransmitPackets pointer for datagram probes\n");
        return;
    }

    for (Index = 0; Index < 6; ++Index)
    {
        Receiver = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        Sender = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        ok(Receiver != INVALID_SOCKET && Sender != INVALID_SOCKET,
           "udp: socket creation failed, error %d\n", WSAGetLastError());
        if (Receiver == INVALID_SOCKET || Sender == INVALID_SOCKET)
            return;
        ZeroMemory(&Address, sizeof(Address));
        Address.sin_family = AF_INET;
        Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        Size = sizeof(Address);
        if (bind(Receiver, (SOCKADDR *)&Address, sizeof(Address)) ||
            getsockname(Receiver, (SOCKADDR *)&Address, &Size) ||
            connect(Sender, (SOCKADDR *)&Address, sizeof(Address)))
        {
            ok(0, "udp: pair setup failed, error %d\n", WSAGetLastError());
            closesocket(Receiver);
            closesocket(Sender);
            return;
        }
        setsockopt(Receiver, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout));

        ZeroMemory(Elements, sizeof(Elements));
        switch (Index)
        {
            case 0: /* three memory elements, no EOP */
                Elements[0].dwElFlags = TP_ELEMENT_MEMORY;
                Elements[0].pBuffer = Alpha;
                Elements[0].cLength = sizeof(Alpha);
                Elements[1].dwElFlags = TP_ELEMENT_MEMORY;
                Elements[1].pBuffer = Beta;
                Elements[1].cLength = sizeof(Beta);
                Elements[2].dwElFlags = TP_ELEMENT_MEMORY;
                Elements[2].pBuffer = Gamma;
                Elements[2].cLength = sizeof(Gamma);
                break;
            case 1: /* EOP on the first and third elements */
                Elements[0].dwElFlags = TP_ELEMENT_MEMORY | TP_ELEMENT_EOP;
                Elements[0].pBuffer = Alpha;
                Elements[0].cLength = sizeof(Alpha);
                Elements[1].dwElFlags = TP_ELEMENT_MEMORY;
                Elements[1].pBuffer = Beta;
                Elements[1].cLength = sizeof(Beta);
                Elements[2].dwElFlags = TP_ELEMENT_MEMORY | TP_ELEMENT_EOP;
                Elements[2].pBuffer = Gamma;
                Elements[2].cLength = sizeof(Gamma);
                break;
            case 2: /* file element between memory elements */
                Elements[0].dwElFlags = TP_ELEMENT_MEMORY;
                Elements[0].pBuffer = Alpha;
                Elements[0].cLength = sizeof(Alpha);
                Elements[1].dwElFlags = TP_ELEMENT_FILE;
                Elements[1].nFileOffset.QuadPart = TEST_OFFSET + 3;
                Elements[1].hFile = File;
                Elements[1].cLength = 11;
                Elements[2].dwElFlags = TP_ELEMENT_MEMORY;
                Elements[2].pBuffer = Tail;
                Elements[2].cLength = sizeof(Tail);
                break;
            case 3: /* zero elements */
                break;
            case 4: /* disconnect on a datagram socket */
                Elements[0].dwElFlags = TP_ELEMENT_MEMORY;
                Elements[0].pBuffer = Alpha;
                Elements[0].cLength = sizeof(Alpha);
                break;
            case 5: /* caller-controlled messages through EOP with nSendSize -1 */
                Elements[0].dwElFlags = TP_ELEMENT_MEMORY;
                Elements[0].pBuffer = Alpha;
                Elements[0].cLength = sizeof(Alpha);
                Elements[1].dwElFlags = TP_ELEMENT_MEMORY | TP_ELEMENT_EOP;
                Elements[1].pBuffer = Beta;
                Elements[1].cLength = sizeof(Beta);
                Elements[2].dwElFlags = TP_ELEMENT_MEMORY;
                Elements[2].pBuffer = Gamma;
                Elements[2].cLength = sizeof(Gamma);
                break;
        }

        ZeroMemory(&Overlapped, sizeof(Overlapped));
        Overlapped.hEvent = WSACreateEvent();
        Ret = TransmitPackets(Sender, Index == 3 ? NULL : Elements, Index == 3 ? 0 : 3,
                              Index == 5 ? 0xFFFFFFFF : 0, &Overlapped, Index == 4 ? TF_DISCONNECT : 0);
        Error = Ret ? 0 : WSAGetLastError();
        if (Ret || Error == ERROR_IO_PENDING)
        {
            Error = AwaitTransmit(Sender, &Overlapped, &Bytes, 5000);
            trace("udp case %d: completion error %d bytes %lu\n", Index, Error, Bytes);
        }
        else
            trace("udp case %d: submit error %d\n", Index, Error);
        CloseOverlapped(&Overlapped);

        for (Got = 0; Got < 4; ++Got)
        {
            int Length = recv(Receiver, (char *)Buffer, sizeof(Buffer), 0);
            if (Length <= 0)
            {
                trace("udp case %d: datagram %d length %d error %d\n", Index, Got, Length,
                      Length < 0 ? WSAGetLastError() : 0);
                break;
            }
            trace("udp case %d: datagram %d length %d content %02x %02x %02x %02x\n", Index, Got, Length,
                  Length > 0 ? Buffer[0] : 0, Length > 1 ? Buffer[1] : 0,
                  Length > 2 ? Buffer[2] : 0, Length > 3 ? Buffer[3] : 0);
        }
        closesocket(Sender);
        closesocket(Receiver);
    }

    /* TransmitPackets on a datagram socket that was never connected */
    Sender = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (Sender != INVALID_SOCKET)
    {
        ZeroMemory(Elements, sizeof(Elements));
        Elements[0].dwElFlags = TP_ELEMENT_MEMORY;
        Elements[0].pBuffer = Alpha;
        Elements[0].cLength = sizeof(Alpha);
        ZeroMemory(&Overlapped, sizeof(Overlapped));
        Overlapped.hEvent = WSACreateEvent();
        Ret = TransmitPackets(Sender, Elements, 1, 0, &Overlapped, 0);
        Error = Ret ? 0 : WSAGetLastError();
        if (Ret || Error == ERROR_IO_PENDING)
        {
            Error = AwaitTransmit(Sender, &Overlapped, &Bytes, 2000);
            trace("udp unconnected: completion error %d bytes %lu\n", Error, Bytes);
        }
        else
            trace("udp unconnected: submit error %d\n", Error);
        CloseOverlapped(&Overlapped);
        closesocket(Sender);
    }

    /* TransmitFile on a connected datagram socket */
    Receiver = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    Sender = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (Receiver != INVALID_SOCKET && Sender != INVALID_SOCKET)
    {
        ZeroMemory(&Address, sizeof(Address));
        Address.sin_family = AF_INET;
        Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        Size = sizeof(Address);
        if (!bind(Receiver, (SOCKADDR *)&Address, sizeof(Address)) &&
            !getsockname(Receiver, (SOCKADDR *)&Address, &Size) &&
            !connect(Sender, (SOCKADDR *)&Address, sizeof(Address)))
        {
            Error = SubmitTransmit(TransmitFile, Sender, File, 16, &Overlapped, 0);
            if (Error == ERROR_IO_PENDING)
            {
                CancelIoEx((HANDLE)Sender, &Overlapped);
                Error = AwaitTransmit(Sender, &Overlapped, &Bytes, 2000);
                trace("udp transmitfile: completion error %d bytes %lu\n", Error, Bytes);
            }
            else
                trace("udp transmitfile: submit error %d\n", Error);
            CloseOverlapped(&Overlapped);
        }
    }
    if (Sender != INVALID_SOCKET)
        closesocket(Sender);
    if (Receiver != INVALID_SOCKET)
        closesocket(Receiver);
}

START_TEST(TransmitFile)
{
    static BYTE Data[TEST_OFFSET + 69000 + 27];
    WSADATA Wsa;
    SOCKET Sender, Peer;
    HANDLE Queue, File;
    LPFN_TRANSMITFILE Transmit = NULL;
    DWORD Size = 0;
    INT Result;

    /* Keep every diagnostic byte visible even when a probe dies mid-run */
    setvbuf(stdout, NULL, _IONBF, 0);
    mark("start\n");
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
    Transmit = GetTransmitFile(Sender);
    Result = Transmit ? 0 : -1;
    Size = Transmit ? sizeof(Transmit) : 0;
    ok(Transmit && Size == sizeof(Transmit), "TransmitFile lookup returned %d, size %lu\n", Result, Size);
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
            mark("filerange-done\n");
            CheckTransmitPackets(Sender, Peer, Queue, File, Data);
            mark("tcpackets-done\n");
        }
        CloseHandle(File);
        File = INVALID_HANDLE_VALUE;
    }
    if (Queue)
        CloseHandle(Queue);
    closesocket(Peer);
    closesocket(Sender);
    if (!Result && Transmit)
    {
        LPFN_TRANSMITPACKETS TransmitPackets;

        CheckCancelledTransmitFile(Transmit);
        mark("cancel-done\n");
        CheckTransmitMisuse(Transmit);
        mark("misuse-done\n");
        CheckTcpDisconnect(Transmit);
        mark("disconnect-done\n");
        CheckTcpReuse(Transmit, FALSE);
        mark("reuse-done\n");
        CheckTcpReuse(Transmit, TRUE);
        mark("reusex-done\n");
        CheckReuseDrain(Transmit);
        mark("drain-done\n");
        CheckTcpReuseConnect(Transmit);
        mark("reuseconnect-done\n");
        TransmitPackets = GetTransmitPackets(Sender);
        if (!TransmitPackets)
        {
            Sender = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (Sender != INVALID_SOCKET)
            {
                TransmitPackets = GetTransmitPackets(Sender);
                closesocket(Sender);
            }
        }
        if (File == INVALID_HANDLE_VALUE)
            File = CreatePayload(Data, sizeof(Data));
        if (File != INVALID_HANDLE_VALUE)
        {
            CheckDatagramTransmit(TransmitPackets, Transmit, File);
            mark("datagram-done\n");
            CloseHandle(File);
        }
    }
    WSACleanup();
}
