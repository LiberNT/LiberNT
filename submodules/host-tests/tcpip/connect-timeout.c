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

typedef int32_t NTSTATUS;
typedef uint32_t ULONG;
typedef uintptr_t ULONG_PTR;
typedef unsigned char BOOLEAN;
typedef void VOID, *PVOID;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;

#define TRUE 1
#define FALSE 0
#define ASSERT(e) HOST_CHECK(e)
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define DbgPrint(...) ((void)0)
#define TI_DbgPrint(l, x) ((void)0)

/* Values from the Windows SDK ntstatus.h */
#define STATUS_SUCCESS                  ((NTSTATUS)0x00000000L)
#define STATUS_TIMEOUT                  ((NTSTATUS)0x00000102L)
#define STATUS_PENDING                  ((NTSTATUS)0x00000103L)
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

typedef struct _TDI_BUCKET
{
    LIST_ENTRY Entry;
    NTSTATUS Status;
    ULONG_PTR Information;
} TDI_BUCKET, *PTDI_BUCKET;

struct _CONNECTION_ENDPOINT;
typedef struct _ADDRESS_FILE
{
    struct _CONNECTION_ENDPOINT *Connection;
    struct _CONNECTION_ENDPOINT *Listener;
    int Locked;
} ADDRESS_FILE, *PADDRESS_FILE;

typedef struct _CONNECTION_ENDPOINT
{
    PVOID SocketContext;
    PADDRESS_FILE AddressFile;
    LIST_ENTRY ConnectRequest;
    BOOLEAN ReceiveShutdown;
    NTSTATUS ReceiveShutdownStatus;
    BOOLEAN WfpReceiveFinHeld;
    BOOLEAN WfpSendFinHeld;
    BOOLEAN WfpSendFinQueued;
    BOOLEAN WfpLingering;
    struct _CONNECTION_ENDPOINT *Next;
    int Locked;
} CONNECTION_ENDPOINT, *PCONNECTION_ENDPOINT;

unsigned int HostChecks, HostCheckFailures;
static int Completed, RecvEvents, Flushes;
static NTSTATUS CompletedStatus, FlushStatus;

static void InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static BOOLEAN IsListEmpty(PLIST_ENTRY Head) { return Head->Flink == Head; }
static void InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    Entry->Flink = Head;
    Entry->Blink = Head->Blink;
    Head->Blink->Flink = Entry;
    Head->Blink = Entry;
}
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY Head)
{
    PLIST_ENTRY Entry = Head->Flink;

    Head->Flink = Entry->Flink;
    Entry->Flink->Blink = Head;
    return Entry;
}

#define LockObject(o) do { HOST_CHECK(!(o)->Locked); (o)->Locked = 1; } while (0)
#define UnlockObject(o) do { HOST_CHECK((o)->Locked); (o)->Locked = 0; } while (0)
#define ASSERT_TCPIP_OBJECT_LOCKED(o) HOST_CHECK((o)->Locked)
#define DereferenceObject(o) ((void)(o))
#define LibTCPCoreHeld() 1

static void CompleteBucket(PCONNECTION_ENDPOINT Connection, PTDI_BUCKET Bucket, BOOLEAN Synchronous)
{
    HOST_CHECK(!Synchronous);
    Completed++;
    CompletedStatus = Bucket->Status;
}

static void FlushConnectQueue(PCONNECTION_ENDPOINT Connection, NTSTATUS Status)
{
    while (!IsListEmpty(&Connection->ConnectRequest))
    {
        PTDI_BUCKET Bucket = CONTAINING_RECORD(RemoveHeadList(&Connection->ConnectRequest), TDI_BUCKET, Entry);

        Bucket->Status = Status;
        CompleteBucket(Connection, Bucket, FALSE);
    }
}

static void FlushAllQueues(PCONNECTION_ENDPOINT Connection, NTSTATUS Status)
{
    Flushes++;
    FlushStatus = Status;
    FlushConnectQueue(Connection, Status == STATUS_SUCCESS ? STATUS_FILE_CLOSED : Status);
}

static void CompleteShutdownRequestsInState(PCONNECTION_ENDPOINT Connection, NTSTATUS Status)
{
}

static void LibTCPWfpFlushInjections(PCONNECTION_ENDPOINT Connection, NTSTATUS Status)
{
    HOST_CHECK(Status == STATUS_CONNECTION_ABORTED);
}

static void TCPRecvEventHandler(void *arg)
{
    RecvEvents++;
}

#include "connect-timeout.h"

static void Run(int Connecting, err_t Error, NTSTATUS Expected, NTSTATUS ExpectedReceive)
{
    ADDRESS_FILE AddressFile = {0};
    CONNECTION_ENDPOINT Connection = {0};
    TDI_BUCKET Bucket = {0};
    int Pcb;

    Connection.SocketContext = &Pcb;
    Connection.AddressFile = &AddressFile;
    AddressFile.Connection = &Connection;
    InitializeListHead(&Connection.ConnectRequest);
    if (Connecting)
        InsertTailList(&Connection.ConnectRequest, &Bucket.Entry);
    Completed = RecvEvents = Flushes = 0;
    CompletedStatus = FlushStatus = STATUS_PENDING;

    InternalErrorEventHandler(&Connection, Error);

    HOST_CHECK(Connection.SocketContext == NULL);
    HOST_CHECK(Connection.ReceiveShutdown);
    HOST_CHECK(Connection.ReceiveShutdownStatus == ExpectedReceive);
    HOST_CHECK(RecvEvents == 1);
    HOST_CHECK(Flushes == 1);
    HOST_CHECK(IsListEmpty(&Connection.ConnectRequest));
    HOST_CHECK(Completed == Connecting);
    if (Connecting)
        HOST_CHECK_MSG(CompletedStatus == Expected, "error %d completed the connect with 0x%08x, expected 0x%08x",
                       Error, (unsigned)CompletedStatus, (unsigned)Expected);
    HOST_CHECK(Connection.AddressFile == NULL);
    HOST_CHECK(AddressFile.Connection == NULL);
    HOST_CHECK(Connection.Locked == 0);
    HOST_CHECK(AddressFile.Locked == 0);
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
