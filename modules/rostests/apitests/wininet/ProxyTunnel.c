/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Secure requests through a proxy ask for a tunnel, whatever idle connections there are
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <winsock2.h>
#include <wininet.h>

#define MAX_LINES 16

static SOCKET Listener;
static CRITICAL_SECTION Lock;
static char Lines[MAX_LINES][128];
static LONG LineCount, Connections;

static BOOL ReadRequest(SOCKET Client, char *Buffer, int Size)
{
    int Received = 0, Result;

    do
    {
        Result = recv(Client, Buffer + Received, 1, 0);
        if (Result <= 0 || ++Received == Size - 1)
            return FALSE;
        Buffer[Received] = 0;
    } while (Received < 4 || memcmp(Buffer + Received - 4, "\r\n\r\n", 4));
    return TRUE;
}

static DWORD WINAPI ServeClient(void *Context)
{
    SOCKET Client = (SOCKET)Context;
    char Request[4096];
    PCSTR Reply;

    while (ReadRequest(Client, Request, sizeof(Request)))
    {
        *strstr(Request, "\r\n") = 0;
        EnterCriticalSection(&Lock);
        if (LineCount < MAX_LINES)
            lstrcpynA(Lines[LineCount++], Request, sizeof(Lines[0]));
        LeaveCriticalSection(&Lock);
        if (!strncmp(Request, "CONNECT ", 8))
            Reply = "HTTP/1.1 403 Forbidden\r\nConnection: keep-alive\r\nContent-Length: 2\r\n\r\nno";
        else if (strstr(Request, "/redirect"))
            Reply = "HTTP/1.1 302 Found\r\nLocation: https://secure.test/secret\r\nConnection: keep-alive\r\nContent-Length: 2\r\n\r\nno";
        else
            Reply = "HTTP/1.1 200 OK\r\nConnection: keep-alive\r\nContent-Length: 2\r\n\r\nok";
        send(Client, Reply, strlen(Reply), 0);
    }
    closesocket(Client);
    return 0;
}

static DWORD WINAPI Accept(void *Context)
{
    SOCKET Client;

    while ((Client = accept(Listener, NULL, NULL)) != INVALID_SOCKET)
    {
        InterlockedIncrement(&Connections);
        CloseHandle(CreateThread(NULL, 0, ServeClient, (void *)Client, 0, NULL));
    }
    return 0;
}

static void Get(HINTERNET Session, PCSTR Url)
{
    HINTERNET Request;
    char Buffer[64];
    DWORD Read = 0;

    Request = InternetOpenUrlA(Session, Url, NULL, 0,
                               INTERNET_FLAG_KEEP_CONNECTION | INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE |
                               INTERNET_FLAG_NO_UI | INTERNET_FLAG_IGNORE_REDIRECT_TO_HTTPS, 0);
    trace("%s: %p, error %lu\n", Url, Request, Request ? 0 : GetLastError());
    if (!Request)
        return;
    while (InternetReadFile(Request, Buffer, sizeof(Buffer), &Read) && Read)
        ;
    InternetCloseHandle(Request);
}

static void Check(PCSTR Name, HINTERNET Session, PCSTR First, PCSTR Second, PCSTR ExpectedFirst, PCSTR ExpectedSecond,
                  LONG ExpectedConnections)
{
    LONG Index;

    LineCount = Connections = 0;
    if (First)
        Get(Session, First);
    if (Second)
        Get(Session, Second);
    EnterCriticalSection(&Lock);
    for (Index = 0; Index < LineCount; Index++)
        trace("%s: request %ld: %s\n", Name, Index, Lines[Index]);
    trace("%s: %ld new connections\n", Name, Connections);
    ok(LineCount == 2, "%s: %ld requests\n", Name, LineCount);
    ok(LineCount > 0 && !strncmp(Lines[0], ExpectedFirst, strlen(ExpectedFirst)), "%s: first request %s\n", Name, Lines[0]);
    ok(LineCount > 1 && !strncmp(Lines[1], ExpectedSecond, strlen(ExpectedSecond)), "%s: second request %s\n", Name, Lines[1]);
    if (ExpectedConnections)
        ok(Connections == ExpectedConnections, "%s: %ld new connections\n", Name, Connections);
    LeaveCriticalSection(&Lock);
}

START_TEST(ProxyTunnel)
{
    struct sockaddr_in Address = { AF_INET };
    int Length = sizeof(Address);
    HINTERNET Session;
    WSADATA Data;
    char Proxy[64];

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    InitializeCriticalSection(&Lock);
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)), "bind failed with %d\n", WSAGetLastError());
    ok(!listen(Listener, SOMAXCONN), "listen failed with %d\n", WSAGetLastError());
    getsockname(Listener, (struct sockaddr *)&Address, &Length);
    CloseHandle(CreateThread(NULL, 0, Accept, NULL, 0, NULL));

    sprintf(Proxy, "http=http://127.0.0.1:%u https=http://127.0.0.1:%u", ntohs(Address.sin_port), ntohs(Address.sin_port));
    Session = InternetOpenA("LiberNT", INTERNET_OPEN_TYPE_PROXY, Proxy, NULL, 0);
    ok(Session != NULL, "InternetOpenA failed with %lu\n", GetLastError());

    Check("plain", Session, "http://plain.test/first", "http://plain.test/second", "GET http://plain.test/first HTTP/1.1",
          "GET http://plain.test/second HTTP/1.1", 1);
    Check("plain, secure", Session, "http://plain.test/first", "https://secure.test/secret",
          "GET http://plain.test/first HTTP/1.1", "CONNECT secure.test:443 ", 0);
    Check("redirect to secure", Session, "http://plain.test/redirect", NULL, "GET http://plain.test/redirect HTTP/1.1",
          "CONNECT secure.test:443 ", 0);
    Check("secure twice", Session, "https://secure.test/secret", "https://secure.test/secret",
          "CONNECT secure.test:443 ", "CONNECT secure.test:443 ", 0);

    InternetCloseHandle(Session);
    closesocket(Listener);
}
