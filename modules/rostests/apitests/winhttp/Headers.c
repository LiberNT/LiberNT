/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the functions that add, send and return HTTP headers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <winsock2.h>
#include <winhttp.h>

#define SAFETY_TIMEOUT 30000
#define ADD WINHTTP_ADDREQ_FLAG_ADD
#define NEW WINHTTP_ADDREQ_FLAG_ADD_IF_NEW
#define REPLACE WINHTTP_ADDREQ_FLAG_REPLACE
#define COMMA WINHTTP_ADDREQ_FLAG_COALESCE_WITH_COMMA
#define SEMICOLON WINHTTP_ADDREQ_FLAG_COALESCE_WITH_SEMICOLON
#define REQUEST WINHTTP_QUERY_FLAG_REQUEST_HEADERS

static const char Response[] =
    "HTTP/1.1 200 OK\r\nX-Other: 0\r\nServer: test\r\nX-Rep: one\r\nX-Empty: \r\nX-Rep:   two \t \r\nVia: a\r\nx-rep: three\r\n"
    "X-Utf8: caf\xc3\xa9\r\nX-Latin: \xe9z\r\nStatus: 7\r\nVia: b\r\nContent-Length: 5\r\nConnection: close\r\n\r\nhello";

static SOCKET Listener;
static HINTERNET Session, Connect;
static char Received[8192];
static const char *Reply;

static DWORD WINAPI Serve(void *Context)
{
    char Buffer[512];
    SOCKET Client = accept(Listener, NULL, NULL);
    int Size = 0, Result;

    do
    {
        Result = recv(Client, Received + Size, sizeof(Received) - 1 - Size, 0);
        if (Result <= 0)
            break;
        Size += Result;
        Received[Size] = 0;
    } while (!strstr(Received, "\r\n\r\n"));
    send(Client, Reply, strlen(Reply), 0);
    shutdown(Client, SD_SEND);
    while (recv(Client, Buffer, sizeof(Buffer), 0) > 0)
        ;
    closesocket(Client);
    return 0;
}

static HANDLE Send(HINTERNET Request, PCWSTR Headers, const char *Data)
{
    HANDLE Thread;

    Reply = Data;
    Thread = CreateThread(NULL, 0, Serve, NULL, 0, NULL);
    ok(WinHttpSendRequest(Request, Headers, Headers ? -1 : 0, NULL, 0, 0, 0), "WinHttpSendRequest failed with %lu\n", GetLastError());
    ok(WinHttpReceiveResponse(Request, NULL), "WinHttpReceiveResponse failed with %lu\n", GetLastError());
    return Thread;
}

static void Close(HINTERNET Request, HANDLE Thread)
{
    WinHttpCloseHandle(Request);
    ok(WaitForSingleObject(Thread, SAFETY_TIMEOUT) == WAIT_OBJECT_0, "The server did not end\n");
    CloseHandle(Thread);
}

static HINTERNET NewRequest(void)
{
    HINTERNET Request = WinHttpOpenRequest(Connect, NULL, L"/", NULL, NULL, NULL, 0);

    ok(Request != NULL, "WinHttpOpenRequest failed with %lu\n", GetLastError());
    return Request;
}

#define ExpectHeaders(Request, Expected) ExpectHeaders_(__LINE__, Request, Expected)
static void ExpectHeaders_(int Line, HINTERNET Request, PCWSTR Expected)
{
    WCHAR Buffer[512] = L"", *Start;
    DWORD Size = sizeof(Buffer);

    ok_(__FILE__, Line)(WinHttpQueryHeaders(Request, WINHTTP_QUERY_RAW_HEADERS_CRLF | REQUEST, NULL, Buffer, &Size, NULL),
                        "error %lu\n", GetLastError());
    Start = wcsstr(Buffer, L"\r\n");
    ok_(__FILE__, Line)(Start && !wcsncmp(Start + 2, Expected, wcslen(Expected)) &&
                        !wcscmp(Start + 2 + wcslen(Expected), L"\r\n"), "headers %s\n", wine_dbgstr_w(Start));
}

static void TestModifiers(void)
{
    static const struct
    {
        DWORD Modifiers;
        PCWSTR Name;
        PCWSTR Value;
        DWORD Error;
        PCWSTR Expected;
    } Tests[] =
    {
        { 0, L"aa", L"7", 0, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\naa: 7\r\n" },
        { ADD, L"aa", L"7", 0, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\naa: 7\r\n" },
        { ADD | 1, L"aa", L"", 0, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\naa: \r\n" },
        { NEW, L"aa", L"7", ERROR_WINHTTP_HEADER_ALREADY_EXISTS, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\n" },
        { NEW, L"Cc", L"7", 0, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\nCc: 7\r\n" },
        { REPLACE, L"aa", L"7", 0, L"aa: 7\r\nBb: 5\r\nAa: 9\r\n" },
        { REPLACE, L"aa", L"", 0, L"Bb: 5\r\nAa: 9\r\n" },
        { REPLACE, L"Cc", L"7", ERROR_WINHTTP_HEADER_NOT_FOUND, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\n" },
        { ADD | REPLACE, L"aa", L"7", 0, L"aa: 7\r\nBb: 5\r\nAa: 9\r\n" },
        { ADD | REPLACE, L"Cc", L"7", 0, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\nCc: 7\r\n" },
        { COMMA, L"aa", L"7", 0, L"aa: 1, 7\r\nBb: 5\r\nAa: 9\r\n" },
        { COMMA, L"aa", L"", 0, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\n" },
        { SEMICOLON, L"aa", L"7", 0, L"aa: 1; 7\r\nBb: 5\r\nAa: 9\r\n" },
        { ADD | COMMA, L"Cc", L"7", 0, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\nCc: 7\r\n" },
        { COMMA | NEW, L"aa", L"7", ERROR_WINHTTP_HEADER_ALREADY_EXISTS, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\n" },
    };
    HINTERNET Request;
    WCHAR Line[32];
    DWORD Error;
    BOOL Result;
    UINT Index;

    for (Index = 0; Index < _countof(Tests); Index++)
    {
        winetest_push_context("%u", Index);
        Request = NewRequest();
        WinHttpAddRequestHeaders(Request, L"Aa: 1\r\nBb: 5\r\nAa: 9", -1, ADD);
        _snwprintf(Line, _countof(Line), L"%s: %s", Tests[Index].Name, Tests[Index].Value);
        Result = WinHttpAddRequestHeaders(Request, Line, -1, Tests[Index].Modifiers);
        Error = Result ? ERROR_SUCCESS : GetLastError();
        ok(Error == Tests[Index].Error, "error %lu\n", Error);
        ExpectHeaders(Request, Tests[Index].Expected);
        WinHttpCloseHandle(Request);
        winetest_pop_context();
    }
}

static void TestSendEmptyHeader(void)
{
    HINTERNET Request = NewRequest();
    HANDLE Thread = Send(Request, L"X-Empty:\r\nX-B: 1", Response);

    ok(strstr(Received, "\r\nX-Empty: \r\n") != NULL, "request %s\n", wine_dbgstr_a(Received));
    ok(strstr(Received, "\r\nX-B: 1\r\n") != NULL, "request %s\n", wine_dbgstr_a(Received));
    Close(Request, Thread);
}

static void TestWire(void)
{
    static const char LatinRequest[] = "\r\nX-Latin: \xe9z\r\n";
    HINTERNET Request;
    HANDLE Thread;

    if (GetACP() != 1252)
    {
        skip("The ANSI code page is %u\n", GetACP());
        return;
    }
    Request = NewRequest();
    ok(WinHttpAddRequestHeaders(Request, L"X-Latin: \xe9z", -1, ADD), "error %lu\n", GetLastError());
    Thread = Send(Request, NULL, Response);
    ok(strstr(Received, LatinRequest) != NULL, "request %s\n", wine_dbgstr_a(Received));
    Close(Request, Thread);
}

START_TEST(Headers)
{
    struct sockaddr_in Address = { AF_INET };
    int Length = sizeof(Address);
    WSADATA Data;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)), "bind failed with %d\n", WSAGetLastError());
    ok(!listen(Listener, SOMAXCONN), "listen failed with %d\n", WSAGetLastError());
    getsockname(Listener, (struct sockaddr *)&Address, &Length);
    Session = WinHttpOpen(L"LiberNT", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
    WinHttpSetTimeouts(Session, 5000, 5000, 5000, 5000);
    Connect = WinHttpConnect(Session, L"127.0.0.1", ntohs(Address.sin_port), 0);

    TestModifiers();
    TestSendEmptyHeader();
    TestWire();

    WinHttpCloseHandle(Connect);
    WinHttpCloseHandle(Session);
    closesocket(Listener);
    WSACleanup();
}
