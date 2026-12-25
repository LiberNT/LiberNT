/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise WinHTTP short writes during IPP uploads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include "../hostwdk/include/hostcheck.h"

typedef int SOCKET, WSAOVERLAPPED;
typedef uint32_t DWORD;
typedef struct { DWORD len; char *buf; } WSABUF;
enum { WSA_IO_PENDING = 997, WSAECONNRESET = 10054, WSAEMSGSIZE = 10040 };
#define WARN(...) ((void)0)
#define __LIBERNT__ 1

unsigned int HostChecks, HostCheckFailures;
static char Data[] = "123456789";
static int Calls, Error, Fail;
static DWORD Offset;

static void WSASetLastError(int Value) { Error = Value; }
static int WSAGetLastError(void) { return Error; }

static int WSASend(SOCKET Socket, WSABUF *Buffer, int Count, DWORD *Size,
                   int Flags, WSAOVERLAPPED *Overlapped, void *Completion)
{
    ++Calls;
    HOST_CHECK(Socket == 1 && Count == 1 && !Flags && !Completion);
    HOST_CHECK(Buffer->buf == Data + Offset && Buffer->len == 9 - Offset);
    if (Overlapped || (Fail && Calls == 2))
    {
        if (Overlapped || Fail == 1)
        {
            Error = Overlapped ? WSA_IO_PENDING : WSAECONNRESET;
            return -1;
        }
        *Size = 0;
        return 0;
    }
    *Size = Buffer->len > 4 ? 4 : Buffer->len;
    Offset += *Size;
    return 0;
}

#include "sock_send.inc"

int main(void)
{
    WSAOVERLAPPED Overlapped = 0;

    HOST_CHECK(sock_send(1, Data, 9, NULL) == 9);
    HOST_CHECK(Calls == 3 && Offset == 9);
    for (Fail = 1; Fail <= 2; ++Fail)
    {
        Calls = Error = Offset = 0;
        HOST_CHECK(sock_send(1, Data, 9, NULL) == -1);
        HOST_CHECK(Calls == 2 && Offset == 4 && Error == WSAECONNRESET);
    }
    Calls = Error = Offset = 0;
    HOST_CHECK(sock_send(1, Data, 9, &Overlapped) == -1);
    HOST_CHECK(Calls == 1 && Error == WSA_IO_PENDING);
    return HOST_CHECK_DONE();
}
