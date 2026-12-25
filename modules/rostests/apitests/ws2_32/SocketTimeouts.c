/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin blocking socket send and receive timeout behavior
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"

#include <ndk/iofuncs.h>
#include <psdk/tdi.h>
#include <drivers/afd/shared.h>

#define TIMEOUT_MS 300
#define PENDING_WAIT_MS (2 * TIMEOUT_MS + 200)
#define CALL_WAIT_MS 1800
#define BACKPRESSURE_BUFFER_SIZE 8192
#define BACKPRESSURE_SEND_SIZE (4 * BACKPRESSURE_BUFFER_SIZE + 1)

typedef struct _WSA_RECV_CALL
{
    HANDLE Started;
    HANDLE Ready;
    SOCKET Socket;
    INT Result;
    INT Error;
    DWORD Bytes;
    DWORD InitialFlags;
    DWORD Flags;
    ULONGLONG Elapsed;
    CHAR Data[16];
} WSA_RECV_CALL, *PWSA_RECV_CALL;

typedef struct _RECV_CALL
{
    HANDLE Started;
    HANDLE Ready;
    SOCKET Socket;
    INT Flags;
    INT Result;
    INT Error;
    ULONGLONG Elapsed;
    CHAR Data[16];
} RECV_CALL, *PRECV_CALL;

typedef struct _SEND_CALL
{
    SOCKET Socket;
    INT Length;
    INT Result;
    INT Error;
    ULONGLONG Elapsed;
} SEND_CALL, *PSEND_CALL;

typedef struct _ACCEPT_CALL
{
    HANDLE Started;
    HANDLE Ready;
    SOCKET Listener;
    SOCKET Accepted;
    INT Error;
    ULONGLONG Elapsed;
} ACCEPT_CALL, *PACCEPT_CALL;

static BOOL WaitSocketReadable(SOCKET Socket);

static DWORD WINAPI
WsaRecvThread(PVOID Parameter)
{
    PWSA_RECV_CALL Call = Parameter;
    WSABUF Buffer;
    ULONGLONG Start;

    if (Call->Started)
        SetEvent(Call->Started);
    Buffer.buf = Call->Data;
    Buffer.len = sizeof(Call->Data);
    Call->Bytes = 0xdeadbeef;
    Call->Flags = Call->InitialFlags;
    Start = GetTickCount64();
    Call->Result = WSARecv(Call->Socket, &Buffer, 1, &Call->Bytes, &Call->Flags, NULL, NULL);
    Call->Error = Call->Result == SOCKET_ERROR ? WSAGetLastError() : 0;
    Call->Elapsed = GetTickCount64() - Start;
    return 0;
}

static DWORD WINAPI
WsaRecvTwoBufferThread(PVOID Parameter)
{
    PWSA_RECV_CALL Call = Parameter;
    WSABUF Buffers[2];
    ULONGLONG Start;

    if (Call->Started)
        SetEvent(Call->Started);
    Buffers[0].buf = Call->Data;
    Buffers[0].len = 8;
    Buffers[1].buf = Call->Data + 8;
    Buffers[1].len = 8;
    Call->Bytes = 0xdeadbeef;
    Call->Flags = Call->InitialFlags;
    Start = GetTickCount64();
    Call->Result = WSARecv(Call->Socket, Buffers, 2, &Call->Bytes, &Call->Flags, NULL, NULL);
    Call->Error = Call->Result == SOCKET_ERROR ? WSAGetLastError() : 0;
    Call->Elapsed = GetTickCount64() - Start;
    return 0;
}

static DWORD WINAPI
RecvThread(PVOID Parameter)
{
    PRECV_CALL Call = Parameter;
    ULONGLONG Start;

    if (Call->Started)
        SetEvent(Call->Started);
    Start = GetTickCount64();
    Call->Result = recv(Call->Socket, Call->Data, sizeof(Call->Data), Call->Flags);
    Call->Error = Call->Result == SOCKET_ERROR ? WSAGetLastError() : 0;
    Call->Elapsed = GetTickCount64() - Start;
    return 0;
}

static DWORD WINAPI
RecvFromThread(PVOID Parameter)
{
    PRECV_CALL Call = Parameter;
    ULONGLONG Start;

    if (Call->Started)
        SetEvent(Call->Started);
    Start = GetTickCount64();
    Call->Result = recvfrom(Call->Socket, Call->Data, sizeof(Call->Data), Call->Flags, NULL, NULL);
    Call->Error = Call->Result == SOCKET_ERROR ? WSAGetLastError() : 0;
    Call->Elapsed = GetTickCount64() - Start;
    return 0;
}

static DWORD WINAPI
SendThread(PVOID Parameter)
{
    PSEND_CALL Call = Parameter;
    static CHAR Data[1048576];
    ULONGLONG Start;

    memset(Data, 'P', sizeof(Data));
    Start = GetTickCount64();
    Call->Result = send(Call->Socket, Data, Call->Length, 0);
    Call->Error = Call->Result == SOCKET_ERROR ? WSAGetLastError() : 0;
    Call->Elapsed = GetTickCount64() - Start;
    return 0;
}

static DWORD WINAPI
AcceptThread(PVOID Parameter)
{
    PACCEPT_CALL Call = Parameter;
    ULONGLONG Start;

    if (Call->Started)
        SetEvent(Call->Started);
    Start = GetTickCount64();
    Call->Accepted = accept(Call->Listener, NULL, NULL);
    Call->Error = Call->Accepted == INVALID_SOCKET ? WSAGetLastError() : 0;
    Call->Elapsed = GetTickCount64() - Start;
    return 0;
}

static DWORD
WaitForWorkerStart(HANDLE Thread, HANDLE Started)
{
    if (!Thread || !Started)
        return WAIT_FAILED;
    return WaitForSingleObject(Started, 1000);
}

static VOID CALLBACK
PendingCallApc(ULONG_PTR Parameter)
{
    SetEvent((HANDLE)Parameter);
}

static DWORD
WaitForAlertableWinsockCall(HANDLE Thread, HANDLE Started, HANDLE Ready)
{
    DWORD Wait;

    Wait = WaitForWorkerStart(Thread, Started);
    if (Wait != WAIT_OBJECT_0)
        return Wait;
    if (!QueueUserAPC(PendingCallApc, Thread, (ULONG_PTR)Ready))
        return WAIT_FAILED;
    return WaitForSingleObject(Ready, 1000);
}

static HANDLE
StartCall(LPTHREAD_START_ROUTINE Routine, PVOID Parameter)
{
    return CreateThread(NULL, 0, Routine, Parameter, 0, NULL);
}

static BOOL
CreateTcpPairEx(SOCKET *Client, SOCKET *Server, DWORD ClientFlags, BOOLEAN UseWsaSocket,
                DWORD SendBuffer, DWORD ReceiveBuffer)
{
    struct sockaddr_in Address = { 0 };
    int Length = sizeof(Address);
    SOCKET Listener;

    *Client = INVALID_SOCKET;
    *Server = INVALID_SOCKET;
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (Listener == INVALID_SOCKET)
        return FALSE;

    if (ReceiveBuffer &&
        setsockopt(Listener, SOL_SOCKET, SO_RCVBUF, (const char *)&ReceiveBuffer, sizeof(ReceiveBuffer)))
    {
        closesocket(Listener);
        return FALSE;
    }

    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) ||
        getsockname(Listener, (struct sockaddr *)&Address, &Length) ||
        listen(Listener, 1))
    {
        closesocket(Listener);
        return FALSE;
    }

    if (UseWsaSocket)
        *Client = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, ClientFlags);
    else
        *Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    if (*Client != INVALID_SOCKET && SendBuffer &&
        setsockopt(*Client, SOL_SOCKET, SO_SNDBUF, (const char *)&SendBuffer, sizeof(SendBuffer)))
    {
        closesocket(*Client);
        *Client = INVALID_SOCKET;
    }

    if (*Client != INVALID_SOCKET &&
        !connect(*Client, (struct sockaddr *)&Address, sizeof(Address)))
    {
        *Server = accept(Listener, NULL, NULL);
    }
    if (*Server != INVALID_SOCKET && ReceiveBuffer)
        setsockopt(*Server, SOL_SOCKET, SO_RCVBUF, (const char *)&ReceiveBuffer, sizeof(ReceiveBuffer));
    closesocket(Listener);

    if (*Server == INVALID_SOCKET)
    {
        if (*Client != INVALID_SOCKET)
            closesocket(*Client);
        *Client = INVALID_SOCKET;
        return FALSE;
    }
    return TRUE;
}

static BOOL
CreateTcpPair(SOCKET *Client, SOCKET *Server, DWORD ClientFlags, BOOLEAN UseWsaSocket)
{
    return CreateTcpPairEx(Client, Server, ClientFlags, UseWsaSocket, 0, 0);
}

static void
CloseTcpPair(SOCKET Client, SOCKET Server)
{
    if (Client != INVALID_SOCKET)
        closesocket(Client);
    if (Server != INVALID_SOCKET)
        closesocket(Server);
}

static void
FinishPendingCall(HANDLE Thread, SOCKET *Socket)
{
    DWORD Wait;

    if (*Socket != INVALID_SOCKET)
        shutdown(*Socket, SD_BOTH);
    Wait = WaitForSingleObject(Thread, 1000);
    if (Wait != WAIT_OBJECT_0 && *Socket != INVALID_SOCKET)
    {
        closesocket(*Socket);
        *Socket = INVALID_SOCKET;
        Wait = WaitForSingleObject(Thread, 1000);
    }
    if (Wait != WAIT_OBJECT_0)
    {
        ok(0, "pending worker did not finish after closing its socket\n");
        Wait = WaitForSingleObject(Thread, INFINITE);
    }
    ok(Wait == WAIT_OBJECT_0, "pending worker cleanup wait returned %lu\n", Wait);
}

static void
FinishPendingDatagramCall(HANDLE Thread, SOCKET *Socket)
{
    DWORD Wait;

    if (*Socket != INVALID_SOCKET)
    {
        closesocket(*Socket);
        *Socket = INVALID_SOCKET;
    }
    Wait = WaitForSingleObject(Thread, 1000);
    if (Wait != WAIT_OBJECT_0)
    {
        ok(0, "pending datagram worker did not finish after closing its socket\n");
        Wait = WaitForSingleObject(Thread, INFINITE);
    }
    ok(Wait == WAIT_OBJECT_0, "pending datagram worker cleanup wait returned %lu\n", Wait);
}

static void
TestWsaRecvTimeout(void)
{
    SOCKET Client, Server;
    WSA_RECV_CALL Call = { 0 };
    HANDLE Thread;
    DWORD Timeout = TIMEOUT_MS;
    DWORD Wait;
    INT Result;
    CHAR Data[4];

    if (!CreateTcpPair(&Client, &Server, WSA_FLAG_OVERLAPPED, TRUE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }
    ok(!setsockopt(Client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout)),
       "SO_RCVTIMEO failed with %d\n", WSAGetLastError());

    Call.Socket = Client;
    Thread = StartCall(WsaRecvThread, &Call);
    ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
    Wait = Thread ? WaitForSingleObject(Thread, CALL_WAIT_MS) : WAIT_FAILED;
    ok(Wait == WAIT_OBJECT_0, "blocking WSARecv wait returned %lu\n", Wait);
    if (Wait == WAIT_OBJECT_0)
    {
        trace("WSARecv timeout: result %d error %d bytes %lu flags 0x%lx elapsed %I64u ms\n",
              Call.Result, Call.Error, Call.Bytes, Call.Flags, Call.Elapsed);
        ok(Call.Result == SOCKET_ERROR, "WSARecv returned %d\n", Call.Result);
        ok(Call.Error == WSAETIMEDOUT, "WSARecv error %d\n", Call.Error);
        ok(Call.Bytes == 0xdeadbeef, "WSARecv byte count %lu\n", Call.Bytes);
        ok(Call.Elapsed >= TIMEOUT_MS / 2, "WSARecv elapsed %I64u ms\n", Call.Elapsed);
        CloseHandle(Thread);

        Result = send(Server, "a", 1, 0);
        ok(Result == 1, "server send returned %d, error %d\n", Result, WSAGetLastError());
        Result = recv(Client, Data, sizeof(Data), 0);
        ok(Result == 1, "recv after timeout returned %d, error %d\n", Result, WSAGetLastError());
        ok(Data[0] == 'a', "recv after timeout byte 0x%02x\n", (UCHAR)Data[0]);
    }
    else if (Thread)
    {
        FinishPendingCall(Thread, &Client);
        CloseHandle(Thread);
    }
    CloseTcpPair(Client, Server);
}

static void
TestZeroReceiveTimeout(void)
{
    SOCKET Client, Server;
    RECV_CALL Call = { 0 };
    HANDLE Thread;
    DWORD Timeout = 0;
    DWORD Wait, ReadyWait = WAIT_FAILED;

    if (!CreateTcpPair(&Client, &Server, WSA_FLAG_OVERLAPPED, TRUE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }
    ok(!setsockopt(Client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout)),
       "SO_RCVTIMEO zero failed with %d\n", WSAGetLastError());

    Call.Started = CreateEventW(NULL, TRUE, FALSE, NULL);
    Call.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Call.Started != NULL, "CreateEvent failed %lu\n", GetLastError());
    ok(Call.Ready != NULL, "CreateEvent failed %lu\n", GetLastError());
    Call.Socket = Client;
    Thread = StartCall(RecvThread, &Call);
    ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
    if (Thread && Call.Started && Call.Ready)
        ReadyWait = WaitForAlertableWinsockCall(Thread, Call.Started, Call.Ready);
    ok(ReadyWait == WAIT_OBJECT_0, "zero-timeout recv readiness wait returned %lu\n", ReadyWait);
    if (ReadyWait == WAIT_OBJECT_0)
    {
        Wait = Thread ? WaitForSingleObject(Thread, 0) : WAIT_FAILED;
        ok(Wait == WAIT_TIMEOUT, "zero-timeout recv state after readiness returned %lu\n", Wait);
        if (Wait == WAIT_TIMEOUT)
        {
            ok(send(Server, "z", 1, 0) == 1, "server send failed %d\n", WSAGetLastError());
            Wait = WaitForSingleObject(Thread, 1000);
            ok(Wait == WAIT_OBJECT_0, "zero-timeout recv completion wait returned %lu\n", Wait);
            if (Wait == WAIT_OBJECT_0)
            {
                ok(Call.Result == 1, "zero-timeout recv returned %d, error %d\n", Call.Result, Call.Error);
                ok(Call.Data[0] == 'z', "zero-timeout recv byte 0x%02x\n", (UCHAR)Call.Data[0]);
                trace("zero-timeout recv completed in %I64u ms after data\n", Call.Elapsed);
            }
        }
    }
    if (Thread)
    {
        if (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
            FinishPendingCall(Thread, &Client);
        CloseHandle(Thread);
    }
    if (Call.Started)
        CloseHandle(Call.Started);
    if (Call.Ready)
        CloseHandle(Call.Ready);
    CloseTcpPair(Client, Server);
}

static void
TestSynchronousSocketIgnoresReceiveTimeout(void)
{
    SOCKET Client, Server;
    RECV_CALL Call = { 0 };
    HANDLE Thread;
    DWORD Timeout = TIMEOUT_MS;
    DWORD Wait, StartedWait = WAIT_FAILED;

    if (!CreateTcpPair(&Client, &Server, 0, TRUE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }
    ok(!setsockopt(Client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout)),
       "SO_RCVTIMEO failed with %d\n", WSAGetLastError());

    Call.Started = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Call.Started != NULL, "CreateEvent failed %lu\n", GetLastError());
    Call.Socket = Client;
    Thread = StartCall(RecvThread, &Call);
    ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
    if (Thread && Call.Started)
        StartedWait = WaitForWorkerStart(Thread, Call.Started);
    ok(StartedWait == WAIT_OBJECT_0, "synchronous recv worker start wait returned %lu\n", StartedWait);
    if (StartedWait == WAIT_OBJECT_0)
    {
        ok(send(Server, "s", 1, 0) == 1, "server send failed %d\n", WSAGetLastError());
        Wait = WaitForSingleObject(Thread, 1000);
        ok(Wait == WAIT_OBJECT_0, "synchronous socket recv completion wait returned %lu\n", Wait);
        if (Wait == WAIT_OBJECT_0)
        {
            ok(Call.Result == 1, "synchronous socket recv returned %d, error %d\n", Call.Result, Call.Error);
            ok(Call.Data[0] == 's', "synchronous socket recv byte 0x%02x\n", (UCHAR)Call.Data[0]);
            trace("synchronous socket recv completed in %I64u ms after data\n", Call.Elapsed);
        }
    }
    if (Thread)
    {
        if (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
            FinishPendingCall(Thread, &Client);
        CloseHandle(Thread);
    }
    if (Call.Started)
        CloseHandle(Call.Started);
    CloseTcpPair(Client, Server);
}

static void
TestMsgWaitAllEmptyReceiveTimeout(void)
{
    SOCKET Client, Server;
    RECV_CALL Call = { 0 };
    HANDLE Thread;
    DWORD Timeout = TIMEOUT_MS;
    DWORD Wait;

    if (!CreateTcpPair(&Client, &Server, WSA_FLAG_OVERLAPPED, TRUE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }
    ok(!setsockopt(Client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout)),
       "SO_RCVTIMEO failed with %d\n", WSAGetLastError());

    Call.Socket = Client;
    Call.Flags = MSG_WAITALL;
    Thread = StartCall(RecvThread, &Call);
    ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
    Wait = Thread ? WaitForSingleObject(Thread, CALL_WAIT_MS) : WAIT_FAILED;
    ok(Wait == WAIT_OBJECT_0, "empty MSG_WAITALL recv wait returned %lu\n", Wait);
    if (Wait == WAIT_OBJECT_0)
    {
        trace("empty MSG_WAITALL recv: result %d error %d elapsed %I64u ms\n",
              Call.Result, Call.Error, Call.Elapsed);
        ok(Call.Result == SOCKET_ERROR, "empty MSG_WAITALL recv returned %d\n", Call.Result);
        ok(Call.Error == WSAETIMEDOUT, "empty MSG_WAITALL recv error %d\n", Call.Error);
        ok(Call.Elapsed >= TIMEOUT_MS / 2, "empty MSG_WAITALL recv elapsed %I64u ms\n", Call.Elapsed);
    }
    if (Thread)
    {
        if (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
            FinishPendingCall(Thread, &Client);
        CloseHandle(Thread);
    }
    CloseTcpPair(Client, Server);
}

static void
TestMsgWaitAllPartialReceiveTimeout(void)
{
    SOCKET Client, Server;
    RECV_CALL Call = { 0 };
    HANDLE Thread;
    DWORD Timeout = TIMEOUT_MS;
    DWORD Wait;
    u_long Mode = 1;
    INT Result, Error;
    CHAR Post[4];

    if (!CreateTcpPair(&Client, &Server, WSA_FLAG_OVERLAPPED, TRUE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }
    ok(!setsockopt(Client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout)),
       "SO_RCVTIMEO failed with %d\n", WSAGetLastError());
    ok(send(Server, "ab", 2, 0) == 2, "server send failed %d\n", WSAGetLastError());

    Call.Socket = Client;
    Call.Flags = MSG_WAITALL;
    Thread = StartCall(RecvThread, &Call);
    ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
    Wait = Thread ? WaitForSingleObject(Thread, CALL_WAIT_MS) : WAIT_FAILED;
    ok(Wait == WAIT_OBJECT_0, "partial MSG_WAITALL recv wait returned %lu\n", Wait);
    if (Wait == WAIT_OBJECT_0)
    {
        trace("partial MSG_WAITALL recv: result %d error %d elapsed %I64u ms data %02x%02x\n",
              Call.Result, Call.Error, Call.Elapsed, (UCHAR)Call.Data[0], (UCHAR)Call.Data[1]);
        ok(Call.Result == 0, "partial MSG_WAITALL recv returned %d\n", Call.Result);
        ok(Call.Error == 0, "partial MSG_WAITALL recv error %d\n", Call.Error);
        ok(Call.Elapsed >= TIMEOUT_MS / 2, "partial MSG_WAITALL recv elapsed %I64u ms\n", Call.Elapsed);
        ok(Call.Data[0] == 'a', "partial MSG_WAITALL first byte 0x%02x\n", (UCHAR)Call.Data[0]);
        ok(Call.Data[1] == 'b', "partial MSG_WAITALL second byte 0x%02x\n", (UCHAR)Call.Data[1]);

        ok(!ioctlsocket(Client, FIONBIO, &Mode), "FIONBIO failed %d\n", WSAGetLastError());
        Result = recv(Client, Post, sizeof(Post), 0);
        Error = Result == SOCKET_ERROR ? WSAGetLastError() : 0;
        ok(Result == SOCKET_ERROR, "recv after partial MSG_WAITALL returned %d\n", Result);
        ok(Error == WSAEWOULDBLOCK, "recv after partial MSG_WAITALL error %d\n", Error);
    }
    if (Thread)
    {
        if (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
            FinishPendingCall(Thread, &Client);
        CloseHandle(Thread);
    }
    CloseTcpPair(Client, Server);
}

static void
TestWsaMsgWaitAllPartialReceiveTimeout(void)
{
    SOCKET Client, Server;
    WSA_RECV_CALL Call = { 0 };
    HANDLE Thread;
    DWORD Timeout = TIMEOUT_MS;
    DWORD Wait;

    if (!CreateTcpPair(&Client, &Server, WSA_FLAG_OVERLAPPED, TRUE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }
    ok(!setsockopt(Client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout)),
       "SO_RCVTIMEO failed with %d\n", WSAGetLastError());
    ok(send(Server, "ab", 2, 0) == 2, "server send failed %d\n", WSAGetLastError());

    Call.Socket = Client;
    Call.InitialFlags = MSG_WAITALL;
    Thread = StartCall(WsaRecvThread, &Call);
    ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
    Wait = Thread ? WaitForSingleObject(Thread, CALL_WAIT_MS) : WAIT_FAILED;
    ok(Wait == WAIT_OBJECT_0, "partial MSG_WAITALL WSARecv wait returned %lu\n", Wait);
    if (Wait == WAIT_OBJECT_0)
    {
        trace("partial MSG_WAITALL WSARecv: result %d error %d bytes %lu flags 0x%lx elapsed %I64u ms data %02x%02x\n",
              Call.Result, Call.Error, Call.Bytes, Call.Flags, Call.Elapsed,
              (UCHAR)Call.Data[0], (UCHAR)Call.Data[1]);
        ok(Call.Result == 0, "partial MSG_WAITALL WSARecv returned %d\n", Call.Result);
        ok(Call.Error == 0, "partial MSG_WAITALL WSARecv error %d\n", Call.Error);
        ok(Call.Bytes == 0, "partial MSG_WAITALL WSARecv byte count %lu\n", Call.Bytes);
        ok(Call.Flags == 0, "partial MSG_WAITALL WSARecv flags 0x%lx\n", Call.Flags);
        ok(Call.Elapsed >= TIMEOUT_MS / 2, "partial MSG_WAITALL WSARecv elapsed %I64u ms\n", Call.Elapsed);
        ok(Call.Data[0] == 'a', "partial MSG_WAITALL WSARecv first byte 0x%02x\n", (UCHAR)Call.Data[0]);
        ok(Call.Data[1] == 'b', "partial MSG_WAITALL WSARecv second byte 0x%02x\n", (UCHAR)Call.Data[1]);
    }
    if (Thread)
    {
        if (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
            FinishPendingCall(Thread, &Client);
        CloseHandle(Thread);
    }
    CloseTcpPair(Client, Server);
}

static void
TestWsaMsgWaitAllAccumulatesPartialData(void)
{
    SOCKET Client, Server;
    WSA_RECV_CALL Call = { 0 };
    HANDLE Thread;
    DWORD Timeout = 0;
    DWORD Wait, ReadyWait = WAIT_FAILED;
    INT Result;

    if (!CreateTcpPair(&Client, &Server, WSA_FLAG_OVERLAPPED, TRUE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }
    ok(!setsockopt(Client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout)),
       "SO_RCVTIMEO failed with %d\n", WSAGetLastError());
    ok(send(Server, "ab", 2, 0) == 2, "server send failed %d\n", WSAGetLastError());

    Call.Started = CreateEventW(NULL, TRUE, FALSE, NULL);
    Call.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Call.Started != NULL, "CreateEvent failed %lu\n", GetLastError());
    ok(Call.Ready != NULL, "CreateEvent failed %lu\n", GetLastError());
    Call.Socket = Client;
    Call.InitialFlags = MSG_WAITALL;
    Thread = StartCall(WsaRecvTwoBufferThread, &Call);
    ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
    if (Thread && Call.Started && Call.Ready)
        ReadyWait = WaitForAlertableWinsockCall(Thread, Call.Started, Call.Ready);
    ok(ReadyWait == WAIT_OBJECT_0, "accumulating MSG_WAITALL readiness wait returned %lu\n", ReadyWait);
    if (ReadyWait == WAIT_OBJECT_0)
    {
        Wait = Thread ? WaitForSingleObject(Thread, 0) : WAIT_FAILED;
        ok(Wait == WAIT_TIMEOUT, "accumulating MSG_WAITALL WSARecv state after readiness returned %lu\n", Wait);
        if (Wait == WAIT_TIMEOUT)
        {
            Result = send(Server, "cdefghijklmnop", 14, 0);
            ok(Result == 14, "server continuation send returned %d, error %d\n", Result, WSAGetLastError());
            Wait = Thread ? WaitForSingleObject(Thread, CALL_WAIT_MS) : WAIT_FAILED;
            ok(Wait == WAIT_OBJECT_0, "accumulating MSG_WAITALL WSARecv wait returned %lu\n", Wait);
            if (Wait == WAIT_OBJECT_0)
            {
                trace("accumulating MSG_WAITALL WSARecv: result %d error %d bytes %lu flags 0x%lx elapsed %I64u ms\n",
                      Call.Result, Call.Error, Call.Bytes, Call.Flags, Call.Elapsed);
                ok(Call.Result == 0, "accumulating MSG_WAITALL WSARecv returned %d\n", Call.Result);
                ok(Call.Error == 0, "accumulating MSG_WAITALL WSARecv error %d\n", Call.Error);
                ok(Call.Bytes == 16, "accumulating MSG_WAITALL WSARecv byte count %lu\n", Call.Bytes);
                ok(Call.Flags == 0, "accumulating MSG_WAITALL WSARecv flags 0x%lx\n", Call.Flags);
                ok(!memcmp(Call.Data, "abcdefghijklmnop", 16), "accumulating MSG_WAITALL data mismatch\n");
            }
        }
    }
    if (Thread)
    {
        if (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
            FinishPendingCall(Thread, &Client);
        CloseHandle(Thread);
    }
    if (Call.Started)
        CloseHandle(Call.Started);
    if (Call.Ready)
        CloseHandle(Call.Ready);
    CloseTcpPair(Client, Server);
}

static void
TestMsgWaitAllReceiveComplete(void)
{
    SOCKET Client, Server;
    CHAR Data[16] = { 0 };
    INT Result, Error;

    if (!CreateTcpPair(&Client, &Server, WSA_FLAG_OVERLAPPED, TRUE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }
    ok(send(Server, "abcd", 4, 0) == 4, "server send failed %d\n", WSAGetLastError());

    Result = recv(Client, Data, 4, MSG_WAITALL);
    Error = Result == SOCKET_ERROR ? WSAGetLastError() : 0;
    trace("complete MSG_WAITALL recv: result %d error %d\n", Result, Error);
    ok(Result == 4, "complete MSG_WAITALL recv returned %d, error %d\n", Result, Error);
    ok(!memcmp(Data, "abcd", 4), "complete MSG_WAITALL data mismatch\n");
    CloseTcpPair(Client, Server);
}

static void
TestMsgWaitAllReceiveClose(void)
{
    SOCKET Client, Server;
    CHAR Data[16] = { 0 };
    ULONGLONG Start, Elapsed;
    INT Result, Error;

    if (!CreateTcpPair(&Client, &Server, WSA_FLAG_OVERLAPPED, TRUE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }
    ok(send(Server, "ab", 2, 0) == 2, "server send failed %d\n", WSAGetLastError());
    ok(!shutdown(Server, SD_SEND), "server shutdown failed %d\n", WSAGetLastError());

    Start = GetTickCount64();
    Result = recv(Client, Data, 4, MSG_WAITALL);
    Error = Result == SOCKET_ERROR ? WSAGetLastError() : 0;
    Elapsed = GetTickCount64() - Start;
    trace("MSG_WAITALL close recv: result %d error %d elapsed %I64u ms\n", Result, Error, Elapsed);
    ok(Result == 2, "MSG_WAITALL close recv returned %d, error %d\n", Result, Error);
    ok(Data[0] == 'a' && Data[1] == 'b', "MSG_WAITALL close data 0x%02x 0x%02x\n",
       (UCHAR)Data[0], (UCHAR)Data[1]);
    CloseTcpPair(Client, Server);
}

static void
TestMsgWaitAllInvalidStreamFlags(DWORD InvalidFlags)
{
    SOCKET Client, Server;
    RECV_CALL Call = { 0 };
    HANDLE Thread;
    DWORD Wait;
    CHAR Pattern[16], Post[16];
    INT Result, Error;

    memset(Pattern, 'q', sizeof(Pattern));
    if (!CreateTcpPair(&Client, &Server, WSA_FLAG_OVERLAPPED, TRUE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }
    ok(send(Server, Pattern, sizeof(Pattern), 0) == (INT)sizeof(Pattern), "server send failed %d\n", WSAGetLastError());

    Call.Socket = Client;
    Call.Flags = (INT)InvalidFlags;
    Thread = StartCall(RecvThread, &Call);
    ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
    Wait = Thread ? WaitForSingleObject(Thread, CALL_WAIT_MS) : WAIT_FAILED;
    ok(Wait == WAIT_OBJECT_0, "invalid MSG_WAITALL flags 0x%lx wait returned %lu\n", InvalidFlags, Wait);
    if (Wait == WAIT_OBJECT_0)
    {
        trace("invalid MSG_WAITALL flags 0x%lx recv: result %d error %d\n", InvalidFlags, Call.Result, Call.Error);
        ok(Call.Result == SOCKET_ERROR, "invalid MSG_WAITALL flags 0x%lx recv returned %d\n", InvalidFlags, Call.Result);
        ok(Call.Error == WSAEOPNOTSUPP, "invalid MSG_WAITALL flags 0x%lx recv error %d\n", InvalidFlags, Call.Error);

        if (Call.Error == WSAEOPNOTSUPP)
        {
            memset(Post, 0, sizeof(Post));
            Result = recv(Client, Post, sizeof(Post), 0);
            Error = Result == SOCKET_ERROR ? WSAGetLastError() : 0;
            ok(Result == (INT)sizeof(Pattern), "recv after invalid MSG_WAITALL flags 0x%lx returned %d, error %d\n",
               InvalidFlags, Result, Error);
            ok(Result != (INT)sizeof(Pattern) || !memcmp(Post, Pattern, sizeof(Pattern)),
               "recv after invalid MSG_WAITALL flags 0x%lx data mismatch\n", InvalidFlags);
        }
    }
    if (Thread)
    {
        if (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
            FinishPendingCall(Thread, &Client);
        CloseHandle(Thread);
    }
    CloseTcpPair(Client, Server);
}

static void
TestMsgWaitAllInvalidWsaFlags(DWORD InvalidFlags)
{
    SOCKET Client, Server;
    WSA_RECV_CALL Call = { 0 };
    HANDLE Thread;
    DWORD Wait;
    CHAR Pattern[16], Post[16];
    INT Result, Error;

    memset(Pattern, 'q', sizeof(Pattern));
    memset(Call.Data, 'z', sizeof(Call.Data));
    if (!CreateTcpPair(&Client, &Server, WSA_FLAG_OVERLAPPED, TRUE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }
    ok(send(Server, Pattern, sizeof(Pattern), 0) == (INT)sizeof(Pattern), "server send failed %d\n", WSAGetLastError());

    Call.Socket = Client;
    Call.InitialFlags = InvalidFlags;
    Thread = StartCall(WsaRecvThread, &Call);
    ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
    Wait = Thread ? WaitForSingleObject(Thread, CALL_WAIT_MS) : WAIT_FAILED;
    ok(Wait == WAIT_OBJECT_0, "invalid MSG_WAITALL flags 0x%lx WSARecv wait returned %lu\n", InvalidFlags, Wait);
    if (Wait == WAIT_OBJECT_0)
    {
        trace("invalid MSG_WAITALL flags 0x%lx WSARecv: result %d error %d bytes %lu flags 0x%lx\n",
              InvalidFlags, Call.Result, Call.Error, Call.Bytes, Call.Flags);
        ok(Call.Result == SOCKET_ERROR, "invalid MSG_WAITALL flags 0x%lx WSARecv returned %d\n", InvalidFlags, Call.Result);
        ok(Call.Error == WSAEOPNOTSUPP, "invalid MSG_WAITALL flags 0x%lx WSARecv error %d\n", InvalidFlags, Call.Error);
        ok(Call.Bytes == 0xdeadbeef, "invalid MSG_WAITALL flags 0x%lx WSARecv byte count %lu\n", InvalidFlags, Call.Bytes);
        ok(Call.Flags == InvalidFlags, "invalid MSG_WAITALL flags 0x%lx WSARecv output flags 0x%lx\n", InvalidFlags, Call.Flags);
        ok(Call.Data[0] == 'z', "invalid MSG_WAITALL flags 0x%lx WSARecv first byte 0x%02x\n", InvalidFlags, (UCHAR)Call.Data[0]);

        if (Call.Error == WSAEOPNOTSUPP)
        {
            memset(Post, 0, sizeof(Post));
            Result = recv(Client, Post, sizeof(Post), 0);
            Error = Result == SOCKET_ERROR ? WSAGetLastError() : 0;
            ok(Result == (INT)sizeof(Pattern), "recv after invalid MSG_WAITALL WSARecv flags 0x%lx returned %d, error %d\n",
               InvalidFlags, Result, Error);
            ok(Result != (INT)sizeof(Pattern) || !memcmp(Post, Pattern, sizeof(Pattern)),
               "recv after invalid MSG_WAITALL WSARecv flags 0x%lx data mismatch\n", InvalidFlags);
        }
    }
    if (Thread)
    {
        if (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
            FinishPendingCall(Thread, &Client);
        CloseHandle(Thread);
    }
    CloseTcpPair(Client, Server);
}

static void
TestMsgWaitAllNonblockingUnsupported(void)
{
    SOCKET Client, Server;
    u_long Mode = 1;
    CHAR Data[16], Post[4];
    WSABUF Buffer;
    DWORD Bytes, Flags;
    INT Result, Error;

    if (!CreateTcpPair(&Client, &Server, WSA_FLAG_OVERLAPPED, TRUE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }
    ok(send(Server, "ab", 2, 0) == 2, "server send failed %d\n", WSAGetLastError());
    ok(WaitSocketReadable(Client), "client did not become readable before nonblocking MSG_WAITALL\n");
    ok(!ioctlsocket(Client, FIONBIO, &Mode), "FIONBIO failed %d\n", WSAGetLastError());

    memset(Data, 'z', sizeof(Data));
    Result = recv(Client, Data, sizeof(Data), MSG_WAITALL);
    Error = Result == SOCKET_ERROR ? WSAGetLastError() : 0;
    trace("nonblocking MSG_WAITALL recv: result %d error %d data %02x%02x\n",
          Result, Error, (UCHAR)Data[0], (UCHAR)Data[1]);
    ok(Result == SOCKET_ERROR, "nonblocking MSG_WAITALL recv returned %d\n", Result);
    ok(Error == WSAEOPNOTSUPP, "nonblocking MSG_WAITALL recv error %d\n", Error);
    ok(Data[0] == 'z' && Data[1] == 'z', "nonblocking MSG_WAITALL recv data 0x%02x 0x%02x\n",
       (UCHAR)Data[0], (UCHAR)Data[1]);

    memset(Post, 0, sizeof(Post));
    Result = recv(Client, Post, sizeof(Post), 0);
    Error = Result == SOCKET_ERROR ? WSAGetLastError() : 0;
    ok(Result == 2, "recv after nonblocking MSG_WAITALL returned %d, error %d\n", Result, Error);
    ok(Result != 2 || (Post[0] == 'a' && Post[1] == 'b'),
       "recv after nonblocking MSG_WAITALL data 0x%02x 0x%02x\n", (UCHAR)Post[0], (UCHAR)Post[1]);
    CloseTcpPair(Client, Server);

    if (!CreateTcpPair(&Client, &Server, WSA_FLAG_OVERLAPPED, TRUE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }
    ok(send(Server, "ab", 2, 0) == 2, "server send failed %d\n", WSAGetLastError());
    ok(WaitSocketReadable(Client), "client did not become readable before nonblocking MSG_WAITALL\n");
    ok(!ioctlsocket(Client, FIONBIO, &Mode), "FIONBIO failed %d\n", WSAGetLastError());

    memset(Data, 'z', sizeof(Data));
    Buffer.buf = Data;
    Buffer.len = sizeof(Data);
    Bytes = 0xdeadbeef;
    Flags = MSG_WAITALL;
    Result = WSARecv(Client, &Buffer, 1, &Bytes, &Flags, NULL, NULL);
    Error = Result == SOCKET_ERROR ? WSAGetLastError() : 0;
    trace("nonblocking MSG_WAITALL WSARecv: result %d error %d bytes %lu flags 0x%lx data %02x%02x\n",
          Result, Error, Bytes, Flags, (UCHAR)Data[0], (UCHAR)Data[1]);
    ok(Result == SOCKET_ERROR, "nonblocking MSG_WAITALL WSARecv returned %d\n", Result);
    ok(Error == WSAEOPNOTSUPP, "nonblocking MSG_WAITALL WSARecv error %d\n", Error);
    ok(Bytes == 0xdeadbeef, "nonblocking MSG_WAITALL WSARecv byte count %lu\n", Bytes);
    ok(Flags == 0, "nonblocking MSG_WAITALL WSARecv output flags 0x%lx\n", Flags);
    ok(Data[0] == 'z' && Data[1] == 'z', "nonblocking MSG_WAITALL WSARecv data 0x%02x 0x%02x\n",
       (UCHAR)Data[0], (UCHAR)Data[1]);
    CloseTcpPair(Client, Server);
}

static void
TestMsgWaitAllDatagramUnsupported(void)
{
    SOCKET Receiver = INVALID_SOCKET, Sender = INVALID_SOCKET;
    struct sockaddr_in Address = { 0 };
    int Length = sizeof(Address);
    RECV_CALL Call = { 0 };
    WSA_RECV_CALL WsaCall = { 0 };
    HANDLE Thread;
    DWORD Wait;
    INT Result;
    INT UnsupportedCount = 0;
    CHAR Drain[16];

    Receiver = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    Sender = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(Receiver != INVALID_SOCKET && Sender != INVALID_SOCKET, "UDP socket creation failed %d\n", WSAGetLastError());
    if (Receiver == INVALID_SOCKET || Sender == INVALID_SOCKET)
        goto Cleanup;

    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(Receiver, (struct sockaddr *)&Address, sizeof(Address)) ||
        getsockname(Receiver, (struct sockaddr *)&Address, &Length))
    {
        ok(0, "UDP bind/getsockname failed %d\n", WSAGetLastError());
        goto Cleanup;
    }
    Result = sendto(Sender, "u", 1, 0, (struct sockaddr *)&Address, sizeof(Address));
    ok(Result == 1, "sendto returned %d, error %d\n", Result, WSAGetLastError());

    Call.Socket = Receiver;
    Call.Flags = MSG_WAITALL;
    memset(Call.Data, 'z', sizeof(Call.Data));
    Thread = StartCall(RecvThread, &Call);
    ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
    Wait = Thread ? WaitForSingleObject(Thread, CALL_WAIT_MS) : WAIT_FAILED;
    ok(Wait == WAIT_OBJECT_0, "datagram MSG_WAITALL recv wait returned %lu\n", Wait);
    if (Wait == WAIT_OBJECT_0)
    {
        trace("datagram MSG_WAITALL recv: result %d error %d\n", Call.Result, Call.Error);
        ok(Call.Result == SOCKET_ERROR, "datagram MSG_WAITALL recv returned %d\n", Call.Result);
        ok(Call.Error == WSAEOPNOTSUPP, "datagram MSG_WAITALL recv error %d\n", Call.Error);
        ok(Call.Data[0] == 'z', "datagram MSG_WAITALL recv first byte 0x%02x\n", (UCHAR)Call.Data[0]);
        if (Call.Error == WSAEOPNOTSUPP)
            UnsupportedCount++;
    }
    if (Thread)
    {
        if (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
        {
            FinishPendingDatagramCall(Thread, &Receiver);
        }
        CloseHandle(Thread);
    }

    if (Receiver != INVALID_SOCKET)
    {
        Result = sendto(Sender, "u", 1, 0, (struct sockaddr *)&Address, sizeof(Address));
        ok(Result == 1, "second sendto returned %d, error %d\n", Result, WSAGetLastError());
        WsaCall.Socket = Receiver;
        WsaCall.InitialFlags = MSG_WAITALL;
        memset(WsaCall.Data, 'z', sizeof(WsaCall.Data));
        Thread = StartCall(WsaRecvThread, &WsaCall);
        ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
        Wait = Thread ? WaitForSingleObject(Thread, CALL_WAIT_MS) : WAIT_FAILED;
        ok(Wait == WAIT_OBJECT_0, "datagram MSG_WAITALL WSARecv wait returned %lu\n", Wait);
        if (Wait == WAIT_OBJECT_0)
        {
            trace("datagram MSG_WAITALL WSARecv: result %d error %d bytes %lu flags 0x%lx first 0x%02x\n",
                  WsaCall.Result, WsaCall.Error, WsaCall.Bytes, WsaCall.Flags, (UCHAR)WsaCall.Data[0]);
            ok(WsaCall.Result == SOCKET_ERROR, "datagram MSG_WAITALL WSARecv returned %d\n", WsaCall.Result);
            ok(WsaCall.Error == WSAEOPNOTSUPP, "datagram MSG_WAITALL WSARecv error %d\n", WsaCall.Error);
            ok(WsaCall.Bytes == 0xdeadbeef, "datagram MSG_WAITALL WSARecv byte count %lu\n", WsaCall.Bytes);
            ok(WsaCall.Flags == 0, "datagram MSG_WAITALL WSARecv output flags 0x%lx\n", WsaCall.Flags);
            ok(WsaCall.Data[0] == 'z', "datagram MSG_WAITALL WSARecv first byte 0x%02x\n", (UCHAR)WsaCall.Data[0]);
            if (WsaCall.Error == WSAEOPNOTSUPP)
                UnsupportedCount++;
        }
        if (Thread)
        {
            if (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
            {
                FinishPendingDatagramCall(Thread, &Receiver);
            }
            CloseHandle(Thread);
        }
    }

    if (Receiver != INVALID_SOCKET)
    {
        Call.Result = 0;
        Call.Error = 0;
        Call.Flags = MSG_WAITALL;
        memset(Call.Data, 'z', sizeof(Call.Data));
        Thread = StartCall(RecvFromThread, &Call);
        ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
        Wait = Thread ? WaitForSingleObject(Thread, CALL_WAIT_MS) : WAIT_FAILED;
        ok(Wait == WAIT_OBJECT_0, "datagram MSG_WAITALL recvfrom wait returned %lu\n", Wait);
        if (Wait == WAIT_OBJECT_0)
        {
            trace("datagram MSG_WAITALL recvfrom: result %d error %d first 0x%02x\n",
                  Call.Result, Call.Error, (UCHAR)Call.Data[0]);
            ok(Call.Result == SOCKET_ERROR, "datagram MSG_WAITALL recvfrom returned %d\n", Call.Result);
            ok(Call.Error == WSAEOPNOTSUPP, "datagram MSG_WAITALL recvfrom error %d\n", Call.Error);
            ok(Call.Data[0] == 'z', "datagram MSG_WAITALL recvfrom first byte 0x%02x\n", (UCHAR)Call.Data[0]);
            if (Call.Error == WSAEOPNOTSUPP)
                UnsupportedCount++;
        }
        if (Thread)
        {
            if (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
            {
                FinishPendingDatagramCall(Thread, &Receiver);
            }
            CloseHandle(Thread);
        }
    }

    if (Receiver != INVALID_SOCKET && UnsupportedCount == 3)
    {
        memset(Drain, 0, sizeof(Drain));
        Result = recvfrom(Receiver, Drain, sizeof(Drain), 0, NULL, NULL);
        ok(Result == 1 && Drain[0] == 'u', "first recvfrom after datagram MSG_WAITALL returned %d, error %d, byte 0x%02x\n",
           Result, Result == SOCKET_ERROR ? WSAGetLastError() : 0, (UCHAR)Drain[0]);
        memset(Drain, 0, sizeof(Drain));
        Result = recvfrom(Receiver, Drain, sizeof(Drain), 0, NULL, NULL);
        ok(Result == 1 && Drain[0] == 'u', "second recvfrom after datagram MSG_WAITALL returned %d, error %d, byte 0x%02x\n",
           Result, Result == SOCKET_ERROR ? WSAGetLastError() : 0, (UCHAR)Drain[0]);
    }

Cleanup:
    if (Receiver != INVALID_SOCKET)
        closesocket(Receiver);
    if (Sender != INVALID_SOCKET)
        closesocket(Sender);
}

static void
TestMsgWaitAllUnboundDatagram(void)
{
    SOCKET Receiver = INVALID_SOCKET;
    SOCKET PlainReceiver = INVALID_SOCKET;
    WSA_RECV_CALL Call = { 0 };
    RECV_CALL PlainCall = { 0 };
    HANDLE Thread;
    DWORD Wait;

    PlainReceiver = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(PlainReceiver != INVALID_SOCKET, "unbound plain UDP socket creation failed %d\n", WSAGetLastError());
    if (PlainReceiver != INVALID_SOCKET)
    {
        PlainCall.Socket = PlainReceiver;
        memset(PlainCall.Data, 'z', sizeof(PlainCall.Data));
        Thread = StartCall(RecvThread, &PlainCall);
        ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
        Wait = Thread ? WaitForSingleObject(Thread, CALL_WAIT_MS) : WAIT_FAILED;
        ok(Wait == WAIT_OBJECT_0, "unbound datagram plain recv wait returned %lu\n", Wait);
        if (Wait == WAIT_OBJECT_0)
        {
            trace("unbound datagram plain recv: result %d error %d elapsed %I64u ms first 0x%02x\n",
                  PlainCall.Result, PlainCall.Error, PlainCall.Elapsed, (UCHAR)PlainCall.Data[0]);
            ok(PlainCall.Result == SOCKET_ERROR, "unbound datagram plain recv returned %d\n", PlainCall.Result);
            ok(PlainCall.Error == WSAEINVAL, "unbound datagram plain recv error %d\n", PlainCall.Error);
            ok(PlainCall.Data[0] == 'z', "unbound datagram plain recv first byte 0x%02x\n", (UCHAR)PlainCall.Data[0]);
        }
        if (Thread)
        {
            if (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
            {
                FinishPendingDatagramCall(Thread, &PlainReceiver);
            }
            CloseHandle(Thread);
        }
        if (PlainReceiver != INVALID_SOCKET)
            closesocket(PlainReceiver);
    }

    Receiver = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(Receiver != INVALID_SOCKET, "UDP socket creation failed %d\n", WSAGetLastError());
    if (Receiver == INVALID_SOCKET)
        return;

    Call.Socket = Receiver;
    Call.InitialFlags = MSG_WAITALL;
    memset(Call.Data, 'z', sizeof(Call.Data));
    Thread = StartCall(WsaRecvThread, &Call);
    ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
    Wait = Thread ? WaitForSingleObject(Thread, CALL_WAIT_MS) : WAIT_FAILED;
    ok(Wait == WAIT_OBJECT_0, "unbound datagram MSG_WAITALL WSARecv wait returned %lu\n", Wait);
    if (Wait == WAIT_OBJECT_0)
    {
        trace("unbound datagram MSG_WAITALL WSARecv: result %d error %d bytes %lu flags 0x%lx first 0x%02x\n",
              Call.Result, Call.Error, Call.Bytes, Call.Flags, (UCHAR)Call.Data[0]);
        ok(Call.Result == SOCKET_ERROR, "unbound datagram MSG_WAITALL WSARecv returned %d\n", Call.Result);
        ok(Call.Error == WSAEINVAL, "unbound datagram MSG_WAITALL WSARecv error %d\n", Call.Error);
        ok(Call.Bytes == 0xdeadbeef, "unbound datagram MSG_WAITALL WSARecv byte count %lu\n", Call.Bytes);
        ok(Call.Flags == 0, "unbound datagram MSG_WAITALL WSARecv output flags 0x%lx\n", Call.Flags);
        ok(Call.Data[0] == 'z', "unbound datagram MSG_WAITALL WSARecv first byte 0x%02x\n", (UCHAR)Call.Data[0]);
    }
    if (Thread)
    {
        if (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
        {
            FinishPendingDatagramCall(Thread, &Receiver);
        }
        CloseHandle(Thread);
    }

    if (Receiver != INVALID_SOCKET)
    {
        Call.Result = 0;
        Call.Error = 0;
        Call.InitialFlags = MSG_WAITALL | MSG_PEEK;
        memset(Call.Data, 'z', sizeof(Call.Data));
        Thread = StartCall(WsaRecvThread, &Call);
        ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
        Wait = Thread ? WaitForSingleObject(Thread, CALL_WAIT_MS) : WAIT_FAILED;
        ok(Wait == WAIT_OBJECT_0, "unbound datagram invalid MSG_WAITALL WSARecv wait returned %lu\n", Wait);
        if (Wait == WAIT_OBJECT_0)
        {
            trace("unbound datagram invalid MSG_WAITALL WSARecv: result %d error %d bytes %lu flags 0x%lx first 0x%02x\n",
                  Call.Result, Call.Error, Call.Bytes, Call.Flags, (UCHAR)Call.Data[0]);
            ok(Call.Result == SOCKET_ERROR, "unbound datagram invalid MSG_WAITALL WSARecv returned %d\n", Call.Result);
            ok(Call.Error == WSAEOPNOTSUPP, "unbound datagram invalid MSG_WAITALL WSARecv error %d\n", Call.Error);
            ok(Call.Bytes == 0xdeadbeef, "unbound datagram invalid MSG_WAITALL WSARecv byte count %lu\n", Call.Bytes);
            ok(Call.Flags == (MSG_WAITALL | MSG_PEEK), "unbound datagram invalid MSG_WAITALL WSARecv output flags 0x%lx\n", Call.Flags);
            ok(Call.Data[0] == 'z', "unbound datagram invalid MSG_WAITALL WSARecv first byte 0x%02x\n", (UCHAR)Call.Data[0]);
        }
        if (Thread)
        {
            if (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
            {
                FinishPendingDatagramCall(Thread, &Receiver);
            }
            CloseHandle(Thread);
        }
    }
    if (Receiver != INVALID_SOCKET)
        closesocket(Receiver);
}

static void
TestUdpReceiveTimeout(void)
{
    SOCKET Receiver = INVALID_SOCKET, Sender = INVALID_SOCKET;
    struct sockaddr_in Address = { 0 };
    int Length = sizeof(Address);
    RECV_CALL Call = { 0 };
    HANDLE Thread;
    DWORD Timeout = TIMEOUT_MS;
    DWORD Wait;
    INT Result;
    CHAR Data[1];

    Receiver = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    Sender = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(Receiver != INVALID_SOCKET && Sender != INVALID_SOCKET, "UDP socket creation failed %d\n", WSAGetLastError());
    if (Receiver == INVALID_SOCKET || Sender == INVALID_SOCKET)
        goto Cleanup;

    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(Receiver, (struct sockaddr *)&Address, sizeof(Address)) ||
        getsockname(Receiver, (struct sockaddr *)&Address, &Length))
    {
        ok(0, "UDP bind/getsockname failed %d\n", WSAGetLastError());
        goto Cleanup;
    }
    ok(!setsockopt(Receiver, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout)),
       "UDP SO_RCVTIMEO failed with %d\n", WSAGetLastError());

    Call.Socket = Receiver;
    Thread = StartCall(RecvFromThread, &Call);
    ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
    Wait = Thread ? WaitForSingleObject(Thread, CALL_WAIT_MS) : WAIT_FAILED;
    ok(Wait == WAIT_OBJECT_0, "blocking recvfrom wait returned %lu\n", Wait);
    if (Wait == WAIT_OBJECT_0)
    {
        trace("recvfrom timeout: result %d error %d elapsed %I64u ms\n", Call.Result, Call.Error, Call.Elapsed);
        ok(Call.Result == SOCKET_ERROR, "recvfrom returned %d\n", Call.Result);
        ok(Call.Error == WSAETIMEDOUT, "recvfrom error %d\n", Call.Error);
        ok(Call.Elapsed >= TIMEOUT_MS / 2, "recvfrom elapsed %I64u ms\n", Call.Elapsed);
        CloseHandle(Thread);

        Result = sendto(Sender, "u", 1, 0, (struct sockaddr *)&Address, sizeof(Address));
        ok(Result == 1, "sendto returned %d, error %d\n", Result, WSAGetLastError());
        Result = recvfrom(Receiver, Data, sizeof(Data), 0, NULL, NULL);
        ok(Result == 1, "recvfrom after timeout returned %d, error %d\n", Result, WSAGetLastError());
        ok(Data[0] == 'u', "recvfrom after timeout byte 0x%02x\n", (UCHAR)Data[0]);
    }
    else if (Thread)
    {
        FinishPendingCall(Thread, &Receiver);
        CloseHandle(Thread);
    }

Cleanup:
    if (Receiver != INVALID_SOCKET)
        closesocket(Receiver);
    if (Sender != INVALID_SOCKET)
        closesocket(Sender);
}

static void
CancelAndDrainSocketIo(SOCKET Socket, HANDLE Event)
{
    IO_STATUS_BLOCK CancelIosb;
    NTSTATUS Status;
    DWORD Wait;

    Status = NtCancelIoFile((HANDLE)Socket, &CancelIosb);
    ok(NT_SUCCESS(Status), "NtCancelIoFile returned 0x%lx\n", (ULONG)Status);
    Wait = WaitForSingleObject(Event, 5000);
    ok(Wait == WAIT_OBJECT_0, "cancelled request completion wait returned %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        ExitProcess(1);
}

static void
TestOverlappedReceiveIgnoresTimeout(void)
{
    SOCKET Client, Server;
    WSAOVERLAPPED Overlapped;
    WSABUF Buffer;
    CHAR Data[4];
    DWORD Bytes = 0, Flags = 0, Timeout = 100, Wait;
    INT Result, Error;

    if (!CreateTcpPair(&Client, &Server, WSA_FLAG_OVERLAPPED, TRUE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }
    ok(!setsockopt(Client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout)),
       "SO_RCVTIMEO failed with %d\n", WSAGetLastError());

    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Overlapped.hEvent != NULL, "CreateEvent failed %lu\n", GetLastError());
    if (!Overlapped.hEvent)
    {
        CloseTcpPair(Client, Server);
        return;
    }
    Buffer.buf = Data;
    Buffer.len = sizeof(Data);
    Result = WSARecv(Client, &Buffer, 1, &Bytes, &Flags, &Overlapped, NULL);
    Error = Result == SOCKET_ERROR ? WSAGetLastError() : 0;
    ok(Result == SOCKET_ERROR && Error == WSA_IO_PENDING,
       "overlapped WSARecv returned %d error %d\n", Result, Error);
    Wait = WaitForSingleObject(Overlapped.hEvent, PENDING_WAIT_MS);
    ok(Wait == WAIT_TIMEOUT, "overlapped WSARecv event wait returned %lu\n", Wait);

    ok(send(Server, "o", 1, 0) == 1, "server send failed %d\n", WSAGetLastError());
    Wait = WaitForSingleObject(Overlapped.hEvent, 1000);
    ok(Wait == WAIT_OBJECT_0, "overlapped WSARecv completion wait returned %lu\n", Wait);
    if (Wait == WAIT_OBJECT_0)
    {
        Bytes = 0;
        ok(WSAGetOverlappedResult(Client, &Overlapped, &Bytes, FALSE, &Flags),
           "WSAGetOverlappedResult failed %d\n", WSAGetLastError());
        ok(Bytes == 1, "overlapped WSARecv byte count %lu\n", Bytes);
        ok(Data[0] == 'o', "overlapped WSARecv byte 0x%02x\n", (UCHAR)Data[0]);
    }
    else if (Error == WSA_IO_PENDING)
    {
        CancelAndDrainSocketIo(Client, Overlapped.hEvent);
    }
    CloseHandle(Overlapped.hEvent);
    CloseTcpPair(Client, Server);
}

static void
TestNonblockingReceiveIgnoresTimeout(void)
{
    SOCKET Client, Server;
    CHAR Data[4];
    DWORD Timeout = TIMEOUT_MS;
    ULONGLONG Start, Elapsed;
    INT Result, Error;
    u_long NonBlocking = 1;

    if (!CreateTcpPair(&Client, &Server, WSA_FLAG_OVERLAPPED, TRUE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }
    ok(!setsockopt(Client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout)),
       "SO_RCVTIMEO failed with %d\n", WSAGetLastError());
    ok(!ioctlsocket(Client, FIONBIO, &NonBlocking), "FIONBIO failed %d\n", WSAGetLastError());

    Start = GetTickCount64();
    Result = recv(Client, Data, sizeof(Data), 0);
    Error = Result == SOCKET_ERROR ? WSAGetLastError() : 0;
    Elapsed = GetTickCount64() - Start;
    trace("nonblocking recv: result %d error %d elapsed %I64u ms\n", Result, Error, Elapsed);
    ok(Result == SOCKET_ERROR, "nonblocking recv returned %d\n", Result);
    ok(Error == WSAEWOULDBLOCK, "nonblocking recv error %d\n", Error);
    ok(Elapsed < TIMEOUT_MS / 2, "nonblocking recv elapsed %I64u ms\n", Elapsed);
    CloseTcpPair(Client, Server);
}

static void
TestAcceptIgnoresTimeouts(void)
{
    SOCKET Listener = INVALID_SOCKET, Client = INVALID_SOCKET;
    struct sockaddr_in Address = { 0 };
    int Length = sizeof(Address);
    DWORD Timeout = TIMEOUT_MS, Wait, ReadyWait = WAIT_FAILED;
    ACCEPT_CALL Call = { 0 };
    HANDLE Thread;

    Listener = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED);
    ok(Listener != INVALID_SOCKET, "listener creation failed %d\n", WSAGetLastError());
    if (Listener == INVALID_SOCKET)
        return;

    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) ||
        getsockname(Listener, (struct sockaddr *)&Address, &Length) ||
        listen(Listener, 1))
    {
        ok(0, "listener setup failed %d\n", WSAGetLastError());
        goto Cleanup;
    }
    ok(!setsockopt(Listener, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout)),
       "listener SO_RCVTIMEO failed with %d\n", WSAGetLastError());
    ok(!setsockopt(Listener, SOL_SOCKET, SO_SNDTIMEO, (const char *)&Timeout, sizeof(Timeout)),
       "listener SO_SNDTIMEO failed with %d\n", WSAGetLastError());

    Call.Started = CreateEventW(NULL, TRUE, FALSE, NULL);
    Call.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Call.Started != NULL, "CreateEvent failed %lu\n", GetLastError());
    ok(Call.Ready != NULL, "CreateEvent failed %lu\n", GetLastError());
    Call.Listener = Listener;
    Call.Accepted = INVALID_SOCKET;
    Thread = StartCall(AcceptThread, &Call);
    ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
    if (Thread && Call.Started && Call.Ready)
        ReadyWait = WaitForAlertableWinsockCall(Thread, Call.Started, Call.Ready);
    ok(ReadyWait == WAIT_OBJECT_0, "accept readiness wait returned %lu\n", ReadyWait);
    if (ReadyWait == WAIT_OBJECT_0)
    {
        Wait = Thread ? WaitForSingleObject(Thread, 0) : WAIT_FAILED;
        ok(Wait == WAIT_TIMEOUT, "accept state after readiness returned %lu\n", Wait);
        if (Wait == WAIT_TIMEOUT)
        {
            Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            ok(Client != INVALID_SOCKET, "client creation failed %d\n", WSAGetLastError());
            ok(!connect(Client, (struct sockaddr *)&Address, sizeof(Address)),
               "connect failed %d\n", WSAGetLastError());
            Wait = WaitForSingleObject(Thread, 1000);
            ok(Wait == WAIT_OBJECT_0, "accept completion wait returned %lu\n", Wait);
            if (Wait == WAIT_OBJECT_0)
            {
                trace("accept completed in %I64u ms\n", Call.Elapsed);
                ok(Call.Accepted != INVALID_SOCKET, "accept error %d\n", Call.Error);
                if (Call.Accepted != INVALID_SOCKET)
                    closesocket(Call.Accepted);
            }
        }
    }
    if (Thread)
    {
        if (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
            FinishPendingCall(Thread, &Listener);
        CloseHandle(Thread);
    }

Cleanup:
    if (Call.Started)
        CloseHandle(Call.Started);
    if (Call.Ready)
        CloseHandle(Call.Ready);
    if (Client != INVALID_SOCKET)
        closesocket(Client);
    if (Listener != INVALID_SOCKET)
        closesocket(Listener);
}

static void
TestAfdReceivePendingTransition(void)
{
    SOCKET Client, Server;
    HANDLE Event = NULL;
    IO_STATUS_BLOCK Iosb = { 0 };
    AFD_RECV_INFO RecvInfo = { 0 };
    AFD_WSABUF Buffer;
    CHAR Data[4] = { 0 };
    NTSTATUS Status;
    DWORD Wait = WAIT_FAILED;
    INT Result;

    if (!CreateTcpPair(&Client, &Server, WSA_FLAG_OVERLAPPED, TRUE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }

    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Event != NULL, "CreateEvent failed %lu\n", GetLastError());
    if (!Event)
    {
        CloseTcpPair(Client, Server);
        return;
    }

    Buffer.buf = Data;
    Buffer.len = sizeof(Data);
    RecvInfo.BufferArray = &Buffer;
    RecvInfo.BufferCount = 1;
    RecvInfo.TdiFlags = TDI_RECEIVE_NORMAL;
    Iosb.Status = STATUS_PENDING;
    Status = NtDeviceIoControlFile((HANDLE)Client,
                                   Event,
                                   NULL,
                                   NULL,
                                   &Iosb,
                                   IOCTL_AFD_RECV,
                                   &RecvInfo,
                                   sizeof(RecvInfo),
                                   NULL,
                                   0);
    ok(Status == STATUS_PENDING, "AFD recv ioctl returned 0x%lx\n", (ULONG)Status);
    if (Status == STATUS_PENDING)
    {
        ok(Iosb.Information == 0, "AFD recv pending byte count %Iu\n", (size_t)Iosb.Information);
        Result = send(Server, "x", 1, 0);
        ok(Result == 1, "server send returned %d, error %d\n", Result, WSAGetLastError());
        Wait = WaitForSingleObject(Event, 1000);
        ok(Wait == WAIT_OBJECT_0, "AFD recv completion wait returned %lu\n", Wait);
        if (Wait == WAIT_OBJECT_0)
        {
            ok(Iosb.Status == STATUS_SUCCESS, "AFD recv final status 0x%lx\n", (ULONG)Iosb.Status);
            ok(Iosb.Information == 1, "AFD recv byte count %Iu\n", (size_t)Iosb.Information);
            ok(Data[0] == 'x', "AFD recv byte 0x%02x\n", (UCHAR)Data[0]);
        }
        else
        {
            CancelAndDrainSocketIo(Client, Event);
        }
    }

    CloseHandle(Event);
    CloseTcpPair(Client, Server);
}

static void
TestAfdAcceptPendingTransition(void)
{
    SOCKET Listener = INVALID_SOCKET, Client = INVALID_SOCKET;
    struct sockaddr_in Address = { 0 };
    int Length = sizeof(Address);
    HANDLE Event = NULL;
    IO_STATUS_BLOCK Iosb = { 0 };
    UCHAR ReceiveBuffer[sizeof(AFD_RECEIVED_ACCEPT_DATA) + 128];
    NTSTATUS Status;
    DWORD Wait = WAIT_FAILED;

    Listener = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED);
    ok(Listener != INVALID_SOCKET, "listener creation failed %d\n", WSAGetLastError());
    if (Listener == INVALID_SOCKET)
        return;

    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) ||
        getsockname(Listener, (struct sockaddr *)&Address, &Length) ||
        listen(Listener, 1))
    {
        ok(0, "listener setup failed %d\n", WSAGetLastError());
        closesocket(Listener);
        return;
    }

    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Event != NULL, "CreateEvent failed %lu\n", GetLastError());
    if (!Event)
    {
        closesocket(Listener);
        return;
    }

    memset(ReceiveBuffer, 0, sizeof(ReceiveBuffer));
    Iosb.Status = STATUS_PENDING;
    Status = NtDeviceIoControlFile((HANDLE)Listener,
                                   Event,
                                   NULL,
                                   NULL,
                                   &Iosb,
                                   IOCTL_AFD_WAIT_FOR_LISTEN,
                                   NULL,
                                   0,
                                   ReceiveBuffer,
                                   sizeof(ReceiveBuffer));
    ok(Status == STATUS_PENDING, "AFD listen ioctl returned 0x%lx\n", (ULONG)Status);
    if (Status == STATUS_PENDING)
    {
        Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        ok(Client != INVALID_SOCKET, "client creation failed %d\n", WSAGetLastError());
        if (Client != INVALID_SOCKET)
        {
            BOOLEAN Connected;

            Connected = !connect(Client, (struct sockaddr *)&Address, sizeof(Address));
            ok(Connected, "connect failed %d\n", WSAGetLastError());
            if (Connected)
            {
                Wait = WaitForSingleObject(Event, 1000);
                ok(Wait == WAIT_OBJECT_0, "AFD listen completion wait returned %lu\n", Wait);
                if (Wait == WAIT_OBJECT_0)
                {
                    ok(Iosb.Status == STATUS_SUCCESS, "AFD listen final status 0x%lx\n", (ULONG)Iosb.Status);
                    ok(Iosb.Information != 0, "AFD listen byte count %Iu\n", (size_t)Iosb.Information);
                }
            }
        }
        if (Wait != WAIT_OBJECT_0)
        {
            CancelAndDrainSocketIo(Listener, Event);
        }
    }

    if (Client != INVALID_SOCKET)
        closesocket(Client);
    CloseHandle(Event);
    closesocket(Listener);
}

static void
TestZeroLengthOperations(void)
{
    SOCKET Client, Server;
    CHAR Data[1];
    DWORD Timeout = TIMEOUT_MS;
    ULONGLONG Start, RecvElapsed, SendElapsed;
    INT Result, Error;

    if (!CreateTcpPair(&Client, &Server, WSA_FLAG_OVERLAPPED, TRUE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }
    ok(!setsockopt(Client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout)),
       "SO_RCVTIMEO failed with %d\n", WSAGetLastError());
    ok(!setsockopt(Client, SOL_SOCKET, SO_SNDTIMEO, (const char *)&Timeout, sizeof(Timeout)),
       "SO_SNDTIMEO failed with %d\n", WSAGetLastError());

    Start = GetTickCount64();
    Result = recv(Client, Data, 0, 0);
    Error = Result == SOCKET_ERROR ? WSAGetLastError() : 0;
    RecvElapsed = GetTickCount64() - Start;
    trace("zero-length empty recv: result %d error %d elapsed %I64u ms\n", Result, Error, RecvElapsed);
    ok(Result == SOCKET_ERROR, "zero-length empty recv returned %d\n", Result);
    ok(Error == WSAETIMEDOUT, "zero-length empty recv error %d\n", Error);
    ok(RecvElapsed >= TIMEOUT_MS / 2, "zero-length empty recv elapsed %I64u ms\n", RecvElapsed);

    ok(send(Server, "z", 1, 0) == 1, "server send failed %d\n", WSAGetLastError());
    Start = GetTickCount64();
    Result = recv(Client, Data, 0, 0);
    Error = Result == SOCKET_ERROR ? WSAGetLastError() : 0;
    RecvElapsed = GetTickCount64() - Start;
    trace("zero-length data recv: result %d error %d elapsed %I64u ms\n", Result, Error, RecvElapsed);
    ok(Result == 0, "zero-length data recv returned %d, error %d\n", Result, Error);
    Result = recv(Client, Data, sizeof(Data), 0);
    ok(Result == 1, "recv after zero-length data recv returned %d, error %d\n", Result, WSAGetLastError());
    ok(Data[0] == 'z', "recv after zero-length data byte 0x%02x\n", (UCHAR)Data[0]);

    Start = GetTickCount64();
    Result = send(Client, Data, 0, 0);
    Error = Result == SOCKET_ERROR ? WSAGetLastError() : 0;
    SendElapsed = GetTickCount64() - Start;
    trace("zero-length send: result %d error %d elapsed %I64u ms\n", Result, Error, SendElapsed);
    ok(Result == 0, "zero-length send returned %d, error %d\n", Result, Error);
    CloseTcpPair(Client, Server);
}

static BOOL
WaitSocketWriteable(SOCKET Socket)
{
    TIMEVAL Timeout = { 1, 0 };
    fd_set WriteSet;
    INT Result;

    FD_ZERO(&WriteSet);
    FD_SET(Socket, &WriteSet);
    Result = select(0, NULL, &WriteSet, NULL, &Timeout);
    return Result == 1 && FD_ISSET(Socket, &WriteSet);
}

static BOOL
WaitSocketReadable(SOCKET Socket)
{
    TIMEVAL Timeout = { 1, 0 };
    fd_set ReadSet;
    INT Result;

    FD_ZERO(&ReadSet);
    FD_SET(Socket, &ReadSet);
    Result = select(0, &ReadSet, NULL, NULL, &Timeout);
    return Result == 1 && FD_ISSET(Socket, &ReadSet);
}

static BOOL
FillSendQueue(SOCKET Client, DWORD *Queued)
{
    static CHAR Data[65536];
    u_long Mode = 1;
    ULONGLONG Start = GetTickCount64(), LastProgress = Start;
    INT Result;
    BOOL Full = FALSE;

    memset(Data, 'F', sizeof(Data));
    *Queued = 0;
    if (ioctlsocket(Client, FIONBIO, &Mode))
        return FALSE;
    while (GetTickCount64() - Start < 5000)
    {
        Result = send(Client, Data, sizeof(Data), 0);
        if (Result > 0)
        {
            *Queued += Result;
            LastProgress = GetTickCount64();
        }
        else if (Result == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK)
        {
            if (GetTickCount64() - LastProgress >= 100)
            {
                Result = send(Client, Data, 1, 0);
                if (Result > 0)
                {
                    *Queued += Result;
                    LastProgress = GetTickCount64();
                }
                else if (Result == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK)
                {
                    Full = TRUE;
                    break;
                }
                else
                {
                    break;
                }
            }
            Sleep(1);
        }
        else
        {
            break;
        }
    }
    Mode = 0;
    return !ioctlsocket(Client, FIONBIO, &Mode) && Full && *Queued != 0;
}

static void
TestSendTimeout(void)
{
    SOCKET Client, Server;
    SEND_CALL Call = { 0 };
    HANDLE Thread;
    DWORD Timeout = TIMEOUT_MS, Queued = 0, Wait;
    BOOL Filled;

    if (!CreateTcpPairEx(&Client, &Server, WSA_FLAG_OVERLAPPED, TRUE,
                         BACKPRESSURE_BUFFER_SIZE, BACKPRESSURE_BUFFER_SIZE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }
    Filled = FillSendQueue(Client, &Queued);
    trace("send queue filled with %lu bytes\n", Queued);
    ok(Filled, "could not establish send backpressure, error %d\n", WSAGetLastError());
    ok(!setsockopt(Client, SOL_SOCKET, SO_SNDTIMEO, (const char *)&Timeout, sizeof(Timeout)),
       "SO_SNDTIMEO failed with %d\n", WSAGetLastError());

    Call.Socket = Client;
    Call.Length = BACKPRESSURE_SEND_SIZE;
    Thread = StartCall(SendThread, &Call);
    ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
    Wait = Thread ? WaitForSingleObject(Thread, CALL_WAIT_MS) : WAIT_FAILED;
    ok(Wait == WAIT_OBJECT_0, "blocking send wait returned %lu\n", Wait);
    if (Wait == WAIT_OBJECT_0)
    {
        trace("send timeout: result %d error %d elapsed %I64u ms\n", Call.Result, Call.Error, Call.Elapsed);
        ok(Call.Result == SOCKET_ERROR, "send returned %d\n", Call.Result);
        ok(Call.Error == WSAETIMEDOUT, "send error %d\n", Call.Error);
        ok(Call.Elapsed >= TIMEOUT_MS / 2, "send elapsed %I64u ms\n", Call.Elapsed);
    }
    if (Thread)
    {
        if (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
            FinishPendingCall(Thread, &Client);
        CloseHandle(Thread);
    }
    CloseTcpPair(Client, Server);
}

static void
TestLargeSendTimeoutWithoutSpace(void)
{
    SOCKET Client, Server;
    SEND_CALL Call = { 0 };
    HANDLE Thread;
    DWORD Timeout = TIMEOUT_MS, Queued = 0, Wait;
    BOOL Filled;

    if (!CreateTcpPairEx(&Client, &Server, WSA_FLAG_OVERLAPPED, TRUE,
                         BACKPRESSURE_BUFFER_SIZE, BACKPRESSURE_BUFFER_SIZE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }
    Filled = FillSendQueue(Client, &Queued);
    trace("large-send queue filled with %lu bytes\n", Queued);
    ok(Filled, "could not establish large-send backpressure, error %d\n", WSAGetLastError());
    ok(!setsockopt(Client, SOL_SOCKET, SO_SNDTIMEO, (const char *)&Timeout, sizeof(Timeout)),
       "large SO_SNDTIMEO failed with %d\n", WSAGetLastError());

    Call.Socket = Client;
    Call.Length = 1048576;
    Thread = StartCall(SendThread, &Call);
    ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
    Wait = Thread ? WaitForSingleObject(Thread, CALL_WAIT_MS) : WAIT_FAILED;
    ok(Wait == WAIT_OBJECT_0, "large blocking send wait returned %lu\n", Wait);
    if (Wait == WAIT_OBJECT_0)
    {
        trace("large send timeout: result %d error %d elapsed %I64u ms\n",
              Call.Result, Call.Error, Call.Elapsed);
        ok(Call.Result == SOCKET_ERROR, "large send returned %d\n", Call.Result);
        ok(Call.Error == WSAETIMEDOUT, "large send error %d\n", Call.Error);
        ok(Call.Elapsed >= TIMEOUT_MS / 2, "large send elapsed %I64u ms\n", Call.Elapsed);
    }
    if (Thread)
    {
        if (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
            FinishPendingCall(Thread, &Client);
        CloseHandle(Thread);
    }
    CloseTcpPair(Client, Server);
}

static void
TestPartialSendTimeout(void)
{
    SOCKET Client, Server;
    SEND_CALL Call = { 0 };
    HANDLE Thread;
    DWORD Timeout = TIMEOUT_MS, Queued = 0, Wait;
    CHAR Data[4096];
    INT Result;
    BOOL Filled, Writeable;

    if (!CreateTcpPairEx(&Client, &Server, WSA_FLAG_OVERLAPPED, TRUE,
                         BACKPRESSURE_BUFFER_SIZE, BACKPRESSURE_BUFFER_SIZE))
    {
        skip("loopback TCP connection failed, error %d\n", WSAGetLastError());
        return;
    }
    Filled = FillSendQueue(Client, &Queued);
    trace("partial-send queue filled with %lu bytes\n", Queued);
    ok(Filled, "could not establish partial-send backpressure, error %d\n", WSAGetLastError());

    ok(WaitSocketReadable(Server), "server did not become readable\n");
    Result = recv(Server, Data, sizeof(Data), 0);
    ok(Result > 0, "server drain recv returned %d, error %d\n", Result, WSAGetLastError());
    Writeable = WaitSocketWriteable(Client);
    trace("client writeable after the partial drain: %u\n", Writeable != 0);
    ok(!setsockopt(Client, SOL_SOCKET, SO_SNDTIMEO, (const char *)&Timeout, sizeof(Timeout)),
       "partial SO_SNDTIMEO failed with %d\n", WSAGetLastError());

    Call.Socket = Client;
    Call.Length = 131072;
    Thread = StartCall(SendThread, &Call);
    ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
    Wait = Thread ? WaitForSingleObject(Thread, CALL_WAIT_MS) : WAIT_FAILED;
    ok(Wait == WAIT_OBJECT_0, "partial blocking send wait returned %lu\n", Wait);
    if (Wait == WAIT_OBJECT_0)
    {
        trace("partial send timeout: result %d error %d elapsed %I64u ms\n",
              Call.Result, Call.Error, Call.Elapsed);
        ok(Call.Result == SOCKET_ERROR, "partial send returned %d\n", Call.Result);
        ok(Call.Error == WSAETIMEDOUT, "partial send error %d\n", Call.Error);
        ok(Call.Elapsed >= TIMEOUT_MS / 2, "partial send elapsed %I64u ms\n", Call.Elapsed);
    }
    if (Thread)
    {
        if (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
            FinishPendingCall(Thread, &Client);
        CloseHandle(Thread);
    }
    CloseTcpPair(Client, Server);
}

START_TEST(SocketTimeouts)
{
    WSADATA Data;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    TestWsaRecvTimeout();
    TestZeroReceiveTimeout();
    TestSynchronousSocketIgnoresReceiveTimeout();
    TestMsgWaitAllEmptyReceiveTimeout();
    TestMsgWaitAllPartialReceiveTimeout();
    TestWsaMsgWaitAllPartialReceiveTimeout();
    TestWsaMsgWaitAllAccumulatesPartialData();
    TestMsgWaitAllReceiveComplete();
    TestMsgWaitAllReceiveClose();
    TestMsgWaitAllInvalidStreamFlags(MSG_WAITALL | MSG_PEEK);
    TestMsgWaitAllInvalidStreamFlags(MSG_WAITALL | MSG_OOB);
    TestMsgWaitAllInvalidStreamFlags(MSG_WAITALL | MSG_PARTIAL);
    TestMsgWaitAllInvalidWsaFlags(MSG_WAITALL | MSG_PEEK);
    TestMsgWaitAllInvalidWsaFlags(MSG_WAITALL | MSG_OOB);
    TestMsgWaitAllInvalidWsaFlags(MSG_WAITALL | MSG_PARTIAL);
    TestMsgWaitAllNonblockingUnsupported();
    TestMsgWaitAllDatagramUnsupported();
    TestMsgWaitAllUnboundDatagram();
    TestUdpReceiveTimeout();
    TestOverlappedReceiveIgnoresTimeout();
    TestNonblockingReceiveIgnoresTimeout();
    TestAcceptIgnoresTimeouts();
    TestAfdReceivePendingTransition();
    TestAfdAcceptPendingTransition();
    TestZeroLengthOperations();
    TestSendTimeout();
    TestLargeSendTimeoutWithoutSpace();
    TestPartialSendTimeout();
    WSACleanup();
}
