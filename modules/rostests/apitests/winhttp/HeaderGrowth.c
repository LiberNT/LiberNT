/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test response headers around each size of the raw header buffer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winsock2.h>
#include <winhttp.h>

#define MAX_LINE 5000

typedef struct _SWEEP
{
    UINT ReasonLength;
    UINT First;
    UINT Last;
} SWEEP;

static const SWEEP Sweeps[] =
{
    { 2, 440, 500 },
    { 2, 950, 1012 },
    { 2, 1974, 2036 },
    { 587, 550, 610 },
    { 588, 550, 610 },
};

static SOCKET ListenSocket = INVALID_SOCKET;
static UINT ReasonLength, ValueLength;

static DWORD WINAPI ServerThread(PVOID Context)
{
    static char Buffer[2048], Reply[2 * MAX_LINE];
    int Size, Received;
    SOCKET Socket;

    while ((Socket = accept(ListenSocket, NULL, NULL)) != INVALID_SOCKET)
    {
        Size = 0;
        while ((Received = recv(Socket, Buffer + Size, sizeof(Buffer) - 1 - Size, 0)) > 0)
        {
            Size += Received;
            Buffer[Size] = 0;
            if (!strstr(Buffer, "\r\n\r\n"))
                continue;
            Size = sprintf(Reply, "HTTP/1.1 200 ");
            memset(Reply + Size, 'r', ReasonLength);
            Size += ReasonLength;
            Size += sprintf(Reply + Size, "\r\nContent-Length: 2\r\nX:");
            memset(Reply + Size, 'v', ValueLength);
            Size += ValueLength;
            Size += sprintf(Reply + Size, "\r\nX-After:1\r\n\r\nok");
            send(Socket, Reply, Size, 0);
            Size = 0;
        }
        closesocket(Socket);
    }
    return 0;
}

static void CheckLength(HINTERNET Connect)
{
    static WCHAR Value[MAX_LINE];
    DWORD Size, Read, Index;
    HINTERNET Request;
    char Body[16];

    Request = WinHttpOpenRequest(Connect, L"GET", L"/", NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
    ok(Request != NULL, "WinHttpOpenRequest failed with %lu\n", GetLastError());
    if (!Request)
        return;
    ok(WinHttpSendRequest(Request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
       WinHttpReceiveResponse(Request, NULL), "length %u: the request failed with %lu\n", ValueLength, GetLastError());

    Size = sizeof(Value);
    ok(WinHttpQueryHeaders(Request, WINHTTP_QUERY_CUSTOM, L"X", Value, &Size, NULL),
       "length %u: no header, error %lu\n", ValueLength, GetLastError());
    ok(Size == ValueLength * sizeof(WCHAR), "length %u: size %lu\n", ValueLength, Size);
    for (Index = 0; Index < ValueLength && Value[Index] == L'v'; Index++)
        ;
    ok(Index == ValueLength, "length %u: wrong character at %lu\n", ValueLength, Index);

    Size = sizeof(Value);
    ok(WinHttpQueryHeaders(Request, WINHTTP_QUERY_CUSTOM, L"X-After", Value, &Size, NULL),
       "length %u: no following header, error %lu\n", ValueLength, GetLastError());
    ok(Size == sizeof(WCHAR) && Value[0] == L'1', "length %u: wrong following header\n", ValueLength);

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
}

static void RunSweep(const SWEEP *Sweep)
{
    struct sockaddr_in Address;
    int AddressSize = sizeof(Address);
    HINTERNET Session, Connect;
    WSADATA Data;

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
    ReasonLength = Sweep->ReasonLength;
    for (ValueLength = Sweep->First; ValueLength <= Sweep->Last; ValueLength++)
        CheckLength(Connect);
    WinHttpCloseHandle(Connect);
    WinHttpCloseHandle(Session);
}

START_TEST(HeaderGrowth)
{
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    PROCESS_INFORMATION Process;
    STARTUPINFOW Startup;
    char **Arguments;
    UINT Index;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        RunSweep(&Sweeps[atoi(Arguments[2])]);
        return;
    }

    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    GetModuleFileNameW(NULL, Path, _countof(Path));
    for (Index = 0; Index < _countof(Sweeps); Index++)
    {
        ZeroMemory(&Startup, sizeof(Startup));
        Startup.cb = sizeof(Startup);
        swprintf(CommandLine, _countof(CommandLine), L"\"%ls\" HeaderGrowth %u", Path, Index);
        ok(CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process),
           "sweep %u: CreateProcessW failed with %lu\n", Index, GetLastError());
        winetest_push_context("sweep %u", Index);
        wait_child_process(Process.hProcess);
        winetest_pop_context();
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
}
