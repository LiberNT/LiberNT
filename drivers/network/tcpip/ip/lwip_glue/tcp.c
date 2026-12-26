#include <debug.h>
#include <lwip/tcpip.h>
#include <lwip/prot/tcp.h>
#include <tags.h>

#include "lwip_glue.h"
#include "wfpreceive.h"
#include "wfpsend.h"
#include <lwip/priv/tcp_priv.h>
#include <address.h>

static void LibTCPPathMtuSync(PTCP_PCB pcb);
static void LibTCPReceiveFin(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb);
static void LibTCPAbortConnection(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb, NTSTATUS ReceiveStatus, err_t Error);

static
void
LibTCPConfirmPath(PTCP_PCB pcb)
{
    if (IP_IS_V4(&pcb->remote_ip))
        PathConfirmV4(ip4_addr_get_u32(ip_2_ip4(&pcb->remote_ip)));
    else
        LibIP6ConfirmPath(ip_2_ip6(&pcb->remote_ip));
}

static const char * const tcp_state_str[] = {
  "CLOSED",
  "LISTEN",
  "SYN_SENT",
  "SYN_RCVD",
  "ESTABLISHED",
  "FIN_WAIT_1",
  "FIN_WAIT_2",
  "CLOSE_WAIT",
  "CLOSING",
  "LAST_ACK",
  "TIME_WAIT"
};

/* lwIP raw API calls are serialized either by its core lock or by a callback on
 * the tcpip thread. Callers that hold the connection resource use callbacks to
 * preserve the core-lock/resource order; other synchronous calls use the core lock. */

extern KEVENT TerminationEvent;
extern NPAGED_LOOKASIDE_LIST QueueEntryLookasideList;

/* Required for ERR_T to NTSTATUS translation in receive error handling */
NTSTATUS TCPTranslateError(const err_t err);

void
LibTCPDumpPcb(PVOID SocketContext)
{
    struct tcp_pcb *pcb = (struct tcp_pcb*)SocketContext;
    char addr[IPADDR_STRLEN_MAX];

    DbgPrint("\tState: %s\n", tcp_state_str[pcb->state]);
    DbgPrint("\tRemote: (%s, %d)\n",
    ipaddr_ntoa_r(&pcb->remote_ip, addr, sizeof(addr)),
    pcb->remote_port);
}

static
void
LibTCPEmptyQueue(PCONNECTION_ENDPOINT Connection)
{
    PLIST_ENTRY Entry;
    PQUEUE_ENTRY qp = NULL;

    ReferenceObject(Connection);

    while (!IsListEmpty(&Connection->PacketQueue))
    {
        Entry = RemoveHeadList(&Connection->PacketQueue);
        qp = CONTAINING_RECORD(Entry, QUEUE_ENTRY, ListEntry);

        /* The caller is in serialized lwIP core context, so this is safe. */
        pbuf_free(qp->p);

        ExFreeToNPagedLookasideList(&QueueEntryLookasideList, qp);
    }

    DereferenceObject(Connection);
}

static
void
LibTCPEnqueuePacket(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb, struct pbuf *p, PQUEUE_ENTRY qp)
{
    qp->p = p;
    qp->Offset = 0;
    qp->Injected = FALSE;
    qp->Urgent = pcb->urg_in_data;
    qp->UrgentOffset = pcb->urg_offset;
    pcb->urg_in_data = 0;

    LockObject(Connection);
    InsertTailList(&Connection->PacketQueue, &qp->ListEntry);
    UnlockObject(Connection);
}

PQUEUE_ENTRY LibTCPDequeuePacket(PCONNECTION_ENDPOINT Connection)
{
    PLIST_ENTRY Entry;
    PQUEUE_ENTRY qp = NULL;

    if (IsListEmpty(&Connection->PacketQueue)) return NULL;

    Entry = RemoveHeadList(&Connection->PacketQueue);

    qp = CONTAINING_RECORD(Entry, QUEUE_ENTRY, ListEntry);

    return qp;
}

/* tcp_recved() takes a u16 count, so larger credits are fed in chunks */
static
void
LibTCPRecvedChunked(PTCP_PCB pcb, u32_t Length)
{
    while (pcb && Length > 0)
    {
        u16_t Chunk = (Length > 0xFFFF) ? 0xFFFF : (u16_t)Length;
        tcp_recved(pcb, Chunk);
        Length -= Chunk;
    }
}

/* The gate drops before the credit is drained: a producer racing in between either has its credit drained here or queues a new flush */
static
LONG
LibTCPRecvedDrainCredit(PCONNECTION_ENDPOINT Connection)
{
    InterlockedExchange(&Connection->CreditFlushQueued, 0);
    return InterlockedExchange(&Connection->PendingRecvCredit, 0);
}

static
void
LibTCPRecvedFlush(void *arg)
{
    PCONNECTION_ENDPOINT Connection = arg;
    LONG Credit;

    ASSERT(LibTCPCoreHeld());
    Credit = LibTCPRecvedDrainCredit(Connection);
    ASSERT(Credit >= 0);
    if (Credit > 0)
        LibTCPRecvedChunked((PTCP_PCB)Connection->SocketContext, (u32_t)Credit);

    DereferenceObject(Connection);
}

static
void
LibTCPRecved(PCONNECTION_ENDPOINT Connection, u32_t Length, const int safe)
{
    LONG Pending;

    if (safe)
    {
        LibTCPRecvedChunked((PTCP_PCB)Connection->SocketContext, Length);
        return;
    }

    /* An application receive must not wait for the core lock the lwIP thread holds while it takes in segments */
    ASSERT(Length <= MAXLONG);
    Pending = InterlockedExchangeAdd(&Connection->PendingRecvCredit, (LONG)Length);
    ASSERT(Pending >= 0);
    if (InterlockedCompareExchange(&Connection->CreditFlushQueued, 1, 0) != 0)
        return;

    ReferenceObject(Connection);
    if (tcpip_callback(LibTCPRecvedFlush, Connection) != ERR_OK)
    {
        /* With the window used up no more data arrives, so the credit has to reach lwIP now */
        LONG Credit = LibTCPRecvedDrainCredit(Connection);

        if (Credit > 0)
        {
            LOCK_TCPIP_CORE();
            LibTCPRecvedChunked((PTCP_PCB)Connection->SocketContext, (u32_t)Credit);
            UNLOCK_TCPIP_CORE();
        }

        DereferenceObject(Connection);
    }
}

VOID
LibTCPRecheckReceive(PCONNECTION_ENDPOINT Connection)
{
    LOCK_TCPIP_CORE();
    TCPRecvEventHandler(Connection);
    UNLOCK_TCPIP_CORE();
}

VOID
LibTCPRecheckSend(PCONNECTION_ENDPOINT Connection)
{
    PTCP_PCB pcb;

    LOCK_TCPIP_CORE();
    pcb = Connection->SocketContext;
    if (pcb && tcp_sndbuf(pcb))
        TCPSendEventHandler(Connection, tcp_sndbuf(pcb));
    UNLOCK_TCPIP_CORE();
}

NTSTATUS LibTCPGetDataFromConnectionQueue(PCONNECTION_ENDPOINT Connection, PMDL RecvMdl, UINT *Received, const int safe)
{
    PQUEUE_ENTRY qp;
    struct pbuf* p;
    NTSTATUS Status = STATUS_SUCCESS;
    UINT ReadLength, PayloadLength, Offset, Copied, Credit = 0;
    UINT RecvLen = MmGetMdlByteCount(RecvMdl);
    PUCHAR RecvBuffer;
    BOOLEAN AtMark, Injected;

    (*Received) = 0;

    LockObject(Connection);

    if (!IsListEmpty(&Connection->PacketQueue))
    {
        RecvBuffer = MmGetSystemAddressForMdlSafe(RecvMdl, NormalPagePriority);
        if (!RecvBuffer)
        {
            UnlockObject(Connection);
            return STATUS_INSUFFICIENT_RESOURCES;
        }

        while ((qp = LibTCPDequeuePacket(Connection)) != NULL)
        {
            p = qp->p;
            Injected = qp->Injected;

            /* Calculate the payload length first */
            PayloadLength = p->tot_len;
            PayloadLength -= qp->Offset;
            Offset = qp->Offset;

            /* Check if we're reading the whole buffer */
            ReadLength = MIN(PayloadLength, RecvLen);
            ASSERT(ReadLength != 0);
            AtMark = FALSE;

            if (qp->Urgent && qp->UrgentOffset >= Offset && qp->UrgentOffset - Offset < ReadLength)
            {
                if (qp->UrgentOffset == Offset)
                {
                    if (*Received != 0)
                    {
                        InsertHeadList(&Connection->PacketQueue, &qp->ListEntry);
                        break;
                    }
                    ReadLength = 1;
                    qp->Urgent = FALSE;
                    Status = STATUS_RECEIVE_EXPEDITED;
                }
                else
                {
                    ReadLength = qp->UrgentOffset - Offset;
                }
                AtMark = TRUE;
            }
            if (ReadLength != PayloadLength)
            {
                /* Save this one for later */
                qp->Offset += ReadLength;
                InsertHeadList(&Connection->PacketQueue, &qp->ListEntry);
                qp = NULL;
            }

            Copied = pbuf_copy_partial(p, RecvBuffer, ReadLength, Offset);
            ASSERT(Copied == ReadLength);

            /* Update trackers */
            RecvLen -= ReadLength;
            RecvBuffer += ReadLength;
            (*Received) += ReadLength;
            if (!Injected)
                Credit += ReadLength;

            if (qp != NULL)
            {
                /* Use this special pbuf free callback function because we're outside tcpip thread */
                pbuf_free_callback(qp->p);

                ExFreeToNPagedLookasideList(&QueueEntryLookasideList, qp);
            }
            else
            {
                /* If we get here, it means we've filled the buffer */
                ASSERT(RecvLen == 0 || AtMark);
            }

            ASSERT((*Received) != 0);
            if (Status != STATUS_RECEIVE_EXPEDITED)
                Status = STATUS_SUCCESS;

            if (!RecvLen || AtMark)
                break;
        }
    }
    else
    {
        if (Connection->ReceiveShutdown)
            Status = Connection->ReceiveShutdownStatus;
        else
            Status = STATUS_PENDING;
    }

    UnlockObject(Connection);

    ASSERT(Credit <= *Received);
    if (Credit != 0)
        LibTCPRecved(Connection, Credit, safe);

    return Status;
}

static
BOOLEAN
WaitForEventSafely(PRKEVENT Event)
{
    PVOID WaitObjects[] = {Event, &TerminationEvent};

    if (KeWaitForMultipleObjects(2,
                                 WaitObjects,
                                 WaitAny,
                                 Executive,
                                 KernelMode,
                                 FALSE,
                                 NULL,
                                 NULL) == STATUS_WAIT_0)
    {
        /* Signalled by the caller's event */
        return TRUE;
    }
    else /* if KeWaitForMultipleObjects() == STATUS_WAIT_1 */
    {
        /* Signalled by our termination event */
        return FALSE;
    }
}

void
LibTCPInitialRto(PTCP_PCB pcb)
{
    PCONNECTION_ENDPOINT Connection;
    ULONG InitialRto, Rtt, Attempts;

    C_ASSERT((MAXUSHORT + TCP_SLOW_INTERVAL - 1) / TCP_SLOW_INTERVAL <= MAXSHORT);
    C_ASSERT(TCP_SYNMAXRTX < MAXUCHAR);
    C_ASSERT(TCP_MAXRTX < MAXUCHAR);
    ASSERT(LibTCPCoreHeld());
    ASSERT(pcb != NULL);
    ASSERT(pcb->state == CLOSED || pcb->state == SYN_RCVD);
    Connection = pcb->callback_arg;
    if (!Connection)
        return;

    InitialRto = ReadULongAcquire(&Connection->InitialRto);
    Rtt = InitialRto & MAXUSHORT;
    Attempts = InitialRto >> 16;
    if (Rtt && !Attempts)
        Attempts = (pcb->state == SYN_RCVD ? TCP_MAXRTX : TCP_SYNMAXRTX) + 1;
    ASSERT(Attempts <= MAXUCHAR);
    pcb->rto = Rtt ? (s16_t)((Rtt + TCP_SLOW_INTERVAL - 1) / TCP_SLOW_INTERVAL) : pcb->sv;
    pcb->syn_attempts = (u8_t)Attempts;
    ASSERT(pcb->rto > 0);
}

void
LibTCPWfpEstablish(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb, BOOLEAN Outbound)
{
    WFP_SHIM_FLOW Flow;

    if (!WfpShimStreamActive())
        return;

    RtlZeroMemory(&Flow, sizeof(Flow));
    Flow.EndpointId = Connection->WfpEndpointId;
    Flow.Outbound = Outbound;
    Flow.Protocol = IPPROTO_TCP;
    Flow.LocalAddress = lwip_ntohl(ip4_addr_get_u32(ip_2_ip4(&pcb->local_ip)));
    Flow.RemoteAddress = lwip_ntohl(ip4_addr_get_u32(ip_2_ip4(&pcb->remote_ip)));
    Flow.LocalPort = pcb->local_port;
    Flow.RemotePort = pcb->remote_port;
    Flow.Loopback = (Flow.RemoteAddress >> 24) == IP_LOOPBACKNET || Flow.RemoteAddress == Flow.LocalAddress;
    Flow.InterfaceType = Flow.Loopback ? IF_TYPE_SOFTWARE_LOOPBACK : IF_TYPE_ETHERNET_CSMACD;
    if (Connection->AddressFile)
        Flow.ProcessId = Connection->AddressFile->ProcessId;

    WfpShimEstablishFlow(&Flow);
}

err_t
LibTCPWfpInPacket(PTCP_PCB pcb, struct tcp_hdr *hdr)
{
    PCONNECTION_ENDPOINT Connection = pcb->callback_arg;
    struct netif *netif = ip_current_input_netif();
    PIP_INTERFACE Interface;
    WFP_SHIM_FLOW Flow;

    if (pcb->state != LISTEN || (TCPH_FLAGS(hdr) & (TCP_SYN | TCP_ACK)) != TCP_SYN ||
        ip_current_is_v6() || !Connection)
        return ERR_OK;

    RtlZeroMemory(&Flow, sizeof(Flow));
    Flow.EndpointId = Connection->WfpEndpointId;
    Flow.Protocol = IPPROTO_TCP;
    Flow.LocalAddress = lwip_ntohl(ip4_addr_get_u32(ip4_current_dest_addr()));
    Flow.RemoteAddress = lwip_ntohl(ip4_addr_get_u32(ip4_current_src_addr()));
    Flow.LocalPort = hdr->dest;
    Flow.RemotePort = hdr->src;
    Flow.Loopback = (Flow.RemoteAddress >> 24) == IP_LOOPBACKNET || Flow.RemoteAddress == Flow.LocalAddress;
    Flow.InterfaceType = Flow.Loopback ? IF_TYPE_SOFTWARE_LOOPBACK : IF_TYPE_ETHERNET_CSMACD;
    if (netif && (Interface = netif->state))
        Flow.InterfaceIndex = Interface->Index;
    if (Connection->AddressFile)
        Flow.ProcessId = Connection->AddressFile->ProcessId;

    return WfpShimAuthorizeConnection(&Flow) ? ERR_OK : ERR_ABRT;
}

static
NTSTATUS
LibTCPWfpActionStatus(WFP_SHIM_STREAM_ACTION Action)
{
    ASSERT(Action <= WfpShimStreamDrop);

    if (Action == WfpShimStreamDrop)
        return STATUS_CONNECTION_ABORTED;
    return Action == WfpShimStreamBlock ? STATUS_ACCESS_DENIED : STATUS_SUCCESS;
}

static
NTSTATUS
LibTCPWfpReceive(PCONNECTION_ENDPOINT Connection, struct pbuf *p)
{
    ULONG Flags = (p->flags & PBUF_FLAG_PUSH) ? WFP_SHIM_STREAM_PUSH : 0;
    WFP_SHIM_STREAM_ACTION Action;
    PVOID Buffer;

    if (!WfpShimStreamActive())
        return STATUS_SUCCESS;

    if (p->next == NULL)
    {
        Action = WfpShimClassifyStream(Connection->WfpEndpointId, Flags, p->payload, p->len);
        return LibTCPWfpActionStatus(Action);
    }

    Buffer = ExAllocatePoolWithTag(NonPagedPool, p->tot_len, PACKET_BUFFER_TAG);
    if (!Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;

    pbuf_copy_partial(p, Buffer, p->tot_len, 0);
    Action = WfpShimClassifyStream(Connection->WfpEndpointId, Flags, Buffer, p->tot_len);
    ExFreePoolWithTag(Buffer, PACKET_BUFFER_TAG);
    return LibTCPWfpActionStatus(Action);
}

typedef struct _TCP_WFP_INJECTION
{
    LIST_ENTRY Link;
    ULONG64 EndpointId;
    ULONG Flags;
    const UCHAR *Data;
    ULONG Length;
    ULONG Offset;
    PWFP_SHIM_COMPLETE Complete;
    PVOID Context;
} TCP_WFP_INJECTION, *PTCP_WFP_INJECTION;

static
void
LibTCPWfpCompleteInjection(PTCP_WFP_INJECTION Injection, NTSTATUS Status)
{
    PWFP_SHIM_COMPLETE Complete = Injection->Complete;
    PVOID Context = Injection->Context;

    ASSERT(Complete != NULL);
    ExFreePoolWithTag(Injection, PACKET_BUFFER_TAG);
    Complete(Context, Status);
}

VOID
LibTCPWfpFlushInjections(PCONNECTION_ENDPOINT Connection, NTSTATUS Status)
{
    PLIST_ENTRY Entry;

    ASSERT(!NT_SUCCESS(Status));

    while (!IsListEmpty(&Connection->WfpInjectQueue))
    {
        Entry = RemoveHeadList(&Connection->WfpInjectQueue);
        LibTCPWfpCompleteInjection(CONTAINING_RECORD(Entry, TCP_WFP_INJECTION, Link), Status);
    }
}

/* Injection is NULL when the FIN has only waited for the injections before it */
static
BOOLEAN
LibTCPWfpFinishSendDisconnect(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb, PTCP_WFP_INJECTION Injection)
{
    err_t Error;

    ASSERT(LibTCPCoreHeld());
    ASSERT(Connection->SocketContext == pcb);

    ASSERT(!Connection->WfpSendFinHeld || Connection->SendShutdown);
    ASSERT(Injection != NULL || Connection->WfpSendFinQueued);

    if (Connection->SendShutdown && !Connection->WfpSendFinHeld)
    {
        LibTCPWfpCompleteInjection(Injection, STATUS_SUCCESS);
        return TRUE;
    }

    Error = tcp_shutdown(pcb, FALSE, TRUE);
    ASSERT(Injection != NULL || Error == ERR_OK);
    if (Error != ERR_OK && Injection != NULL)
    {
        LibTCPWfpCompleteInjection(Injection, TCPTranslateError(Error));
        return TRUE;
    }

    Connection->SendShutdown = TRUE;
    Connection->WfpSendFinHeld = FALSE;
    Connection->WfpSendFinQueued = FALSE;
    if (Injection != NULL)
        LibTCPWfpCompleteInjection(Injection, STATUS_SUCCESS);
    if (LibTCPWfpDetachEnded(Connection, pcb))
        return FALSE;
    if (!Connection->ReceiveShutdown)
        return TRUE;

    /* The PCB is not ours anymore */
    Connection->SocketContext = NULL;
    tcp_arg(pcb, NULL);
    LibTCPWfpEndConnection(Connection, ERR_CLSD);
    return FALSE;
}

/* ERR_OK when nothing waits any more, ERR_INPROGRESS when something does,
 * ERR_CLSD when the connection let go of the PCB, ERR_ABRT when the PCB is freed */
static
err_t
LibTCPWfpDrainInjections(PCONNECTION_ENDPOINT Connection)
{
    PTCP_WFP_INJECTION Injection;
    PTCP_PCB pcb = NULL;
    BOOLEAN Wrote = FALSE;
    err_t Error;
    u16_t Chunk;

    ASSERT(LibTCPCoreHeld());

    while (!IsListEmpty(&Connection->WfpInjectQueue))
    {
        pcb = Connection->SocketContext;
        if (pcb == NULL)
        {
            LibTCPWfpFlushInjections(Connection, STATUS_CONNECTION_ABORTED);
            return ERR_CLSD;
        }

        Injection = CONTAINING_RECORD(Connection->WfpInjectQueue.Flink, TCP_WFP_INJECTION, Link);
        ASSERT(Injection->Flags & WFP_SHIM_STREAM_SEND);
        ASSERT(Injection->Offset <= Injection->Length);
        if (Injection->Offset < Injection->Length)
        {
            Chunk = (u16_t)min(min(Injection->Length - Injection->Offset, (ULONG)tcp_sndbuf(pcb)), 0xFFFF);
            if (Chunk == 0)
                break;

            Error = tcp_write(pcb, Injection->Data + Injection->Offset, Chunk, TCP_WRITE_FLAG_COPY);
            if (Error == ERR_MEM)
            {
                LibTCPRetrySend(pcb);
                break;
            }
            if (Error != ERR_OK)
            {
                RemoveEntryList(&Injection->Link);
                LibTCPWfpCompleteInjection(Injection, TCPTranslateError(Error));
                continue;
            }

            Injection->Offset += Chunk;
            Wrote = TRUE;
            continue;
        }

        RemoveEntryList(&Injection->Link);
        if (Injection->Flags & WFP_SHIM_STREAM_ABORT)
        {
            LibTCPWfpCompleteInjection(Injection, STATUS_SUCCESS);
            LibTCPAbortConnection(Connection, pcb, STATUS_CONNECTION_RESET, ERR_ABRT);
            return ERR_ABRT;
        }
        if (Injection->Flags & WFP_SHIM_STREAM_DISCONNECT)
        {
            if (!LibTCPWfpFinishSendDisconnect(Connection, pcb, Injection))
                return ERR_CLSD;
            continue;
        }
        LibTCPWfpCompleteInjection(Injection, STATUS_SUCCESS);
    }

    pcb = Connection->SocketContext;
    if (Wrote && pcb != NULL)
        tcp_output(pcb);

    if (pcb != NULL && Connection->WfpSendFinQueued && IsListEmpty(&Connection->WfpInjectQueue) &&
        !LibTCPWfpFinishSendDisconnect(Connection, pcb, NULL))
    {
        return ERR_CLSD;
    }

    if (pcb == NULL)
        return ERR_CLSD;

    return IsListEmpty(&Connection->WfpInjectQueue) ? ERR_OK : ERR_INPROGRESS;
}

static
void
LibTCPWfpInjectReceive(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb, PTCP_WFP_INJECTION Injection)
{
    NTSTATUS Status;

    ASSERT(LibTCPCoreHeld());
    ASSERT(Connection->SocketContext == pcb);
    ASSERT(pcb != NULL || Connection->WfpReceiveFinHeld);
    ASSERT(!(Injection->Flags & WFP_SHIM_STREAM_SEND));

    /* TODO: data injected after the end went through stays unread, the socket driver does not read past an end */
    Status = LibTCPWfpQueueReceive(Connection, Injection->Data, Injection->Length);
    if (!NT_SUCCESS(Status))
    {
        LibTCPWfpCompleteInjection(Injection, Status);
        return;
    }

    if (Injection->Flags & WFP_SHIM_STREAM_ABORT)
    {
        LibTCPWfpCompleteInjection(Injection, STATUS_SUCCESS);
        /* FIXME: an injected receive abort also resets the peer */
        LibTCPAbortConnection(Connection, pcb, STATUS_CONNECTION_RESET, ERR_ABRT);
        return;
    }

    if ((Injection->Flags & WFP_SHIM_STREAM_DISCONNECT) && !Connection->ReceiveShutdown)
        LibTCPReceiveFin(Connection, pcb);
    else
        TCPRecvEventHandler(Connection);

    LibTCPWfpCompleteInjection(Injection, STATUS_SUCCESS);
}

static
void
LibTCPWfpInjectCallback(void *arg)
{
    PTCP_WFP_INJECTION Injection = arg;
    PCONNECTION_ENDPOINT Connection;
    PTCP_PCB pcb;

    ASSERT(LibTCPCoreHeld());

    Connection = TCPReferenceWfpConnection(Injection->EndpointId);
    if (Connection == NULL)
    {
        LibTCPWfpCompleteInjection(Injection, STATUS_CONNECTION_ABORTED);
        return;
    }

    pcb = Connection->SocketContext;
    if (pcb == NULL && ((Injection->Flags & WFP_SHIM_STREAM_SEND) || !Connection->WfpReceiveFinHeld))
    {
        LibTCPWfpCompleteInjection(Injection, STATUS_CONNECTION_ABORTED);
    }
    else if (Injection->Flags & WFP_SHIM_STREAM_SEND)
    {
        InsertTailList(&Connection->WfpInjectQueue, &Injection->Link);
        if (LibTCPWfpDrainInjections(Connection) == ERR_OK)
        {
            pcb = Connection->SocketContext;
            TCPSendEventHandler(Connection, tcp_sndbuf(pcb));
        }
    }
    else
    {
        LibTCPWfpInjectReceive(Connection, pcb, Injection);
    }

    DereferenceObject(Connection);
}

NTSTATUS
NTAPI
LibTCPWfpInjectStream(
    _In_ ULONG64 EndpointId,
    _In_ ULONG StreamFlags,
    _In_reads_bytes_opt_(Length) const VOID *Data,
    _In_ ULONG Length,
    _In_ PWFP_SHIM_COMPLETE Complete,
    _In_ PVOID Context)
{
    PTCP_WFP_INJECTION Injection;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Data != NULL || Length == 0);
    ASSERT(Complete != NULL);

    Injection = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Injection), PACKET_BUFFER_TAG);
    if (Injection == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Injection, sizeof(*Injection));
    Injection->EndpointId = EndpointId;
    Injection->Flags = StreamFlags;
    Injection->Data = Data;
    Injection->Length = Length;
    Injection->Complete = Complete;
    Injection->Context = Context;

    if (tcpip_callback(LibTCPWfpInjectCallback, Injection) != ERR_OK)
    {
        ExFreePoolWithTag(Injection, PACKET_BUFFER_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    return STATUS_SUCCESS;
}

static
err_t
InternalSendEventHandler(void *arg, PTCP_PCB pcb, const u16_t space)
{
    PCONNECTION_ENDPOINT Connection = arg;
    err_t Error;

    /* Make sure the socket didn't get closed */
    if (!arg) return ERR_OK;

    LibTCPConfirmPath(pcb);
    Error = LibTCPWfpDrainInjections(arg);
    if (Error != ERR_OK)
        return Error == ERR_ABRT ? ERR_ABRT : ERR_OK;

    if (Connection->SocketContext != pcb)
    {
        TCPSendEventHandler(Connection, space);
        return ERR_OK;
    }

    /* A filter that drops the connection while waiting data goes out frees the PCB */
    ReferenceObject(Connection);
    TCPSendEventHandler(Connection, tcp_sndbuf(pcb));
    Error = Connection->SocketContext == pcb ? ERR_OK : ERR_ABRT;
    DereferenceObject(Connection);
    return Error;
}

static
void
LibTCPReceiveFin(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb)
{
    BOOLEAN FinSent;

    ASSERT(LibTCPCoreHeld());
    ASSERT(pcb != NULL || Connection->WfpReceiveFinHeld);
    ASSERT(Connection->SocketContext == pcb);

    /* Complete pending reads with 0 bytes to indicate a graceful closure,
     * but note that send is still possible in this state so we don't close the
     * whole socket here (by calling tcp_close()) as that would violate TCP specs
     */
    Connection->ReceiveShutdown = TRUE;
    Connection->ReceiveShutdownStatus = STATUS_SUCCESS;
    Connection->WfpReceiveFinHeld = FALSE;

    FinSent = Connection->SendShutdown && !Connection->WfpSendFinHeld;
    ASSERT(pcb != NULL || FinSent);

    /* If we already did a send shutdown, we're in TIME_WAIT so we can't use this PCB anymore */
    if (FinSent && pcb != NULL)
    {
        Connection->SocketContext = NULL;
        tcp_arg(pcb, NULL);
    }

    /* Indicate the graceful close event */
    TCPRecvEventHandler(Connection);

    /* If the PCB is gone, clean up the connection */
    if (FinSent)
        LibTCPWfpEndConnection(Connection, ERR_CLSD);
}

static
err_t
InternalRecvEventHandler(void *arg, PTCP_PCB pcb, struct pbuf *p, const err_t err)
{
    PCONNECTION_ENDPOINT Connection = arg;
    PQUEUE_ENTRY qp;
    NTSTATUS Status;

    /* Make sure the socket didn't get closed */
    if (!arg)
    {
        if (p)
            pbuf_free(p);

        return ERR_OK;
    }

    if (p)
    {
        LibTCPConfirmPath(pcb);

        /* A segment that is refused stays with the stack, which offers it again, so the stream filter must not have seen it */
        qp = ExAllocateFromNPagedLookasideList(&QueueEntryLookasideList);
        if (qp == NULL)
            return ERR_MEM;

        Status = LibTCPWfpReceive(Connection, p);
        if (!NT_SUCCESS(Status))
        {
            ExFreeToNPagedLookasideList(&QueueEntryLookasideList, qp);
            if (Status == STATUS_INSUFFICIENT_RESOURCES)
                return ERR_MEM;
            if (Status == STATUS_CONNECTION_ABORTED)
            {
                pbuf_free(p);
                LibTCPAbortConnection(Connection, pcb, STATUS_CONNECTION_RESET, ERR_RST);
                return ERR_ABRT;
            }

            tcp_recved(pcb, p->tot_len);
            pbuf_free(p);
            return ERR_OK;
        }

        LibTCPEnqueuePacket(Connection, pcb, p, qp);
        TCPRecvEventHandler(arg);
    }
    else if (err == ERR_OK)
    {
        Status = LibTCPWfpActionStatus(WfpShimClassifyStream(Connection->WfpEndpointId, WFP_SHIM_STREAM_DISCONNECT, NULL, 0));
        if (Status == STATUS_CONNECTION_ABORTED)
        {
            LibTCPAbortConnection(Connection, pcb, STATUS_CONNECTION_RESET, ERR_RST);
            return ERR_ABRT;
        }
        if (NT_SUCCESS(Status))
            LibTCPReceiveFin(Connection, pcb);
        else
            LibTCPWfpHoldReceiveFin(Connection, pcb);
    }

    return ERR_OK;
}

static
err_t
InternalPendingAcceptRecvEventHandler(void *arg,
                                      PTCP_PCB pcb,
                                      struct pbuf *p,
                                      const err_t err)
{
    PTCP_PENDING_ACCEPT Pending = arg;

    UNREFERENCED_PARAMETER(pcb);

    if (p)
        return ERR_MEM;

    if (Pending && err == ERR_OK)
        Pending->FinReceived = TRUE;

    return err;
}

static
void
InternalPendingAcceptErrorEventHandler(void *arg, const err_t err)
{
    PTCP_PENDING_ACCEPT Pending = arg;
    PCONNECTION_ENDPOINT Listener;

    UNREFERENCED_PARAMETER(err);

    if (!Pending)
        return;

    Listener = Pending->Listener;
    LockObject(Listener);
    RemoveEntryList(&Pending->Entry);
    UnlockObject(Listener);

    DereferenceObject(Listener);
    ExFreePoolWithTag(Pending, TCP_ACCEPT_TAG);
}

NTSTATUS
LibTCPDeferAcceptLocked(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb)
{
    PTCP_PENDING_ACCEPT Pending;

    ASSERT_TCPIP_OBJECT_LOCKED(Connection);

    Pending = ExAllocatePoolWithTag(NonPagedPool,
                                    sizeof(*Pending),
                                    TCP_ACCEPT_TAG);
    if (!Pending)
        return STATUS_NO_MEMORY;

    Pending->Listener = Connection;
    Pending->SocketContext = pcb;
    Pending->FinReceived = FALSE;
    ReferenceObject(Connection);
    InsertTailList(&Connection->PendingAccepts, &Pending->Entry);

    tcp_arg(pcb, Pending);
    tcp_recv(pcb, InternalPendingAcceptRecvEventHandler);
    tcp_sent(pcb, NULL);
    tcp_err(pcb, InternalPendingAcceptErrorEventHandler);
    tcp_backlog_delayed(pcb);

    return STATUS_PENDING;
}

static
void
LibTCPDrainPendingAcceptCallback(void *arg)
{
    PCONNECTION_ENDPOINT Connection = arg;
    PTCP_PENDING_ACCEPT Pending;
    PTCP_PCB pcb;
    PLIST_ENTRY Entry;
    NTSTATUS Status;

    LockObject(Connection);
    if (IsListEmpty(&Connection->PendingAccepts) ||
        IsListEmpty(&Connection->ListenRequest))
    {
        UnlockObject(Connection);
        return;
    }

    Entry = RemoveHeadList(&Connection->PendingAccepts);
    Pending = CONTAINING_RECORD(Entry, TCP_PENDING_ACCEPT, Entry);
    pcb = Pending->SocketContext;
    UnlockObject(Connection);

    Status = TCPAcceptEventHandler(Connection, pcb);
    if (Status == STATUS_SUCCESS)
    {
        tcp_backlog_accepted(pcb);
        if (Pending->FinReceived && pcb->callback_arg)
            InternalRecvEventHandler(pcb->callback_arg, pcb, NULL, ERR_OK);
    }
    else if (Status != STATUS_PENDING)
    {
        tcp_arg(pcb, NULL);
        tcp_recv(pcb, NULL);
        tcp_sent(pcb, NULL);
        tcp_err(pcb, NULL);
        tcp_abort(pcb);
    }

    DereferenceObject(Pending->Listener);
    ExFreePoolWithTag(Pending, TCP_ACCEPT_TAG);
}

void
LibTCPDrainPendingAccept(PCONNECTION_ENDPOINT Connection)
{
    (void)tcpip_callback_wait(LibTCPDrainPendingAcceptCallback, Connection);
}

/* This function MUST return an error value that is not ERR_ABRT or ERR_OK if the connection
 * is not accepted to avoid leaking the new PCB */
static
err_t
InternalAcceptEventHandler(void *arg, PTCP_PCB newpcb, const err_t err)
{
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(err);

    /* Make sure the socket didn't get closed */
    if (!arg)
        return ERR_CLSD;
    if (!newpcb)
        return ERR_MEM;

    Status = TCPAcceptEventHandler(arg, newpcb);

    if (NT_SUCCESS(Status))
        return ERR_OK;

    return ERR_MEM;
}

static
err_t
InternalConnectEventHandler(void *arg, PTCP_PCB pcb, const err_t err)
{
    /* Make sure the socket didn't get closed */
    if (!arg)
        return ERR_OK;

    if (err == ERR_OK)
        LibTCPWfpEstablish(arg, pcb, TRUE);

    TCPConnectEventHandler(arg, err);

    return ERR_OK;
}

static
void
InternalErrorEventHandler(void *arg, const err_t err)
{
    PCONNECTION_ENDPOINT Connection = arg;

    /* Make sure the socket didn't get closed */
    if (!arg || Connection->SocketContext == NULL) return;

    /* The PCB is dead now */
    Connection->SocketContext = NULL;
    Connection->WfpReceiveFinHeld = FALSE;
    LibTCPWfpFlushInjections(Connection, STATUS_CONNECTION_ABORTED);

    /* Give them one shot to receive the remaining data */
    Connection->ReceiveShutdown = TRUE;
    Connection->ReceiveShutdownStatus = (err == ERR_RST) ? STATUS_CONNECTION_RESET : TCPTranslateError(err);
    TCPRecvEventHandler(Connection);

    /* lwIP aborts a connection whose handshake timed out with ERR_ABRT */
    if (err == ERR_ABRT)
        TCPConnectEventHandler(Connection, ERR_TIMEOUT);

    /* Terminate the connection */
    LibTCPWfpEndConnection(Connection, err);
}

static
void
LibTCPSocketCallback(void *arg)
{
    struct lwip_callback_msg *msg = arg;

    ASSERT(msg);

    msg->Output.Socket.NewPcb = tcp_new_ip_type(IPADDR_TYPE_ANY);

    if (msg->Output.Socket.NewPcb)
    {
        tcp_arg(msg->Output.Socket.NewPcb, msg->Input.Socket.Arg);
        tcp_err(msg->Output.Socket.NewPcb, InternalErrorEventHandler);
    }
}

struct tcp_pcb *
LibTCPSocket(void *arg)
{
    struct lwip_callback_msg msg;

    msg.Input.Socket.Arg = arg;

    if (tcpip_callback_wait(LibTCPSocketCallback, &msg) != ERR_OK)
        return NULL;

    return msg.Output.Socket.NewPcb;
}

static
void
LibTCPFreeSocketCallback(void *arg)
{
    struct lwip_callback_msg *msg = arg;

    ASSERT(msg);

    /* Calling tcp_close will free it */
    tcp_close(msg->Input.FreeSocket.pcb);

    KeSetEvent(&msg->Event, IO_NO_INCREMENT, FALSE);
}

void LibTCPFreeSocket(PTCP_PCB pcb)
{
    struct lwip_callback_msg msg;

    KeInitializeEvent(&msg.Event, NotificationEvent, FALSE);
    msg.Input.FreeSocket.pcb = pcb;

    tcpip_callback_with_block(LibTCPFreeSocketCallback, &msg, 1);

    WaitForEventSafely(&msg.Event);
}


static
void
LibTCPBindCallback(void *arg)
{
    struct lwip_callback_msg *msg = arg;
    PTCP_PCB pcb = msg->Input.Bind.Connection->SocketContext;

    ASSERT(msg);

    if (!msg->Input.Bind.Connection->SocketContext)
    {
        msg->Output.Bind.Error = ERR_CLSD;
        goto done;
    }

    /* We're guaranteed that the local address is valid to bind at this point */
    pcb->so_options |= SOF_REUSEADDR;

    msg->Output.Bind.Error = tcp_bind(pcb,
                                      msg->Input.Bind.IpAddress,
                                      lwip_ntohs(msg->Input.Bind.Port));

done:
    KeSetEvent(&msg->Event, IO_NO_INCREMENT, FALSE);
}

err_t
LibTCPBind(PCONNECTION_ENDPOINT Connection, ip_addr_t *const ipaddr, const u16_t port)
{
    struct lwip_callback_msg msg;
    err_t ret;

    KeInitializeEvent(&msg.Event, NotificationEvent, FALSE);
    msg.Input.Bind.Connection = Connection;
    msg.Input.Bind.IpAddress = ipaddr;
    msg.Input.Bind.Port = port;

    if (tcpip_callback_with_block(LibTCPBindCallback, &msg, 1) != ERR_OK)
        return ERR_MEM;

    if (WaitForEventSafely(&msg.Event))
        ret = msg.Output.Bind.Error;
    else
        ret = ERR_CLSD;

    return ret;
}

static
void
LibTCPListenCallback(void *arg)
{
    struct lwip_callback_msg *msg = arg;
    u8_t backlog;

    ASSERT(msg);

    if (!msg->Input.Listen.Connection->SocketContext)
    {
        msg->Output.Listen.NewPcb = NULL;
        goto done;
    }

    /* lwIP stores the backlog in a u8_t. Saturate larger TDI values. */
    backlog = msg->Input.Listen.Backlog > 0xffU ?
              0xffU : (u8_t)msg->Input.Listen.Backlog;
    msg->Output.Listen.NewPcb =
        tcp_listen_with_backlog((PTCP_PCB)msg->Input.Listen.Connection->SocketContext,
                                backlog);

    if (msg->Output.Listen.NewPcb)
    {
        tcp_accept(msg->Output.Listen.NewPcb, InternalAcceptEventHandler);
    }

done:
    KeSetEvent(&msg->Event, IO_NO_INCREMENT, FALSE);
}

PTCP_PCB
LibTCPListen(PCONNECTION_ENDPOINT Connection, const UINT backlog)
{
    struct lwip_callback_msg msg;
    PTCP_PCB ret;

    KeInitializeEvent(&msg.Event, NotificationEvent, FALSE);
    msg.Input.Listen.Connection = Connection;
    msg.Input.Listen.Backlog = backlog;

    if (tcpip_callback_with_block(LibTCPListenCallback, &msg, 1) != ERR_OK)
        return NULL;

    if (WaitForEventSafely(&msg.Event))
        ret = msg.Output.Listen.NewPcb;
    else
        ret = NULL;

    return ret;
}

static
void
LibTCPSendCallback(void *arg)
{
    struct lwip_callback_msg *msg = arg;
    PTCP_PCB pcb = msg->Input.Send.Connection->SocketContext;
    ULONG SendLength;
    UCHAR SendFlags;
    BOOLEAN Urgent, NoDelay = TRUE;
    WFP_SHIM_STREAM_ACTION Action;

    ASSERT(msg);

    if (!msg->Input.Send.Connection->SocketContext)
    {
        msg->Output.Send.Error = ERR_CLSD;
        goto done;
    }

    if (msg->Input.Send.Connection->SendShutdown)
    {
        msg->Output.Send.Error = ERR_CLSD;
        goto done;
    }

    if (!IsListEmpty(&msg->Input.Send.Connection->WfpInjectQueue))
    {
        /* Injected stream data goes out before data the application sends after it */
        msg->Output.Send.Error = ERR_INPROGRESS;
        goto done;
    }

    SendFlags = TCP_WRITE_FLAG_COPY;
    SendLength = msg->Input.Send.DataLength;
    if (msg->Input.Send.Flags & TDI_SEND_EXPEDITED)
        SendFlags |= TCP_WRITE_FLAG_URG;
    if (tcp_sndbuf(pcb) == 0)
    {
        /* No buffer space so return pending */
        msg->Output.Send.Error = ERR_INPROGRESS;
        goto done;
    }
    else if (tcp_sndbuf(pcb) < SendLength)
    {
        /* We've got some room so let's send what we can */
        SendLength = tcp_sndbuf(pcb);

        /* Don't set the push flag */
        SendFlags |= TCP_WRITE_FLAG_MORE;
        SendFlags &= ~TCP_WRITE_FLAG_URG;
    }

    Action = WfpShimClassifyStream(msg->Input.Send.Connection->WfpEndpointId,
                                   WFP_SHIM_STREAM_SEND,
                                   msg->Input.Send.Data,
                                   SendLength);
    if (Action == WfpShimStreamDrop)
    {
        LibTCPAbortConnection(msg->Input.Send.Connection, pcb, STATUS_CONNECTION_ABORTED, ERR_ABRT);
        msg->Output.Send.Error = ERR_ABRT;
        goto done;
    }
    if (Action == WfpShimStreamBlock)
    {
        msg->Output.Send.Error = ERR_OK;
        msg->Output.Send.Information = SendLength;
        goto done;
    }

    LibTCPPathMtuSync(pcb);

    Urgent = (SendFlags & TCP_WRITE_FLAG_URG) != 0;
    if (Urgent)
    {
        NoDelay = tcp_nagle_disabled(pcb);
        tcp_nagle_disable(pcb);
        tcp_output(pcb);
    }

    msg->Output.Send.Error = tcp_write(pcb,
                                       msg->Input.Send.Data,
                                       SendLength,
                                       SendFlags);
    if (msg->Output.Send.Error == ERR_OK)
    {
        /* Queued successfully so try to send it */
        tcp_output((PTCP_PCB)msg->Input.Send.Connection->SocketContext);
        msg->Output.Send.Information = SendLength;
    }
    else if (msg->Output.Send.Error == ERR_MEM)
    {
        /* The queue is too long */
        LibTCPRetrySend(pcb);
        msg->Output.Send.Error = ERR_INPROGRESS;
    }

    if (Urgent && !NoDelay)
        tcp_nagle_enable(pcb);

done:
    return;
}

err_t
LibTCPSend(PCONNECTION_ENDPOINT Connection, void *const dataptr, const u32_t len, ULONG *sent, ULONG Flags, const int safe)
{
    err_t ret;
    struct lwip_callback_msg msg;

    msg.Input.Send.Connection = Connection;
    msg.Input.Send.Data = dataptr;
    msg.Input.Send.DataLength = len;
    msg.Input.Send.Flags = Flags;

    if (safe)
        LibTCPSendCallback(&msg);
    else if ((ret = tcpip_callback_wait(LibTCPSendCallback, &msg)) != ERR_OK)
    {
        *sent = 0;
        return ret;
    }

    ret = msg.Output.Send.Error;
    if (ret == ERR_OK)
        *sent = msg.Output.Send.Information;
    else
        *sent = 0;

    return ret;
}

static
void
LibTCPConnectCallback(void *arg)
{
    struct lwip_callback_msg *msg = arg;
    err_t Error;

    ASSERT(arg);

    if (!msg->Input.Connect.Connection->SocketContext)
    {
        msg->Output.Connect.Error = ERR_CLSD;
        goto done;
    }

    tcp_recv((PTCP_PCB)msg->Input.Connect.Connection->SocketContext, InternalRecvEventHandler);
    tcp_sent((PTCP_PCB)msg->Input.Connect.Connection->SocketContext, InternalSendEventHandler);

    Error = tcp_connect((PTCP_PCB)msg->Input.Connect.Connection->SocketContext,
                        msg->Input.Connect.IpAddress, lwip_ntohs(msg->Input.Connect.Port),
                        InternalConnectEventHandler);

    msg->Output.Connect.Error = Error == ERR_OK ? ERR_INPROGRESS : Error;

done:
    return;
}

err_t
LibTCPConnect(PCONNECTION_ENDPOINT Connection, ip_addr_t *const ipaddr, const u16_t port)
{
    struct lwip_callback_msg msg;
    err_t Error;

    msg.Input.Connect.Connection = Connection;
    msg.Input.Connect.IpAddress = ipaddr;
    msg.Input.Connect.Port = port;

    Error = tcpip_callback_wait(LibTCPConnectCallback, &msg);
    if (Error != ERR_OK)
        return Error;

    return msg.Output.Connect.Error;
}

static
void
LibTCPShutdownCallback(void *arg)
{
    struct lwip_callback_msg *msg = arg;
    PTCP_PCB pcb = msg->Input.Shutdown.Connection->SocketContext;
    WFP_SHIM_STREAM_ACTION Action = WfpShimStreamPermit;

    if (!msg->Input.Shutdown.Connection->SocketContext)
    {
        msg->Output.Shutdown.Error = ERR_CLSD;
        goto done;
    }

    /* LwIP makes the (questionable) assumption that SHUTDOWN_RDWR is equivalent to tcp_close().
     * This assumption holds even if the shutdown calls are done separately (even through multiple
     * WinSock shutdown() calls). This assumption means that lwIP has the right to deallocate our
     * PCB without telling us if we shutdown TX and RX. To avoid these problems, we'll clear the
     * socket context if we have called shutdown for TX and RX.
     */
    if (msg->Input.Shutdown.shut_tx && !msg->Input.Shutdown.Connection->SendShutdown)
    {
        Action = WfpShimClassifyStream(msg->Input.Shutdown.Connection->WfpEndpointId,
                                       WFP_SHIM_STREAM_SEND | WFP_SHIM_STREAM_DISCONNECT,
                                       NULL,
                                       0);
        if (Action == WfpShimStreamDrop)
        {
            LibTCPAbortConnection(msg->Input.Shutdown.Connection, pcb, STATUS_CONNECTION_ABORTED, ERR_ABRT);
            msg->Output.Shutdown.Error = ERR_ABRT;
            goto done;
        }
    }

    if (msg->Input.Shutdown.shut_rx && msg->Input.Shutdown.shut_tx)
        LibTCPRecvedChunked(pcb, (u32_t)LibTCPRecvedDrainCredit(msg->Input.Shutdown.Connection));

    /* A FIN that waits leaves the stream when a callout injects it or when the injections before it are out */
    if (msg->Input.Shutdown.shut_tx &&
        LibTCPWfpEndSend(msg->Input.Shutdown.Connection, pcb, Action == WfpShimStreamBlock, msg->Input.Shutdown.shut_rx != 0))
    {
        msg->Output.Shutdown.Error = ERR_OK;
    }
    else if (msg->Input.Shutdown.shut_rx != msg->Input.Shutdown.shut_tx) {
        if (msg->Input.Shutdown.shut_rx) {
            msg->Output.Shutdown.Error = tcp_shutdown(pcb, TRUE, FALSE);
        }
        if (msg->Input.Shutdown.shut_tx) {
            msg->Output.Shutdown.Error = tcp_shutdown(pcb, FALSE, TRUE);
        }
    }
    else if (msg->Input.Shutdown.shut_rx) {
        /* We received both RX and TX requests, which seems to mean closing connection from TDI.
         * So call tcp_close, otherwise we risk to be put in TCP_WAIT_* states, which makes further
         * attempts to close the socket to fail in this state.
         */
        tcp_arg(pcb, NULL);
        msg->Output.Shutdown.Error = tcp_close(pcb);
        if (msg->Output.Shutdown.Error)
            tcp_arg(pcb, msg->Input.Shutdown.Connection);
    }
    else {
        /* This case shouldn't happen */
        DbgPrint("Requested socket shutdown(0, 0) !\n");
    }

    if (!msg->Output.Shutdown.Error)
    {
        if (msg->Input.Shutdown.shut_rx)
        {
            msg->Input.Shutdown.Connection->ReceiveShutdown = TRUE;
            msg->Input.Shutdown.Connection->ReceiveShutdownStatus = STATUS_FILE_CLOSED;
            msg->Input.Shutdown.Connection->WfpReceiveFinHeld = FALSE;
        }

        if (msg->Input.Shutdown.shut_tx && !msg->Input.Shutdown.Connection->SendShutdown)
        {
            msg->Input.Shutdown.Connection->SendShutdown = TRUE;
            LibTCPWfpDetachEnded(msg->Input.Shutdown.Connection, pcb);
        }

        if (msg->Input.Shutdown.Connection->ReceiveShutdown &&
            msg->Input.Shutdown.Connection->SendShutdown &&
            !msg->Input.Shutdown.Connection->WfpSendFinHeld)
        {
            /* The PCB is not ours anymore, a close may even have freed it */
            msg->Input.Shutdown.Connection->SocketContext = NULL;
            if (!msg->Input.Shutdown.shut_rx || !msg->Input.Shutdown.shut_tx)
                tcp_arg(pcb, NULL);
            LibTCPWfpEndConnection(msg->Input.Shutdown.Connection, ERR_CLSD);
        }
    }

done:
    return;
}

err_t
LibTCPShutdown(PCONNECTION_ENDPOINT Connection, const int shut_rx, const int shut_tx)
{
    struct lwip_callback_msg msg;
    err_t Error;

    msg.Input.Shutdown.Connection = Connection;
    msg.Input.Shutdown.shut_rx = shut_rx;
    msg.Input.Shutdown.shut_tx = shut_tx;

    Error = tcpip_callback_wait(LibTCPShutdownCallback, &msg);
    if (Error != ERR_OK)
        return Error;

    return msg.Output.Shutdown.Error;
}

static
void
LibTCPAbortConnection(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb, NTSTATUS ReceiveStatus, err_t Error)
{
    ASSERT(LibTCPCoreHeld());
    ASSERT(pcb != NULL || Connection->WfpReceiveFinHeld);
    ASSERT(Connection->SocketContext == pcb);

    Connection->SocketContext = NULL;
    Connection->ReceiveShutdown = TRUE;
    Connection->ReceiveShutdownStatus = ReceiveStatus;
    Connection->SendShutdown = TRUE;
    if (pcb != NULL)
    {
        tcp_arg(pcb, NULL);
        tcp_abort(pcb);
    }

    LibTCPWfpEndConnection(Connection, Error);
}

static
void
LibTCPAbortCallback(void *arg)
{
    struct lwip_callback_msg *msg = arg;
    PCONNECTION_ENDPOINT Connection = msg->Input.Shutdown.Connection;
    PTCP_PCB pcb = Connection->SocketContext;

    if (!pcb)
    {
        msg->Output.Shutdown.Error = ERR_CLSD;
        return;
    }

    if (!Connection->SendShutdown && pcb->state == ESTABLISHED)
    {
        WfpShimClassifyStream(Connection->WfpEndpointId,
                              WFP_SHIM_STREAM_SEND | WFP_SHIM_STREAM_DISCONNECT,
                              NULL,
                              0);
    }

    LibTCPAbortConnection(Connection, pcb, STATUS_FILE_CLOSED, ERR_ABRT);
    msg->Output.Shutdown.Error = ERR_OK;
}

err_t
LibTCPAbort(PCONNECTION_ENDPOINT Connection)
{
    struct lwip_callback_msg msg;
    err_t Error;

    msg.Input.Shutdown.Connection = Connection;

    Error = tcpip_callback_wait(LibTCPAbortCallback, &msg);
    if (Error != ERR_OK)
        return Error;

    return msg.Output.Shutdown.Error;
}

static
void
LibTCPAbortPendingAccepts(PCONNECTION_ENDPOINT Connection)
{
    PTCP_PENDING_ACCEPT Pending;
    PTCP_PCB pcb;
    PLIST_ENTRY Entry;

    while (TRUE)
    {
        LockObject(Connection);
        if (IsListEmpty(&Connection->PendingAccepts))
        {
            UnlockObject(Connection);
            break;
        }

        Entry = RemoveHeadList(&Connection->PendingAccepts);
        Pending = CONTAINING_RECORD(Entry, TCP_PENDING_ACCEPT, Entry);
        pcb = Pending->SocketContext;
        UnlockObject(Connection);

        tcp_arg(pcb, NULL);
        tcp_recv(pcb, NULL);
        tcp_sent(pcb, NULL);
        tcp_err(pcb, NULL);
        tcp_abort(pcb);

        DereferenceObject(Pending->Listener);
        ExFreePoolWithTag(Pending, TCP_ACCEPT_TAG);
    }
}

static
void
LibTCPCloseCallback(void *arg)
{
    struct lwip_callback_msg *msg = arg;
    PTCP_PCB pcb = msg->Input.Close.Connection->SocketContext;
    WFP_SHIM_STREAM_ACTION Action = WfpShimStreamPermit;

    LibTCPAbortPendingAccepts(msg->Input.Close.Connection);

    /* Empty the queue even if we're already "closed" */
    LibTCPEmptyQueue(msg->Input.Close.Connection);

    /* Check if we've already been closed */
    if (msg->Input.Close.Connection->Closing)
    {
        msg->Output.Close.Error = ERR_OK;
        goto done;
    }

    /* Enter "closing" mode if we're doing a normal close */
    if (msg->Input.Close.Callback)
        msg->Input.Close.Connection->Closing = TRUE;

    /* Check if the PCB was already "closed" but the client doesn't know it yet */
    if (!msg->Input.Close.Connection->SocketContext)
    {
        msg->Output.Close.Error = ERR_OK;
        if (msg->Input.Close.Connection->WfpReceiveFinHeld)
            LibTCPWfpEndConnection(msg->Input.Close.Connection, ERR_CLSD);
        goto done;
    }

    if (!msg->Input.Close.Connection->SendShutdown && (pcb->state == ESTABLISHED || pcb->state == CLOSE_WAIT))
    {
        Action = WfpShimClassifyStream(msg->Input.Close.Connection->WfpEndpointId,
                                       WFP_SHIM_STREAM_SEND | WFP_SHIM_STREAM_DISCONNECT,
                                       NULL,
                                       0);
        if (Action == WfpShimStreamDrop)
        {
            /* Without a callback the endpoint goes on with another PCB, which only one that never connected does */
            ASSERT(msg->Input.Close.Callback);
            LibTCPAbortConnection(msg->Input.Close.Connection, pcb, STATUS_FILE_CLOSED, ERR_ABRT);
            msg->Output.Close.Error = ERR_OK;
            goto done;
        }
    }

    /* Data the program has read is not unread because its credit is still on the way */
    LibTCPRecvedChunked(pcb, (u32_t)LibTCPRecvedDrainCredit(msg->Input.Close.Connection));

    if (msg->Input.Close.Callback && LibTCPWfpEndSend(msg->Input.Close.Connection, pcb, Action == WfpShimStreamBlock, TRUE))
    {
        LibTCPWfpLinger(msg->Input.Close.Connection, pcb);
        msg->Output.Close.Error = ERR_OK;
        return;
    }

    /* Clear the PCB pointer and stop callbacks */
    msg->Input.Close.Connection->SocketContext = NULL;
    tcp_arg(pcb, NULL);
    LibTCPWfpFlushInjections(msg->Input.Close.Connection, STATUS_CONNECTION_ABORTED);

    /* This may generate additional callbacks but we don't care,
     * because they're too inconsistent to rely on */
    msg->Output.Close.Error = tcp_close(pcb);

    if (msg->Output.Close.Error)
    {
        /* Restore the PCB pointer */
        msg->Input.Close.Connection->SocketContext = pcb;
        msg->Input.Close.Connection->Closing = FALSE;
    }
    else if (msg->Input.Close.Callback)
    {
        LibTCPWfpEndConnection(msg->Input.Close.Connection, ERR_CLSD);
    }

done:
    return;
}

err_t
LibTCPClose(PCONNECTION_ENDPOINT Connection, const int safe, const int callback)
{
    struct lwip_callback_msg msg;
    err_t Error;

    msg.Input.Close.Connection = Connection;
    msg.Input.Close.Callback = callback;

    if (safe)
        LibTCPCloseCallback(&msg);
    else
    {
        Error = tcpip_callback_wait(LibTCPCloseCallback, &msg);
        if (Error != ERR_OK)
            return Error;
    }

    return msg.Output.Close.Error;
}

void
LibTCPAccept(PTCP_PCB pcb, struct tcp_pcb *listen_pcb, void *arg)
{
    ASSERT(arg);

    tcp_arg(pcb, NULL);
    tcp_recv(pcb, InternalRecvEventHandler);
    tcp_sent(pcb, InternalSendEventHandler);
    tcp_err(pcb, InternalErrorEventHandler);
    tcp_arg(pcb, arg);

    tcp_accepted(listen_pcb);
}

err_t
LibTCPGetHostName(PTCP_PCB pcb, ip_addr_t *const ipaddr, u16_t *const port)
{
    if (!pcb)
        return ERR_CLSD;

    *ipaddr = pcb->local_ip;
    *port = pcb->local_port;

    return ERR_OK;
}

err_t
LibTCPGetPeerName(PTCP_PCB pcb, ip_addr_t * const ipaddr, u16_t * const port)
{
    if (!pcb)
        return ERR_CLSD;

    *ipaddr = pcb->remote_ip;
    *port = pcb->remote_port;

    return ERR_OK;
}

void
LibTCPSetNoDelay(
    PTCP_PCB pcb,
    BOOLEAN Set)
{
    if (Set)
        pcb->flags |= TF_NODELAY;
    else
        pcb->flags &= ~TF_NODELAY;
}

void
LibTCPSetQosTos(
    PTCP_PCB pcb,
    UCHAR QosTos)
{
    pcb->tos = (u8_t)((pcb->tos & 3) | QosTos);
}

void
LibTCPSetKeepAlive(
    PTCP_PCB pcb,
    BOOLEAN Set)
{
    if (Set)
        pcb->so_options |= SOF_KEEPALIVE;
    else
        pcb->so_options &= ~SOF_KEEPALIVE;
}

void
LibTcpSetKeepAliveValues(
    PTCP_PCB pcb,
    u32_t KeepAliveTime,
    u32_t KeepAliveInterval
)
{
    pcb->keep_idle = KeepAliveTime;
    pcb->keep_intvl = KeepAliveInterval;
}

void
LibTcpSetKeepAliveCount(
    PTCP_PCB pcb,
    u32_t KeepAliveCount)
{
    pcb->keep_cnt = KeepAliveCount;
}

void
LibTCPGetStatistics(
    BOOLEAN Ip6,
    PLIBTCP_STATISTICS Statistics)
{
    struct tcp_pcb_listen *Listener;
    struct tcp_pcb *pcb;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    RtlZeroMemory(Statistics, sizeof(*Statistics));

    LOCK_TCPIP_CORE();
    /* FIXME: lwIP keeps one set of MIB-II counters for both address families */
    Statistics->ActiveOpens = lwip_stats.mib2.tcpactiveopens;
    Statistics->PassiveOpens = lwip_stats.mib2.tcppassiveopens;
    Statistics->AttemptFails = lwip_stats.mib2.tcpattemptfails;
    Statistics->EstablishedResets = lwip_stats.mib2.tcpestabresets;
    Statistics->InSegments = lwip_stats.mib2.tcpinsegs;
    Statistics->OutSegments = lwip_stats.mib2.tcpoutsegs;
    Statistics->RetransmittedSegments = lwip_stats.mib2.tcpretranssegs;
    Statistics->InErrors = lwip_stats.mib2.tcpinerrs;
    Statistics->OutResets = lwip_stats.mib2.tcpoutrsts;

    for (pcb = tcp_active_pcbs; pcb; pcb = pcb->next)
    {
        if (IP_IS_V6(&pcb->local_ip) != Ip6)
            continue;
        Statistics->Connections++;
        if (pcb->state == ESTABLISHED || pcb->state == CLOSE_WAIT)
            Statistics->CurrentEstablished++;
    }
    for (pcb = tcp_tw_pcbs; pcb; pcb = pcb->next)
    {
        if (IP_IS_V6(&pcb->local_ip) == Ip6)
            Statistics->Connections++;
    }
    for (Listener = tcp_listen_pcbs.listen_pcbs; Listener; Listener = Listener->next)
    {
        if (IP_IS_V6(&Listener->local_ip) == Ip6)
            Statistics->Connections++;
    }
    UNLOCK_TCPIP_CORE();

    ASSERT(Statistics->CurrentEstablished <= Statistics->Connections);
}

void
LibTCPGetSocketStatus(
    PTCP_PCB pcb,
    PULONG State)
{
    /* Translate state from enum tcp_state -> MIB_TCP_STATE */
    *State = pcb->state + 1;
}

struct lib_tcp_pmtu_msg
{
    PIP_INTERFACE Interface;
    ip4_addr_t Source;
    ip4_addr_t Destination;
    u16_t SourcePort;
    u16_t DestinationPort;
    u32_t Sequence;
    u32_t Mtu;
};

static
void
LibTCPResegment(PTCP_PCB pcb)
{
    struct tcp_seg *head, *seg;

    tcp_rexmit_rto_prepare(pcb);
    head = pcb->unsent;
    for (seg = head; seg; seg = seg->next)
    {
        u16_t split = (u16_t)(pcb->mss - (LWIP_TCP_OPT_LENGTH(seg->flags)));

        while (seg->len > split)
        {
            pcb->unsent = seg;
            if (tcp_split_unsent_seg(pcb, split) != ERR_OK)
                break;
        }
    }
    pcb->unsent = head;
    tcp_output(pcb);
}

static
void
LibTCPApplyPathMtu(PIP_INTERFACE Interface, const ip4_addr_t *Destination)
{
    struct tcp_pcb *pcb;
    u16_t mss;

    mss = (u16_t)(PmtuQuery(Interface, ip4_addr_get_u32(Destination), NULL) - IP_HLEN - TCP_HLEN);
    for (pcb = tcp_active_pcbs; pcb; pcb = pcb->next)
    {
        if (!IP_IS_V4(&pcb->remote_ip) || !ip4_addr_eq(ip_2_ip4(&pcb->remote_ip), Destination))
            continue;
        if (pcb->mss <= mss)
            continue;
        if (!pcb->base_mss)
            pcb->base_mss = pcb->mss;
        pcb->mss = mss;
        pcb->persist_backoff = 0;
        pcb->persist_cnt = 0;
        pcb->persist_probe = 0;
#if TCP_OVERSIZE
        pcb->unsent_oversize = 0;
#if TCP_OVERSIZE_DBGCHECK
        {
            struct tcp_seg *seg;

            for (seg = pcb->unsent; seg; seg = seg->next)
                seg->oversize_left = 0;
        }
#endif
#endif
        LibTCPResegment(pcb);
    }
}

static
void
LibTCPPathMtuCallback(void *arg)
{
    struct lib_tcp_pmtu_msg *msg = arg;
    struct tcp_pcb *pcb;

    for (pcb = tcp_active_pcbs; pcb; pcb = pcb->next)
    {
        if (IP_IS_V4(&pcb->local_ip) && ip4_addr_eq(ip_2_ip4(&pcb->local_ip), &msg->Source) &&
            ip4_addr_eq(ip_2_ip4(&pcb->remote_ip), &msg->Destination) &&
            pcb->local_port == msg->SourcePort && pcb->remote_port == msg->DestinationPort &&
            TCP_SEQ_GEQ(msg->Sequence, pcb->lastack) && TCP_SEQ_LT(msg->Sequence, pcb->snd_nxt))
            break;
    }
    if (pcb && PmtuLower(msg->Interface, ip4_addr_get_u32(&msg->Destination), msg->Mtu))
        LibTCPApplyPathMtu(msg->Interface, &msg->Destination);
}

VOID
LibTCPPathMtuExceeded(PIP_INTERFACE Interface, ULONG Source, ULONG Destination, USHORT SourcePort,
                      USHORT DestinationPort, ULONG Sequence, ULONG Mtu)
{
    struct lib_tcp_pmtu_msg msg;

    msg.Interface = Interface;
    ip4_addr_set_u32(&msg.Source, Source);
    ip4_addr_set_u32(&msg.Destination, Destination);
    msg.SourcePort = SourcePort;
    msg.DestinationPort = DestinationPort;
    msg.Sequence = Sequence;
    msg.Mtu = Mtu;
    (void)tcpip_callback_wait(LibTCPPathMtuCallback, &msg);
}

static
void
LibTCPPathMtuSync(PTCP_PCB pcb)
{
    ULONG Mtu;
    u16_t mss;

    if (!pcb->base_mss || !IP_IS_V4(&pcb->remote_ip))
        return;
    Mtu = PmtuForDestination(ip4_addr_get_u32(ip_2_ip4(&pcb->remote_ip)), 0);
    if (Mtu <= IP_HLEN + TCP_HLEN)
        return;
    mss = (u16_t)LWIP_MIN(pcb->base_mss, Mtu - IP_HLEN - TCP_HLEN);
    if (mss > pcb->mss)
        pcb->mss = mss;
}

u16_t
LibIP4PathMtu(const ip4_addr_t *Destination, struct netif *Netif)
{
    return (u16_t)PmtuForDestination(ip4_addr_get_u32(Destination), Netif->mtu);
}
