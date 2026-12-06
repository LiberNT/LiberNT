/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check shutdown request ownership across graceful and abortive teardown
 * COPYRIGHT:   Copyright 2026 Igor Zateryukin <xor2003@users.noreply.github.com>
 */

#include <assert.h>
#include <stddef.h>
#include <stdlib.h>

typedef void VOID, *PVOID, *PTDI_CONNECTION_INFORMATION;
typedef int NTSTATUS, err_t;
typedef unsigned UINT;
typedef void (*PTCP_COMPLETION_ROUTINE)(void);
typedef struct { long long QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
typedef struct entry { struct entry *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct {
    LIST_ENTRY Entry;
    struct { void *RequestNotifyObject, *RequestContext; } Request;
    NTSTATUS Status;
    size_t Information;
} TDI_BUCKET, *PTDI_BUCKET;

struct connection;
typedef struct { struct connection *Connection, *Listener; int locked, refs; } ADDRESS_FILE;
typedef struct connection {
    struct connection *Next;
    ADDRESS_FILE *AddressFile;
    void *SocketContext;
    LIST_ENTRY SendRequest, ShutdownRequest, ConnectRequest;
    int locked, refs;
} CONNECTION_ENDPOINT, *PCONNECTION_ENDPOINT;

enum { STATUS_SUCCESS, STATUS_PENDING, STATUS_INVALID_PARAMETER, STATUS_TIMEOUT,
       STATUS_CONNECTION_REFUSED, STATUS_CONNECTION_RESET, STATUS_NO_MEMORY, STATUS_FILE_CLOSED };
enum { ERR_OK, ERR_CLSD, ERR_RST, TDI_DISCONNECT_RELEASE = 1, TDI_DISCONNECT_ABORT = 2 };
#define FALSE 0
#define ASSERT assert
#define ASSERT_TCPIP_OBJECT_LOCKED(c) assert((c)->locked)
#define LockObject(c) assert(!(c)->locked++)
#define UnlockObject(c) assert((c)->locked-- == 1)
#define ReferenceObject(c) (++(c)->refs)
#define DereferenceObject(c) assert((c)->refs-- > 0)
#define TI_DbgPrint(level, message) ((void)0)
#define CONTAINING_RECORD(p,t,f) ((t *)((char *)(p) - offsetof(t,f)))
#define IsListEmpty(h) ((h)->Flink == (h))
#define Init(h) ((h)->Flink = (h)->Blink = (h))

static void InsertTailList(PLIST_ENTRY head, PLIST_ENTRY entry)
{
    entry->Flink = head;
    entry->Blink = head->Blink;
    head->Blink->Flink = entry;
    head->Blink = entry;
}

static PLIST_ENTRY RemoveEntryList(PLIST_ENTRY entry)
{
    entry->Flink->Blink = entry->Blink;
    entry->Blink->Flink = entry->Flink;
    return entry;
}

#define RemoveHeadList(h) RemoveEntryList((h)->Flink)
#define ExAllocateFromNPagedLookasideList(pool) calloc(1, sizeof(TDI_BUCKET))
#define ExFreeToNPagedLookasideList(pool, ptr) free(ptr)
#define KeSetTimer(timer, time, dpc) ((void)(time), 0)
#define TCPTranslateError(err) ((err) == ERR_OK ? STATUS_SUCCESS : STATUS_FILE_CLOSED)
#define LibTCPAbort(c) ERR_RST
#define FlushReceiveQueue(c, s) ((void)0)
#define FlushListenQueue(c, s) ((void)0)
#define FlushConnectQueue(c, s) ((void)0)
#define FlushSendQueue(c, s) Init(&(c)->SendRequest)

static int fins;
static int LibTCPShutdown(PCONNECTION_ENDPOINT c, int rx, int tx)
{
    assert(!c->locked && !rx && tx);
    ++fins;
    return ERR_OK;
}

static void (*next_work)(void *);
static void *next_context;

static inline int Enqueue(void (*work)(void *), void *context)
{
    assert(!next_work);
    next_work = work;
    next_context = context;
    return 1;
}
#define ChewCreate Enqueue
#define ChewCreateHighPriority Enqueue
#define tcpip_callback(work, ctx) (Enqueue(work, ctx), ERR_OK)

static void Drain(void)
{
    while (next_work)
    {
        void (*work)(void *) = next_work;
        next_work = NULL;
        work(next_context);
    }
}

static void CompleteBucket(PCONNECTION_ENDPOINT c, PTDI_BUCKET b, int synchronous)
{
    int *result = b->Request.RequestContext;
    assert(c->locked && !synchronous && *result == -1 && b->Information == 0);
    *result = b->Status;
    free(b);
}

#include "shutdown.inc"

static void TestTeardown(int reason, int teardownFirst)
{
    CONNECTION_ENDPOINT c = {0};
    ADDRESS_FILE address = {0};
    LIST_ENTRY send;
    int sent = -1, waiting = -1;

    c.SocketContext = &c;
    c.AddressFile = &address;
    address.Connection = &c;
    address.refs = c.refs = 1;
    Init(&c.ShutdownRequest);
    Init(&c.SendRequest);
    Init(&c.ConnectRequest);
    fins = 0;
    assert(TCPDisconnect(&c, TDI_DISCONNECT_RELEASE, NULL, NULL, NULL, NULL, &sent) == STATUS_PENDING);
    assert(fins == 1 && sent == -1);

    InsertTailList(&c.SendRequest, &send);
    assert(TCPDisconnect(&c, TDI_DISCONNECT_RELEASE, NULL, NULL, NULL, NULL, &waiting) == STATUS_PENDING);
    assert(fins == 1 && waiting == -1);

    if (!teardownFirst)
    {
        Drain();
        assert(sent == STATUS_SUCCESS && waiting == -1);
    }
    c.SocketContext = NULL;
    TCPFinEventHandler(&c, reason);
    Drain();
    assert(sent == (reason == ERR_RST && teardownFirst ? STATUS_CONNECTION_RESET : STATUS_SUCCESS));
    assert(waiting == (reason == ERR_RST ? STATUS_CONNECTION_RESET : STATUS_FILE_CLOSED));
    assert(IsListEmpty(&c.ShutdownRequest) && !address.Connection && !c.AddressFile);
    assert(c.refs == 1 && address.refs == 0);
}

int main(void)
{
    TestTeardown(ERR_CLSD, 1);
    TestTeardown(ERR_CLSD, 0);
    TestTeardown(ERR_RST, 1);
    return 0;
}
