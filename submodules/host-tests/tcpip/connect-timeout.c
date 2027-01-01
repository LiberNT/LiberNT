/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A connect whose handshake lwIP gave up on completes with STATUS_IO_TIMEOUT
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/tcpip/ip/stream/error.c"
#include <hostrt.h>

static unsigned RecvEvents, Flushes, Discards;
static NTSTATUS Results[3];

VOID StreamFlush(PLIST_ENTRY Queue, NTSTATUS Status)
{
    HOST_CHECK(Flushes < RTL_NUMBER_OF(Results));
    Results[Flushes++] = Status;
    while (!IsListEmpty(Queue))
        RemoveHeadList(Queue);
}

VOID StreamClearInput(PCONNECTION_ENDPOINT Connection)
{
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Connection->Resource) && !RecvEvents);
    Discards++;
}

VOID TCPRecvEventHandler(PVOID Context)
{
    PCONNECTION_ENDPOINT Connection = Context;

    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Connection->Resource));
    HOST_CHECK(!Connection->SocketContext);
    RecvEvents++;
}

BOOLEAN LibTCPCoreHeld(void) { return TRUE; }

static void Run(int Connecting, err_t Error, NTSTATUS Expected, NTSTATUS ExpectedReceive)
{
    CONNECTION_ENDPOINT Connection = {.RefCount = 1};
    struct tcp_pcb Pcb = {0};
    LIST_ENTRY Pending;

    Connection.SocketContext = &Pcb;
    ExInitializeResourceLite(&Connection.Resource);
    InitializeListHead(&Connection.ConnectRequest);
    InitializeListHead(&Connection.SendRequest);
    InitializeListHead(&Connection.ShutdownRequest);
    if (Connecting)
        InsertTailList(&Connection.ConnectRequest, &Pending);
    RecvEvents = Flushes = Discards = 0;
    TCPFinEventHandler(&Connection, Error);
    HOST_CHECK(Connection.SocketContext == NULL);
    HOST_CHECK(Connection.ReceiveShutdown);
    HOST_CHECK(Connection.SendShutdown);
    HOST_CHECK(Connection.ReceiveShutdownStatus == ExpectedReceive);
    HOST_CHECK(RecvEvents == 1);
    /* Nobody gets data any more that came in front of a reset */
    HOST_CHECK(Discards == (Error == ERR_RST));
    HOST_CHECK(Flushes == 3);
    HOST_CHECK(IsListEmpty(&Connection.ConnectRequest));
    if (Connecting)
        HOST_CHECK(Results[0] == Expected);
    HOST_CHECK(Results[1] == TCPTranslateError(Error));
    HOST_CHECK(Results[2] == TCPTranslateError(Error));
    HOST_CHECK(!Connection.Resource.ActiveCount && Connection.RefCount == 1);
}

int main(void)
{
    /* The handshake ran out of SYN retransmissions: connect() fails with WSAETIMEDOUT */
    Run(1, ERR_ABRT, STATUS_IO_TIMEOUT, STATUS_LOCAL_DISCONNECT);
    /* The peer refused the connection */
    Run(1, ERR_RST, STATUS_CONNECTION_REFUSED, STATUS_CONNECTION_RESET);
    /* An established connection the data retransmissions gave up on stays an abort (WSAECONNABORTED) */
    Run(0, ERR_ABRT, 0, STATUS_LOCAL_DISCONNECT);
    Run(0, ERR_RST, 0, STATUS_CONNECTION_RESET);
    return HOST_CHECK_DONE();
}
