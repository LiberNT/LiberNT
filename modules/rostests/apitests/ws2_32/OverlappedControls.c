/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     How many bytes an overlapped control request completes with
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "ws2_32.h"

#include <iphlpapi.h>
#include <mswsock.h>

static GUID ExtensionId = WSAID_ACCEPTEX;
static INTERFACE_INFO Interfaces[32];
static ULONG Blocking = 1, Pending;
static QOS Quality;
static PVOID Function;

#define ALL_INTERFACES MAXDWORD

static const struct
{
    PCSTR Name;
    DWORD Code;
    PVOID Input;
    DWORD InputLength;
    PVOID Output;
    DWORD OutputLength, Returned, Completed;
} Controls[] =
{
    { "extension", SIO_GET_EXTENSION_FUNCTION_POINTER, &ExtensionId, sizeof(ExtensionId), &Function, sizeof(Function), sizeof(Function), 0 },
    { "pending bytes", FIONREAD, NULL, 0, &Pending, sizeof(Pending), sizeof(Pending), 0 },
    { "blocking mode", FIONBIO, &Blocking, sizeof(Blocking), NULL, 0, 0, 0 },
    { "quality", SIO_GET_QOS, NULL, 0, &Quality, sizeof(Quality), sizeof(Quality), 0 },
    { "interfaces", SIO_GET_INTERFACE_LIST, NULL, 0, Interfaces, sizeof(Interfaces), ALL_INTERFACES, ALL_INTERFACES },
};

static DWORD RoutineError, RoutineBytes;
static ULONG RoutineCalls;

static VOID CALLBACK Routine(DWORD Error, DWORD Count, LPWSAOVERLAPPED Overlapped, DWORD Flags)
{
    RoutineCalls++;
    RoutineError = Error;
    RoutineBytes = Count;
}

static DWORD Bytes(DWORD Expected)
{
    static DWORD Size;
    MIB_IPADDRTABLE *Table;
    ULONG Length = 0;

    if (Expected != ALL_INTERFACES || Size)
        return Expected == ALL_INTERFACES ? Size : Expected;
    GetIpAddrTable(NULL, &Length, FALSE);
    Table = malloc(Length);
    ok(!GetIpAddrTable(Table, &Length, FALSE), "no table of the addresses\n");
    Size = Table->dwNumEntries * sizeof(Interfaces[0]);
    free(Table);
    return Size;
}

static SOCKET NewSocket(void)
{
    SOCKET Socket = WSASocketW(AF_INET, SOCK_DGRAM, IPPROTO_UDP, NULL, 0, WSA_FLAG_OVERLAPPED);
    struct sockaddr_in Name = { AF_INET };

    ok(Socket != INVALID_SOCKET, "no socket, error %d\n", WSAGetLastError());
    Name.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Socket, (struct sockaddr *)&Name, sizeof(Name)), "not bound, error %d\n", WSAGetLastError());
    return Socket;
}

static int Ask(SOCKET Socket, UINT Index, LPWSAOVERLAPPED Overlapped, LPWSAOVERLAPPED_COMPLETION_ROUTINE Completion)
{
    DWORD Returned = 0xdead;
    int Error;

    Error = WSAIoctl(Socket, Controls[Index].Code, Controls[Index].Input, Controls[Index].InputLength, Controls[Index].Output,
                     Controls[Index].OutputLength, &Returned, Overlapped, Completion) ? WSAGetLastError() : 0;
    ok(!Error || Error == WSA_IO_PENDING, "%s: error %d\n", Controls[Index].Name, Error);
    ok(Error || Returned == Bytes(Controls[Index].Returned), "%s: %lu bytes at once\n", Controls[Index].Name, Returned);
    return Error;
}

static void TestEvent(UINT Index)
{
    WSAOVERLAPPED Overlapped = {0};
    DWORD Returned = 0xdead, Flags = 0;
    SOCKET Socket = NewSocket();

    Overlapped.hEvent = WSACreateEvent();
    Ask(Socket, Index, &Overlapped, NULL);
    ok(WaitForSingleObject(Overlapped.hEvent, 2000) == WAIT_OBJECT_0, "%s: the event is not set\n", Controls[Index].Name);
    ok(WSAGetOverlappedResult(Socket, &Overlapped, &Returned, FALSE, &Flags), "%s: error %d\n", Controls[Index].Name, WSAGetLastError());
    ok(Returned == Bytes(Controls[Index].Completed), "%s, event: %lu bytes\n", Controls[Index].Name, Returned);
    ok(Overlapped.InternalHigh == Bytes(Controls[Index].Completed), "%s, event: %Iu bytes inside\n", Controls[Index].Name, (size_t)Overlapped.InternalHigh);
    closesocket(Socket);
    WSACloseEvent(Overlapped.hEvent);
}

static void TestRoutine(UINT Index)
{
    WSAOVERLAPPED Overlapped = {0};
    SOCKET Socket = NewSocket();

    RoutineCalls = 0;
    RoutineError = RoutineBytes = 0xdead;
    Ask(Socket, Index, &Overlapped, Routine);
    ok(!RoutineCalls, "%s: the routine ran too early\n", Controls[Index].Name);
    SleepEx(2000, TRUE);
    ok(RoutineCalls == 1, "%s: %lu calls\n", Controls[Index].Name, RoutineCalls);
    ok(!RoutineError, "%s: error %lu\n", Controls[Index].Name, RoutineError);
    ok(RoutineBytes == Bytes(Controls[Index].Completed), "%s, routine: %lu bytes\n", Controls[Index].Name, RoutineBytes);
    closesocket(Socket);
}

static void TestPort(UINT Index)
{
    WSAOVERLAPPED Overlapped = {0};
    LPOVERLAPPED Finished = NULL;
    SOCKET Socket = NewSocket();
    DWORD Count = 0xdead;
    ULONG_PTR Key = 0;
    HANDLE Port;

    Port = CreateIoCompletionPort((HANDLE)Socket, NULL, 77, 1);
    ok(Port != NULL, "%s: no port, error %lu\n", Controls[Index].Name, GetLastError());
    Ask(Socket, Index, &Overlapped, NULL);
    ok(GetQueuedCompletionStatus(Port, &Count, &Key, &Finished, 2000), "%s: no packet, error %lu\n", Controls[Index].Name, GetLastError());
    ok(Finished == (LPOVERLAPPED)&Overlapped, "%s: packet of %p\n", Controls[Index].Name, Finished);
    ok(Key == 77, "%s: key %Iu\n", Controls[Index].Name, (size_t)Key);
    ok(Count == Bytes(Controls[Index].Completed), "%s, port: %lu bytes\n", Controls[Index].Name, Count);
    closesocket(Socket);
    CloseHandle(Port);
}

START_TEST(OverlappedControls)
{
    WSADATA Data;
    UINT i;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "no Winsock\n");
    for (i = 0; i < _countof(Controls); i++)
    {
        TestEvent(i);
        TestRoutine(i);
        TestPort(i);
    }
    WSACleanup();
}
