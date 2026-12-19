/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Winsock public-API memory lifetime tests
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include "ws2_32.h"
#include <psapi.h>

#define SOCKET_WARMUP_ITERATIONS    1000
#define SOCKET_TEST_ITERATIONS      5000
#define STARTUP_WARMUP_ITERATIONS   1000
#define STARTUP_TEST_ITERATIONS     5000

#define SOCKET_GROWTH_LIMIT         (128 * 1024)
#define STARTUP_GROWTH_LIMIT        (256 * 1024)

typedef BOOL (WINAPI *PK32GETPROCESSMEMORYINFO)(HANDLE Process,
                                                PPROCESS_MEMORY_COUNTERS Counters,
                                                DWORD cb);

static PK32GETPROCESSMEMORYINFO pK32GetProcessMemoryInfo;

static BOOLEAN
ReadPrivateBytes(
    _Out_ PSIZE_T PrivateBytes)
{
    PROCESS_MEMORY_COUNTERS_EX Counters;

    if (!pK32GetProcessMemoryInfo)
        return FALSE;

    ZeroMemory(&Counters, sizeof(Counters));
    Counters.cb = sizeof(Counters);
    if (!pK32GetProcessMemoryInfo(GetCurrentProcess(),
                                  (PPROCESS_MEMORY_COUNTERS)&Counters,
                                  sizeof(Counters)))
        return FALSE;

    *PrivateBytes = Counters.PrivateUsage;
    return TRUE;
}

static SIZE_T
PositiveDelta(
    _In_ SIZE_T End,
    _In_ SIZE_T Start)
{
    return End > Start ? End - Start : 0;
}

static BOOLEAN
ExerciseSockets(
    _In_ UINT Iterations)
{
    UINT i;

    for (i = 0; i < Iterations; i++)
    {
        SOCKET Socket = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP,
                                   NULL, 0, 0);
        if (Socket == INVALID_SOCKET)
        {
            ok(0, "WSASocketW failed at iteration %u with %d\n",
               i, WSAGetLastError());
            return FALSE;
        }
        if (closesocket(Socket) == SOCKET_ERROR)
        {
            ok(0, "closesocket failed at iteration %u with %d\n",
               i, WSAGetLastError());
            return FALSE;
        }
    }

    return TRUE;
}

static BOOLEAN
ExerciseStartup(
    _In_ UINT Iterations)
{
    WSADATA WsaData;
    UINT i;

    for (i = 0; i < Iterations; i++)
    {
        int Error = WSAStartup(MAKEWORD(2, 2), &WsaData);
        if (Error)
        {
            ok(0, "WSAStartup failed at iteration %u with %d\n", i, Error);
            return FALSE;
        }
        Error = WSACleanup();
        if (Error)
        {
            ok(0, "WSACleanup failed at iteration %u with %d\n",
               i, WSAGetLastError());
            return FALSE;
        }
    }

    return TRUE;
}

static void TestSocketMemory(void)
{
    WSADATA WsaData;
    SIZE_T Start = 0, End = 0, Delta;
    int Error;
    BOOLEAN Okay;

    Error = WSAStartup(MAKEWORD(2, 2), &WsaData);
    ok(Error == 0, "WSAStartup failed with %d\n", Error);
    if (Error)
        return;

    if (!ExerciseSockets(SOCKET_WARMUP_ITERATIONS))
    {
        WSACleanup();
        return;
    }

    Okay = ReadPrivateBytes(&Start);
    ok(Okay, "failed to read process memory before socket loop\n");
    if (!Okay)
    {
        WSACleanup();
        return;
    }
    Okay = ExerciseSockets(SOCKET_TEST_ITERATIONS);
    Error = WSACleanup();
    ok(Error == 0, "WSACleanup after the socket loop failed with %d\n",
       WSAGetLastError());
    if (!Okay || Error)
        return;
    Okay = ReadPrivateBytes(&End);
    ok(Okay, "failed to read process memory after socket loop\n");
    if (!Okay)
        return;

    Delta = PositiveDelta(End, Start);
    ok(Delta < SOCKET_GROWTH_LIMIT,
       "private bytes grew by %lu over %u socket create/close cycles; limit is %lu\n",
       (ULONG)Delta, SOCKET_TEST_ITERATIONS, (ULONG)SOCKET_GROWTH_LIMIT);
}

static void TestStartupMemory(void)
{
    SIZE_T Start = 0, End = 0, Delta;
    BOOLEAN Okay;

    if (!ExerciseStartup(STARTUP_WARMUP_ITERATIONS))
        return;

    Okay = ReadPrivateBytes(&Start);
    ok(Okay, "failed to read process memory before startup loop\n");
    if (!Okay)
        return;
    if (!ExerciseStartup(STARTUP_TEST_ITERATIONS))
        return;
    Okay = ReadPrivateBytes(&End);
    ok(Okay, "failed to read process memory after startup loop\n");
    if (!Okay)
        return;

    Delta = PositiveDelta(End, Start);
    ok(Delta < STARTUP_GROWTH_LIMIT,
       "private bytes grew by %lu over %u WSAStartup/WSACleanup cycles; limit is %lu\n",
       (ULONG)Delta, STARTUP_TEST_ITERATIONS, (ULONG)STARTUP_GROWTH_LIMIT);
}

START_TEST(memory)
{
    pK32GetProcessMemoryInfo =
        (PK32GETPROCESSMEMORYINFO)GetProcAddress(GetModuleHandleW(L"kernel32.dll"),
                                                 "K32GetProcessMemoryInfo");
    if (!pK32GetProcessMemoryInfo)
    {
        skip("K32GetProcessMemoryInfo is unavailable\n");
        return;
    }

    TestSocketMemory();
    TestStartupMemory();
}
