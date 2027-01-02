/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     How an overlapped control code completes that needs no waiting: event, port and routine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loopback.h"

static ULONG RoutineCalls;
static DWORD RoutineError;

static VOID CALLBACK
Routine(DWORD Error, DWORD Bytes, LPWSAOVERLAPPED Overlapped, DWORD Flags)
{
    RoutineCalls++;
    RoutineError = Error;
}

static BOOL
PacketFor(
    _In_ HANDLE Port,
    _In_ LPWSAOVERLAPPED Overlapped)
{
    LPOVERLAPPED Packet = NULL;
    ULONG_PTR Key;
    DWORD Bytes;

    return GetQueuedCompletionStatus(Port, &Bytes, &Key, &Packet, 200) && Packet == Overlapped;
}

static VOID
Completion(VOID)
{
    SOCKET Socket = TcpSocket();
    HANDLE Port = CreateIoCompletionPort((HANDLE)Socket, NULL, 0, 0), Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    WSAOVERLAPPED Overlapped = { 0 };
    DWORD Bytes = 7, Flags;
    u_long On = 1;
    int Error;

    Overlapped.hEvent = Event;
    Error = WSAIoctl(Socket, FIONBIO, &On, sizeof(On), NULL, 0, &Bytes, &Overlapped, NULL) ? WSAGetLastError() : 0;
    ok(!Error || Error == WSA_IO_PENDING, "error %d\n", Error);
    ok(WaitForSingleObject(Event, 1000) == WAIT_OBJECT_0, "the event is not set\n");
    ok(PacketFor(Port, &Overlapped), "no packet\n");
    ok(WSAGetOverlappedResult(Socket, &Overlapped, &Bytes, FALSE, &Flags) && !Bytes, "error %d, %lu bytes\n", WSAGetLastError(), Bytes);

    ResetEvent(Event);
    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.hEvent = (HANDLE)((ULONG_PTR)Event | 1);
    Error = WSAIoctl(Socket, FIONBIO, &On, sizeof(On), NULL, 0, &Bytes, &Overlapped, NULL) ? WSAGetLastError() : 0;
    ok(!Error || Error == WSA_IO_PENDING, "error %d\n", Error);
    ok(WaitForSingleObject(Event, 1000) == WAIT_OBJECT_0, "the event with bit 0 is not set\n");
    ok(!PacketFor(Port, &Overlapped), "a packet although bit 0 of the event forbids it\n");

    /* An error completes nothing */
    ResetEvent(Event);
    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.hEvent = Event;
    Error = WSAIoctl(Socket, FIONBIO, &On, sizeof(On) - 1, NULL, 0, &Bytes, &Overlapped, NULL) ? WSAGetLastError() : 0;
    ok(Error == WSAEFAULT, "short input: error %d\n", Error);
    ok(WaitForSingleObject(Event, 0) == WAIT_TIMEOUT, "short input: the event is set\n");
    ok(!PacketFor(Port, &Overlapped), "short input: a packet\n");
    closesocket(Socket);
    CloseHandle(Port);
    CloseHandle(Event);
}

static VOID
CompletionRoutine(VOID)
{
    SOCKET Socket = TcpSocket();
    WSAOVERLAPPED Overlapped = { 0 };
    DWORD Bytes = 7;
    u_long On = 1;
    int Error;

    Error = WSAIoctl(Socket, FIONBIO, &On, sizeof(On), NULL, 0, &Bytes, &Overlapped, Routine) ? WSAGetLastError() : 0;
    ok(!Error || Error == WSA_IO_PENDING, "error %d\n", Error);
    ok(!RoutineCalls, "the routine runs during the call\n");
    ok(SleepEx(1000, TRUE) == WAIT_IO_COMPLETION, "no routine while the thread waits\n");
    ok(RoutineCalls == 1 && !RoutineError, "%lu calls, error %lu\n", RoutineCalls, RoutineError);
    closesocket(Socket);
}

static VOID
Buffers(VOID)
{
    static const DWORD Codes[] = { SIO_BASE_HANDLE, SIO_BSP_HANDLE, SIO_BSP_HANDLE_SELECT, SIO_BSP_HANDLE_POLL };
    GUID Id = { 0x12345678, 1, 2, { 3 } }, Known = WSAID_ACCEPTEX;
    SOCKET Socket = TcpSocket(), Base;
    DWORD Bytes = 0;
    PVOID Function;
    u_long Data = 0;
    int Error;
    ULONG i;

    Error = WSAIoctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, &Id, sizeof(Id), &Function, sizeof(Function), &Bytes, NULL, NULL) ?
            WSAGetLastError() : 0;
    ok(Error == WSAEINVAL, "Unknown extension: error %d\n", Error);
    Error = WSAIoctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, &Known, sizeof(Known) - 1, &Function, sizeof(Function), &Bytes, NULL,
                     NULL) ? WSAGetLastError() : 0;
    ok(Error == WSAEFAULT, "Short name of an extension: error %d\n", Error);
    Error = WSAIoctl(Socket, FIONREAD, NULL, 0, &Data, 3, &Bytes, NULL, NULL) ? WSAGetLastError() : 0;
    ok(Error == WSAEFAULT, "Short answer of FIONREAD: error %d\n", Error);
    Error = WSAIoctl(Socket, SIO_ADDRESS_LIST_CHANGE, &Data, sizeof(Data), NULL, 0, &Bytes, NULL, NULL) ? WSAGetLastError() : 0;
    ok(Error == WSAEINVAL, "Input for an address list change: error %d\n", Error);
    for (i = 0; i < ARRAYSIZE(Codes); i++)
    {
        Base = 0;
        Error = WSAIoctl(Socket, Codes[i], NULL, 0, &Base, sizeof(Base), &Bytes, NULL, NULL) ? WSAGetLastError() : 0;
        ok(!Error && Base == Socket && Bytes == sizeof(Base), "Code %#lx: error %d, socket %Ix, %lu bytes\n", Codes[i], Error, Base, Bytes);
    }
    closesocket(Socket);
}

START_TEST(OverlappedIoctl)
{
    WSADATA Data;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Completion();
    CompletionRoutine();
    Buffers();
    WSACleanup();
}
