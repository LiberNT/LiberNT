/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A connect whose handshake lwIP gave up on completes with STATUS_IO_TIMEOUT
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stddef.h>
#include <lwip/err.h>
#include "../hostwdk/include/hostcheck.h"

#include "stream/test.h"
typedef int8_t INT8;
#define STATUS_DEVICE_BUSY ((NTSTATUS)0x80000011L)
#define STATUS_CONNECTION_INVALID ((NTSTATUS)0xC000023AL)
#define STATUS_CONNECTION_ACTIVE ((NTSTATUS)0xC000023BL)
/* Values from the Windows SDK ntstatus.h */
#define STATUS_TIMEOUT                  ((NTSTATUS)0x00000102L)
#define STATUS_UNSUCCESSFUL             ((NTSTATUS)0xC0000001L)
#define STATUS_INVALID_PARAMETER        ((NTSTATUS)0xC000000DL)
#define STATUS_INSUFFICIENT_RESOURCES   ((NTSTATUS)0xC000009AL)
#define STATUS_BUFFER_TOO_SMALL         ((NTSTATUS)0xC0000023L)
#define STATUS_IO_TIMEOUT               ((NTSTATUS)0xC00000B5L)
#define STATUS_CANT_WAIT                ((NTSTATUS)0xC00000D8L)
#define STATUS_FILE_CLOSED              ((NTSTATUS)0xC0000128L)
#define STATUS_LOCAL_DISCONNECT         ((NTSTATUS)0xC000013BL)
#define STATUS_REMOTE_DISCONNECT        ((NTSTATUS)0xC000013CL)
#define STATUS_INVALID_CONNECTION       ((NTSTATUS)0xC0000140L)
#define STATUS_ADDRESS_ALREADY_EXISTS   ((NTSTATUS)0xC000020AL)
#define STATUS_CONNECTION_REFUSED       ((NTSTATUS)0xC0000236L)
#define STATUS_NETWORK_UNREACHABLE      ((NTSTATUS)0xC000023CL)
#define STATUS_CONNECTION_RESET         ((NTSTATUS)0xC000020DL)
#define STATUS_CONNECTION_ABORTED       ((NTSTATUS)0xC0000241L)
#define STATUS_UNEXPECTED_NETWORK_ERROR ((NTSTATUS)0xC00000C4L)


unsigned int HostChecks, HostCheckFailures;
static unsigned RecvEvents, Flushes;
static NTSTATUS Results[3];

static void StreamFlush(PLIST_ENTRY Queue, NTSTATUS Status)
{
    ASSERT(Flushes < RTL_NUMBER_OF(Results));
    Results[Flushes++] = Status;
    while (!IsListEmpty(Queue))
        RemoveHeadList(Queue);
}

static void LibTCPWfpFlushInjections(PCONNECTION_ENDPOINT Connection, NTSTATUS Status)
{
    HOST_CHECK(Connection->Locked);
    HOST_CHECK(Status == STATUS_CONNECTION_ABORTED);
}

static void TCPRecvEventHandler(void *Context)
{
    PCONNECTION_ENDPOINT Connection = Context;

    HOST_CHECK(Connection->Locked);
    HOST_CHECK(!Connection->SocketContext);
    RecvEvents++;
}

#include "error.c"

static void Run(int Connecting, err_t Error, NTSTATUS Expected, NTSTATUS ExpectedReceive)
{
    CONNECTION_ENDPOINT Connection = {0};
    struct tcp_pcb Pcb = {0};
    LIST_ENTRY Pending;

    Connection.SocketContext = &Pcb;
    InitializeListHead(&Connection.ConnectRequest);
    InitializeListHead(&Connection.SendRequest);
    InitializeListHead(&Connection.ShutdownRequest);
    if (Connecting)
        InsertTailList(&Connection.ConnectRequest, &Pending);
    RecvEvents = Flushes = 0;
    TCPFinEventHandler(&Connection, Error);
    HOST_CHECK(Connection.SocketContext == NULL);
    HOST_CHECK(Connection.ReceiveShutdown);
    HOST_CHECK(Connection.SendShutdown);
    HOST_CHECK(Connection.ReceiveShutdownStatus == ExpectedReceive);
    HOST_CHECK(RecvEvents == 1);
    HOST_CHECK(Flushes == 3);
    HOST_CHECK(IsListEmpty(&Connection.ConnectRequest));
    if (Connecting)
        HOST_CHECK(Results[0] == Expected);
    HOST_CHECK(Results[1] == TCPTranslateError(Error));
    HOST_CHECK(Results[2] == TCPTranslateError(Error));
    HOST_CHECK(Connection.Locked == 0);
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
