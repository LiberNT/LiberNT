/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Overlapped send ownership tests for the DirectPlay winsock provider
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <winsock2.h>

/*
 * wine/debug.h cannot be combined with the test framework's wine/test.h, so
 * the production source's debug output is compiled away: the include guard is
 * predefined and the macros the file uses become no-ops.
 */
#define __WINE_DEBUG_H
#define WINE_DEFAULT_DEBUG_CHANNEL(channel)
#define TRACE(...) do { } while (0)
#define WARN(...) do { } while (0)
#define FIXME(...) do { } while (0)
#define ERR(...) do { } while (0)

/*
 * The harness records every overlapped send that is left pending and every
 * overlapped result wait. A send routine may only return after every
 * overlapped operation it posted has been waited on, because the first send
 * buffer points at a header that lives in the routine's own stack frame: a
 * return with an operation still pending leaves the asynchronous write
 * referencing the abandoned frame.
 */
#define MAX_TRACKED 16

static int WsaLastError;
static int WsaSendCalls;
static int WsaSendToCalls;
static int OverlappedResultCalls;

static LPWSAOVERLAPPED PostedOverlapped[MAX_TRACKED];
static int PostedCount;
static LPWSAOVERLAPPED DrainedOverlapped[MAX_TRACKED];
static int DrainedCount;

/* the connection whose send fails with an immediate error instead of going pending */
static LPWSAOVERLAPPED FailOverlapped;
static int FailError;

static void RecordPosted(LPWSAOVERLAPPED overlapped)
{
    if (PostedCount < MAX_TRACKED)
        PostedOverlapped[PostedCount++] = overlapped;
}

static void RecordDrained(LPWSAOVERLAPPED overlapped)
{
    if (DrainedCount < MAX_TRACKED)
        DrainedOverlapped[DrainedCount++] = overlapped;
}

static int WasDrained(LPWSAOVERLAPPED overlapped)
{
    int i;

    for (i = 0; i < DrainedCount; i++)
    {
        if (DrainedOverlapped[i] == overlapped)
            return 1;
    }
    return 0;
}

static int WINAPI TestWSASend(SOCKET s, LPWSABUF buffers, DWORD bufferCount,
                              LPDWORD transferred, DWORD flags, LPWSAOVERLAPPED overlapped,
                              LPWSAOVERLAPPED_COMPLETION_ROUTINE completion)
{
    (void)buffers;
    (void)bufferCount;
    (void)transferred;
    (void)flags;
    (void)completion;

    (void)s;
    WsaSendCalls++;
    if (overlapped == FailOverlapped)
    {
        WsaLastError = FailError;
        return SOCKET_ERROR;
    }

    RecordPosted(overlapped);
    WsaLastError = WSA_IO_PENDING;
    return SOCKET_ERROR;
}

static int WINAPI TestWSASendTo(SOCKET s, LPWSABUF buffers, DWORD bufferCount,
                                LPDWORD transferred, DWORD flags, const SOCKADDR *addr,
                                int addrLen, LPWSAOVERLAPPED overlapped,
                                LPWSAOVERLAPPED_COMPLETION_ROUTINE completion)
{
    (void)s;
    (void)buffers;
    (void)bufferCount;
    (void)transferred;
    (void)flags;
    (void)addr;
    (void)addrLen;
    (void)completion;

    (void)s;
    WsaSendToCalls++;
    if (overlapped == FailOverlapped)
    {
        WsaLastError = FailError;
        return SOCKET_ERROR;
    }

    RecordPosted(overlapped);
    WsaLastError = WSA_IO_PENDING;
    return SOCKET_ERROR;
}

static DWORD MessageSizeForCompletion;

static BOOL WINAPI TestWSAGetOverlappedResult(SOCKET s, LPWSAOVERLAPPED overlapped,
                                              LPDWORD transferred, BOOL wait, LPDWORD flags)
{
    (void)s;
    (void)wait;
    (void)flags;

    OverlappedResultCalls++;
    RecordDrained(overlapped);
    *transferred = MessageSizeForCompletion;
    return TRUE;
}

static int WINAPI TestWSAGetLastError(void)
{
    return WsaLastError;
}

#define WSASend TestWSASend
#define WSASendTo TestWSASendTo
#define WSAGetOverlappedResult TestWSAGetOverlappedResult
#define WSAGetLastError TestWSAGetLastError
#include "dpwsockx_main.c"
#undef WSAGetLastError
#undef WSAGetOverlappedResult
#undef WSASendTo
#undef WSASend

static void ResetHarness(void)
{
    WsaLastError = 0;
    WsaSendCalls = 0;
    WsaSendToCalls = 0;
    OverlappedResultCalls = 0;
    PostedCount = 0;
    DrainedCount = 0;
    FailOverlapped = NULL;
    FailError = WSAEHOSTUNREACH;
    MessageSizeForCompletion = 0;
}

static void InitConnection(DPWS_OUT_CONNECTION *connection, DPWS_CONNECTION_REF *connectionRef,
                           DPWS_PLAYER *player, SOCKET sock, USHORT port, BOOL guaranteed)
{
    memset(connection, 0, sizeof(*connection));
    memset(connectionRef, 0, sizeof(*connectionRef));

    connection->key.addr.sin_family = AF_INET;
    connection->key.addr.sin_port = port;
    connection->key.guaranteed = guaranteed;
    connection->tcpSock = sock;

    connectionRef->ref = 1;
    connectionRef->connection = connection;
    rb_put(&player->connectionRefs, &connection->key, &connectionRef->entry);
}

/*
 * Three guaranteed connections; the middle one in iteration order fails its
 * send with an immediate error. The send posted for the first connection is
 * still pending at that point, and the routine may only return after it has
 * been waited on. The connection past the failing one must never be sent to
 * nor waited on.
 */
static void TestTcpSendFailure(void)
{
    static DPWS_DATA dpwsData;
    static DPWS_PLAYER player;
    static DPWS_OUT_CONNECTION connection1, connection2, connection3;
    static DPWS_CONNECTION_REF ref1, ref2, ref3;
    static unsigned char body[64];
    SGBUFFER buffers[1];
    HRESULT hr;

    ResetHarness();
    memset(&dpwsData, 0, sizeof(dpwsData));
    memset(&player, 0, sizeof(player));
    InitializeCriticalSection(&dpwsData.sendCs);
    rb_init(&dpwsData.connections, DPWS_CompareConnections);
    rb_init(&player.connectionRefs, DPWS_CompareConnectionRefs);

    InitConnection(&connection1, &ref1, &player, (SOCKET)0x101, 1000, TRUE);
    InitConnection(&connection2, &ref2, &player, (SOCKET)0x102, 2000, TRUE);
    InitConnection(&connection3, &ref3, &player, (SOCKET)0x103, 3000, TRUE);

    buffers[0].len = sizeof(body);
    buffers[0].pData = body;
    MessageSizeForCompletion = sizeof(body);

    FailOverlapped = &connection2.overlapped;

    hr = DPWS_SendImpl(&dpwsData, &player, buffers, 1, sizeof(body), TRUE, TRUE);

    ok(hr == DPERR_UNAVAILABLE, "send reports the failure, got 0x%08lx\n", hr);
    ok(WsaSendCalls == 2, "the send loop stops at the failure, got %d sends\n", WsaSendCalls);
    ok(PostedCount == 1, "one overlapped send went pending, got %d\n", PostedCount);
    ok(WasDrained(&connection1.overlapped),
       "the pending overlapped send is waited on before the return\n");
    ok(!WasDrained(&connection2.overlapped),
       "the failed connection posted nothing and is not waited on\n");
    ok(!WasDrained(&connection3.overlapped),
       "the unreached connection is not waited on\n");
    ok(PostedCount == DrainedCount && DrainedCount == OverlappedResultCalls,
       "every pending overlapped send is drained: %d posted, %d drained, %d waits\n",
       PostedCount, DrainedCount, OverlappedResultCalls);

    DeleteCriticalSection(&dpwsData.sendCs);
}

/*
 * The same ordering over unguaranteed datagram sends of a system message,
 * where the first buffer also points at the stack frame header.
 */
static void TestUdpSystemSendFailure(void)
{
    static DPWS_DATA dpwsData;
    static DPWS_PLAYER player;
    static DPWS_OUT_CONNECTION connection1, connection2, connection3;
    static DPWS_CONNECTION_REF ref1, ref2, ref3;
    static unsigned char body[64];
    SGBUFFER buffers[1];
    HRESULT hr;

    ResetHarness();
    memset(&dpwsData, 0, sizeof(dpwsData));
    memset(&player, 0, sizeof(player));
    InitializeCriticalSection(&dpwsData.sendCs);
    rb_init(&dpwsData.connections, DPWS_CompareConnections);
    rb_init(&player.connectionRefs, DPWS_CompareConnectionRefs);
    dpwsData.udpSock = (SOCKET)0x200;

    InitConnection(&connection1, &ref1, &player, INVALID_SOCKET, 1000, FALSE);
    InitConnection(&connection2, &ref2, &player, INVALID_SOCKET, 2000, FALSE);
    InitConnection(&connection3, &ref3, &player, INVALID_SOCKET, 3000, FALSE);

    buffers[0].len = sizeof(body);
    buffers[0].pData = body;
    MessageSizeForCompletion = sizeof(body);

    /* the middle datagram connection in iteration order fails its send */
    FailOverlapped = &connection2.overlapped;

    hr = DPWS_SendImpl(&dpwsData, &player, buffers, 1, sizeof(body), FALSE, TRUE);

    ok(hr == DPERR_UNAVAILABLE, "send reports the failure, got 0x%08lx\n", hr);
    ok(WsaSendToCalls == 2, "the send loop stops at the failure, got %d sends\n", WsaSendToCalls);
    ok(PostedCount == 1, "one overlapped send went pending, got %d\n", PostedCount);
    ok(WasDrained(&connection1.overlapped),
       "the pending overlapped send is waited on before the return\n");
    ok(!WasDrained(&connection2.overlapped),
       "the failed connection posted nothing and is not waited on\n");
    ok(!WasDrained(&connection3.overlapped),
       "the unreached connection is not waited on\n");
    ok(PostedCount == DrainedCount && DrainedCount == OverlappedResultCalls,
       "every pending overlapped send is drained: %d posted, %d drained, %d waits\n",
       PostedCount, DrainedCount, OverlappedResultCalls);

    DeleteCriticalSection(&dpwsData.sendCs);
}

START_TEST(OverlappedDrain)
{
    TestTcpSendFailure();
    TestUdpSystemSendFailure();
}
