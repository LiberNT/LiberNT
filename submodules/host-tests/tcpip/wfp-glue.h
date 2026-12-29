/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stand-ins that run the TCP glue and its stream filter code on the real lwIP core
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <lwip/priv/tcp_priv.h>
#include "../hostwdk/include/hostcheck.h"

typedef int32_t NTSTATUS;
typedef int32_t LONG;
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
void LibTCPConfirmPath(PTCP_PCB Pcb) { (void)Pcb; }
void StreamSyncMtu(PTCP_PCB Pcb) { (void)Pcb; }
#define NTAPI
#define _In_
#define _In_reads_bytes_opt_(n)
#define KeGetCurrentIrql() 0
#define DISPATCH_LEVEL 2
#define RtlZeroMemory(p, n) memset(p, 0, n)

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
typedef enum { WfpShimStreamPermit, WfpShimStreamBlock, WfpShimStreamDrop } WFP_SHIM_STREAM_ACTION;

/* From the Windows driver kit's tdi.h */
#define TDI_SEND_EXPEDITED         0x00000020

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
    NTSTATUS ReceiveShutdownStatus, ResetStatus;
    BOOLEAN Closing;
    BOOLEAN WfpSendFinHeld;
    BOOLEAN WfpSendFinQueued;
    BOOLEAN WfpLingering;
    BOOLEAN WfpReceiveFinHeld;
    int References;
    union { int Locked; int Resource; };
} CONNECTION_ENDPOINT, *PCONNECTION_ENDPOINT;

static int ExAcquireResourceExclusiveLite(int *Resource, int Wait)
{
    HOST_CHECK(!Wait);
    if (*Resource)
        return FALSE;
    *Resource = TRUE;
    return TRUE;
}

static void ExReleaseResourceLite(int *Resource)
{
    HOST_CHECK(*Resource);
    *Resource = FALSE;
}

typedef void *PIO_WORKITEM;
typedef ULONG *PULONG;
typedef int NPAGED_LOOKASIDE_LIST;
typedef void (*PTCP_COMPLETION_ROUTINE)(PVOID, NTSTATUS, ULONG);
#define STATUS_INVALID_USER_BUFFER ((NTSTATUS)0xC00000E8L)
#define STATUS_INVALID_CONNECTION ((NTSTATUS)0xC0000140L)
#define ASSERT_TCPIP_OBJECT_LOCKED(c) HOST_CHECK((c)->Locked)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#include "stream.h"

unsigned int HostChecks, HostCheckFailures;
const ip_addr_t ip_addr_any = {0};
#ifndef REAL_TCP_INPUT
struct tcp_pcb *tcp_input_pcb;
void tcp_trigger_input_pcb_close(void) { abort(); }
#endif
int QueueEntryLookasideList;
static WFP_SHIM_STREAM_ACTION Answer;
static int Classified, RecvEvents, SendEvents, Ends, Completed, AllocationsLeft = -1, PoolEmpty, Entries, Poor;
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

static unsigned Acquisitions;
#define LockObject(o) do { HOST_CHECK(!(o)->Locked); (o)->Locked = 1; Acquisitions++; } while (0)
#define UnlockObject(o) do { HOST_CHECK((o)->Locked); (o)->Locked = 0; } while (0)
#define ReferenceObject(o) ((void)(o)->References++)
#define DereferenceObject(o) do { HOST_CHECK((o)->References > 1); (o)->References--; } while (0)
/* Only fail allocations in the TCP core, including on linkers without --wrap. */
void *WfpTestMalloc(size_t Size) { return Poor ? NULL : malloc(Size); }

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
void tcp_timer_needed(void) { }
void LibTCPInitialRto(struct tcp_pcb *Pcb) { }
err_t ip4_output_if(struct pbuf *Packet, const ip4_addr_t *Source, const ip4_addr_t *Destination,
                    u8_t Ttl, u8_t Tos, u8_t Protocol, struct netif *Netif)
{
    return ERR_OK;
}

static BOOLEAN StreamActive = TRUE;
static BOOLEAN WfpShimStreamActive(void) { return StreamActive; }

static WFP_SHIM_STREAM_ACTION WfpShimClassifyStream(ULONG64 EndpointId, ULONG Flags, const VOID *Data, ULONG Length)
{
    Classified++;
    ClassifiedFlags = Flags;
    return Answer;
}

void StreamDrainReadsLocked(PCONNECTION_ENDPOINT Connection)
{
    HOST_CHECK(Connection->Locked);
    RecvEvents++;
}

void TCPRecvEventHandler(void *arg)
{
    PCONNECTION_ENDPOINT Connection = arg;

    LockObject(Connection);
    StreamDrainReadsLocked(Connection);
    UnlockObject(Connection);
}

void TCPFinEventHandler(void *arg, const err_t err)
{
    PCONNECTION_ENDPOINT Connection = arg;

    HOST_CHECK(Connection->SocketContext == NULL);
    Ends++;
    EndError = err;
}

static NTSTATUS TCPTranslateError(const err_t err) { return err == ERR_OK ? STATUS_SUCCESS : STATUS_FILE_CLOSED; }
static PCONNECTION_ENDPOINT Current;
static PCONNECTION_ENDPOINT TCPReferenceWfpConnection(ULONG64 EndpointId)
{
    ReferenceObject(Current);
    return Current;
}
static int SendWaiting;
static UCHAR WaitingData[100];
err_t TCPSendEventHandler(void *arg, const u16_t space)
{
    PCONNECTION_ENDPOINT Connection = arg;
    ULONG Sent;
    NTSTATUS Status = STATUS_SUCCESS;

    SendEvents++;
    if (SendWaiting)
    {
        LockObject(Connection);
        Status = WriteStream(Connection, WaitingData, SendWaiting, 0, &Sent);
        UnlockObject(Connection);
    }
    return Status == STATUS_CONNECTION_ABORTED ? ERR_ABRT : ERR_OK;
}

VOID LibTCPWfpFlushInjections(PCONNECTION_ENDPOINT Connection, NTSTATUS Status);
static void (*Posted)(void *);
static void *Argument;
static int FailPost, FailWrite, WritesBeforeFailure = -1;

static err_t tcpip_try_callback(void (*Callback)(void *), void *Context)
{
    HOST_CHECK(!Posted);
    if (FailPost)
        return ERR_MEM;
    Posted = Callback;
    Argument = Context;
    return ERR_OK;
}

static void Deliver(void)
{
    void (*Callback)(void *) = Posted;

    Posted = NULL;
    HOST_CHECK(Callback != NULL);
    if (Callback)
        Callback(Argument);
}

static err_t Write(struct tcp_pcb *Pcb, const void *Data, u16_t Length, u8_t Flags)
{
    if (WritesBeforeFailure == 0)
        return ERR_MEM;
    if (WritesBeforeFailure > 0)
        WritesBeforeFailure--;
    return FailWrite ? ERR_CONN : tcp_write(Pcb, Data, Length, Flags);
}

#define tcp_write Write
#include "wfpreceive.c"
#include "wfpsend.c"
#include "filter.c"
#include "inject.c"
#undef tcp_write

static void CloseStream(PCONNECTION_ENDPOINT Connection)
{
    LockObject(Connection);
    Connection->Closing = TRUE;
    StreamCloseSocket(Connection);
    UnlockObject(Connection);
}

static NTSTATUS ShutdownSend(PCONNECTION_ENDPOINT Connection)
{
    NTSTATUS Status;

    LockObject(Connection);
    Status = HalfClose(Connection);
    UnlockObject(Connection);
    return Status;
}

static void FreeReceived(PCONNECTION_ENDPOINT Connection)
{
    while (!IsListEmpty(&Connection->PacketQueue))
    {
        PQUEUE_ENTRY Entry = CONTAINING_RECORD(RemoveHeadList(&Connection->PacketQueue), QUEUE_ENTRY, ListEntry);

        pbuf_free(Entry->p);
        ExFreeToNPagedLookasideList(&QueueEntryLookasideList, Entry);
    }
}

static VOID Complete(PVOID Context, NTSTATUS Status)
{
    Completed++;
    CompletedStatus = Status;
}

static void RetryFin(PCONNECTION_ENDPOINT Connection, ULONG Flags, const void *Data, ULONG Length)
{
    NTSTATUS Status;
    int References = Connection->References;

    Current = Connection;
    Flags |= WFP_SHIM_STREAM_DISCONNECT;
    PoolEmpty = TRUE;
    Status = LibTCPWfpInjectStream(Connection->WfpEndpointId, Flags, Data, Length, Complete, NULL);
    PoolEmpty = FALSE;
    HOST_CHECK(Status == STATUS_INSUFFICIENT_RESOURCES && !Posted && !Completed);
    FailPost = TRUE;
    Status = LibTCPWfpInjectStream(Connection->WfpEndpointId, Flags, Data, Length, Complete, NULL);
    FailPost = FALSE;
    HOST_CHECK(Status == STATUS_INSUFFICIENT_RESOURCES && !Posted && !Completed);
    HOST_CHECK(LibTCPWfpInjectStream(Connection->WfpEndpointId, Flags, Data, Length, Complete, NULL) == STATUS_SUCCESS);
    FailWrite = TRUE;
    AllocationsLeft = 0;
    Deliver();
    AllocationsLeft = -1;
    FailWrite = FALSE;
    HOST_CHECK(Completed == 1 && !NT_SUCCESS(CompletedStatus));
    HOST_CHECK(Connection->References == References);
    HOST_CHECK(IsListEmpty(&Connection->PacketQueue) && IsListEmpty(&Connection->WfpInjectQueue));
    HOST_CHECK(Flags & WFP_SHIM_STREAM_SEND ? Connection->WfpSendFinHeld : Connection->WfpReceiveFinHeld);
    HOST_CHECK(LibTCPWfpInjectStream(Connection->WfpEndpointId, Flags, Data, Length, Complete, NULL) == STATUS_SUCCESS);
    Deliver();
    HOST_CHECK(Completed == 2 && CompletedStatus == STATUS_SUCCESS);
    HOST_CHECK(!Connection->WfpSendFinHeld && !Connection->WfpReceiveFinHeld);
    HOST_CHECK(Connection->References == 1 && Ends == 1);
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
}

static struct tcp_pcb *Open(PCONNECTION_ENDPOINT Connection, enum tcp_state State)
{
    struct tcp_pcb *Pcb = tcp_new();

    if (!Pcb)
        abort();
    memset(Connection, 0, sizeof(*Connection));
    Connection->References = 1;
    InitializeListHead(&Connection->PacketQueue);
    InitializeListHead(&Connection->WfpInjectQueue);
    Connection->SocketContext = Pcb;
    tcp_arg(Pcb, Connection);
    tcp_sent(Pcb, StreamSent);
    IP_ADDR4(&Pcb->local_ip, 127, 0, 0, 1);
    IP_ADDR4(&Pcb->remote_ip, 127, 0, 0, 2);
    Pcb->state = State;
    Pcb->tmr = tcp_ticks;
    if (State == TIME_WAIT)
        TCP_REG(&tcp_tw_pcbs, Pcb);
    else
        TCP_REG_ACTIVE(Pcb);
    Answer = WfpShimStreamBlock;
    Classified = RecvEvents = SendEvents = Ends = Completed = Poor = 0;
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
