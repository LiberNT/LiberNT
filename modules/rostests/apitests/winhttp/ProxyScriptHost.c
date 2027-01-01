/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Look up the proxy of URLs with host names of any length
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winsock2.h>
#include <winhttp.h>

static SOCKET ListenSocket;

static void RunChild(PCSTR Test, UINT Index)
{
    char Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;

    GetModuleFileNameA(NULL, Path, _countof(Path));
    sprintf(CommandLine, "\"%s\" %s %u", Path, Test, Index);
    ok(CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process),
       "Case %u: CreateProcessA failed with %lu\n", Index, GetLastError());
    winetest_wait_child_process(Process.hProcess);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

static DWORD WINAPI ServerThread(PVOID Context)
{
    static const char Script[] = "function FindProxyForURL(url, host) { return \"DIRECT\"; }";
    char Buffer[2048];
    int Size, Received;
    SOCKET Socket;

    while ((Socket = accept(ListenSocket, NULL, NULL)) != INVALID_SOCKET)
    {
        Size = 0;
        while ((Received = recv(Socket, Buffer + Size, sizeof(Buffer) - 1 - Size, 0)) > 0)
        {
            Size += Received;
            Buffer[Size] = 0;
            if (strstr(Buffer, "\r\n\r\n"))
                break;
        }
        Size = sprintf(Buffer, "HTTP/1.1 200 OK\r\nContent-Type: application/x-ns-proxy-autoconfig\r\n"
                       "Content-Length: %u\r\nConnection: close\r\n\r\n%s", (UINT)sizeof(Script) - 1, Script);
        send(Socket, Buffer, Size, 0);
        shutdown(Socket, SD_SEND);
        while (recv(Socket, Buffer, sizeof(Buffer), 0) > 0)
            ;
        closesocket(Socket);
    }
    return 0;
}

static void LookUp(UINT HostLength, DWORD Flags)
{
    static WCHAR Url[8192], Script[64];
    WINHTTP_AUTOPROXY_OPTIONS Options = { WINHTTP_AUTOPROXY_CONFIG_URL | Flags };
    WINHTTP_PROXY_INFO Info = { 0 };
    struct sockaddr_in Address = { 0 };
    int AddressSize = sizeof(Address), Length;
    HINTERNET Session;
    WSADATA Data;
    BOOL Result;
    UINT Index;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    ListenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(ListenSocket, (struct sockaddr *)&Address, sizeof(Address)) || listen(ListenSocket, 5) ||
        getsockname(ListenSocket, (struct sockaddr *)&Address, &AddressSize))
    {
        skip("Cannot listen on the loopback address, error %d\n", WSAGetLastError());
        return;
    }
    CloseHandle(CreateThread(NULL, 0, ServerThread, NULL, 0, NULL));
    swprintf(Script, _countof(Script), L"http://127.0.0.1:%u/proxy.pac", ntohs(Address.sin_port));
    Length = swprintf(Url, _countof(Url), L"http://");
    for (Index = 0; Index < HostLength; Index++)
        Url[Length++] = Index % 50 == 49 ? '.' : 'H';
    Url[Length++] = '/';
    Url[Length] = 0;

    Session = WinHttpOpen(L"LiberNT apitest", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
    ok(Session != NULL, "WinHttpOpen failed with %lu\n", GetLastError());
    Options.lpszAutoConfigUrl = Script;
    SetLastError(0xdeadbeef);
    Result = WinHttpGetProxyForUrl(Session, Url, &Options, &Info);
    trace("Host of %u characters, flags 0x%lx: result %d, error %lu\n", HostLength, Flags, Result, GetLastError());
    if (HostLength <= 200)
        ok(Result, "Host of %u characters: error %lu\n", HostLength, GetLastError());
    WinHttpCloseHandle(Session);
}

START_TEST(ProxyScriptHost)
{
    static const UINT Lengths[] = { 20, 200, 256, 257, 300, 2000, 4000 };
    char **Arguments;
    UINT Index;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        Index = atoi(Arguments[2]);
        LookUp(Lengths[Index / 2], Index % 2 ? WINHTTP_AUTOPROXY_HOST_LOWERCASE : 0);
        return;
    }
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    for (Index = 0; Index < 2 * _countof(Lengths); Index++)
        RunChild("ProxyScriptHost", Index);
}
