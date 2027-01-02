/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Quality of service by name: the provider's answer and its errors reach the caller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/ws2_32/library.h"
#include "dll/win32/ws2_32/src/qos.c"

static BOOL Answers;
static INT Reason;
static ULONG Asked;
static WSABUF Name = { 5, "G711" };
static QOS Quality;

static BOOL WSPAPI FakeGetQuality(SOCKET s, LPWSABUF Wanted, LPQOS Found, LPINT ErrorPointer)
{
    Asked++;
    HOST_CHECK_MSG(s == FIRST && Wanted == &Name && Found == &Quality, "arguments");
    HOST_CHECK_MSG(SocketOf(FIRST)->RefCount == 2, "%d references", SocketOf(FIRST)->RefCount);
    *ErrorPointer = Reason;
    return Answers;
}

static BOOL Ask(SOCKET s)
{
    Provider.Service.lpWSPGetQOSByName = FakeGetQuality;
    Lib.LastError = 77;
    return WSAGetQOSByName(s, &Name, &Quality);
}

static VOID Success(VOID)
{
    BOOL Result;

    Answers = TRUE;
    Result = Ask(FIRST);
    HOST_CHECK_MSG(Result == TRUE && Asked == 1, "result %d, %u calls", Result, Asked);
    HOST_CHECK_MSG(Lib.LastError == 77, "error %u", Lib.LastError);
    Answers = 5;
    Result = Ask(FIRST);
    HOST_CHECK_MSG(Result == 5, "result %d", Result);
}

static VOID Failure(VOID)
{
    BOOL Result;

    Reason = WSAEFAULT;
    Result = Ask(FIRST);
    HOST_CHECK_MSG(!Result && Asked == 1 && Lib.LastError == WSAEFAULT, "result %d, %u calls, error %u", Result, Asked, Lib.LastError);
    Reason = NO_ERROR;
    Result = Ask(FIRST);
    HOST_CHECK_MSG(!Result && Asked == 2 && Lib.LastError == WSASYSCALLFAILURE, "result %d, %u calls, error %u", Result, Asked,
                   Lib.LastError);
}

static VOID NotAsked(VOID)
{
    BOOL Result;

    Answers = TRUE;
    Result = Ask(0x4444);
    HOST_CHECK_MSG(!Result && Lib.LastError == WSAENOTSOCK, "no socket: result %d, error %u", Result, Lib.LastError);
    CurrentWsProcess = NULL;
    Result = Ask(FIRST);
    CurrentWsProcess = &Process;
    HOST_CHECK_MSG(!Result && Lib.LastError == WSANOTINITIALISED, "before the start: result %d, error %u", Result, Lib.LastError);
    HOST_CHECK(!Asked);
}

int main(void)
{
    RUN(Success);
    RUN(Failure);
    RUN(NotAsked);
    return HOST_CHECK_DONE();
}
