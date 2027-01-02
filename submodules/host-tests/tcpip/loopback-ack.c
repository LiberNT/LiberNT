/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Data from a sender on this machine is acknowledged at once, however long the connection is busy
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "tcp-core.h"

#define SEGMENTS (TCP_QUICKACK_SEGMENTS + 24)
#define LENGTH   10

static struct tcp_hdr Sent;
static unsigned Packets;

err_t ip4_output_if(struct pbuf *Packet, const ip4_addr_t *Source, const ip4_addr_t *Destination,
                    u8_t Ttl, u8_t Tos, u8_t Protocol, struct netif *Netif)
{
    memcpy(&Sent, Packet->payload, TCP_HLEN);
    Packets++;
    return ERR_OK;
}

static err_t Take(void *Context, struct tcp_pcb *Pcb, struct pbuf *Packet, err_t Error)
{
    HOST_CHECK(Packet && Packet->tot_len == LENGTH && Error == ERR_OK);
    tcp_recved(Pcb, Packet->tot_len);
    pbuf_free(Packet);
    return ERR_OK;
}

static void Receive(u8_t Flags, u32_t Sequence, u32_t Ack, u16_t Length)
{
    struct pbuf *Packet = pbuf_alloc(PBUF_RAW, TCP_HLEN + Length, PBUF_RAM);
    struct tcp_hdr *Header;

    if (!Packet)
        abort();
    Header = Packet->payload;
    memset(Header, 0, TCP_HLEN + Length);
    Header->src = Sent.dest;
    Header->dest = Sent.src;
    Header->seqno = lwip_htonl(Sequence);
    Header->ackno = lwip_htonl(Ack);
    Header->wnd = lwip_htons(8192);
    TCPH_HDRLEN_FLAGS_SET(Header, 5, Flags);
    Header->chksum = ip_chksum_pseudo(Packet, IP_PROTO_TCP, Packet->tot_len, ip_current_src_addr(), ip_current_dest_addr());
    tcp_input(Packet, &Link);
}

static void Check(u8_t Network, u8_t LocalHost, int ImmediateAck)
{
    CONNECTION_ENDPOINT Endpoint = {0};
    struct tcp_pcb *Pcb = tcp_new();
    unsigned Segment, Before;
    u32_t Next;

    if (!Pcb)
        abort();
    IP_ADDR4(ip_current_src_addr(), Network, 0, 0, 1);
    IP_ADDR4(ip_current_dest_addr(), Network, 0, 0, LocalHost);
    tcp_arg(Pcb, &Endpoint);
    tcp_recv(Pcb, Take);
    Pcb->local_ip = *ip_current_dest_addr();
    HOST_CHECK(tcp_connect(Pcb, ip_current_src_addr(), 9, NULL) == ERR_OK);
    Next = lwip_ntohl(Sent.seqno) + 1;
    Receive(TCP_SYN | TCP_ACK, 0, Next, 0);
    HOST_CHECK(Pcb->state == ESTABLISHED);

    for (Segment = 0; Segment < SEGMENTS; Segment++)
    {
        Before = Packets;
        Receive(TCP_ACK | TCP_PSH, 1 + Segment * LENGTH, Next, LENGTH);
        HOST_CHECK(Pcb->rcv_nxt == 1 + (Segment + 1) * LENGTH);
        if (ImmediateAck || Segment < TCP_QUICKACK_SEGMENTS)
        {
            HOST_CHECK(Packets == Before + 1);
            HOST_CHECK(lwip_ntohl(Sent.ackno) == Pcb->rcv_nxt);
        }
        else
        {
            HOST_CHECK(Packets == Before + (Segment - TCP_QUICKACK_SEGMENTS) % 2);
        }
    }
    tcp_abandon(Pcb, 0);
}

int main(void)
{
    mem_init();
    memp_init();
    tcp_init();
    Link.flags = NETIF_FLAG_UP | NETIF_FLAG_LINK_UP;
    Link.mtu = 1500;
    ip_data.current_netif = ip_data.current_input_netif = &Link;

    Check(127, 1, 1);
    Check(127, 2, 1);
    Check(10, 1, 1);
    Check(10, 2, 0);
    return HOST_CHECK_DONE();
}
