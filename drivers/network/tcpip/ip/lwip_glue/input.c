/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     lwIP input handoff and startup synchronization
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <lwip/tcpip.h>
#include <lwip/ip.h>

#ifdef LWIP_HOOK_TCPIP_MERGE_INPUT
#include <lwip/inet_chksum.h>
#include <lwip/priv/tcp_priv.h>
#include <lwip/priv/tcpip_priv.h>
#include <lwip/prot/ip4.h>
#include <lwip/stats.h>

/* Exclude the IP header without changing the owner or the packet on failure. */
static u16_t
InputTcpChecksum(const struct pbuf *Packet)
{
    const struct ip_hdr *Ip = Packet->payload;
    struct pbuf View = *Packet;
    ip4_addr_t Source, Destination;

    ASSERT(Packet->len >= IP_HLEN + TCP_HLEN);
    Source.addr = Ip->src.addr;
    Destination.addr = Ip->dest.addr;
    View.payload = (UCHAR *)View.payload + IP_HLEN;
    View.len -= IP_HLEN;
    View.tot_len -= IP_HLEN;
    return inet_chksum_pseudo(&View, IP_PROTO_TCP, View.tot_len, &Source, &Destination);
}

static BOOLEAN
InputSegmentValid(const struct pbuf *Packet)
{
    const struct ip_hdr *Ip = Packet->payload;
    const struct tcp_hdr *Tcp = (const struct tcp_hdr *)(Ip + 1);

    ASSERT(Packet->len > IP_HLEN + TCP_HLEN);
    ASSERT(!Packet->next);
    /* Only plain data, possibly ending in PSH. Reject all IP/TCP options,
     * ECN, reserved bits, fragments and padding before touching either pbuf. */
    return IPH_V(Ip) == 4 && IPH_HL_BYTES(Ip) == IP_HLEN && IPH_PROTO(Ip) == IP_PROTO_TCP &&
           !IPH_TOS(Ip) && !(lwip_ntohs(IPH_OFFSET(Ip)) & ~IP_DF) &&
           lwip_ntohs(IPH_LEN(Ip)) == Packet->len && !Tcp->urgp &&
           (lwip_ntohs(Tcp->_hdrlen_rsvd_flags) & ~TCP_PSH) == ((TCP_HLEN / 4) << 12 | TCP_ACK) &&
           !inet_chksum(Ip, IP_HLEN) && !InputTcpChecksum(Packet);
}

/* For a verified segment, the complement of the pseudo-header plus the
 * TCP header (including its checksum) is the payload sum. Append that
 * sum, adjusting byte parity, pseudo-header length and the PSH flag.
 * The receiver still verifies the complete joined packet in tcp_input. */
static u16_t
JoinedChecksum(const struct tcp_hdr *Tcp, u32_t DataLength, const struct pbuf *Next)
{
    const struct ip_hdr *Ip = Next->payload;
    const struct tcp_hdr *Tail = (const struct tcp_hdr *)(Ip + 1);
    ip4_addr_t Source = { Ip->src.addr }, Destination = { Ip->dest.addr };
    struct pbuf View = *Next;
    u16_t Payload;
    u32_t Sum;

    ASSERT(!Next->next && Next->len > IP_HLEN + TCP_HLEN);
    View.payload = (UCHAR *)View.payload + IP_HLEN;
    View.len = View.tot_len = TCP_HLEN;
    Payload = inet_chksum_pseudo(&View, IP_PROTO_TCP, Next->len - IP_HLEN, &Source, &Destination);
    if (DataLength & 1)
        Payload = (u16_t)((Payload << 8) | (Payload >> 8));
    Sum = (u16_t)~Tcp->chksum + Payload + lwip_htons(Next->len - IP_HLEN - TCP_HLEN);
    Sum += (u16_t)~Tcp->_hdrlen_rsvd_flags + Tail->_hdrlen_rsvd_flags;
    Sum = (Sum & 0xffff) + (Sum >> 16);
    Sum = (Sum & 0xffff) + (Sum >> 16);
    return (u16_t)~Sum;
}

/* Search a bounded prefix without changing the order of active flows.
 * A miss goes through normal IP and TCP processing in mailbox order. */
static BOOLEAN
JoinInputSegments(struct netif *Interface, struct pbuf *Head, struct pbuf *Next)
{
    const struct tcp_pcb *Pcb = tcp_active_pcbs;
    const struct ip_hdr *First = Head->payload, *Last = Next->payload;
    struct tcp_hdr *Tcp;
    const struct tcp_hdr *Tail;
    u32_t DataLength, Total;
    u16_t Checksum;
    u8_t Removed;
    unsigned Remaining = 8;

    ASSERT(LibTCPCoreHeld());
    if (Head->len <= IP_HLEN + TCP_HLEN || Next->len <= IP_HLEN + TCP_HLEN ||
        Head->ref != 1 || Next->ref != 1 || Next->next)
        return FALSE;
    Tcp = (struct tcp_hdr *)(First + 1);
    Tail = (const struct tcp_hdr *)(Last + 1);
    if (First->src.addr != Last->src.addr || First->dest.addr != Last->dest.addr ||
        Tcp->src != Tail->src || Tcp->dest != Tail->dest)
        return FALSE;
    for (; Pcb; Pcb = Pcb->next)
    {
        if (!Remaining)
            return FALSE;
        --Remaining;
        if (IP_IS_V4_VAL(Pcb->local_ip) && IP_IS_V4_VAL(Pcb->remote_ip) &&
            lwip_ntohs(Tcp->src) == Pcb->remote_port && lwip_ntohs(Tcp->dest) == Pcb->local_port &&
            First->src.addr == ip_2_ip4(&Pcb->remote_ip)->addr &&
            First->dest.addr == ip_2_ip4(&Pcb->local_ip)->addr &&
            (Pcb->netif_idx == NETIF_NO_INDEX || Pcb->netif_idx == netif_get_index(Interface)))
            break;
    }
    if (!Pcb || Pcb->state != ESTABLISHED || Pcb->unacked || Pcb->refused_data ||
        Pcb->urg_in_data || (Pcb->flags & TF_RXCLOSED))
        return FALSE;
#if TCP_QUEUE_OOSEQ
    if (Pcb->ooseq)
        return FALSE;
#endif
#if LWIP_TCP_PCB_NUM_EXT_ARGS
    for (unsigned i = 0; i < LWIP_TCP_PCB_NUM_EXT_ARGS; ++i)
        if (Pcb->ext_args[i].data || Pcb->ext_args[i].callbacks)
            return FALSE;
#endif
    DataLength = Head->tot_len - IP_HLEN - TCP_HLEN;
    Total = DataLength + Next->tot_len;
    if (Total > MAXUSHORT || Total - IP_HLEN - TCP_HLEN > Pcb->rcv_wnd ||
        lwip_ntohl(Tcp->seqno) != Pcb->rcv_nxt || lwip_ntohl(Tcp->ackno) != Pcb->lastack ||
        (TCPH_FLAGS(Tcp) & TCP_PSH) ||
        IPH_TTL(First) != IPH_TTL(Last) || IPH_OFFSET(First) != IPH_OFFSET(Last) ||
        Tcp->ackno != Tail->ackno || Tcp->wnd != Tail->wnd ||
        Pcb->rcv_nxt + DataLength != lwip_ntohl(Tail->seqno) || WfpShimStreamActive())
        return FALSE;

    /* Only an earlier successful join can have created a chain. Validate
     * each original checksum exactly once before discarding its header. */
    if ((!Head->next && !InputSegmentValid(Head)) || !InputSegmentValid(Next))
        return FALSE;
    Checksum = JoinedChecksum(Tcp, DataLength, Next);
    Removed = pbuf_remove_header(Next, IP_HLEN + TCP_HLEN);
    ASSERT(!Removed);
    if (Removed)
        return FALSE;
    Tcp->chksum = Checksum;
    Tcp->_hdrlen_rsvd_flags = Tail->_hdrlen_rsvd_flags;
    pbuf_cat(Head, Next);
    ASSERT(Head->tot_len == Total);
    return TRUE;
}

static VOID
FinishInputSegments(struct pbuf *Packet)
{
    struct ip_hdr *Ip = Packet->payload;

    ASSERT(LibTCPCoreHeld());
    ASSERT(Packet->next);
    ASSERT(Packet->len > IP_HLEN + TCP_HLEN);
    IPH_LEN_SET(Ip, lwip_htons(Packet->tot_len));
    IPH_CHKSUM_SET(Ip, 0);
    IPH_CHKSUM_SET(Ip, inet_chksum(Ip, IP_HLEN));
}
#endif

static err_t
ProcessInput(struct pbuf *Packet, struct netif *Interface)
{
    PIP_INTERFACE Owner = Interface->state;
    err_t Status;

    ASSERT(LibTCPCoreHeld());
#ifdef LWIP_HOOK_TCPIP_MERGE_INPUT
    if (Packet->next)
        FinishInputSegments(Packet);
#endif
    Status = ip_input(Packet, Interface);
    IPDereferenceInterface(Owner);
    return Status;
}

#ifdef LWIP_HOOK_TCPIP_APPEND_INPUT
/* The tail is writable only while queued. Consume unlinks it under the
 * same lock. Leave the existing mailbox semaphore counts unchanged and
 * never append across a callback, an interface change or a full ring. */
int
LibIPAppendInput(sys_mbox_t *Box, struct netif *Interface, struct pbuf *Packet, netif_input_fn Input)
{
    struct tcpip_msg *Last;
    KIRQL Irql;
    unsigned Queued;
    int Added = 0;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Interface && Packet);
    if (Input != ProcessInput)
        return 0;
    KeAcquireSpinLock(&Box->Lock, &Irql);
    ASSERT(Box->Tail < Box->Capacity);
    ASSERT(Box->Head < Box->Capacity);
    /* Keep at most one ring's worth of extra packets in a normal
     * mailbox. Once it backs up, revert to one packet per slot. */
    Queued = Box->Tail >= Box->Head ? Box->Tail - Box->Head : Box->Capacity - Box->Head + Box->Tail;
    if (Queued == 1 || (Queued && Queued <= Box->Capacity / LWIP_TCPIP_INPUT_BATCH))
    {
        Last = Box->Messages[Box->Tail ? Box->Tail - 1 : Box->Capacity - 1];
        ASSERT(Last);
        if (Last && Last->type == TCPIP_MSG_INPKT && Last->msg.inp.input_fn == Input &&
            Last->msg.inp.netif == Interface && Last->msg.inp.extra < RTL_NUMBER_OF(Last->msg.inp.pending))
        {
            Last->msg.inp.pending[Last->msg.inp.extra++] = Packet;
            Added = 1;
        }
    }
    KeReleaseSpinLock(&Box->Lock, Irql);
    return Added;
}
#endif

#ifdef LWIP_HOOK_TCPIP_MERGE_INPUT
int
LibIPMergeInput(struct tcpip_msg *Head, struct pbuf *Next)
{
    struct netif *Interface = Head->msg.inp.netif;

    ASSERT(LibTCPCoreHeld());
    ASSERT(Head->type == TCPIP_MSG_INPKT);
    ASSERT(Next);
    if (Head->msg.inp.input_fn != ProcessInput || !JoinInputSegments(Interface, Head->msg.inp.p, Next))
        return 0;

    /* ip_input accounts for the head and releases its interface reference. */
    MIB2_STATS_INC(mib2.ipinreceives);
    MIB2_STATS_INC(mib2.ipindelivers);
    MIB2_STATS_INC(mib2.tcpinsegs);
    IPDereferenceInterface(Interface->state);
    return 1;
}
#endif

VOID
LibIPInsertPacket(PVOID Context, const void *Data, u32_t Length)
{
    struct netif *Interface = Context;
    struct pbuf *Buffer;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (!Interface || !Data || !Length || Length > MAXUSHORT)
        return;

    Buffer = pbuf_alloc(PBUF_RAW, (u16_t)Length, PBUF_RAM);
    if (!Buffer)
        return;
#ifdef LWIP_HOOK_TCPIP_MERGE_INPUT
    /* A chain at ProcessInput must be the result of a successful join. */
    ASSERT(!Buffer->next);
    if (Buffer->next)
    {
        pbuf_free(Buffer);
        return;
    }
#endif
    if (pbuf_take(Buffer, Data, (u16_t)Length) == ERR_OK && IPReferenceInterface(Interface->state))
    {
        if (tcpip_inpkt(Buffer, Interface, ProcessInput) == ERR_OK)
            return;
        IPDereferenceInterface(Interface->state);
    }
    pbuf_free(Buffer);
}

static VOID
Ready(PVOID Context)
{
    LibIP6ConfigInit();
    KeSetEvent(Context, IO_NO_INCREMENT, FALSE);
}

NTSTATUS
LibIPInitialize(VOID)
{
    KEVENT Event;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeInitializeEvent(&Event, SynchronizationEvent, FALSE);
    tcpip_init(Ready, &Event);
    if (!NT_SUCCESS(LibWorkerStatus()))
        return LibWorkerStatus();
    return KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
}
