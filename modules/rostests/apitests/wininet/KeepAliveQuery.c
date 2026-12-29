/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test INTERNET_OPTION_DIAGNOSTIC_SOCKET_INFO with connection headers of any length
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winsock2.h>
#include <wininet.h>

typedef struct _HEADER_CASE
{
    PCSTR Connection;
    UINT ConnectionLength;
    PCSTR ProxyConnection;
    UINT ProxyConnectionLength;
} HEADER_CASE;

static const HEADER_CASE Cases[] =
{
    { NULL, 0, NULL, 0 },
    { "close", 0, NULL, 0 },
    { "a", 19, "b", 19 },
    { "a", 20, "b", 20 },
    { "a", 300, "b", 400 },
    { "a", 1000, "b", 1000 },
    { "a", 1000, NULL, 0 },
    { NULL, 0, "b", 1000 },
};

static SOCKET ListenSocket = INVALID_SOCKET;
static const HEADER_CASE *Current;

static int AppendHeader(char *Buffer, PCSTR Name, PCSTR Value, UINT Length)
{
    int Size;

    if (!Value)
        return 0;
    Size = sprintf(Buffer, "%s: ", Name);
    if (Length)
    {
        memset(Buffer + Size, Value[0], Length);
        Size += Length;
    }
    else
    {
        Size += sprintf(Buffer + Size, "%s", Value);
    }
    return Size + sprintf(Buffer + Size, "\r\n");
}

static DWORD WINAPI ServerThread(PVOID Context)
{
    char Buffer[2048], Reply[4096];
    int Size = 0, Received;
    SOCKET Socket;

    Socket = accept(ListenSocket, NULL, NULL);
    while ((Received = recv(Socket, Buffer + Size, sizeof(Buffer) - 1 - Size, 0)) > 0)
    {
        Size += Received;
        Buffer[Size] = 0;
        if (!strstr(Buffer, "\r\n\r\n"))
            continue;
        Size = sprintf(Reply, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n");
        Size += AppendHeader(Reply + Size, "Connection", Current->Connection, Current->ConnectionLength);
        Size += AppendHeader(Reply + Size, "Proxy-Connection", Current->ProxyConnection, Current->ProxyConnectionLength);
        Size += sprintf(Reply + Size, "\r\nok");
        send(Socket, Reply, Size, 0);
        Size = 0;
    }
    closesocket(Socket);
    return 0;
}

static void RunCase(UINT Index)
{
    INTERNET_DIAGNOSTIC_SOCKET_INFO Info;
    struct sockaddr_in Address;
    int AddressSize = sizeof(Address);
    HINTERNET Session, Connect, Request;
    DWORD Size = sizeof(Info);
    WSADATA Data;

    Current = &Cases[Index];
    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    ListenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (ListenSocket == INVALID_SOCKET || bind(ListenSocket, (struct sockaddr *)&Address, sizeof(Address)) ||
        listen(ListenSocket, 5) || getsockname(ListenSocket, (struct sockaddr *)&Address, &AddressSize))
    {
        skip("Cannot listen on the loopback address, error %d\n", WSAGetLastError());
        return;
    }
    CloseHandle(CreateThread(NULL, 0, ServerThread, NULL, 0, NULL));

    Session = InternetOpenA("LiberNT apitest", INTERNET_OPEN_TYPE_DIRECT, NULL, NULL, 0);
    ok(Session != NULL, "InternetOpenA failed with %lu\n", GetLastError());
    Connect = InternetConnectA(Session, "127.0.0.1", ntohs(Address.sin_port), NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
    ok(Connect != NULL, "InternetConnectA failed with %lu\n", GetLastError());
    Request = HttpOpenRequestA(Connect, "GET", "/", NULL, NULL, NULL,
                               INTERNET_FLAG_KEEP_CONNECTION | INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE, 0);
    ok(Request != NULL, "HttpOpenRequestA failed with %lu\n", GetLastError());
    ok(HttpSendRequestA(Request, NULL, 0, NULL, 0), "HttpSendRequestA failed with %lu\n", GetLastError());

    ZeroMemory(&Info, sizeof(Info));
    ok(InternetQueryOptionA(Request, INTERNET_OPTION_DIAGNOSTIC_SOCKET_INFO, &Info, &Size),
       "InternetQueryOptionA failed with %lu\n", GetLastError());
    ok(Size == sizeof(Info), "case %u: size %lu\n", Index, Size);

    InternetCloseHandle(Request);
    InternetCloseHandle(Connect);
    InternetCloseHandle(Session);
}

START_TEST(KeepAliveQuery)
{
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    PROCESS_INFORMATION Process;
    STARTUPINFOW Startup;
    char **Arguments;
    UINT Index;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        RunCase(atoi(Arguments[2]));
        return;
    }

    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    GetModuleFileNameW(NULL, Path, _countof(Path));
    for (Index = 0; Index < _countof(Cases); Index++)
    {
        ZeroMemory(&Startup, sizeof(Startup));
        Startup.cb = sizeof(Startup);
        swprintf(CommandLine, _countof(CommandLine), L"\"%ls\" KeepAliveQuery %u", Path, Index);
        ok(CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process),
           "case %u: CreateProcessW failed with %lu\n", Index, GetLastError());
        winetest_push_context("case %u", Index);
        wait_child_process(Process.hProcess);
        winetest_pop_context();
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
}
