/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deterministic socket ownership tests for tftpd interface detection
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#include <stdio.h>
#include <winsock2.h>
#include <process.h>
#include <time.h>
#include <tchar.h>
#include <ws2tcpip.h>
#include <limits.h>
#include <iphlpapi.h>
#include <math.h>
#include <strsafe.h>

#define TRACKED_SOCKETS 16
#define FAILURE_ITERATIONS 4

static SOCKET CreatedSockets[TRACKED_SOCKETS];
static BOOL ClosedSockets[TRACKED_SOCKETS];
static UINT SocketCreateCalls;
static UINT SocketCloseCalls;
static UINT IoctlCalls;
static BOOL FailIoctl;

static void TrackCreatedSocket(SOCKET Socket)
{
    UINT Index;

    SocketCreateCalls++;
    for (Index = 0; Index < TRACKED_SOCKETS; Index++)
    {
        if (CreatedSockets[Index] == INVALID_SOCKET)
        {
            CreatedSockets[Index] = Socket;
            return;
        }
    }
}

static SOCKET WINAPI TestWSASocket(int af, int type, int protocol,
                                   LPWSAPROTOCOL_INFOA lpProtocolInfo,
                                   GROUP g, DWORD dwFlags)
{
    SOCKET Socket = WSASocketA(af, type, protocol, lpProtocolInfo, g, dwFlags);

    if (Socket != INVALID_SOCKET)
        TrackCreatedSocket(Socket);
    return Socket;
}

static int WINAPI TestCloseSocket(SOCKET Socket)
{
    UINT Index;
    int Result;

    SocketCloseCalls++;
    Result = closesocket(Socket);
    if (Result == 0)
    {
        for (Index = 0; Index < TRACKED_SOCKETS; Index++)
        {
            if (CreatedSockets[Index] == Socket && !ClosedSockets[Index])
            {
                ClosedSockets[Index] = TRUE;
                break;
            }
        }
    }
    return Result;
}

static int WINAPI TestWSAIoctl(SOCKET s, DWORD dwIoControlCode,
                               LPVOID lpvInBuffer, DWORD cbInBuffer,
                               LPVOID lpvOutBuffer, DWORD cbOutBuffer,
                               LPDWORD lpcbBytesReturned,
                               LPWSAOVERLAPPED lpOverlapped,
                               LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine)
{
    IoctlCalls++;
    if (FailIoctl)
    {
        if (lpcbBytesReturned)
            *lpcbBytesReturned = 0;
        WSASetLastError(WSAEFAULT);
        return SOCKET_ERROR;
    }

    return WSAIoctl(s, dwIoControlCode, lpvInBuffer, cbInBuffer,
                    lpvOutBuffer, cbOutBuffer, lpcbBytesReturned,
                    lpOverlapped, lpCompletionRoutine);
}

#define main tftpd_service_main
#undef WSASocket
#define WSASocket TestWSASocket
#define WSAIoctl TestWSAIoctl
#define closesocket TestCloseSocket
#include "tftpd.cpp"
#undef closesocket
#undef WSAIoctl
#undef WSASocket
#undef main

static void CleanupTrackedSockets(void)
{
    UINT Index;

    for (Index = 0; Index < TRACKED_SOCKETS; Index++)
    {
        if (CreatedSockets[Index] != INVALID_SOCKET && !ClosedSockets[Index])
        {
            closesocket(CreatedSockets[Index]);
            ClosedSockets[Index] = TRUE;
        }
    }
}

static void ResetSocketTracking(void)
{
    UINT Index;

    for (Index = 0; Index < TRACKED_SOCKETS; Index++)
    {
        CreatedSockets[Index] = INVALID_SOCKET;
        ClosedSockets[Index] = FALSE;
    }
    SocketCreateCalls = 0;
    SocketCloseCalls = 0;
    IoctlCalls = 0;
}

static BOOL ReadHandleCount(DWORD *Count)
{
    return GetProcessHandleCount(GetCurrentProcess(), Count);
}

START_TEST(GetInterfaces)
{
    WSADATA WsaData;
    data1 TestNetwork;
    DWORD HandlesBefore = 0;
    DWORD HandlesAfter = 0;
    int Index;

    if (WSAStartup(MAKEWORD(2, 2), &WsaData) != 0)
    {
        skip("WSAStartup failed\n");
        return;
    }

    FailIoctl = TRUE;
    ResetSocketTracking();
    getInterfaces(&TestNetwork);
    if (SocketCreateCalls != 1 || IoctlCalls != 1)
    {
        skip("socket warmup created %u sockets and made %u ioctls\n",
             SocketCreateCalls, IoctlCalls);
        CleanupTrackedSockets();
        WSACleanup();
        return;
    }
    CleanupTrackedSockets();
    ResetSocketTracking();

    ok(ReadHandleCount(&HandlesBefore), "GetProcessHandleCount failed %lu\n", GetLastError());
    for (Index = 0; Index < FAILURE_ITERATIONS; Index++)
        getInterfaces(&TestNetwork);
    ok(ReadHandleCount(&HandlesAfter), "GetProcessHandleCount failed %lu\n", GetLastError());

    ok(IoctlCalls == FAILURE_ITERATIONS, "failure-path ioctls %u\n", IoctlCalls);
    ok(SocketCreateCalls == FAILURE_ITERATIONS, "failure-path sockets created %u\n", SocketCreateCalls);
    ok(SocketCloseCalls == FAILURE_ITERATIONS, "failure-path sockets closed %u\n", SocketCloseCalls);
    ok(HandlesAfter == HandlesBefore,
       "failure-path handle count before %lu after %lu\n", HandlesBefore, HandlesAfter);

    CleanupTrackedSockets();
    ResetSocketTracking();
    FailIoctl = FALSE;
    HandlesBefore = HandlesAfter = 0;

    ok(ReadHandleCount(&HandlesBefore), "GetProcessHandleCount failed %lu\n", GetLastError());
    getInterfaces(&TestNetwork);
    ok(ReadHandleCount(&HandlesAfter), "GetProcessHandleCount failed %lu\n", GetLastError());
    ok(SocketCreateCalls == 1, "real-ioctl sockets created %u\n", SocketCreateCalls);
    ok(SocketCloseCalls == SocketCreateCalls,
       "real-ioctl sockets closed %u of %u\n", SocketCloseCalls, SocketCreateCalls);
    ok(HandlesAfter == HandlesBefore,
       "real-ioctl handle count before %lu after %lu\n", HandlesBefore, HandlesAfter);

    CleanupTrackedSockets();
    WSACleanup();
}
