/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the retries of a refused connection through complete TCP input and output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <lwip/priv/tcp_priv.h>
#include <lwip/inet_chksum.h>
#include "../hostwdk/include/hostcheck.h"

#include "stream/precomp.h"

#define RETRY_TICKS(Attempt) (500 / TCP_SLOW_INTERVAL + ((Attempt) == 1 ? 2 : 0))

unsigned int HostChecks, HostCheckFailures;

struct ip_globals ip_data;
const ip_addr_t ip_addr_any = {0};
static struct netif Link;
static struct tcp_hdr Sent;
static unsigned Sends, Connects, Errors;
static err_t LastError;

struct netif *ip4_route(const ip4_addr_t *Address)
{
    return &Link;
}

struct netif *netif_get_by_index(u8_t Index)
{
    return &Link;
}

u8_t ip4_addr_isbroadcast_u32(u32_t Address, const struct netif *Netif)
{
    return 0;
}

void tcp_timer_needed(void)
{
}

err_t ip4_output_if(struct pbuf *Packet, const ip4_addr_t *Source, const ip4_addr_t *Destination,
                    u8_t Ttl, u8_t Tos, u8_t Protocol, struct netif *Netif)
{
    memcpy(&Sent, Packet->payload, TCP_HLEN);
    Sends++;
    return ERR_OK;
}

static void OnError(void *Context, err_t Error)
{
    LastError = Error;
    Errors++;
}

static err_t OnConnected(void *Context, struct tcp_pcb *Pcb, err_t Error)
{
    HOST_CHECK(Error == ERR_OK);
    Connects++;
    return ERR_OK;
}

static void Answer(u8_t Flags, u32_t Ack)
{
    struct pbuf *Packet = pbuf_alloc(PBUF_RAW, TCP_HLEN, PBUF_RAM);
    struct tcp_hdr *Header;

    if (!Packet)
        abort();
    Header = Packet->payload;
    memset(Header, 0, TCP_HLEN);
    Header->src = Sent.dest;
    Header->dest = Sent.src;
    Header->ackno = lwip_htonl(Ack);
    Header->wnd = lwip_htons(8192);
    TCPH_HDRLEN_FLAGS_SET(Header, 5, Flags);
    Header->chksum = inet_chksum_pseudo(Packet, IP_PROTO_TCP, Packet->tot_len,
                                        ip_current_src_addr(), ip_current_dest_addr());
    tcp_input(Packet, &Link);
}

static struct tcp_pcb *Connect(PCONNECTION_ENDPOINT Endpoint)
{
    struct tcp_pcb *Pcb = tcp_new();

    if (!Pcb)
        abort();
    Sends = Connects = Errors = 0;
    LastError = ERR_OK;
    tcp_arg(Pcb, Endpoint);
    tcp_err(Pcb, OnError);
    Pcb->local_ip = *ip_current_dest_addr();
    HOST_CHECK(tcp_connect(Pcb, ip_current_src_addr(), 9, OnConnected) == ERR_OK);
    HOST_CHECK(Sends == 1);
    HOST_CHECK(TCPH_FLAGS(&Sent) == TCP_SYN);
    return Pcb;
}

static void WaitForRetry(unsigned Attempt)
{
    unsigned Tick;

    for (Tick = 1; Tick < RETRY_TICKS(Attempt); ++Tick)
        tcp_slowtmr();
    HOST_CHECK(Sends == Attempt);
    tcp_slowtmr();
    HOST_CHECK(Sends == Attempt + 1);
}

static void CheckRefused(unsigned Rtt, unsigned Limit, unsigned Attempts, unsigned AnswerDelay)
{
    CONNECTION_ENDPOINT Endpoint = {Rtt | (Limit << 16)};
    struct tcp_hdr First;
    unsigned Attempt, Tick;

    Connect(&Endpoint);
    First = Sent;
    for (Attempt = 1; Attempt <= Attempts; ++Attempt)
    {
        HOST_CHECK(Sent.src == First.src && Sent.seqno == First.seqno);
        HOST_CHECK(TCPH_FLAGS(&Sent) == TCP_SYN);
        for (Tick = 0; Tick < AnswerDelay; ++Tick)
            tcp_slowtmr();
        HOST_CHECK(Sends == Attempt);
        HOST_CHECK(Errors == 0);
        HOST_CHECK(tcp_active_pcbs != NULL);
        if (!tcp_active_pcbs)
            return;
        Answer(TCP_RST | TCP_ACK, lwip_ntohl(Sent.seqno) + 1);
        if (Attempt == Attempts)
            break;
        HOST_CHECK_MSG(Errors == 0, "RTT %u limit %u: refused after attempt %u of %u", Rtt, Limit, Attempt, Attempts);
        if (Errors)
            return;
        WaitForRetry(Attempt);
    }
    HOST_CHECK(Errors == 1);
    HOST_CHECK(LastError == ERR_RST);
    HOST_CHECK(tcp_active_pcbs == NULL);
    HOST_CHECK(Sends == Attempts);
    if (tcp_active_pcbs)
        tcp_abandon(tcp_active_pcbs, 0);
}

static void CheckLateListener(void)
{
    CONNECTION_ENDPOINT Endpoint = {0};
    struct tcp_pcb *Pcb = Connect(&Endpoint);

    Answer(TCP_RST | TCP_ACK, lwip_ntohl(Sent.seqno) + 1);
    HOST_CHECK(Errors == 0);
    if (Errors)
        return;
    WaitForRetry(1);
    Answer(TCP_SYN | TCP_ACK, lwip_ntohl(Sent.seqno) + 1);
    HOST_CHECK(Connects == 1);
    HOST_CHECK(Errors == 0);
    HOST_CHECK(Pcb->state == ESTABLISHED);
    tcp_abandon(Pcb, 0);
}

static void CheckAbandoned(void)
{
    CONNECTION_ENDPOINT Endpoint = {0};
    struct tcp_pcb *Pcb = Connect(&Endpoint);
    unsigned Tick;

    Answer(TCP_RST | TCP_ACK, lwip_ntohl(Sent.seqno) + 1);
    HOST_CHECK(Errors == 0);
    if (Errors)
        return;
    tcp_abandon(Pcb, 0);
    for (Tick = 0; Tick <= RETRY_TICKS(1); ++Tick)
        tcp_slowtmr();
    HOST_CHECK(Sends == 1);
    HOST_CHECK(tcp_active_pcbs == NULL);
}

static void CheckForeignReset(void)
{
    CONNECTION_ENDPOINT Endpoint = {0};
    struct tcp_pcb *Pcb = Connect(&Endpoint);
    unsigned Tick;

    Answer(TCP_RST | TCP_ACK, lwip_ntohl(Sent.seqno) + 2);
    HOST_CHECK(Errors == 0);
    for (Tick = 0; Tick < RETRY_TICKS(1); ++Tick)
        tcp_slowtmr();
    HOST_CHECK(Sends == 1);
    HOST_CHECK(Pcb->state == SYN_SENT);
    tcp_abandon(Pcb, 0);
}

int main(void)
{
    mem_init();
    memp_init();
    tcp_init();
    Link.flags = NETIF_FLAG_UP | NETIF_FLAG_LINK_UP;
    IP_ADDR4(ip_current_src_addr(), 127, 0, 0, 2);
    IP_ADDR4(ip_current_dest_addr(), 127, 0, 0, 1);

    /* Attempts measured on Windows 11 with SIO_TCP_INITIAL_RTO */
    CheckRefused(0, 0, 5, 0);
    CheckRefused(300, 0, 5, 0);
    CheckRefused(0, 1, 1, 0);
    CheckRefused(300, 3, 3, 0);
    CheckRefused(0, 2, 2, 0);
    CheckRefused(1000, 4, 4, 0);
    CheckRefused(0, 0, 5, 4);
    CheckLateListener();
    CheckAbandoned();
    CheckForeignReset();
    return HOST_CHECK_DONE();
}
