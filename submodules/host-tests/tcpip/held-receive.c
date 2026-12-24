/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Received TCP data a stream filter keeps outlives the PCB and never gets a hole
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <lwip/priv/tcp_priv.h>
#include "../hostwdk/include/hostcheck.h"

typedef int32_t NTSTATUS;
typedef uint32_t ULONG;
typedef uint64_t ULONG64;
typedef unsigned char BOOLEAN, UCHAR;
typedef void VOID, *PVOID;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct tcp_pcb *PTCP_PCB;
typedef VOID WFP_SHIM_COMPLETE(PVOID Context, NTSTATUS Status);
typedef WFP_SHIM_COMPLETE *PWFP_SHIM_COMPLETE;

#define TRUE 1
#define FALSE 0
#define ASSERT(e) HOST_CHECK(e)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define NonPagedPool 0
#define PACKET_BUFFER_TAG 0
#define LibTCPCoreHeld() 1
#define LibTCPConfirmPath(pcb) ((void)(pcb))

/* Values from the Windows SDK ntstatus.h */
#define STATUS_SUCCESS                  ((NTSTATUS)0x00000000L)
#define STATUS_PENDING                  ((NTSTATUS)0x00000103L)
#define STATUS_ACCESS_DENIED            ((NTSTATUS)0xC0000022L)
#define STATUS_INSUFFICIENT_RESOURCES   ((NTSTATUS)0xC000009AL)
#define STATUS_FILE_CLOSED              ((NTSTATUS)0xC0000128L)
#define STATUS_CONNECTION_RESET         ((NTSTATUS)0xC000020DL)
#define STATUS_CONNECTION_ABORTED       ((NTSTATUS)0xC0000241L)

/* From sdk/include/libernt/drivers/wfp/wfpshim.h */
#define WFP_SHIM_STREAM_SEND       0x00000001
#define WFP_SHIM_STREAM_PUSH       0x00000002
#define WFP_SHIM_STREAM_DISCONNECT 0x00000004
#define WFP_SHIM_STREAM_ABORT      0x00000008

typedef struct _QUEUE_ENTRY
{
    struct pbuf *p;
    ULONG Offset;
    ULONG UrgentOffset;
    BOOLEAN Urgent;
    BOOLEAN Injected;
    LIST_ENTRY ListEntry;
} QUEUE_ENTRY, *PQUEUE_ENTRY;

typedef struct _CONNECTION_ENDPOINT
{
    PVOID SocketContext;
    LIST_ENTRY PacketQueue;
    LIST_ENTRY WfpInjectQueue;
    ULONG64 WfpEndpointId;
    BOOLEAN SendShutdown;
    BOOLEAN ReceiveShutdown;
    NTSTATUS ReceiveShutdownStatus;
    BOOLEAN Closing;
    BOOLEAN WfpSendFinHeld;
    BOOLEAN WfpReceiveFinHeld;
    int Locked;
} CONNECTION_ENDPOINT, *PCONNECTION_ENDPOINT;

struct lwip_callback_msg
{
    union {
        struct { PCONNECTION_ENDPOINT Connection; int Callback; } Close;
        struct { PCONNECTION_ENDPOINT Connection; int shut_rx; int shut_tx; } Shutdown;
    } Input;
    union {
        struct { err_t Error; } Close;
        struct { err_t Error; } Shutdown;
    } Output;
};

unsigned int HostChecks, HostCheckFailures;
const ip_addr_t ip_addr_any = {0};
struct tcp_pcb *tcp_input_pcb;
static int QueueEntryLookasideList;
static int Permit, Classified, RecvEvents, Ends, Completed, AllocationsLeft = -1, PoolEmpty, Entries;
static ULONG ClassifiedFlags;
static err_t EndError;
static NTSTATUS CompletedStatus;

static void InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static BOOLEAN IsListEmpty(const LIST_ENTRY *Head) { return Head->Flink == Head; }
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

static BOOLEAN RemoveEntryList(PLIST_ENTRY Entry)
{
    Entry->Blink->Flink = Entry->Flink;
    Entry->Flink->Blink = Entry->Blink;
    return Entry->Flink == Entry->Blink;
}

#define LockObject(o) do { HOST_CHECK(!(o)->Locked); (o)->Locked = 1; } while (0)
#define UnlockObject(o) do { HOST_CHECK((o)->Locked); (o)->Locked = 0; } while (0)
#define ReferenceObject(o) ((void)(o))
#define DereferenceObject(o) ((void)(o))
#define DbgPrint(...) ((void)0)

static PVOID Allocate(size_t Size)
{
    if (AllocationsLeft == 0)
        return NULL;
    if (AllocationsLeft > 0)
        AllocationsLeft--;
    return malloc(Size);
}

static PVOID ExAllocateFromNPagedLookasideList(int *List)
{
    PVOID Entry = Allocate(sizeof(QUEUE_ENTRY));

    if (Entry != NULL)
        Entries++;
    return Entry;
}

static void ExFreeToNPagedLookasideList(int *List, PVOID Entry)
{
    Entries--;
    free(Entry);
}

#define ExAllocatePoolWithTag(Type, Size, Tag) (PoolEmpty ? NULL : Allocate(Size))
#define ExFreePoolWithTag(Pointer, Tag) free(Pointer)

struct netif *ip4_route(const ip4_addr_t *Address) { return NULL; }
struct netif *netif_get_by_index(u8_t Index) { return NULL; }
void tcp_trigger_input_pcb_close(void) { abort(); }
void tcp_timer_needed(void) { }
void LibTCPInitialRto(struct tcp_pcb *Pcb) { }
err_t ip4_output_if(struct pbuf *Packet, const ip4_addr_t *Source, const ip4_addr_t *Destination,
                    u8_t Ttl, u8_t Tos, u8_t Protocol, struct netif *Netif)
{
    return ERR_OK;
}

static BOOLEAN WfpShimStreamActive(void) { return TRUE; }

static BOOLEAN WfpShimClassifyStream(ULONG64 EndpointId, ULONG Flags, const VOID *Data, ULONG Length)
{
    Classified++;
    ClassifiedFlags = Flags;
    return Permit;
}

static void TCPRecvEventHandler(void *arg) { RecvEvents++; }

static void TCPFinEventHandler(void *arg, const err_t err)
{
    PCONNECTION_ENDPOINT Connection = arg;

    HOST_CHECK(Connection->SocketContext == NULL);
    Ends++;
    EndError = err;
}

static void TCPConnectEventHandler(void *arg, const err_t err) { }
static NTSTATUS TCPTranslateError(const err_t err) { return err == ERR_OK ? STATUS_SUCCESS : STATUS_FILE_CLOSED; }
static void LibTCPAbortPendingAccepts(PCONNECTION_ENDPOINT Connection) { }
static PCONNECTION_ENDPOINT Current;
static PCONNECTION_ENDPOINT TCPReferenceWfpConnection(ULONG64 EndpointId) { return Current; }
static void TCPSendEventHandler(void *arg, const u16_t space) { }

static VOID LibTCPWfpFlushInjections(PCONNECTION_ENDPOINT Connection, NTSTATUS Status)
{
    HOST_CHECK(IsListEmpty(&Connection->WfpInjectQueue));
}

#include "held-receive.h"

static VOID Complete(PVOID Context, NTSTATUS Status)
{
    Completed++;
    CompletedStatus = Status;
}

static void Inject(PCONNECTION_ENDPOINT Connection, ULONG Flags, const void *Data, ULONG Length)
{
    PTCP_WFP_INJECTION Injection = calloc(1, sizeof(*Injection));

    if (!Injection)
        abort();
    Injection->Flags = Flags;
    Injection->Data = Data;
    Injection->Length = Length;
    Injection->Complete = Complete;
    Completed = 0;
    CompletedStatus = STATUS_PENDING;
    Current = Connection;
    LibTCPWfpInjectCallback(Injection);
    HOST_CHECK(Completed == 1);
}

static struct tcp_pcb *Open(PCONNECTION_ENDPOINT Connection, enum tcp_state State)
{
    struct tcp_pcb *Pcb = tcp_new();

    if (!Pcb)
        abort();
    memset(Connection, 0, sizeof(*Connection));
    InitializeListHead(&Connection->PacketQueue);
    InitializeListHead(&Connection->WfpInjectQueue);
    Connection->SocketContext = Pcb;
    tcp_arg(Pcb, Connection);
    IP_ADDR4(&Pcb->local_ip, 127, 0, 0, 1);
    IP_ADDR4(&Pcb->remote_ip, 127, 0, 0, 2);
    Pcb->state = State;
    Pcb->tmr = tcp_ticks;
    if (State == TIME_WAIT)
        TCP_REG(&tcp_tw_pcbs, Pcb);
    else
        TCP_REG_ACTIVE(Pcb);
    Permit = Classified = RecvEvents = Ends = 0;
    AllocationsLeft = -1;
    return Pcb;
}

static ULONG Queued(PCONNECTION_ENDPOINT Connection)
{
    PLIST_ENTRY Entry;
    ULONG Length = 0;

    for (Entry = Connection->PacketQueue.Flink; Entry != &Connection->PacketQueue; Entry = Entry->Flink)
        Length += CONTAINING_RECORD(Entry, QUEUE_ENTRY, ListEntry)->p->tot_len;
    return Length;
}

static void ClosePcb(struct tcp_pcb *Pcb)
{
    tcp_arg(Pcb, NULL);
    tcp_abandon(Pcb, 0);
}

/* The program has ended, the filter keeps the peer's end and lwIP lets TIME_WAIT run out */
static void HeldPastTimeWait(int Release)
{
    static const char Data[] = "held";
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Open(&Connection, TIME_WAIT);
    struct lwip_callback_msg Message;

    Connection.SendShutdown = TRUE;
    HOST_CHECK(InternalRecvEventHandler(&Connection, Pcb, NULL, ERR_OK) == ERR_OK);
    HOST_CHECK(ClassifiedFlags == WFP_SHIM_STREAM_DISCONNECT);
    HOST_CHECK(!Connection.ReceiveShutdown);
    HOST_CHECK(Ends == 0);

    tcp_ticks += 2 * TCP_MSL / TCP_SLOW_INTERVAL + 1;
    tcp_slowtmr();
    HOST_CHECK(tcp_tw_pcbs == NULL);
    HOST_CHECK_MSG(Connection.SocketContext == NULL, "the connection still points to the PCB lwIP has freed");
    if (Connection.SocketContext != NULL)
        return;

    if (Release)
    {
        Inject(&Connection, 0, Data, sizeof(Data));
        HOST_CHECK(CompletedStatus == STATUS_SUCCESS);
        HOST_CHECK(Queued(&Connection) == sizeof(Data));
        HOST_CHECK(RecvEvents == 1);
        HOST_CHECK(!Connection.ReceiveShutdown);
        HOST_CHECK(Ends == 0);
        Inject(&Connection, WFP_SHIM_STREAM_DISCONNECT, NULL, 0);
        HOST_CHECK(CompletedStatus == STATUS_SUCCESS);
        HOST_CHECK(Connection.ReceiveShutdown);
        HOST_CHECK(Connection.ReceiveShutdownStatus == STATUS_SUCCESS);
        HOST_CHECK(Queued(&Connection) == sizeof(Data));
        HOST_CHECK(Ends == 1);
        HOST_CHECK(EndError == ERR_CLSD);
        LibTCPEmptyQueue(&Connection);
    }
    else
    {
        Message.Input.Close.Connection = &Connection;
        Message.Input.Close.Callback = TRUE;
        LibTCPCloseCallback(&Message);
        HOST_CHECK(Message.Output.Close.Error == ERR_OK);
        HOST_CHECK(Ends == 1);
    }

    /* Nothing goes to a connection that is over */
    Inject(&Connection, 0, Data, sizeof(Data));
    HOST_CHECK(CompletedStatus == STATUS_CONNECTION_ABORTED);
    HOST_CHECK(Queued(&Connection) == 0);
    HOST_CHECK(Ends == 1);
}

/* The peer's end is kept first and the program ends afterwards, so the last ACK frees the PCB */
static void HeldPastLastAck(ULONG ReleaseFlags, NTSTATUS Expected, err_t ExpectedEnd)
{
    static const char Data[] = "held";
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Open(&Connection, CLOSE_WAIT);
    struct lwip_callback_msg Message;

    HOST_CHECK(InternalRecvEventHandler(&Connection, Pcb, NULL, ERR_OK) == ERR_OK);
    HOST_CHECK(Connection.SocketContext == Pcb);
    HOST_CHECK(!Connection.ReceiveShutdown);

    Permit = TRUE;
    Message.Input.Shutdown.Connection = &Connection;
    Message.Input.Shutdown.shut_rx = FALSE;
    Message.Input.Shutdown.shut_tx = TRUE;
    LibTCPShutdownCallback(&Message);
    HOST_CHECK(Message.Output.Shutdown.Error == ERR_OK);
    HOST_CHECK(Connection.SendShutdown);
    HOST_CHECK(Pcb->state == LAST_ACK);
    HOST_CHECK(Ends == 0);

    /* What tcp_input() does when the ACK of the last FIN arrives */
    InternalErrorEventHandler(Pcb->callback_arg, ERR_CLSD);
    HOST_CHECK_MSG(!Connection.ReceiveShutdown, "the end the filter keeps reached the program");
    HOST_CHECK(Ends == 0);
    HOST_CHECK(RecvEvents == 0);
    ClosePcb(Pcb);

    Inject(&Connection, ReleaseFlags, Data, sizeof(Data));
    HOST_CHECK_MSG(CompletedStatus == STATUS_SUCCESS, "the data the filter gives back was refused with 0x%08x",
                   (unsigned)CompletedStatus);
    HOST_CHECK(Queued(&Connection) == sizeof(Data));
    HOST_CHECK(Connection.ReceiveShutdown);
    HOST_CHECK(Connection.ReceiveShutdownStatus == Expected);
    HOST_CHECK(Ends == 1);
    HOST_CHECK(EndError == ExpectedEnd);
    LibTCPEmptyQueue(&Connection);
}

/* Memory runs out at every possible point of a block that takes three queue entries */
static void NoHole(void)
{
    enum { Length = 0xFFFF * 2 + 100 };
    UCHAR *Data = calloc(1, Length);
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Open(&Connection, ESTABLISHED);
    int Left;

    if (!Data)
        abort();
    for (Left = 0; Left < 3; Left++)
    {
        AllocationsLeft = Left;
        Inject(&Connection, WFP_SHIM_STREAM_DISCONNECT, Data, Length);
        HOST_CHECK(CompletedStatus == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK_MSG(Queued(&Connection) == 0, "%u of %u bytes stayed in the stream", Queued(&Connection), Length);
        HOST_CHECK(!Connection.ReceiveShutdown);
        LibTCPEmptyQueue(&Connection);
        HOST_CHECK(Entries == 0);
    }

    AllocationsLeft = 3;
    Inject(&Connection, 0, Data, Length);
    HOST_CHECK(CompletedStatus == STATUS_SUCCESS);
    HOST_CHECK(Queued(&Connection) == Length);
    LibTCPEmptyQueue(&Connection);
    HOST_CHECK(Entries == 0);
    free(Data);
    ClosePcb(Pcb);
}

/* A segment there is no memory for stays with lwIP, without having been shown to the filter */
static void RefusedSegment(int Pieces, int Left, int NoPool)
{
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Open(&Connection, ESTABLISHED);
    struct pbuf *Packet = pbuf_alloc(PBUF_RAW, 100, PBUF_RAM);

    if (!Packet)
        abort();
    if (Pieces > 1)
        pbuf_cat(Packet, pbuf_alloc(PBUF_RAW, 100, PBUF_RAM));
    Permit = TRUE;
    AllocationsLeft = Left;
    PoolEmpty = NoPool;
    HOST_CHECK_MSG(InternalRecvEventHandler(&Connection, Pcb, Packet, ERR_OK) == ERR_MEM,
                   "a segment of %d pieces went on with %d allocations", Pieces, Left);
    HOST_CHECK_MSG(Classified == 0, "the filter saw a segment that comes again");
    HOST_CHECK_MSG(Queued(&Connection) == 0, "the segment passed the filter by");
    PoolEmpty = FALSE;
    if (Queued(&Connection) == 0)
    {
        HOST_CHECK(Entries == 0);
        AllocationsLeft = -1;
        HOST_CHECK(InternalRecvEventHandler(&Connection, Pcb, Packet, ERR_OK) == ERR_OK);
        HOST_CHECK(Classified == 1);
        HOST_CHECK(Queued(&Connection) == Packet->tot_len);
    }
    LibTCPEmptyQueue(&Connection);
    HOST_CHECK(Entries == 0);
    ClosePcb(Pcb);
}

int main(void)
{
    HeldPastTimeWait(TRUE);
    HeldPastTimeWait(FALSE);
    HeldPastLastAck(WFP_SHIM_STREAM_DISCONNECT, STATUS_SUCCESS, ERR_CLSD);
    HeldPastLastAck(WFP_SHIM_STREAM_ABORT, STATUS_CONNECTION_RESET, ERR_ABRT);
    NoHole();
    RefusedSegment(1, 0, FALSE);
    RefusedSegment(2, 0, FALSE);
    RefusedSegment(2, 1, FALSE);
    RefusedSegment(2, -1, TRUE);
    return HOST_CHECK_DONE();
}
