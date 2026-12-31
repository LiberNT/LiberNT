/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A connection that ends inside a callback of tcp_input leaves no received data behind
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wfp-glue.h"
#include <lwip/inet_chksum.h>
#include <lwip/ip.h>
#include <lwip/prot/tcp.h>

#define FIRST_SEQUENCE 5000
#define FIRST_ACK      9000
#define UNACKED        100

struct ip_globals ip_data;
static struct netif Netif;

err_t LibTCPWfpInPacket(struct tcp_pcb *Pcb, struct tcp_hdr *Header) { return ERR_OK; }

static struct tcp_pcb *Connect(PCONNECTION_ENDPOINT Connection)
{
    struct tcp_pcb *Pcb = Open(Connection, ESTABLISHED);

    tcp_recv(Pcb, StreamReceive);
    tcp_err(Pcb, StreamError);
    Pcb->local_port = 80;
    Pcb->remote_port = 1025;
    Pcb->rcv_nxt = Pcb->rcv_ann_right_edge = FIRST_SEQUENCE;
    Pcb->lastack = Pcb->snd_wl2 = FIRST_ACK;
    Pcb->snd_nxt = Pcb->snd_lbb = FIRST_ACK;
    Pcb->snd_wnd = Pcb->snd_wnd_max = 0xFFFF;
    Pcb->mss = 1000;
    if (tcp_write(Pcb, WaitingData, UNACKED, TCP_WRITE_FLAG_COPY) != ERR_OK)
        abort();
    /* As after tcp_output: the peer has it and has not acknowledged it */
    Pcb->unacked = Pcb->unsent;
    Pcb->unsent = NULL;
    Pcb->unsent_oversize = 0;
    Pcb->snd_nxt = FIRST_ACK + UNACKED;
    Answer = WfpShimStreamPermit;
    return Pcb;
}

/* Returns the packet with one reference of our own */
static struct pbuf *Arrive(u32_t Sequence, u32_t Ack, u8_t Flags, u16_t Length)
{
    struct pbuf *Packet = pbuf_alloc(PBUF_RAW, TCP_HLEN + Length, PBUF_RAM);
    struct tcp_hdr *Header;

    if (!Packet)
        abort();
    memset(Packet->payload, 0, Packet->len);
    Header = Packet->payload;
    Header->src = lwip_htons(1025);
    Header->dest = lwip_htons(80);
    Header->seqno = lwip_htonl(Sequence);
    Header->ackno = lwip_htonl(Ack);
    TCPH_HDRLEN_FLAGS_SET(Header, TCP_HLEN / 4, TCP_ACK | Flags);
    Header->wnd = lwip_htons(0xFFFF);
    for (unsigned i = 0; i < Length; ++i)
        ((UCHAR *)(Header + 1))[i] = (UCHAR)(Sequence + i);
    IP_ADDR4(&ip_data.current_iphdr_dest, 127, 0, 0, 1);
    IP_ADDR4(&ip_data.current_iphdr_src, 127, 0, 0, 2);
    Header->chksum = ip_chksum_pseudo(Packet, IP_PROTO_TCP, Packet->tot_len, ip_current_src_addr(), ip_current_dest_addr());
    ip_data.current_netif = ip_data.current_input_netif = &Netif;
    pbuf_ref(Packet);
    tcp_input(Packet, &Netif);
    return Packet;
}

static void Release(struct pbuf *Packet, int References)
{
    HOST_CHECK_MSG(Packet->ref == References, "%d references", Packet->ref);
    while (Packet->ref > 1)
        pbuf_free(Packet);
    pbuf_free(Packet);
}

static void Gone(PCONNECTION_ENDPOINT Connection)
{
    HOST_CHECK(Connection->SocketContext == NULL && Connection->RefCount == 1);
    HOST_CHECK(Ends == 1 && Entries == 0);
    HOST_CHECK(tcp_active_pcbs == NULL && tcp_tw_pcbs == NULL && tcp_input_pcb == NULL);
}

/* An acknowledgement makes room for a waiting send, and the filter drops the connection at that send */
static void DropAtSend(u16_t Length, u16_t Later)
{
    CONNECTION_ENDPOINT Connection;
    struct pbuf *Packet, *Early = NULL;

    Connect(&Connection);
    if (Later)
    {
        Early = Arrive(FIRST_SEQUENCE + Length, FIRST_ACK, 0, Later);
        HOST_CHECK(Early->ref == 2 && RecvEvents == 0 && Classified == 0);
    }
    Answer = WfpShimStreamDrop;
    SendWaiting = sizeof(WaitingData);
    Packet = Arrive(FIRST_SEQUENCE, FIRST_ACK + UNACKED, 0, Length);
    SendWaiting = 0;
    HOST_CHECK(SendEvents == 1 && RecvEvents == 0);
    HOST_CHECK(Classified == 1 && ClassifiedFlags == WFP_SHIM_STREAM_SEND);
    HOST_CHECK(EndError == ERR_ABRT);
    Gone(&Connection);
    Release(Packet, 1);
    if (Early)
        Release(Early, 1);
}

/* The filter drops the connection at the data itself: the receive callback has released it by then */
static void DropAtReceive(void)
{
    CONNECTION_ENDPOINT Connection;
    struct pbuf *Packet;

    Connect(&Connection);
    Answer = WfpShimStreamDrop;
    Packet = Arrive(FIRST_SEQUENCE, FIRST_ACK + UNACKED, 0, 10);
    HOST_CHECK(SendEvents == 1 && Classified == 1 && EndError == ERR_RST);
    Gone(&Connection);
    Release(Packet, 1);
}

/* Data that is passed on belongs to the connection */
static void Pass(void)
{
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Connect(&Connection);
    struct pbuf *Packet = Arrive(FIRST_SEQUENCE, FIRST_ACK + UNACKED, 0, 10);

    HOST_CHECK(SendEvents == 1 && RecvEvents == 1 && Ends == 0);
    HOST_CHECK(Queued(&Connection) == 10 && Packet->ref == 2);
    StreamAbort(&Connection, Pcb, STATUS_FILE_CLOSED);
    FreeReceived(&Connection);
    Gone(&Connection);
    Release(Packet, 1);
}

/* Data that found no memory is offered again with the next segment, and dropped then */
static void DropAtRetry(u16_t Length)
{
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Connect(&Connection);
    struct pbuf *First, *Second;

    AllocationsLeft = 0;
    First = Arrive(FIRST_SEQUENCE, FIRST_ACK + UNACKED, 0, 10);
    AllocationsLeft = -1;
    HOST_CHECK(Pcb->refused_data == First && First->ref == 2 && Classified == 0);
    Answer = WfpShimStreamDrop;
    Second = Arrive(FIRST_SEQUENCE + 10, FIRST_ACK + UNACKED, 0, Length);
    HOST_CHECK(Classified == 1 && RecvEvents == 0 && EndError == ERR_RST);
    Gone(&Connection);
    Release(First, 1);
    Release(Second, 1);
}

static void RecoverGap(void)
{
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Connect(&Connection);
    const u32_t Ack = FIRST_ACK + UNACKED;
    const unsigned Segment = 997;
    UCHAR Output[4 * 997];
    ULONG Offset = 0;
    PLIST_ENTRY Head = &Connection.PacketQueue;

    pbuf_free(Arrive(FIRST_SEQUENCE, Ack, 0, Segment));
    pbuf_free(Arrive(FIRST_SEQUENCE + 3 * Segment, Ack, 0, Segment));
    pbuf_free(Arrive(FIRST_SEQUENCE + 2 * Segment, Ack, 0, Segment));
    pbuf_free(Arrive(FIRST_SEQUENCE + 2 * Segment, Ack, 0, Segment));
    HOST_CHECK(Pcb->rcv_nxt == FIRST_SEQUENCE + Segment && Pcb->ooseq);
    HOST_CHECK(Queued(&Connection) == Segment);
    pbuf_free(Arrive(FIRST_SEQUENCE + Segment, Ack, 0, Segment));
    HOST_CHECK(Pcb->rcv_nxt == FIRST_SEQUENCE + sizeof(Output) && !Pcb->ooseq);
    pbuf_free(Arrive(FIRST_SEQUENCE + Segment, Ack, 0, Segment));
    HOST_CHECK(Queued(&Connection) == sizeof(Output));
    for (PLIST_ENTRY Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        PQUEUE_ENTRY Record = CONTAINING_RECORD(Link, QUEUE_ENTRY, ListEntry);
        ULONG Size = Record->p->tot_len;

        if (Size > sizeof(Output) - Offset)
            abort();
        HOST_CHECK(pbuf_copy_partial(Record->p, Output + Offset, Size, 0) == Size);
        Offset += Size;
    }
    HOST_CHECK(Offset == sizeof(Output));
    for (unsigned i = 0; i < Offset; ++i)
        HOST_CHECK(Output[i] == (UCHAR)(FIRST_SEQUENCE + i));
    StreamAbort(&Connection, Pcb, STATUS_FILE_CLOSED);
    FreeReceived(&Connection);
    Gone(&Connection);
}

int main(void)
{
    DropAtSend(0, 0);
    DropAtSend(10, 0);
    DropAtSend(10, 20);
    DropAtReceive();
    Pass();
    DropAtRetry(0);
    DropAtRetry(10);
    RecoverGap();
    return HOST_CHECK_DONE();
}
