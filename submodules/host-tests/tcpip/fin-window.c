/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The end of a stream waits for room in the window of the peer, and a reset stays inside of it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "tcp-core.h"

#define WINDOW 1000

static struct tcp_hdr Sent;
static u32_t Start, Edge, End;
static unsigned Ends, Beyond;

/* Counts the packets with the end of the stream, and what the peer has no room for */
err_t ip4_output_if(struct pbuf *Packet, const ip4_addr_t *Source, const ip4_addr_t *Destination,
                    u8_t Ttl, u8_t Tos, u8_t Protocol, struct netif *Netif)
{
    u32_t Last;

    memcpy(&Sent, Packet->payload, TCP_HLEN);
    Last = lwip_ntohl(Sent.seqno) + Packet->tot_len - TCPH_HDRLEN_BYTES(&Sent);
    if (TCPH_FLAGS(&Sent) & TCP_FIN)
        Ends++, Last++;
    if (Start)
    {
        Beyond += TCP_SEQ_GT(Last, Edge);
        End = TCP_SEQ_GT(Last, End) ? Last : End;
    }
    return ERR_OK;
}

static void Answer(u8_t Flags, u32_t Ack, u16_t Window)
{
    struct pbuf *Packet = pbuf_alloc(PBUF_RAW, TCP_HLEN, PBUF_RAM);
    struct tcp_hdr *Header;

    if (!Packet)
        abort();
    Edge = Ack + Window;
    Header = Packet->payload;
    memset(Header, 0, TCP_HLEN);
    Header->src = Sent.dest;
    Header->dest = Sent.src;
    Header->seqno = lwip_htonl(Flags & TCP_SYN ? 0 : 1);
    Header->ackno = lwip_htonl(Ack);
    Header->wnd = lwip_htons(Window);
    TCPH_HDRLEN_FLAGS_SET(Header, 5, Flags);
    Header->chksum = ip_chksum_pseudo(Packet, IP_PROTO_TCP, Packet->tot_len, ip_current_src_addr(), ip_current_dest_addr());
    tcp_input(Packet, &Link);
}

static struct tcp_pcb *Connect(PCONNECTION_ENDPOINT Endpoint)
{
    struct tcp_pcb *Pcb = tcp_new();

    if (!Pcb)
        abort();
    Start = 0;
    tcp_arg(Pcb, Endpoint);
    Pcb->local_ip = *ip_current_dest_addr();
    HOST_CHECK(tcp_connect(Pcb, ip_current_src_addr(), 9, NULL) == ERR_OK);
    Start = End = lwip_ntohl(Sent.seqno) + 1;
    Answer(TCP_SYN | TCP_ACK, Start, WINDOW);
    HOST_CHECK(Pcb->state == ESTABLISHED);
    Pcb->cwnd = 0xffff;
    tcp_nagle_disable(Pcb);
    Ends = Beyond = 0;
    return Pcb;
}

static void Write(struct tcp_pcb *Pcb, u16_t Length)
{
    static const char Data[4 * WINDOW];

    HOST_CHECK(tcp_write(Pcb, Data, Length, TCP_WRITE_FLAG_COPY) == ERR_OK);
    HOST_CHECK(tcp_output(Pcb) == ERR_OK);
}

static void Finish(struct tcp_pcb *Pcb, u32_t Length)
{
    HOST_CHECK(Ends == 1);
    HOST_CHECK(End == Start + Length + 1);
    HOST_CHECK(Beyond == 0);
    Answer(TCP_ACK, Start + Length + 1, WINDOW);
    HOST_CHECK(Pcb->state == FIN_WAIT_2);
    HOST_CHECK(!Pcb->unsent && !Pcb->unacked);
    tcp_abandon(Pcb, 0);
}

/* The peer takes its data out of the full window before or after this side ends the stream */
static void CheckBehindFullWindow(int AckFirst)
{
    CONNECTION_ENDPOINT Endpoint = {0};
    struct tcp_pcb *Pcb = Connect(&Endpoint);

    Write(Pcb, WINDOW);
    HOST_CHECK(End == Start + WINDOW);
    if (AckFirst)
        Answer(TCP_ACK, Start + WINDOW, 0);
    HOST_CHECK(tcp_shutdown(Pcb, 0, 1) == ERR_OK);
    HOST_CHECK(Ends == 0);
    if (!AckFirst)
        Answer(TCP_ACK, Start + WINDOW, 0);
    HOST_CHECK(Ends == 0);
    Answer(TCP_ACK, Start + WINDOW, WINDOW);
    Finish(Pcb, WINDOW);
}

/* The end is behind data that waits, and the window has room for that data alone */
static void CheckWithLastData(void)
{
    CONNECTION_ENDPOINT Endpoint = {0};
    struct tcp_pcb *Pcb = Connect(&Endpoint);

    Write(Pcb, WINDOW);
    Write(Pcb, 100);
    HOST_CHECK(tcp_shutdown(Pcb, 0, 1) == ERR_OK);
    Answer(TCP_ACK, Start + WINDOW, 100);
    HOST_CHECK(End == Start + WINDOW + 100);
    HOST_CHECK(Ends == 0);
    Answer(TCP_ACK, Start + WINDOW + 100, 0);
    HOST_CHECK(Ends == 0);
    Answer(TCP_ACK, Start + WINDOW + 100, 1);
    Finish(Pcb, WINDOW + 100);
}

/* The end goes with the data if there is room for both */
static void CheckWithRoom(void)
{
    CONNECTION_ENDPOINT Endpoint = {0};
    struct tcp_pcb *Pcb = Connect(&Endpoint);

    Write(Pcb, WINDOW);
    Write(Pcb, 100);
    HOST_CHECK(tcp_shutdown(Pcb, 0, 1) == ERR_OK);
    Answer(TCP_ACK, Start + WINDOW, 101);
    Finish(Pcb, WINDOW + 100);
}

/* The window has room for a part of the last data only. The end must not come with that part */
static void CheckPartOfLastData(void)
{
    CONNECTION_ENDPOINT Endpoint = {0};
    struct tcp_pcb *Pcb = Connect(&Endpoint);
    unsigned Tick;

    Write(Pcb, WINDOW);
    Write(Pcb, 100);
    HOST_CHECK(tcp_shutdown(Pcb, 0, 1) == ERR_OK);
    Answer(TCP_ACK, Start + WINDOW, 40);
    HOST_CHECK(End == Start + WINDOW && Ends == 0);
    for (Tick = 0; Tick < 3; Tick++)
        tcp_slowtmr();
    HOST_CHECK(End == Start + WINDOW + 40);
    HOST_CHECK(Ends == 0);
    Ends = 0;
    Answer(TCP_ACK, Start + WINDOW + 40, WINDOW);
    Finish(Pcb, WINDOW + 100);
}

/* The news of the room got lost: the peer is asked, and may take the end with the question */
static void CheckLostUpdate(int Takes)
{
    CONNECTION_ENDPOINT Endpoint = {0};
    struct tcp_pcb *Pcb = Connect(&Endpoint);
    unsigned Tick;

    Write(Pcb, WINDOW);
    Answer(TCP_ACK, Start + WINDOW, 0);
    HOST_CHECK(tcp_shutdown(Pcb, 0, 1) == ERR_OK);
    HOST_CHECK(Ends == 0);
    for (Tick = 0; Tick < 3; Tick++)
        tcp_slowtmr();
    HOST_CHECK(Ends == 1 && Beyond == 1);
    Beyond = 0;
    if (!Takes)
    {
        Ends = 0;
        Answer(TCP_ACK, Start + WINDOW, WINDOW);
    }
    Finish(Pcb, WINDOW);
}

/* A peer with a full window believes a reset only at the edge of it. One byte is behind the edge if the peer was asked for room */
static void CheckReset(int Asked)
{
    CONNECTION_ENDPOINT Endpoint = {0};
    struct tcp_pcb *Pcb = Connect(&Endpoint);
    unsigned Tick;

    Write(Pcb, WINDOW);
    Answer(TCP_ACK, Start + WINDOW, 0);
    Write(Pcb, 10);
    for (Tick = 0; Asked && Tick < 3; Tick++)
        tcp_slowtmr();
    HOST_CHECK(End == Start + WINDOW + !!Asked);
    tcp_abort(Pcb);
    HOST_CHECK(TCPH_FLAGS(&Sent) & TCP_RST);
    HOST_CHECK(lwip_ntohl(Sent.seqno) == Edge);
}

int main(void)
{
    mem_init();
    memp_init();
    tcp_init();
    Link.flags = NETIF_FLAG_UP | NETIF_FLAG_LINK_UP;
    Link.mtu = 1500;
    ip_data.current_netif = ip_data.current_input_netif = &Link;
    IP_ADDR4(ip_current_src_addr(), 127, 0, 0, 2);
    IP_ADDR4(ip_current_dest_addr(), 127, 0, 0, 1);

    CheckBehindFullWindow(0);
    CheckBehindFullWindow(1);
    CheckWithLastData();
    CheckWithRoom();
    CheckPartOfLastData();
    CheckLostUpdate(0);
    CheckLostUpdate(1);
    CheckReset(0);
    CheckReset(1);
    return HOST_CHECK_DONE();
}
