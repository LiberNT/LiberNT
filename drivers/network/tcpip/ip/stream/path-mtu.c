/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     TCP maximum segment size and path MTU updates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <icmp.h>
#include <lwip/priv/tcp_priv.h>
#include <lwip/tcpip.h>

static PNEIGHBOR_CACHE_ENTRY
StreamRoute(const struct tcp_pcb *Pcb)
{
    IP_ADDRESS Destination;
    ULONG Source;

    ASSERT(LibTCPCoreHeld());
    ASSERT(IP_IS_V4(&Pcb->remote_ip));
    AddrInitIPv4(&Destination, ip4_addr_get_u32(ip_2_ip4(&Pcb->remote_ip)));
    Source = ip4_addr_get_u32(ip_2_ip4(&Pcb->local_ip));
    return RouteTransportIPv4(&Destination, Source, IPPROTO_TCP, WH2N(Pcb->local_port), WH2N(Pcb->remote_port));
}

static ULONG
StreamMtu(const struct tcp_pcb *Pcb, ULONG Default)
{
    PNEIGHBOR_CACHE_ENTRY Hop = StreamRoute(Pcb);
    ULONG Mtu;

    if (!Hop)
        return Default;
    Mtu = PmtuQuery(Hop, ip4_addr_get_u32(ip_2_ip4(&Pcb->remote_ip)));
    NBDereferenceNeighbor(Hop);
    return Mtu;
}

static BOOLEAN
StreamUsesPath(const struct tcp_pcb *Pcb, PNEIGHBOR_CACHE_ENTRY Target)
{
    PNEIGHBOR_CACHE_ENTRY Hop = StreamRoute(Pcb);
    BOOLEAN Match;

    if (!Hop)
        return FALSE;
    Match = Hop->Interface == Target->Interface && Hop->Address.Address.IPv4Address == Target->Address.Address.IPv4Address;
    NBDereferenceNeighbor(Hop);
    return Match;
}

VOID
LibTCPConfirmV4(const struct tcp_pcb *Pcb, const struct pbuf *Buffer)
{
    ASSERT(LibTCPCoreHeld());
    ASSERT(Pcb && Buffer);
    if (IP_IS_V4(&Pcb->remote_ip) && Buffer->path_id)
        PathConfirmV4(ip4_addr_get_u32(ip_2_ip4(&Pcb->remote_ip)), Buffer->path_id);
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
        u16_t Header = TCPH_HDRLEN_BYTES(seg->tcphdr);
        u16_t split;

        ASSERT(Header >= TCP_HLEN);
        ASSERT(Header <= TCP_HLEN + TCP_MAX_OPTION_BYTES);
        if (Header < TCP_HLEN || Header - TCP_HLEN >= pcb->mss)
            break;
        split = (u16_t)(pcb->mss - (Header - TCP_HLEN));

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

static VOID
StreamReduceMss(PTCP_PCB pcb, u16_t mss)
{
    ASSERT(LibTCPCoreHeld());
    ASSERT(mss && mss < pcb->mss);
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

static
void
LibTCPApplyPathMtu(PNEIGHBOR_CACHE_ENTRY Hop, const ip4_addr_t *Destination)
{
    struct tcp_pcb *pcb;
    u16_t mss;

    mss = (u16_t)(PmtuQuery(Hop, ip4_addr_get_u32(Destination)) - IP_HLEN - TCP_HLEN);
    for (pcb = tcp_active_pcbs; pcb; pcb = pcb->next)
    {
        if (!IP_IS_V4(&pcb->remote_ip) || !ip4_addr_eq(ip_2_ip4(&pcb->remote_ip), Destination))
            continue;
        if (pcb->mss <= mss || !StreamUsesPath(pcb, Hop))
            continue;
        StreamReduceMss(pcb, mss);
    }
}

static const struct pbuf *
StreamPacket(const struct tcp_seg *Segment, ULONG Sequence)
{
    for (; Segment; Segment = Segment->next)
    {
        ULONG Start = lwip_ntohl(Segment->tcphdr->seqno);

        if (Sequence - Start < TCP_TCPLEN(Segment))
            return Segment->p;
    }
    return NULL;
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
    if (pcb)
    {
        const struct pbuf *Packet = StreamPacket(pcb->unacked, msg->Sequence);
        PNEIGHBOR_CACHE_ENTRY Hop;

        if (!Packet)
            Packet = StreamPacket(pcb->unsent, msg->Sequence);
        if (!Packet || !Packet->path_id)
            return;
        Hop = StreamRoute(pcb);
        if (!Hop)
            return;
        if (Hop->Interface == msg->Interface &&
            PmtuLower(Hop, ip4_addr_get_u32(&msg->Destination), msg->Mtu, Packet->path_id))
            LibTCPApplyPathMtu(Hop, &msg->Destination);
        NBDereferenceNeighbor(Hop);
    }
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

VOID
StreamSyncMtu(PTCP_PCB pcb)
{
    ULONG Mtu;
    u16_t mss;

    ASSERT(LibTCPCoreHeld());
    if (!IP_IS_V4(&pcb->remote_ip))
        return;
    Mtu = StreamMtu(pcb, 0);
    if (Mtu <= IP_HLEN + TCP_HLEN)
        return;
    mss = (u16_t)LWIP_MIN(pcb->base_mss ? pcb->base_mss : pcb->mss, Mtu - IP_HLEN - TCP_HLEN);
    if (mss < pcb->mss)
        StreamReduceMss(pcb, mss);
    else if (mss > pcb->mss)
        pcb->mss = mss;
}

u16_t
LibIP4PathMtu(const struct tcp_pcb *Pcb, struct netif *Netif)
{
    return (u16_t)StreamMtu(Pcb, Netif->mtu);
}
