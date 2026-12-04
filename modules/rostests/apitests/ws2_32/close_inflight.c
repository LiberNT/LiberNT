/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test closesocket while a send is still in flight
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winsock2.h>

typedef struct
{
    SOCKET Socket;
    HANDLE SendEntered;
    HANDLE CloseEntered;
    ULONGLONG CloseElapsed;
    DWORD SendError, CloseError;
    LONG References;
} CALL_CONTEXT;

static void ReleaseContext(CALL_CONTEXT *Context)
{
    if (!InterlockedDecrement(&Context->References))
    {
        if (Context->SendEntered) CloseHandle(Context->SendEntered);
        if (Context->CloseEntered) CloseHandle(Context->CloseEntered);
        HeapFree(GetProcessHeap(), 0, Context);
    }
}

static HANDLE StartCall(CALL_CONTEXT *Context, LPTHREAD_START_ROUTINE Routine)
{
    HANDLE Thread;
    InterlockedIncrement(&Context->References);
    Thread = CreateThread(NULL, 0, Routine, Context, 0, NULL);
    if (!Thread) ReleaseContext(Context);
    return Thread;
}

static DWORD WINAPI BlockingSender(PVOID Parameter)
{
    static CHAR Buffer[65536];
    CALL_CONTEXT *Context = Parameter;
    SetEvent(Context->SendEntered);
    Context->SendError = send(Context->Socket, Buffer, sizeof(Buffer), 0) == SOCKET_ERROR ? WSAGetLastError() : 0;
    ReleaseContext(Context);
    return 0;
}

static DWORD WINAPI TimedCloser(PVOID Parameter)
{
    CALL_CONTEXT *Context = Parameter;
    ULONGLONG Start;
    SetEvent(Context->CloseEntered);
    Start = GetTickCount64();
    Context->CloseError = closesocket(Context->Socket) == SOCKET_ERROR ? WSAGetLastError() : 0;
    Context->CloseElapsed = GetTickCount64() - Start;
    ReleaseContext(Context);
    return 0;
}

static DWORD WINAPI Closer(PVOID Parameter)
{
    return closesocket((SOCKET)Parameter) == 0 ? 0 : WSAGetLastError();
}

static BOOL Connect(SOCKET *Listener, SOCKET *Client, SOCKET *Server)
{
    SOCKADDR_IN Addr;
    INT Len = sizeof(Addr);

    *Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    *Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (*Listener == INVALID_SOCKET || *Client == INVALID_SOCKET)
        return FALSE;
    ZeroMemory(&Addr, sizeof(Addr));
    Addr.sin_family = AF_INET;
    Addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(*Listener, (SOCKADDR *)&Addr, sizeof(Addr)) || listen(*Listener, 1) ||
        getsockname(*Listener, (SOCKADDR *)&Addr, &Len) ||
        connect(*Client, (SOCKADDR *)&Addr, sizeof(Addr)))
        return FALSE;
    *Server = accept(*Listener, NULL, NULL);
    return *Server != INVALID_SOCKET;
}

static BOOL FillSendQueue(SOCKET Client)
{
    static CHAR Buffer[65536];
    u_long Mode = 1;
    ULONGLONG Start = GetTickCount64();
    DWORD Queued = 0;
    INT Result;
    BOOL SawWouldBlock = FALSE, Full = FALSE;

    if (ioctlsocket(Client, FIONBIO, &Mode)) return FALSE;
    do
    {
        Result = send(Client, Buffer, sizeof(Buffer), 0);
        if (Result > 0)
        {
            Queued += Result;
            SawWouldBlock = FALSE;
        }
        else if (Result == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK)
        {
            if (SawWouldBlock)
            {
                Full = TRUE;
                break;
            }
            SawWouldBlock = TRUE;
            Sleep(100);
        }
        else break;
    } while (GetTickCount64() - Start < 5000);

    Mode = 0;
    trace("%lu bytes queued before blocking send, repeated WSAEWOULDBLOCK %d\n", Queued, Full);
    return !ioctlsocket(Client, FIONBIO, &Mode) && Full && Queued;
}

static void TestCloseWithBlockedSend(void)
{
    SOCKET Listener = INVALID_SOCKET, Client = INVALID_SOCKET, Server = INVALID_SOCKET;
    CALL_CONTEXT *Context = NULL;
    HANDLE SendThread = NULL, CloseThread = NULL;
    DWORD Wait;
    BOOL Ready;

    Ready = Connect(&Listener, &Client, &Server);
    ok(Ready, "loopback connection failed, error %d\n", WSAGetLastError());
    if (!Ready) goto Cleanup;
    Ready = FillSendQueue(Client);
    ok(Ready, "Could not establish send backpressure\n");
    if (!Ready) goto Cleanup;

    Context = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Context));
    ok(Context != NULL, "No memory for test calls\n");
    if (!Context) goto Cleanup;
    Context->References = 1;
    Context->Socket = Client;
    Context->SendEntered = CreateEventW(NULL, TRUE, FALSE, NULL);
    Context->CloseEntered = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Context->SendEntered && Context->CloseEntered, "CreateEvent failed %lu\n", GetLastError());
    if (!Context->SendEntered || !Context->CloseEntered) goto Cleanup;

    SendThread = StartCall(Context, BlockingSender);
    ok(SendThread != NULL, "CreateThread failed %lu\n", GetLastError());
    if (!SendThread) goto Cleanup;
    Wait = WaitForSingleObject(Context->SendEntered, 2000);
    ok(Wait == WAIT_OBJECT_0, "Sender did not start, wait %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0) goto Cleanup;
    Wait = WaitForSingleObject(SendThread, 100);
    ok(Wait == WAIT_TIMEOUT, "Send completed before close, wait %lu\n", Wait);
    if (Wait != WAIT_TIMEOUT) goto Cleanup;

    CloseThread = StartCall(Context, TimedCloser);
    ok(CloseThread != NULL, "CreateThread failed %lu\n", GetLastError());
    if (!CloseThread) goto Cleanup;
    Client = INVALID_SOCKET; /* The closer owns this handle. */
    Wait = WaitForSingleObject(Context->CloseEntered, 2000);
    ok(Wait == WAIT_OBJECT_0, "Closer did not start, wait %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0) goto Cleanup;
    Wait = WaitForSingleObject(CloseThread, 2000);
    ok(Wait == WAIT_OBJECT_0, "closesocket did not return, wait %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0) goto Cleanup;
    trace("closesocket returned %lu after %I64u ms\n", Context->CloseError, Context->CloseElapsed);
    ok(Context->CloseElapsed < 500, "closesocket took %I64u ms\n", Context->CloseElapsed);
    ok(Context->CloseError == 0, "closesocket failed with %lu\n", Context->CloseError);

    Wait = WaitForSingleObject(SendThread, 2000);
    ok(Wait == WAIT_OBJECT_0, "Send did not return after close, wait %lu\n", Wait);
    if (Wait == WAIT_OBJECT_0)
        ok(Context->SendError == WSAECONNABORTED, "Send ended with %lu\n", Context->SendError);

Cleanup:
    if (Server != INVALID_SOCKET) closesocket(Server);
    if (Client != INVALID_SOCKET) closesocket(Client);
    if (Listener != INVALID_SOCKET) closesocket(Listener);
    if (CloseThread)
    {
        Wait = WaitForSingleObject(CloseThread, 2000);
        ok(Wait == WAIT_OBJECT_0, "Closer still active after peer close, wait %lu\n", Wait);
        CloseHandle(CloseThread);
    }
    if (SendThread)
    {
        Wait = WaitForSingleObject(SendThread, 2000);
        ok(Wait == WAIT_OBJECT_0, "Sender still active after peer close, wait %lu\n", Wait);
        CloseHandle(SendThread);
    }
    if (Context) ReleaseContext(Context);
}

static void TestCloseWithQueuedData(BOOL HalfClose)
{
    SOCKET Listener, Client, Server;
    static CHAR Buffer[65536];
    u_long NonBlocking = 1;
    HANDLE CloseThread = NULL;
    DWORD Wait, Code = 0xdeadbeef;
    ULONGLONG Start, Elapsed;
    LONG Queued = 0, Received = 0;
    DWORD Timeout = 5000;
    BOOL Match = TRUE;
    INT Result, i;

    ok(Connect(&Listener, &Client, &Server), "loopback connection failed, error %d\n", WSAGetLastError());
    ok(ioctlsocket(Client, FIONBIO, &NonBlocking) == 0, "FIONBIO failed %d\n", WSAGetLastError());
    for (;;)
    {
        for (i = 0; i < sizeof(Buffer); ++i)
            Buffer[i] = (CHAR)((Queued + i) % 251);
        Result = send(Client, Buffer, sizeof(Buffer), 0);
        if (Result <= 0) break;
        Queued += Result;
    }
    ok(Result == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK, "send ended with %d error %d\n",
       Result, WSAGetLastError());
    trace("%ld bytes queued\n", Queued);

    Start = GetTickCount64();
    if (HalfClose)
    {
        ok(shutdown(Client, SD_SEND) == 0, "shutdown failed with %d\n", WSAGetLastError());
        Elapsed = GetTickCount64() - Start;
        ok(Elapsed < 500, "shutdown took %I64u ms\n", Elapsed);
        Sleep(300);
    }
    else
    {
        CloseThread = CreateThread(NULL, 0, Closer, (PVOID)Client, 0, NULL);
        Wait = WaitForSingleObject(CloseThread, 2000);
        Elapsed = GetTickCount64() - Start;
        ok(Elapsed < 500, "closesocket took %I64u ms\n", Elapsed);
        ok(Wait == WAIT_OBJECT_0, "closesocket with queued data did not return: wait %lu\n", Wait);
        GetExitCodeThread(CloseThread, &Code);
        ok(Code == 0, "closesocket failed with %lu\n", Code);
    }
    ok(!setsockopt(Server, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout)), "SO_RCVTIMEO failed\n");
    while ((Result = recv(Server, Buffer, sizeof(Buffer), 0)) > 0)
    {
        for (i = 0; i < Result; ++i)
            if ((UCHAR)Buffer[i] != (Received + i) % 251)
                Match = FALSE;
        Received += Result;
    }
    trace("Peer received %ld of %ld accepted bytes, final recv %d, error %d\n",
          Received, Queued, Result, Result < 0 ? WSAGetLastError() : 0);
    ok(Match && Received == Queued, "Peer received %ld of %ld bytes, contents matched %d\n",
       Received, Queued, Match);
    ok(Result == 0, "Expected orderly EOF, got %d, error %d\n", Result, WSAGetLastError());
    if (HalfClose)
    {
        NonBlocking = 0;
        ok(!ioctlsocket(Client, FIONBIO, &NonBlocking), "Restoring blocking mode failed\n");
        ok(!setsockopt(Client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout)),
           "SO_RCVTIMEO failed\n");
        ok(send(Server, "R", 1, 0) == 1, "Reply failed with %d\n", WSAGetLastError());
        ok(recv(Client, Buffer, 1, 0) == 1 && Buffer[0] == 'R', "Could not read peer reply\n");
        closesocket(Client);
    }
    closesocket(Server);
    closesocket(Listener);
    if (CloseThread) CloseHandle(CloseThread);
}

START_TEST(close_inflight)
{
    WSADATA Data;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    TestCloseWithQueuedData(FALSE);
    TestCloseWithQueuedData(TRUE);
    TestCloseWithBlockedSend();
    WSACleanup();
}
