/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a connection is not used again after an invalid response
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winsock2.h>
#include <winhttp.h>

#define SOCKET_TIMEOUT 60000

static const char InvalidResponse[] =
    "HTTP/1.1 abc OK\r\n\r\nHTTP/1.1 200 OK\r\nContent-Length: 3\r\nConnection: Keep-Alive\r\n\r\nold";
static const char ValidResponse[] = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: Keep-Alive\r\n\r\nok";

static SOCKET ListenSocket = INVALID_SOCKET;
static LONG Connections;
static LONG Requests;

static BOOL ReadRequest(SOCKET Socket)
{
    char Buffer[2048];
    int Size = 0, Received;

    while (Size < (int)sizeof(Buffer) - 1)
    {
        Received = recv(Socket, Buffer + Size, sizeof(Buffer) - 1 - Size, 0);
        if (Received <= 0)
            return FALSE;
        Size += Received;
        Buffer[Size] = 0;
        if (strstr(Buffer, "\r\n\r\n"))
            return TRUE;
    }
    return FALSE;
}

static DWORD WINAPI ConnectionThread(void *Context)
{
    SOCKET Socket = (SOCKET)Context;

    while (ReadRequest(Socket))
    {
        if (InterlockedIncrement(&Requests) == 1)
            send(Socket, InvalidResponse, sizeof(InvalidResponse) - 1, 0);
        else
            send(Socket, ValidResponse, sizeof(ValidResponse) - 1, 0);
    }
    closesocket(Socket);
    return 0;
}

static DWORD WINAPI ServerThread(void *Context)
{
    HANDLE Threads[4];
    ULONG Count = 0;
    SOCKET Socket;

    while (Count < ARRAYSIZE(Threads) && (Socket = accept(ListenSocket, NULL, NULL)) != INVALID_SOCKET)
    {
        InterlockedIncrement(&Connections);
        Threads[Count++] = CreateThread(NULL, 0, ConnectionThread, (void *)Socket, 0, NULL);
    }
    while (Count)
        CloseHandle(Threads[--Count]);
    return 0;
}

static DWORD SendRequest(HINTERNET Connect, char *Body, DWORD BodySize, PDWORD BodyRead)
{
    HINTERNET Request;
    DWORD Error = 0;

    *BodyRead = 0;
    Request = WinHttpOpenRequest(Connect, L"GET", L"/", NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
    ok(Request != NULL, "WinHttpOpenRequest failed with %lu\n", GetLastError());
    if (!WinHttpSendRequest(Request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(Request, NULL) || !WinHttpReadData(Request, Body, BodySize, BodyRead))
    {
        Error = GetLastError();
    }
    WinHttpCloseHandle(Request);
    return Error;
}

START_TEST(FailedResponse)
{
    struct sockaddr_in Address = { AF_INET };
    int AddressSize = sizeof(Address);
    HINTERNET Session, Connect;
    char Body[64] = "";
    DWORD Read, Error;
    WSADATA Data;
    BOOL Ret;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    ListenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Ret = !bind(ListenSocket, (struct sockaddr *)&Address, sizeof(Address)) && !listen(ListenSocket, 4) &&
          !getsockname(ListenSocket, (struct sockaddr *)&Address, &AddressSize);
    ok(Ret, "Cannot listen on the loopback address, error %d\n", WSAGetLastError());
    if (!Ret)
        return;
    CloseHandle(CreateThread(NULL, 0, ServerThread, NULL, 0, NULL));

    Session = WinHttpOpen(L"LiberNT apitest", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
    ok(Session != NULL, "WinHttpOpen failed with %lu\n", GetLastError());
    WinHttpSetTimeouts(Session, SOCKET_TIMEOUT, SOCKET_TIMEOUT, SOCKET_TIMEOUT, SOCKET_TIMEOUT);
    Connect = WinHttpConnect(Session, L"127.0.0.1", ntohs(Address.sin_port), 0);
    ok(Connect != NULL, "WinHttpConnect failed with %lu\n", GetLastError());

    Error = SendRequest(Connect, Body, sizeof(Body), &Read);
    ok(Error == ERROR_WINHTTP_INVALID_SERVER_RESPONSE, "The first request ended with error %lu\n", Error);
    ok(Read == 0, "Read %lu bytes\n", Read);

    Error = SendRequest(Connect, Body, sizeof(Body), &Read);
    ok(Error == 0, "The second request ended with error %lu\n", Error);
    ok(Read == 2 && !memcmp(Body, "ok", 2), "Body %.*s\n", (int)Read, Body);
    ok(Connections == 2, "The server got %ld connections\n", Connections);
    ok(Requests == 2, "The server got %ld requests\n", Requests);

    WinHttpCloseHandle(Connect);
    WinHttpCloseHandle(Session);
    closesocket(ListenSocket);
    WSACleanup();
}
