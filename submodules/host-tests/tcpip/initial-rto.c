/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check SYN and SYN-ACK response windows by advancing the actual TCP timer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <lwip/priv/tcp_priv.h>
#include "../hostwdk/include/hostcheck.h"

typedef uint32_t ULONG;
typedef struct tcp_pcb *PTCP_PCB;
typedef struct { ULONG InitialRto; } CONNECTION_ENDPOINT, *PCONNECTION_ENDPOINT;
#define MAXUCHAR UINT8_MAX
#define MAXUSHORT UINT16_MAX
#define MAXSHORT INT16_MAX
#define C_ASSERT(e) _Static_assert(e, #e)
#define ASSERT(e) LWIP_ASSERT(#e, e)
#define LibTCPCoreHeld() 1
#define ReadULongAcquire(p) (*(p))
#include "initial-rto.h"

unsigned int HostChecks, HostCheckFailures;
const ip_addr_t ip_addr_any = {0};
struct tcp_pcb *tcp_input_pcb;
static struct netif Interface;
static unsigned Sends, Aborts;
static u8_t Flags;

struct netif *ip4_route(const ip4_addr_t *Address)
{
    return &Interface;
}

struct netif *netif_get_by_index(u8_t Index)
{
    return NULL;
}

void tcp_trigger_input_pcb_close(void)
{
    abort();
}

void tcp_timer_needed(void)
{
}

err_t ip4_output_if(struct pbuf *Packet, const ip4_addr_t *Source, const ip4_addr_t *Destination,
                    u8_t Ttl, u8_t Tos, u8_t Protocol, struct netif *Netif)
{
    struct tcp_hdr *Header = Packet->payload;

    HOST_CHECK(Netif == &Interface);
    HOST_CHECK(Protocol == IP_PROTO_TCP);
    HOST_CHECK(TCPH_FLAGS(Header) == Flags);
    Sends++;
    return ERR_OK;
}

static void OnError(void *Context, err_t Error)
{
    HOST_CHECK(Error == ERR_ABRT);
    Aborts++;
}

static struct tcp_pcb *BeginHandshake(int Passive, PCONNECTION_ENDPOINT Endpoint)
{
    struct tcp_pcb *Pcb = tcp_new();
    err_t Result;

    HOST_CHECK(Pcb != NULL);
    if (!Pcb)
        return NULL;

    Sends = Aborts = 0;
    Flags = Passive ? TCP_SYN | TCP_ACK : TCP_SYN;
    tcp_arg(Pcb, Endpoint);
    tcp_err(Pcb, OnError);
    IP_ADDR4(&Pcb->local_ip, 127, 0, 0, 1);
    IP_ADDR4(&Pcb->remote_ip, 127, 0, 0, 2);
    Pcb->state = Passive ? SYN_RCVD : CLOSED;
    Result = tcp_enqueue_flags(Pcb, Flags);
    HOST_CHECK(Result == ERR_OK);
    if (Result != ERR_OK)
    {
        Pcb->state = CLOSED;
        tcp_abandon(Pcb, 0);
        return NULL;
    }
    Pcb->state = Passive ? SYN_RCVD : SYN_SENT;
    TCP_REG_ACTIVE(Pcb);
    Endpoint->InitialRto = 0;

    Result = tcp_output(Pcb);
    HOST_CHECK(Result == ERR_OK);
    HOST_CHECK(Pcb->unacked != NULL);
    if (Result != ERR_OK || !Pcb->unacked)
    {
        tcp_abandon(Pcb, 0);
        return NULL;
    }
    return Pcb;
}

static void CheckHandshake(int Passive, unsigned Rtt, unsigned Attempts, const unsigned *Windows, unsigned Count)
{
    CONNECTION_ENDPOINT Endpoint = {Rtt | (Attempts << 16)};
    struct tcp_pcb *Pcb = BeginHandshake(Passive, &Endpoint);
    unsigned Window, Tick;

    if (!Pcb)
        return;

    HOST_CHECK(Pcb->rto == Windows[0]);
    for (Window = 0; Window < Count; ++Window)
    {
        HOST_CHECK(Sends == Window + 1);
        HOST_CHECK(Pcb->nrtx == Window);
        HOST_CHECK(Pcb->rtime == 0);
        for (Tick = 1; Tick < Windows[Window]; ++Tick)
        {
            tcp_slowtmr();
            if (!tcp_active_pcbs || Sends != Window + 1)
            {
                HOST_CHECK_MSG(0, "%s RTT %u attempts %u window %u ended on tick %u of %u",
                               Passive ? "SYN-ACK" : "SYN", Rtt, Attempts, Window + 1, Tick, Windows[Window]);
                goto Cleanup;
            }
        }
        HOST_CHECK(Aborts == 0);
        tcp_slowtmr();
        if (Window + 1 < Count && !tcp_active_pcbs)
        {
            HOST_CHECK_MSG(0, "missing window %u of %u", Window + 2, Count);
            return;
        }
    }
    HOST_CHECK(tcp_active_pcbs == NULL);
    HOST_CHECK(Sends == Count);
    HOST_CHECK(Aborts == 1);

Cleanup:
    if (tcp_active_pcbs)
        tcp_abandon(tcp_active_pcbs, 0);
}

static void CheckStalledListener(int Busy)
{
    CONNECTION_ENDPOINT Endpoint = {600 | (4u << 16)};
    struct tcp_pcb *Pcb = BeginHandshake(1, &Endpoint);
    struct pbuf *Held = NULL;
    unsigned Tick;

    if (!Pcb)
        return;

    if (Busy)
    {
        Held = Pcb->unacked->p;
        pbuf_ref(Held);
    }
    else
    {
        Pcb->rtime = -1;
    }
    for (Tick = 0; Tick < TCP_SYN_RCVD_TIMEOUT / TCP_SLOW_INTERVAL; ++Tick)
        tcp_slowtmr();
    HOST_CHECK(tcp_active_pcbs != NULL);
    tcp_slowtmr();
    HOST_CHECK(tcp_active_pcbs == NULL);
    HOST_CHECK(Sends == 1);
    HOST_CHECK(Aborts == 1);
    if (Held)
        pbuf_free(Held);
    if (tcp_active_pcbs)
        tcp_abandon(tcp_active_pcbs, 0);
}

int main(void)
{
    static const unsigned One[] = {501};
    static const unsigned Client[] = {25, 25, 25, 25};
    static const unsigned Listener[] = {12, 120, 240, 480};
    static const unsigned DefaultClient[] = {60, 60, 60, 60, 1};
    static const unsigned DefaultListener[] = {60, 120, 221};
    static const unsigned ClientRttOnly[] = {25, 25, 25, 25, 25};
    static const unsigned AttemptsOnly[] = {60, 120, 240, 480};
    static const unsigned ListenerRttOnly[] = {501, 120, 240, 480, 960, 1920, 3840, 7680, 7680};

    mem_init();
    memp_init();
    CheckHandshake(0, 0, 0, DefaultClient, LWIP_ARRAYSIZE(DefaultClient));
    CheckHandshake(1, 0, 0, DefaultListener, LWIP_ARRAYSIZE(DefaultListener));
    CheckHandshake(0, 25001, 1, One, LWIP_ARRAYSIZE(One));
    CheckHandshake(1, 25001, 1, One, LWIP_ARRAYSIZE(One));
    CheckHandshake(0, 1201, 4, Client, LWIP_ARRAYSIZE(Client));
    CheckHandshake(1, 600, 4, Listener, LWIP_ARRAYSIZE(Listener));
    CheckHandshake(0, 1201, 0, ClientRttOnly, LWIP_ARRAYSIZE(ClientRttOnly));
    CheckHandshake(1, 25001, 0, ListenerRttOnly, LWIP_ARRAYSIZE(ListenerRttOnly));
    CheckHandshake(1, 0, 4, AttemptsOnly, LWIP_ARRAYSIZE(AttemptsOnly));
    CheckStalledListener(0);
    CheckStalledListener(1);
    return HOST_CHECK_DONE();
}
