/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test Connection and Proxy-Connection headers of any length
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winsock2.h>
#include <winhttp.h>

#define MAX_VALUE 1200

typedef struct _HEADER_CASE
{
    PCSTR Version;
    PCSTR Connection;
    UINT ConnectionLength;
    PCSTR ProxyConnection;
    UINT ProxyConnectionLength;
    BOOL InRequest;
    BOOL Reused;
} HEADER_CASE;

static const HEADER_CASE Cases[] =
{
    { "1.1", NULL, 0, NULL, 0, FALSE, TRUE },
    { "1.1", "close", 0, NULL, 0, FALSE, FALSE },
    { "1.1", "a", 19, "b", 19, FALSE, TRUE },
    { "1.1", "a", 20, "b", 20, FALSE, TRUE },
    { "1.1", "a", 21, "b", 20, FALSE, TRUE },
    { "1.1", "a", 400, "b", 300, FALSE, TRUE },
    { "1.1", "a", 300, "b", 400, FALSE, TRUE },
    { "1.1", "a", 1000, "b", 1000, FALSE, TRUE },
    { "1.1", NULL, 0, "b", 1000, FALSE, TRUE },
    { "1.1", "a", 1000, NULL, 0, FALSE, TRUE },
    { "1.1", "a", 400, "b", 300, TRUE, TRUE },
    { "1.1", "a", 300, "b", 400, TRUE, TRUE },
    { "1.1", "a", 1000, "b", 1000, TRUE, TRUE },
    { "1.1", "close", 0, NULL, 0, TRUE, FALSE },
};

static SOCKET ListenSocket = INVALID_SOCKET;
static const HEADER_CASE *Current;
static LONG Connections;

static int AppendHeader(char *Buffer, PCSTR Name, PCSTR Value, UINT Length)
{
    int Size = sprintf(Buffer, "%s: ", Name);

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

static int BuildHeaders(char *Buffer)
{
    int Size = 0;

    Buffer[0] = 0;
    if (Current->Connection)
        Size += AppendHeader(Buffer + Size, "Connection", Current->Connection, Current->ConnectionLength);
    if (Current->ProxyConnection)
        Size += AppendHeader(Buffer + Size, "Proxy-Connection", Current->ProxyConnection, Current->ProxyConnectionLength);
    return Size;
}

static DWORD WINAPI ConnectionThread(PVOID Context)
{
    char Buffer[2 * MAX_VALUE + 1024], Reply[2 * MAX_VALUE + 256];
    SOCKET Socket = (SOCKET)(ULONG_PTR)Context;
    LONG Number = InterlockedIncrement(&Connections);
    int Size = 0, Received;

    while ((Received = recv(Socket, Buffer + Size, sizeof(Buffer) - 1 - Size, 0)) > 0)
    {
        Size += Received;
        Buffer[Size] = 0;
        if (!strstr(Buffer, "\r\n\r\n"))
            continue;
        Size = sprintf(Reply, "HTTP/%s 200 OK\r\nContent-Length: 2\r\nX-Number: %ld\r\n", Current->Version, Number);
        if (!Current->InRequest)
            Size += BuildHeaders(Reply + Size);
        Size += sprintf(Reply + Size, "\r\nok");
        send(Socket, Reply, Size, 0);
        Size = 0;
    }
    closesocket(Socket);
    return 0;
}

static DWORD WINAPI ServerThread(PVOID Context)
{
    SOCKET Socket;

    while ((Socket = accept(ListenSocket, NULL, NULL)) != INVALID_SOCKET)
        CloseHandle(CreateThread(NULL, 0, ConnectionThread, (PVOID)(ULONG_PTR)Socket, 0, NULL));
    return 0;
}

static DWORD SendOne(HINTERNET Connect)
{
    char Headers[2 * MAX_VALUE + 128];
    WCHAR HeadersW[2 * MAX_VALUE + 128];
    DWORD Number = 0, Size = sizeof(Number), Read;
    HINTERNET Request;
    char Body[16];
    int Length = 0;

    if (Current->InRequest)
    {
        Length = BuildHeaders(Headers);
        MultiByteToWideChar(CP_ACP, 0, Headers, Length, HeadersW, _countof(HeadersW));
    }

    Request = WinHttpOpenRequest(Connect, L"GET", L"/", NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
    ok(Request != NULL, "WinHttpOpenRequest failed with %lu\n", GetLastError());
    if (!Request)
        return 0;
    ok(WinHttpSendRequest(Request, Length ? HeadersW : WINHTTP_NO_ADDITIONAL_HEADERS, Length, WINHTTP_NO_REQUEST_DATA, 0, 0, 0),
       "WinHttpSendRequest failed with %lu\n", GetLastError());
    ok(WinHttpReceiveResponse(Request, NULL), "WinHttpReceiveResponse failed with %lu\n", GetLastError());
    ok(WinHttpQueryHeaders(Request, WINHTTP_QUERY_CUSTOM | WINHTTP_QUERY_FLAG_NUMBER, L"X-Number", &Number, &Size, NULL),
       "WinHttpQueryHeaders failed with %lu\n", GetLastError());
    do
    {
        Read = 0;
        if (!WinHttpReadData(Request, Body, sizeof(Body), &Read))
        {
            ok(FALSE, "WinHttpReadData failed with %lu\n", GetLastError());
            break;
        }
    } while (Read);
    WinHttpCloseHandle(Request);
    return Number;
}

static void RunCase(UINT Index)
{
    struct sockaddr_in Address;
    int AddressSize = sizeof(Address);
    HINTERNET Session, Connect;
    DWORD First, Second;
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

    Session = WinHttpOpen(L"LiberNT apitest", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
    ok(Session != NULL, "WinHttpOpen failed with %lu\n", GetLastError());
    Connect = WinHttpConnect(Session, L"127.0.0.1", ntohs(Address.sin_port), 0);
    ok(Connect != NULL, "WinHttpConnect failed with %lu\n", GetLastError());
    First = SendOne(Connect);
    Second = SendOne(Connect);
    ok(First == 1, "case %u: the first request used connection %lu\n", Index, First);
    ok(Second == (Current->Reused ? 1 : 2), "case %u: the second request used connection %lu\n", Index, Second);
    WinHttpCloseHandle(Connect);
    WinHttpCloseHandle(Session);
}

START_TEST(ConnectionHeaders)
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
        swprintf(CommandLine, _countof(CommandLine), L"\"%ls\" ConnectionHeaders %u", Path, Index);
        ok(CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process),
           "case %u: CreateProcessW failed with %lu\n", Index, GetLastError());
        winetest_push_context("case %u", Index);
        wait_child_process(Process.hProcess);
        winetest_pop_context();
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
}
