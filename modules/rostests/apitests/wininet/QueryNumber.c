/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Query headers of a response as 32-bit and 64-bit numbers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <winsock2.h>
#include <wininet.h>

#define LENGTH64 (HTTP_QUERY_FLAG_NUMBER64 | HTTP_QUERY_CONTENT_LENGTH)
#define LENGTH32 (HTTP_QUERY_FLAG_NUMBER | HTTP_QUERY_CONTENT_LENGTH)

static SOCKET Listener;
static PCSTR Value;

static DWORD WINAPI Serve(void *Context)
{
    char Buffer[4096];
    SOCKET Client;
    int Received, Result;

    while ((Client = accept(Listener, NULL, NULL)) != INVALID_SOCKET)
    {
        Received = 0;
        do
        {
            Result = recv(Client, Buffer + Received, sizeof(Buffer) - 1 - Received, 0);
            if (Result <= 0)
                break;
            Received += Result;
            Buffer[Received] = 0;
        } while (!strstr(Buffer, "\r\n\r\n"));
        Result = sprintf(Buffer, "HTTP/1.1 200 OK\r\nContent-Length: %s\r\nX-Number: %s\r\nConnection: close\r\n\r\n", Value, Value);
        send(Client, Buffer, Result, 0);
        shutdown(Client, SD_SEND);
        while (recv(Client, Buffer, sizeof(Buffer), 0) > 0)
            ;
        closesocket(Client);
    }
    return 0;
}

static void CheckQuery(HINTERNET Request, DWORD Info, DWORD Given, DWORD Error, DWORD Size, ULONGLONG Number)
{
    BYTE Buffer[32];
    ULONGLONG Data = 0;
    DWORD Length = Given, Index = 0, i;
    BOOL Result;

    FillMemory(Buffer, sizeof(Buffer), 0xcc);
    SetLastError(0xdeadbeef);
    Result = HttpQueryInfoA(Request, Info, Buffer, &Length, &Index);
    ok(Result == !Error, "%s, %08lx, %lu bytes: result %d, error %lu\n", Value, Info, Given, Result, GetLastError());
    if (Error)
        ok(GetLastError() == Error, "%s, %08lx, %lu bytes: error %lu, expected %lu\n", Value, Info, Given, GetLastError(), Error);
    ok(Length == Size, "%s, %08lx, %lu bytes: size %lu, expected %lu\n", Value, Info, Given, Length, Size);
    ok(Index == !Error, "%s, %08lx, %lu bytes: index %lu\n", Value, Info, Given, Index);
    if (!Error)
    {
        CopyMemory(&Data, Buffer, Size);
        ok(Data == Number, "%s, %08lx, %lu bytes: got %I64u, expected %I64u\n", Value, Info, Given, Data, Number);
    }
    for (i = Error ? 0 : Size; i < sizeof(Buffer) && Buffer[i] == 0xcc; i++)
        ;
    ok(i == sizeof(Buffer), "%s, %08lx, %lu bytes: byte %lu was written\n", Value, Info, Given, i);
}

static void CheckCustom(HINTERNET Request, PCSTR Name, DWORD Given, DWORD Error, DWORD Size, ULONGLONG Number)
{
    union { CHAR Name[32]; ULONGLONG Number; } Buffer;
    DWORD Length = Given, Index = 0;
    BOOL Result;

    ZeroMemory(&Buffer, sizeof(Buffer));
    lstrcpynA(Buffer.Name, Name, sizeof(Buffer.Name));
    SetLastError(0xdeadbeef);
    Result = HttpQueryInfoA(Request, HTTP_QUERY_FLAG_NUMBER64 | HTTP_QUERY_CUSTOM, &Buffer, &Length, &Index);
    ok(Result == !Error, "%s, %s, %lu bytes: result %d, error %lu\n", Value, Name, Given, Result, GetLastError());
    if (Error)
    {
        ok(GetLastError() == Error, "%s, %s, %lu bytes: error %lu, expected %lu\n", Value, Name, Given, GetLastError(), Error);
        ok(!strcmp(Buffer.Name, Name), "%s, %s, %lu bytes: the name was changed\n", Value, Name, Given);
    }
    else
    {
        ok(Buffer.Number == Number, "%s, %s, %lu bytes: got %I64u, expected %I64u\n", Value, Name, Given, Buffer.Number, Number);
    }
    ok(Length == Size, "%s, %s, %lu bytes: size %lu, expected %lu\n", Value, Name, Given, Length, Size);
}

START_TEST(QueryNumber)
{
    static const struct { PCSTR Text; ULONGLONG Number; } Values[] =
    {
        { "0", 0 },
        { "1234", 1234 },
        { "4294967295", 4294967295ULL },
        { "4294967301", 4294967301ULL },
        { "9223372036854775808", 9223372036854775808ULL },
        { "18446744073709551615", 18446744073709551615ULL },
        { "12ab", 12 },
        { "abc", 0 },
        { "-5", 0 },
        { "+7", 0 },
    };
    static const DWORD Sizes[] = { 0, 4, 7, 8, 9, 16 };
    struct sockaddr_in Address = { AF_INET };
    int Length = sizeof(Address);
    HINTERNET Session, Connect, Request;
    HANDLE Thread;
    WSADATA Data;
    DWORD Size;
    UINT i, j;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)), "bind failed with %d\n", WSAGetLastError());
    ok(!listen(Listener, SOMAXCONN), "listen failed with %d\n", WSAGetLastError());
    getsockname(Listener, (struct sockaddr *)&Address, &Length);
    Thread = CreateThread(NULL, 0, Serve, NULL, 0, NULL);
    Session = InternetOpenA("LiberNT", INTERNET_OPEN_TYPE_DIRECT, NULL, NULL, 0);
    Connect = InternetConnectA(Session, "127.0.0.1", ntohs(Address.sin_port), NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
    for (i = 0; i < ARRAYSIZE(Values); i++)
    {
        Value = Values[i].Text;
        Request = HttpOpenRequestA(Connect, "HEAD", "/", NULL, NULL, NULL, INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE, 0);
        ok(HttpSendRequestA(Request, NULL, 0, NULL, 0), "%s: HttpSendRequestA failed with %lu\n", Value, GetLastError());
        for (j = 0; j < ARRAYSIZE(Sizes); j++)
        {
            CheckQuery(Request, LENGTH64, Sizes[j], Sizes[j] < 8 ? ERROR_INSUFFICIENT_BUFFER : 0, 8, Values[i].Number);
            CheckCustom(Request, "X-Number", Sizes[j], Sizes[j] < 8 ? ERROR_INSUFFICIENT_BUFFER : 0, 8, Values[i].Number);
            if (Values[i].Number <= MAXDWORD)
                CheckQuery(Request, LENGTH32, Sizes[j], Sizes[j] < 4 ? ERROR_INSUFFICIENT_BUFFER : 0, 4, Values[i].Number);
        }
        if (Values[i].Number > MAXDWORD)
            CheckQuery(Request, LENGTH32, 4, ERROR_HTTP_INVALID_HEADER, 4, 0);
        CheckCustom(Request, "X-Missing", 8, ERROR_HTTP_HEADER_NOT_FOUND, 8, 0);
        CheckQuery(Request, HTTP_QUERY_FLAG_NUMBER64 | HTTP_QUERY_STATUS_CODE, 8, ERROR_HTTP_INVALID_QUERY_REQUEST, 8, 0);
        CheckQuery(Request, HTTP_QUERY_FLAG_NUMBER64 | HTTP_QUERY_VERSION, 8, ERROR_HTTP_INVALID_QUERY_REQUEST, 8, 0);
        CheckQuery(Request, HTTP_QUERY_FLAG_NUMBER | LENGTH64, 8, ERROR_INVALID_PARAMETER, 8, 0);
        CheckQuery(Request, HTTP_QUERY_FLAG_SYSTEMTIME | LENGTH64, 16, ERROR_INVALID_PARAMETER, 16, 0);
        Size = 8;
        ok(!HttpQueryInfoA(Request, LENGTH64, NULL, &Size, NULL) && GetLastError() == ERROR_INSUFFICIENT_BUFFER && Size == 8,
           "%s: without a buffer: size %lu, error %lu\n", Value, Size, GetLastError());
        InternetCloseHandle(Request);
    }
    InternetCloseHandle(Connect);
    InternetCloseHandle(Session);
    closesocket(Listener);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
}
