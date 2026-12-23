/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The socket calls of libsmb2 report a Winsock failure in errno, in an optimized build too
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdlib.h>

/* the C library of the host has another random() */
#define random LibraryRandom
#include "sdk/lib/3rdparty/libsmb2/lib/compat.h"
#undef random
#include <hostcheck.h>

static int Failure, Calls;
static DWORD Buffers, Bytes;

static int Transfer(LPWSABUF Vector, DWORD Count, LPDWORD Done)
{
    DWORD i;

    Calls++;
    Buffers = Count;
    for (Bytes = 0, i = 0; i < Count; i++)
        Bytes += Vector[i].len;
    *Done = Failure ? 0 : Bytes;
    return Failure ? SOCKET_ERROR : 0;
}

int WSAAPI WSAGetLastError(VOID) { return Failure; }
void WSAAPI WSASetLastError(int Error) { Failure = Error; }

int WSAAPI WSASend(SOCKET Socket, LPWSABUF Vector, DWORD Count, LPDWORD Sent, DWORD Flags, LPWSAOVERLAPPED Overlapped,
                   LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine)
{
    HOST_CHECK(Socket == 5 && Flags == 0 && Overlapped == NULL && Routine == NULL);
    return Transfer(Vector, Count, Sent);
}

int WSAAPI WSARecv(SOCKET Socket, LPWSABUF Vector, DWORD Count, LPDWORD Received, LPDWORD Flags, LPWSAOVERLAPPED Overlapped,
                   LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine)
{
    HOST_CHECK(Socket == 5 && *Flags == 0 && Overlapped == NULL && Routine == NULL);
    return Transfer(Vector, Count, Received);
}

int main(void)
{
    static const struct { int Winsock, Error; } Cases[] =
    {
        { WSAEWOULDBLOCK, EAGAIN }, { WSAEINTR, EINTR }, { WSAECONNRESET, WSAECONNRESET }, { WSAENOTCONN, WSAENOTCONN },
    };
    char Header[4], Body[96];
    struct iovec Vector[2] = { { sizeof(Header), Header }, { sizeof(Body), Body } };
    unsigned i;
    int Result;

    Result = (int)writev(5, Vector, 2);
    HOST_CHECK_MSG(Result == 100 && Buffers == 2 && Bytes == 100, "a write: %d", Result);
    Result = (int)readv(5, Vector, 2);
    HOST_CHECK_MSG(Result == 100 && Buffers == 2 && Bytes == 100, "a read: %d", Result);

    for (i = 0; i < sizeof(Cases) / sizeof(Cases[0]); i++)
    {
        Failure = Cases[i].Winsock;
        errno = 0;
        Result = (int)writev(5, Vector, 2);
        HOST_CHECK_MSG(Result == -1 && errno == Cases[i].Error, "a write that failed with %d: %d, errno %d", Cases[i].Winsock,
                       Result, errno);
        errno = 0;
        Result = (int)readv(5, Vector, 2);
        HOST_CHECK_MSG(Result == -1 && errno == Cases[i].Error && WSAGetLastError() == Cases[i].Winsock,
                       "a read that failed with %d: %d, errno %d", Cases[i].Winsock, Result, errno);
    }
    HOST_CHECK(Calls == 10);
    return HOST_CHECK_DONE();
}
