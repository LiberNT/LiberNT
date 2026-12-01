/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test socket handle inheritance and duplication of a listening socket
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ws2_32.h"
#include <mswsock.h>
#include <strsafe.h>

static
VOID
CheckInheritable(
    _In_ SOCKET Socket,
    _In_ PCSTR What)
{
    DWORD Flags = 0;
    SOCKET Base = INVALID_SOCKET;
    DWORD Returned = 0;

    ok(Socket != INVALID_SOCKET, "%s: no socket %d\n", What, WSAGetLastError());
    if (Socket == INVALID_SOCKET)
        return;
    ok(GetHandleInformation((HANDLE)Socket, &Flags), "%s: GetHandleInformation failed %lu\n", What, GetLastError());
    ok(Flags & HANDLE_FLAG_INHERIT, "%s: handle flags 0x%lx are not inheritable\n", What, Flags);
    ok(WSAIoctl(Socket, SIO_BASE_HANDLE, NULL, 0, &Base, sizeof(Base), &Returned, NULL, NULL) == 0,
       "%s: SIO_BASE_HANDLE failed %d\n", What, WSAGetLastError());
    ok(Base == Socket, "%s: base handle %p, socket %p\n", What, (PVOID)Base, (PVOID)Socket);
}

static
int
InheritedListenerChild(
    _In_ SOCKET Listener)
{
    fd_set Readable;
    struct timeval Timeout = { 10, 0 };
    SOCKET Accepted;
    WSADATA Data;

    if (WSAStartup(MAKEWORD(2, 2), &Data) != 0)
        return 1;
    FD_ZERO(&Readable);
    FD_SET(Listener, &Readable);
    if (select(0, &Readable, NULL, NULL, &Timeout) != 1)
        return 2;
    Accepted = accept(Listener, NULL, NULL);
    if (Accepted == INVALID_SOCKET)
        return 3;
    send(Accepted, "ok", 2, 0);
    closesocket(Accepted);
    return 0;
}

static
VOID
TestInheritedListener(VOID)
{
    struct sockaddr_in Address;
    int AddressLength = sizeof(Address);
    CHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64], Reply[4] = { 0 };
    STARTUPINFOA StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    SOCKET Listener, Client;
    DWORD ExitCode = 0xFFFFFFFF;

    Listener = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED);
    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) == 0, "bind failed %d\n", WSAGetLastError());
    ok(getsockname(Listener, (struct sockaddr *)&Address, &AddressLength) == 0, "getsockname failed\n");
    ok(listen(Listener, 4) == 0, "listen failed %d\n", WSAGetLastError());

    GetModuleFileNameA(NULL, Path, sizeof(Path));
    StringCbPrintfA(CommandLine, sizeof(CommandLine), "\"%s\" SocketHandleInherit child %Iu", Path, (ULONG_PTR)Listener);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        ok(0, "CreateProcess failed %lu\n", GetLastError());
        closesocket(Listener);
        return;
    }
    CloseHandle(ProcessInfo.hThread);

    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(connect(Client, (struct sockaddr *)&Address, sizeof(Address)) == 0, "connect failed %d\n", WSAGetLastError());
    ok(WaitForSingleObject(ProcessInfo.hProcess, 15000) == WAIT_OBJECT_0, "child did not exit\n");
    GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode);
    ok(ExitCode == 0, "child accepting on the inherited listener returned %lu\n", ExitCode);
    if (ExitCode == 0)
        ok(recv(Client, Reply, 2, 0) == 2 && !strcmp(Reply, "ok"), "no reply through the inherited listener\n");
    if (ExitCode == 0xFFFFFFFF || ExitCode == STILL_ACTIVE)
        TerminateProcess(ProcessInfo.hProcess, 1);
    CloseHandle(ProcessInfo.hProcess);
    closesocket(Client);
    closesocket(Listener);
}

START_TEST(SocketHandleInherit)
{
    struct sockaddr_in Address;
    int AddressLength = sizeof(Address);
    WSAPROTOCOL_INFOW Info;
    SOCKET Plain, Overlapped, Listener, Copy, Client, Accepted = INVALID_SOCKET;
    fd_set Readable;
    struct timeval Timeout = { 5, 0 };
    WSADATA Data;

    char **Arguments;
    int ArgumentCount = winetest_get_mainargs(&Arguments);

    if (ArgumentCount >= 4 && !strcmp(Arguments[2], "child"))
        ExitProcess(InheritedListenerChild((SOCKET)_strtoui64(Arguments[3], NULL, 10)));

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");

    Plain = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    CheckInheritable(Plain, "socket");
    Overlapped = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED);
    CheckInheritable(Overlapped, "WSASocket");

    Listener = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED);
    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) == 0, "bind failed %d\n", WSAGetLastError());
    ok(getsockname(Listener, (struct sockaddr *)&Address, &AddressLength) == 0, "getsockname failed\n");
    ok(listen(Listener, 4) == 0, "listen failed %d\n", WSAGetLastError());

    ok(WSADuplicateSocketW(Listener, GetCurrentProcessId(), &Info) == 0, "WSADuplicateSocket failed %d\n",
       WSAGetLastError());
    Copy = WSASocketW(FROM_PROTOCOL_INFO, FROM_PROTOCOL_INFO, FROM_PROTOCOL_INFO, &Info, 0, WSA_FLAG_OVERLAPPED);
    ok(Copy != INVALID_SOCKET, "WSASocket from protocol info failed %d\n", WSAGetLastError());
    if (Copy != INVALID_SOCKET)
    {
        BOOL AcceptConn = FALSE;
        int OptionLength = sizeof(AcceptConn);

        ok(getsockopt(Copy, SOL_SOCKET, SO_ACCEPTCONN, (char *)&AcceptConn, &OptionLength) == 0,
           "SO_ACCEPTCONN on the duplicated listener failed %d\n", WSAGetLastError());
        ok(AcceptConn, "duplicated listener does not report SO_ACCEPTCONN\n");
    }
    closesocket(Listener);

    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(connect(Client, (struct sockaddr *)&Address, sizeof(Address)) == 0, "connect failed %d\n", WSAGetLastError());
    if (Copy != INVALID_SOCKET)
    {
        FD_ZERO(&Readable);
        FD_SET(Copy, &Readable);
        ok(select(0, &Readable, NULL, NULL, &Timeout) == 1, "duplicated listener not readable\n");
        if (FD_ISSET(Copy, &Readable))
            Accepted = accept(Copy, NULL, NULL);
        ok(Accepted != INVALID_SOCKET, "accept through the duplicated listener failed %d\n", WSAGetLastError());
    }

    if (Accepted != INVALID_SOCKET)
        closesocket(Accepted);
    closesocket(Client);
    if (Copy != INVALID_SOCKET)
        closesocket(Copy);
    closesocket(Overlapped);
    closesocket(Plain);
    TestInheritedListener();
    WSACleanup();
}
