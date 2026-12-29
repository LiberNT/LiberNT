/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Query the status code of a response into buffers of every size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <winsock2.h>
#include <wininet.h>

static SOCKET Listener;

static DWORD WINAPI Serve(void *Context)
{
    static const char Response[] = "HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    SOCKET Client = accept(Listener, NULL, NULL);
    char Buffer[4096];
    int Received = 0, Result;

    do
    {
        Result = recv(Client, Buffer + Received, sizeof(Buffer) - 1 - Received, 0);
        if (Result <= 0)
            break;
        Received += Result;
        Buffer[Received] = 0;
    } while (!strstr(Buffer, "\r\n\r\n"));
    send(Client, Response, sizeof(Response) - 1, 0);
    shutdown(Client, SD_SEND);
    while (recv(Client, Buffer, sizeof(Buffer), 0) > 0)
        ;
    closesocket(Client);
    return 0;
}

START_TEST(StatusCodeSize)
{
    struct sockaddr_in Address = { AF_INET };
    int Length = sizeof(Address);
    HINTERNET Session, Connect, Request;
    BYTE Buffer[32];
    WSADATA Data;
    DWORD Given, Size, Index, Needed;
    BOOL Result, Unicode;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)), "bind failed with %d\n", WSAGetLastError());
    ok(!listen(Listener, SOMAXCONN), "listen failed with %d\n", WSAGetLastError());
    getsockname(Listener, (struct sockaddr *)&Address, &Length);
    CloseHandle(CreateThread(NULL, 0, Serve, NULL, 0, NULL));
    Session = InternetOpenA("LiberNT", INTERNET_OPEN_TYPE_DIRECT, NULL, NULL, 0);
    Connect = InternetConnectA(Session, "127.0.0.1", ntohs(Address.sin_port), NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
    Request = HttpOpenRequestA(Connect, NULL, "/", NULL, NULL, NULL, INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE, 0);
    ok(HttpSendRequestA(Request, NULL, 0, NULL, 0), "HttpSendRequestA failed with %lu\n", GetLastError());

    for (Unicode = FALSE; Unicode <= TRUE; Unicode++)
    {
        Needed = Unicode ? 4 * sizeof(WCHAR) : 4;
        for (Given = 0; Given <= Needed + 1; Given++)
        {
            FillMemory(Buffer, sizeof(Buffer), 0xcc);
            Size = Given;
            SetLastError(0xdeadbeef);
            Result = Unicode ? HttpQueryInfoW(Request, HTTP_QUERY_STATUS_CODE, Buffer, &Size, NULL)
                             : HttpQueryInfoA(Request, HTTP_QUERY_STATUS_CODE, Buffer, &Size, NULL);
            ok(Result == (Given >= Needed), "Unicode %d, %lu bytes: result %d, error %lu\n", Unicode, Given, Result, GetLastError());
            if (!Result)
                ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "Unicode %d, %lu bytes: error %lu\n", Unicode, Given, GetLastError());
            ok(Size == (Result ? Needed - (Unicode ? sizeof(WCHAR) : 1) : Needed), "Unicode %d, %lu bytes: size %lu\n", Unicode, Given, Size);
            for (Index = Given; Index < sizeof(Buffer) && Buffer[Index] == 0xcc; Index++)
                ;
            ok(Index == sizeof(Buffer), "Unicode %d, %lu bytes: byte %lu was written\n", Unicode, Given, Index);
        }
    }
    InternetCloseHandle(Request);
    InternetCloseHandle(Connect);
    InternetCloseHandle(Session);
    closesocket(Listener);
}
