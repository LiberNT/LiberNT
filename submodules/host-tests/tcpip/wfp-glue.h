/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Run the stream sources and their filter code on the real lwIP core
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "drivers/network/tcpip/ip/precomp.h"
#include "drivers/network/tcpip/ip/stream/stream.h"
#include <lwip/priv/tcp_priv.h>
#include <hostrt.h>

NPAGED_LOOKASIDE_LIST QueueEntryLookasideList;
static WFP_SHIM_STREAM_ACTION Answer;
static int Classified, RecvEvents, SendEvents, Ends, Completed, AllocationsLeft = -1, PoolEmpty, Entries, Poor;
static unsigned Acquisitions;
static ULONG ClassifiedFlags;
static err_t EndError;
static NTSTATUS CompletedStatus;
static BOOLEAN StreamActive = TRUE;

#define IsLocked(c) ExIsResourceAcquiredExclusiveLite(&(c)->Resource)

#ifndef REAL_TCP_INPUT
struct tcp_pcb *tcp_input_pcb;
void tcp_trigger_input_pcb_close(void) { abort(); }
#endif

BOOLEAN LibTCPCoreHeld(void) { return TRUE; }
int MpTcpCoreHeld(void) { return TRUE; }
#ifndef REAL_STREAM_DATA
VOID LibTCPConfirmPath(PTCP_PCB Pcb) { }
#endif
VOID StreamSyncMtu(PTCP_PCB Pcb) { }
void LibTCPInitialRto(struct tcp_pcb *Pcb) { }
u16_t LibIP4PathMtu(const struct tcp_pcb *Pcb, struct netif *Interface) { return 0; }
void LibTCPConfirmV4(const struct tcp_pcb *Pcb, const struct pbuf *Packet) { }
u32_t sys_now(void) { return 0; }
ULONG Random(void) { return 1; }

static sys_prot_t Protected;
void sys_arch_protect(sys_prot_t *Level) { *Level = ++Protected; }
void sys_arch_unprotect(sys_prot_t Level) { HOST_CHECK(Level == Protected && Protected > 0); Protected--; }

struct netif *ip4_route(const ip4_addr_t *Address) { return NULL; }
struct netif *netif_get_by_index(u8_t Index) { return NULL; }
void tcp_timer_needed(void) { }
err_t ip4_output_if(struct pbuf *Packet, const ip4_addr_t *Source, const ip4_addr_t *Destination,
                    u8_t Ttl, u8_t Tos, u8_t Protocol, struct netif *Interface)
{
    return ERR_OK;
}

/* LockObject enters one critical region for each lock it takes */
VOID NTAPI KeEnterCriticalRegion(VOID) { Acquisitions++; }
VOID NTAPI KeLeaveCriticalRegion(VOID) { }

/* Only the TCP core gets its memory here */
void *WfpTestMalloc(size_t Size) { return Poor ? NULL : malloc(Size); }

static BOOLEAN Allowed(void)
{
    if (AllocationsLeft == 0)
        return FALSE;
    if (AllocationsLeft > 0)
        AllocationsLeft--;
    return TRUE;
}

static PVOID NTAPI AllocateEntry(POOL_TYPE Type, SIZE_T Size, ULONG Tag)
{
    if (!Allowed())
        return NULL;
    Entries++;
    return malloc(Size);
}

static VOID NTAPI FreeEntry(PVOID Entry)
{
    Entries--;
    free(Entry);
}

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag) { return PoolEmpty || !Allowed() ? NULL : malloc(Size); }
VOID NTAPI ExFreePoolWithTag(PVOID Pointer, ULONG Tag) { free(Pointer); }

BOOLEAN WfpShimStreamActive(VOID) { return StreamActive; }

WFP_SHIM_STREAM_ACTION WfpShimClassifyStream(ULONG64 EndpointId, ULONG Flags, const VOID *Data, ULONG Length)
{
    Classified++;
    ClassifiedFlags = Flags;
    return Answer;
}

VOID StreamDrainReadsLocked(PCONNECTION_ENDPOINT Connection)
{
    HOST_CHECK(IsLocked(Connection));
    RecvEvents++;
}

VOID TCPRecvEventHandler(PVOID Context)
{
    PCONNECTION_ENDPOINT Connection = Context;

    LockObject(Connection);
    StreamDrainReadsLocked(Connection);
    UnlockObject(Connection);
}

VOID TCPFinEventHandler(PVOID Context, err_t Error)
{
    PCONNECTION_ENDPOINT Connection = Context;

    HOST_CHECK(Connection->SocketContext == NULL);
    Ends++;
    EndError = Error;
}

NTSTATUS TCPTranslateError(INT8 Error) { return Error == ERR_OK ? STATUS_SUCCESS : STATUS_FILE_CLOSED; }

static PCONNECTION_ENDPOINT Current;
PCONNECTION_ENDPOINT TCPReferenceWfpConnection(ULONG64 EndpointId)
{
    ReferenceObject(Current);
    return Current;
}

static int SendWaiting;
static UCHAR WaitingData[100];
err_t TCPSendEventHandler(PVOID Context, u16_t Space)
{
    PCONNECTION_ENDPOINT Connection = Context;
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

static tcpip_callback_fn Posted;
static void *Argument;
static int FailPost, FailWrite, WritesBeforeFailure = -1;

err_t tcpip_try_callback(tcpip_callback_fn Callback, void *Context)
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
    tcpip_callback_fn Callback = Posted;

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
#include "drivers/network/tcpip/ip/lwip_glue/wfpreceive.c"
#include "drivers/network/tcpip/ip/lwip_glue/wfpsend.c"
#include "drivers/network/tcpip/ip/stream/filter.c"
#include "drivers/network/tcpip/ip/stream/inject.c"
#undef tcp_write

static VOID LastReference(PVOID Object) { HostFail("the last reference of connection %p is gone", Object); }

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
    int References = Connection->RefCount;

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
    HOST_CHECK(Connection->RefCount == References);
    HOST_CHECK(IsListEmpty(&Connection->PacketQueue) && IsListEmpty(&Connection->WfpInjectQueue));
    HOST_CHECK(Flags & WFP_SHIM_STREAM_SEND ? Connection->WfpSendFinHeld : Connection->WfpReceiveFinHeld);
    HOST_CHECK(LibTCPWfpInjectStream(Connection->WfpEndpointId, Flags, Data, Length, Complete, NULL) == STATUS_SUCCESS);
    Deliver();
    HOST_CHECK(Completed == 2 && CompletedStatus == STATUS_SUCCESS);
    HOST_CHECK(!Connection->WfpSendFinHeld && !Connection->WfpReceiveFinHeld);
    HOST_CHECK(Connection->RefCount == 1 && Ends == 1);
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
    Connection->RefCount = 1;
    Connection->Free = LastReference;
    ExInitializeResourceLite(&Connection->Resource);
    if (!QueueEntryLookasideList.L.Allocate)
        ExInitializeNPagedLookasideList(&QueueEntryLookasideList, AllocateEntry, FreeEntry, 0, sizeof(QUEUE_ENTRY), 0, 0);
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
