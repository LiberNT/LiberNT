/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Query the raw headers of responses with carriage returns inside a line
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <winsock2.h>
#include <winhttp.h>

#define GUARD 0x2000

typedef struct _RESPONSE
{
    PCSTR Name;
    PCSTR Headers;
    ULONG Fill;
} RESPONSE;

static const RESPONSE Responses[] =
{
    { "plain", "X-Test: value\r\n", 0 },
    { "one", "X-Test: a\rb\r\n", 0 },
    { "two", "X-Test: a\r\rb\r\n", 0 },
    { "three", "X-Test: a\r\r\rb\r\n", 0 },
    { "at the end", "X-Test: a\r\r\n", 0 },
    { "two at the end", "X-Test: a\r\r\r\n", 0 },
    { "many", "X-Test: a%sb\r\n", 3000 },
    { "in the name", "X-\rTest: a\r\n", 0 },
    { "status line", NULL, 0 },
    { "no colon", "X-Test: a\r\nline without a separator\r\r\n", 0 },
    { "no colon, no return", "X-Test: a\r\nline without a separator\r\n", 0 },
};

static SOCKET Listener;
static char Response[8192];

static DWORD WINAPI Serve(void *Context)
{
    char Buffer[4096];
    SOCKET Client = accept(Listener, NULL, NULL);
    int Received = 0, Result;

    do
    {
        Result = recv(Client, Buffer + Received, sizeof(Buffer) - 1 - Received, 0);
        if (Result <= 0)
            break;
        Received += Result;
        Buffer[Received] = 0;
    } while (!strstr(Buffer, "\r\n\r\n"));
    send(Client, Response, strlen(Response), 0);
    shutdown(Client, SD_SEND);
    while (recv(Client, Buffer, sizeof(Buffer), 0) > 0)
        ;
    closesocket(Client);
    return 0;
}

static void QueryRaw(HINTERNET Request, PCSTR Name, DWORD Level)
{
    DWORD Size = 0, Required, Index;
    WCHAR *Buffer;
    BOOL Result;

    Result = WinHttpQueryHeaders(Request, Level, WINHTTP_HEADER_NAME_BY_INDEX, NULL, &Size, WINHTTP_NO_HEADER_INDEX);
    ok(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "%s: result %d, error %lu\n", Name, Result, GetLastError());
    Required = Size;
    Buffer = HeapAlloc(GetProcessHeap(), 0, Required + GUARD);
    FillMemory(Buffer, Required + GUARD, 0xcc);
    Result = WinHttpQueryHeaders(Request, Level, WINHTTP_HEADER_NAME_BY_INDEX, Buffer, &Size, WINHTTP_NO_HEADER_INDEX);
    ok(Result, "%s: error %lu\n", Name, GetLastError());
    ok(Size + sizeof(WCHAR) == Required, "%s: %lu bytes required, %lu bytes returned\n", Name, Required, Size);
    for (Index = 0; Index < GUARD && ((BYTE *)Buffer)[Required + Index] == 0xcc; Index++)
        ;
    ok(Index == GUARD, "%s: byte %lu after the buffer was written\n", Name, Index);
    ok(Buffer[Required / sizeof(WCHAR) - 1] == 0, "%s: no terminator\n", Name);
    trace("%s: %lu bytes: %s\n", Name, Required, wine_dbgstr_wn(Buffer, min(Required / sizeof(WCHAR), 90)));
    HeapFree(GetProcessHeap(), 0, Buffer);
}

START_TEST(RawHeaders)
{
    static char Fill[4096];
    struct sockaddr_in Address = { AF_INET };
    HINTERNET Session, Connect, Request;
    int Length = sizeof(Address);
    HANDLE Thread;
    WCHAR Value[4096];
    WSADATA Data;
    DWORD Size, Error;
    UINT Index;
    BOOL Result;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)), "bind failed with %d\n", WSAGetLastError());
    ok(!listen(Listener, SOMAXCONN), "listen failed with %d\n", WSAGetLastError());
    getsockname(Listener, (struct sockaddr *)&Address, &Length);
    Session = WinHttpOpen(L"LiberNT", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
    Connect = WinHttpConnect(Session, L"127.0.0.1", ntohs(Address.sin_port), 0);

    for (Index = 0; Index < _countof(Responses); Index++)
    {
        memset(Fill, '\r', Responses[Index].Fill);
        Fill[Responses[Index].Fill] = 0;
        strcpy(Response, Responses[Index].Headers ? "HTTP/1.1 200 OK\r\n" : "HTTP/1.1 200 O\r\rK\r\n");
        if (Responses[Index].Headers)
            sprintf(Response + strlen(Response), Responses[Index].Headers, Fill);
        strcat(Response, "Content-Length: 0\r\nConnection: close\r\n\r\n");

        Thread = CreateThread(NULL, 0, Serve, NULL, 0, NULL);
        Request = WinHttpOpenRequest(Connect, NULL, L"/", NULL, NULL, NULL, 0);
        Result = WinHttpSendRequest(Request, NULL, 0, NULL, 0, 0, 0) && WinHttpReceiveResponse(Request, NULL);
        Error = Result ? ERROR_SUCCESS : GetLastError();
        trace("%s: result %d, error %lu\n", Responses[Index].Name, Result, Error);
        ok(Error == (Index ? ERROR_WINHTTP_INVALID_SERVER_RESPONSE : ERROR_SUCCESS),
           "%s: error %lu\n", Responses[Index].Name, Error);
        if (Result)
        {
            QueryRaw(Request, Responses[Index].Name, WINHTTP_QUERY_RAW_HEADERS);
            QueryRaw(Request, Responses[Index].Name, WINHTTP_QUERY_RAW_HEADERS_CRLF);
            Size = sizeof(Value);
            Result = WinHttpQueryHeaders(Request, WINHTTP_QUERY_CUSTOM, L"X-Test", Value, &Size, WINHTTP_NO_HEADER_INDEX);
            trace("%s: value %s\n", Responses[Index].Name, Result ? wine_dbgstr_wn(Value, min(Size / sizeof(WCHAR), 40)) : "none");
        }
        WinHttpCloseHandle(Request);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    WinHttpCloseHandle(Connect);
    WinHttpCloseHandle(Session);
    closesocket(Listener);
}
