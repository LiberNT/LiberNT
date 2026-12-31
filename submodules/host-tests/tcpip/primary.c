/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deliver packets between two real TCP control blocks with MPTCP enabled
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <openssl/sha.h>
#include <openssl/hmac.h>
#include <lwip/priv/tcp_priv.h>
#include <lwip/inet_chksum.h>
#include "mptcp.h"
#include "mptcp_tcp.h"
#include "../hostwdk/include/hostcheck.h"

unsigned int HostChecks, HostCheckFailures;

struct ip_globals ip_data;
const ip_addr_t ip_addr_any = {0};
static struct netif Link;
static struct tcp_pcb *Server;
static ip_addr_t Local, Remote;
static unsigned char Stream[256];
static unsigned Received, Closed, Connected, Accepts;
static int Refuse;

typedef struct
{
    ip_addr_t Source, Destination;
    u16_t Length;
    union
    {
        struct tcp_hdr Header;
        u8_t Bytes[1600];
    };
} FRAME;

static FRAME Frames[32];
static unsigned Count;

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

u32_t sys_now(void)
{
    return 1;
}

int MpTcpCoreHeld(void)
{
    return 1;
}

int MpTcpCanHash(void)
{
    return 1;
}

int MpRandom(uint8_t *Buffer, uint32_t Size)
{
    static unsigned Key;

    memset(Buffer, ++Key, Size);
    return 1;
}

void MpClear(void *Buffer, size_t Size)
{
    memset(Buffer, 0, Size);
}

int MpDigest(const uint8_t *Key, uint32_t KeySize, const uint8_t *Bytes, uint32_t Size, uint8_t *Hash)
{
    if (Key)
        return HMAC(EVP_sha256(), Key, (int)KeySize, Bytes, Size, Hash, NULL) != NULL;
    return SHA256(Bytes, Size, Hash) != NULL;
}

err_t ip4_output_if(struct pbuf *Packet, const ip4_addr_t *Source, const ip4_addr_t *Destination,
                    u8_t Ttl, u8_t Tos, u8_t Protocol, struct netif *Netif)
{
    FRAME *Frame;

    if (Count >= 32 || Packet->tot_len > sizeof(Frames[0].Bytes))
        abort();
    HOST_CHECK(Netif == &Link);
    HOST_CHECK(Protocol == IP_PROTO_TCP);
    HOST_CHECK(inet_chksum_pseudo(Packet, IP_PROTO_TCP, Packet->tot_len, Source, Destination) == 0);
    Frame = &Frames[Count++];
    Frame->Source = *Source;
    Frame->Destination = *Destination;
    Frame->Length = Packet->tot_len;
    HOST_CHECK(pbuf_copy_partial(Packet, Frame->Bytes, Frame->Length, 0) == Frame->Length);
    return ERR_OK;
}

static void Deliver(FRAME Frame, unsigned Split)
{
    struct pbuf *Packet, *Rest;
    struct tcp_hdr *Header;
    u16_t First = TCP_HLEN + Split;

    if (First > Frame.Length)
        abort();
    *ip_current_src_addr() = Frame.Source;
    *ip_current_dest_addr() = Frame.Destination;
    Packet = pbuf_alloc(PBUF_RAW, First, PBUF_RAM);
    if (!Packet)
        abort();
    memcpy(Packet->payload, Frame.Bytes, First);
    if (First < Frame.Length)
    {
        Rest = pbuf_alloc(PBUF_RAW, Frame.Length - First, PBUF_RAM);
        if (!Rest)
            abort();
        memcpy(Rest->payload, Frame.Bytes + First, Rest->len);
        pbuf_cat(Packet, Rest);
    }
    Header = Packet->payload;
    Header->chksum = 0;
    Header->chksum = inet_chksum_pseudo(Packet, IP_PROTO_TCP, Frame.Length, &Frame.Source, &Frame.Destination);
    Count = 0;
    tcp_input(Packet, &Link);
}

static MP_OPTION Find(const FRAME *Frame, u8_t Subtype, u8_t Size)
{
    MP_OPTION Option;
    u16_t Length = TCPH_HDRLEN_BYTES(&Frame->Header) - TCP_HLEN;
    int Found = MpFindOption(Frame->Bytes + TCP_HLEN, Length, NULL, Length, Subtype, &Option);

    HOST_CHECK(Found);
    HOST_CHECK(Option.Size == Size);
    return Option;
}

static err_t Receive(void *Arg, struct tcp_pcb *Pcb, struct pbuf *Packet, err_t Error)
{
    HOST_CHECK(Error == ERR_OK);
    HOST_CHECK(Pcb == Server);
    if (!Packet)
        ++Closed;
    else if (Refuse)
        return ERR_MEM;
    else
    {
        if (Packet->tot_len > sizeof(Stream) - Received)
            abort();
        Received += pbuf_copy_partial(Packet, Stream + Received, Packet->tot_len, 0);
        tcp_recved(Pcb, Packet->tot_len);
        pbuf_free(Packet);
    }
    return ERR_OK;
}

static err_t Accepted(void *Arg, struct tcp_pcb *Pcb, err_t Error)
{
    HOST_CHECK(!Server && Error == ERR_OK);
    HOST_CHECK(MpTcpEstablished(Pcb));
    ++Accepts;
    Server = Pcb;
    tcp_recv(Pcb, Receive);
    return ERR_OK;
}

static err_t Ready(void *Arg, struct tcp_pcb *Pcb, err_t Error)
{
    HOST_CHECK(Error == ERR_OK && MpTcpEstablished(Pcb));
    ++Connected;
    return ERR_OK;
}

static void CheckPending(struct tcp_pcb *Pcb)
{
    u32_t Next = Pcb->snd_lbb;
    u16_t Queued = Pcb->snd_queuelen;
    err_t Result = tcp_write(Pcb, "abc", 3, TCP_WRITE_FLAG_COPY);

    HOST_CHECK(Result == ERR_CONN);
    HOST_CHECK(Pcb->snd_lbb == Next && Pcb->snd_queuelen == Queued && !Pcb->unsent);
}

static struct tcp_pcb *Open(struct tcp_pcb *Listener)
{
    struct tcp_pcb *Client = tcp_new();
    FRAME SynAck, Invalid;
    MP_OPTION Request, Response, Acknowledgment;
    err_t Result;

    HOST_CHECK(MpTcpConnect(Client, 0));
    Result = tcp_bind(Client, &Local, 0);
    HOST_CHECK(Result == ERR_OK);
    Count = 0;
    Result = tcp_connect(Client, &Remote, Listener->local_port, Ready);
    HOST_CHECK(Result == ERR_OK && Count == 1);
    Request = Find(&Frames[0], 0, 4);
    HOST_CHECK(Request.Bytes[2] == 1 && Request.Bytes[3] == 1);
    Deliver(Frames[0], 3);
    HOST_CHECK(Count == 1);
    HOST_CHECK(tcp_active_pcbs->state == SYN_RCVD);
    CheckPending(tcp_active_pcbs);
    CheckPending(Client);
    if (HostCheckFailures)
        exit(HOST_CHECK_DONE());
    SynAck = Frames[0];
    Response = Find(&SynAck, 0, 12);
    Invalid = SynAck;
    Invalid.Header.ackno = lwip_htonl(lwip_ntohl(SynAck.Header.ackno) + 1);
    Deliver(Invalid, 1);
    HOST_CHECK(Client->state == SYN_SENT && !Connected && !MpTcpEstablished(Client));
    Deliver(SynAck, 2);
    HOST_CHECK(Count == 1 && Connected == 1);
    Acknowledgment = Find(&Frames[0], 0, 20);
    HOST_CHECK(!memcmp(Acknowledgment.Bytes + 12, Response.Bytes + 4, 8));
    Deliver(Frames[0], 9);
    HOST_CHECK(Server && MpTcpEstablished(Server) && MpTcpEstablished(Client));
    if (!Server)
        abort();
    return Client;
}

static void CheckData(struct tcp_pcb *Client)
{
    static const char Text[] = "firstsecondthird";
    FRAME First, Middle, Last, Invalid, Ack;
    MP_OPTION Option;
    unsigned Length;
    u32_t Start = Server->rcv_nxt;

    Count = 0;
    tcp_nagle_disable(Client);
    HOST_CHECK(tcp_write(Client, Text, 5, TCP_WRITE_FLAG_COPY) == ERR_OK);
    HOST_CHECK(tcp_output(Client) == ERR_OK && Count == 1);
    First = Frames[0];
    Option = Find(&First, 0, 22);
    HOST_CHECK(Option.Bytes[20] == 0 && Option.Bytes[21] == 5);
    HOST_CHECK(tcp_rexmit(Client) == ERR_OK);
    HOST_CHECK(tcp_output(Client) == ERR_OK && Count == 2);
    MP_OPTION Retry = Find(&Frames[1], 0, 22);
    HOST_CHECK(!memcmp(Retry.Bytes, Option.Bytes, Option.Size));
    Deliver(First, 17);
    HOST_CHECK(Received == 5 && Server->rcv_nxt == Start + 5);
    if (!Count)
        HOST_CHECK(tcp_send_empty_ack(Server) == ERR_OK);
    HOST_CHECK(Count == 1);
    Ack = Frames[0];
    Find(&Ack, 2, 12);
    Invalid = Ack;
    Invalid.Header.seqno = lwip_htonl(Client->rcv_nxt + Client->rcv_wnd + 1);
    Deliver(Invalid, 7);
    HOST_CHECK(Client->lastack == Start && Client->unacked);
    Invalid.Header.seqno = lwip_htonl(Client->rcv_nxt + Client->rcv_wnd);
    Deliver(Invalid, 7);
    HOST_CHECK(Client->lastack == Start && Client->unacked);
    Deliver(Ack, 7);
    HOST_CHECK(Client->lastack == Start + 5);
    Count = 0;
    HOST_CHECK(tcp_write(Client, Text + 5, 6, TCP_WRITE_FLAG_COPY) == ERR_OK);
    HOST_CHECK(tcp_output(Client) == ERR_OK && Count == 1);
    Middle = Frames[0];
    Option = Find(&Middle, 2, 26);
    HOST_CHECK(Option.Bytes[23] == 6 && Option.Bytes[25] == 6);
    HOST_CHECK(tcp_write(Client, Text + 11, 5, TCP_WRITE_FLAG_COPY) == ERR_OK);
    HOST_CHECK(tcp_output(Client) == ERR_OK && Count == 2);
    Last = Frames[1];
    Invalid = Middle;
    Length = TCPH_HDRLEN_BYTES(&Middle.Header);
    HOST_CHECK(Length == TCP_HLEN + 40);
    Invalid.Bytes[Length - 28 + 23] ^= 1;
    Deliver(Invalid, 11);
    HOST_CHECK(Received == 5 && Server->rcv_nxt == Start + 5);
    Invalid = Middle;
    Invalid.Bytes[Length - 28 + 19] ^= 1;
    Deliver(Invalid, 0);
    HOST_CHECK(Received == 5 && Server->rcv_nxt == Start + 5);
    Deliver(Last, 14);
    HOST_CHECK(Server->flags & TF_SACK);
    HOST_CHECK(Count == 1);
    HOST_CHECK(Frames[0].Bytes[TCP_HLEN + 14] == 5 && Frames[0].Bytes[TCP_HLEN + 15] == 10);
    Find(&Frames[0], 2, 12);
    HOST_CHECK(Received == 5 && Server->rcv_nxt == Start + 5);
    Refuse = 1;
    Deliver(Middle, 13);
    HOST_CHECK(Received == 5 && Server->refused_data && Server->rcv_nxt == Start + 16);
    Refuse = 0;
    HOST_CHECK(tcp_process_refused_data(Server) == ERR_OK);
    HOST_CHECK(Received == 16 && !Server->refused_data && !memcmp(Stream, Text, 16));
    Deliver(First, 5);
    HOST_CHECK(Received == 16 && Server->rcv_nxt == Start + 16);
    Count = 0;
    HOST_CHECK(tcp_shutdown(Client, 0, 1) == ERR_OK);
    HOST_CHECK(Count == 1);
    Option = Find(&Frames[0], 2, 26);
    HOST_CHECK((Option.Bytes[3] & 16) && Option.Bytes[23] == 0 && Option.Bytes[25] == 1);
    Deliver(Frames[0], 21);
    HOST_CHECK(Closed == 1 && Received == 16);
}

static void CheckStrippedAck(struct tcp_pcb *Client)
{
    FRAME Ack;
    MP_OPTION Option;

    Count = 0;
    HOST_CHECK(tcp_write(Client, "one", 3, TCP_WRITE_FLAG_COPY) == ERR_OK);
    HOST_CHECK(tcp_output(Client) == ERR_OK && Count == 1);
    Deliver(Frames[0], 5);
    HOST_CHECK(Received == 3 && !memcmp(Stream, "one", 3));
    if (!Count)
        HOST_CHECK(tcp_send_empty_ack(Server) == ERR_OK);
    HOST_CHECK(Count == 1);
    Ack = Frames[0];
    Find(&Ack, 2, 12);
    memset(Ack.Bytes + TCP_HLEN, 1, Ack.Length - TCP_HLEN);
    Deliver(Ack, 4);
    HOST_CHECK(!MpTcpEstablished(Client) && !Client->unacked);
    HOST_CHECK(Count == 1);
    if (Count != 1)
        return;
    Option = Find(&Frames[0], 2, 18);
    HOST_CHECK(Option.Bytes[3] == 12 && Option.Bytes[15] == 1 && !Option.Bytes[16] && !Option.Bytes[17]);
    Deliver(Frames[0], 9);
    HOST_CHECK(!MpTcpEstablished(Server));
    Count = 0;
    HOST_CHECK(tcp_write(Client, "two", 3, TCP_WRITE_FLAG_COPY) == ERR_OK);
    HOST_CHECK(tcp_output(Client) == ERR_OK && Count == 1);
    HOST_CHECK(!MpFindOption(Frames[0].Bytes + TCP_HLEN, 40, NULL, 40, 2, &Option));
    Deliver(Frames[0], 2);
    HOST_CHECK(Received == 6 && !memcmp(Stream, "onetwo", 6));
}

static FRAME
Piece(FRAME Frame, unsigned Offset, unsigned Size, int Strip)
{
    unsigned Header = TCPH_HDRLEN_BYTES(&Frame.Header);

    if (Header + Offset + Size > Frame.Length)
        abort();
    if (Strip)
        memset(Frame.Bytes + TCP_HLEN, 1, Header - TCP_HLEN);
    Frame.Header.seqno = lwip_htonl(lwip_ntohl(Frame.Header.seqno) + Offset);
    memmove(Frame.Bytes + Header, Frame.Bytes + Header + Offset, Size);
    Frame.Length = (u16_t)(Header + Size);
    return Frame;
}

static void
CheckSpanning(struct tcp_pcb *Client)
{
    static const char Text[] = "first-two-three";
    FRAME First, Whole, Extra, Wrong;
    unsigned Length = sizeof(Text) - 1;
    unsigned Header;
    u32_t Start = Server->rcv_nxt;

    Count = 0;
    tcp_nagle_disable(Client);
    HOST_CHECK(tcp_write(Client, Text, 5, TCP_WRITE_FLAG_COPY) == ERR_OK);
    HOST_CHECK(tcp_output(Client) == ERR_OK && Count == 1);
    First = Frames[0];
    Deliver(First, 3);
    HOST_CHECK(Received == 5 && Server->rcv_nxt == Start + 5);
    if (!Count)
        HOST_CHECK(tcp_send_empty_ack(Server) == ERR_OK);
    HOST_CHECK(Count == 1);
    Deliver(Frames[0], 4);

    Count = 0;
    HOST_CHECK(tcp_write(Client, Text + 5, Length - 5, TCP_WRITE_FLAG_COPY) == ERR_OK);
    HOST_CHECK(tcp_output(Client) == ERR_OK && Count == 1);
    Whole = Frames[0];
    Find(&Whole, 2, 26);
    Header = TCPH_HDRLEN_BYTES(&Whole.Header);
    HOST_CHECK(Whole.Length == Header + Length - 5);
    Deliver(Piece(Whole, 0, 3, 0), 9);
    HOST_CHECK(Received == 8 && Server->rcv_nxt == Start + 8);
    HOST_CHECK(tcp_write(Server, "r", 1, TCP_WRITE_FLAG_COPY) == ERR_OK);
    HOST_CHECK(tcp_output(Server) == ERR_OK && Server->unacked);
    Extra = Piece(Whole, 3, Length - 8, 1);
    Extra.Header.ackno = lwip_htonl(Server->snd_nxt);
    Extra.Bytes[Extra.Length++] = 0xee;
    Deliver(Extra, 1);
    HOST_CHECK(Received == 8 && Server->rcv_nxt == Start + 8);
    HOST_CHECK(MpTcpEstablished(Server) && Server->unacked);
    Wrong = Piece(Whole, 3, 4, 0);
    Wrong.Bytes[Header - 28 + 19] ^= 1;
    Deliver(Wrong, 5);
    HOST_CHECK(Received == 8 && Server->rcv_nxt == Start + 8);
    Extra = Piece(Whole, 7, Length - 12, 1);
    Extra.Header.ackno = lwip_htonl(Server->snd_nxt);
    Deliver(Extra, 0);
    HOST_CHECK(MpTcpEstablished(Server) && !Server->unacked);
    HOST_CHECK(Received == 8 && Server->rcv_nxt == Start + 8);
    Deliver(Piece(Whole, 3, 4, 0), 8);
    HOST_CHECK(Received == Length && Server->rcv_nxt == Start + Length);
    HOST_CHECK(!memcmp(Stream, Text, Length) && MpTcpEstablished(Server));
    Extra = Piece(Whole, Length - 5, 0, 1);
    Extra.Bytes[Extra.Length++] = 0xff;
    Deliver(Extra, 4);
    HOST_CHECK(Received == Length && Server->rcv_nxt == Start + Length);
}

static struct tcp_pcb *JoinedClient;
static unsigned Promotions;

static unsigned Reserved;

void MpTcpReleasePort(struct tcp_pcb *Pcb, u16_t Port)
{
    HOST_CHECK(Reserved == 1 && Port != 0);
    --Reserved;
}

int MpTcpAlternate(struct tcp_pcb *Owner, unsigned Position, ip_addr_t *Address, u32_t Interface)
{
    return 0;
}

int MpTcpSource(struct tcp_pcb *Owner, const ip_addr_t *Peer, ip_addr_t *Address)
{
    return 0;
}

int MpTcpAllowPath(struct tcp_pcb *Pcb, struct tcp_pcb *Child)
{
    ++Reserved;
    return Pcb != NULL && Child != NULL;
}

int MpTcpPromote(struct tcp_pcb *Pcb, struct tcp_pcb *Child)
{
    if (Pcb == Server)
        Server = Child;
    else if (Pcb == JoinedClient)
        JoinedClient = Child;
    else
        return 0;
    ++Promotions;
    return 1;
}

static int Join(struct tcp_pcb *Client)
{
    FRAME Syn, SynAck, Final, Reply, Duplicate;
    unsigned AcceptCount = Accepts;

    Count = 0;
    tcp_nagle_disable(Client);
    HOST_CHECK(tcp_write(Client, "a", 1, TCP_WRITE_FLAG_COPY) == ERR_OK);
    HOST_CHECK(tcp_output(Client) == ERR_OK && Count == 1);
    Deliver(Frames[0], 4);
    HOST_CHECK(Received == 1);
    if (!Count)
        HOST_CHECK(tcp_send_empty_ack(Server) == ERR_OK);
    Deliver(Frames[0], 5);
    Count = 0;
    HOST_CHECK(tcp_send_empty_ack(Client) == ERR_OK);
    Deliver(Frames[0], 2);
    Count = 0;
    tcp_fasttmr();
    HOST_CHECK(Count == 1);
    if (Count != 1)
        return 0;
    Syn = Frames[0];
    Find(&Syn, 1, 12);
    HOST_CHECK((TCPH_FLAGS(&Syn.Header) & (TCP_SYN | TCP_ACK)) == TCP_SYN);
    HOST_CHECK(lwip_ntohs(Syn.Header.src) != Client->local_port);
    Deliver(Syn, 3);
    HOST_CHECK(Count == 1);
    if (!Count)
        return 0;
    SynAck = Frames[0];
    Find(&SynAck, 1, 16);
    HOST_CHECK(TCPH_FLAGS(&SynAck.Header) == (TCP_SYN | TCP_ACK));
    Deliver(SynAck, 7);
    HOST_CHECK(Count == 1);
    if (!Count)
        return 0;
    Final = Frames[0];
    Find(&Final, 1, 24);
    Count = 0;
    tcp_fasttmr();
    HOST_CHECK(Count == 1);
    Duplicate = Frames[0];
    HOST_CHECK(Find(&Duplicate, 1, 24).Size == 24);
    HOST_CHECK(Duplicate.Header.seqno == Final.Header.seqno && Duplicate.Header.ackno == Final.Header.ackno);
    Deliver(Final, 13);
    HOST_CHECK(Count == 1 && Accepts == AcceptCount);
    if (!Count)
        return 0;
    Reply = Frames[0];
    HOST_CHECK(TCPH_FLAGS(&Reply.Header) == TCP_ACK);
    Deliver(Final, 10);
    HOST_CHECK(Count == 1 && Accepts == AcceptCount);
    if (!Count)
        return 0;
    Duplicate = Frames[0];
    HOST_CHECK(Duplicate.Header.seqno == Reply.Header.seqno && Duplicate.Header.ackno == Reply.Header.ackno);
    Deliver(Reply, 4);
    HOST_CHECK(MpTcpEstablished(Client) && MpTcpEstablished(Server));
    HOST_CHECK(Connected == 1);
    return 1;
}

static void CheckPaths(struct tcp_pcb *Client)
{
    FRAME First, Other, Ack, Replayed;
    static const char Text[] = "abcdefghijk";
    u16_t Port = Client->local_port;

    JoinedClient = Client;
    if (!Join(Client))
        return;
    Count = 0;
    HOST_CHECK(tcp_write(Client, Text + 1, 5, TCP_WRITE_FLAG_COPY) == ERR_OK);
    HOST_CHECK(tcp_output(Client) == ERR_OK);
    HOST_CHECK(tcp_write(Client, Text + 6, 5, TCP_WRITE_FLAG_COPY) == ERR_OK);
    HOST_CHECK(tcp_output(Client) == ERR_OK && Count == 2);
    if (Count != 2)
        return;
    First = Frames[0];
    Other = Frames[1];
    HOST_CHECK(First.Header.src != Other.Header.src);
    HOST_CHECK(lwip_ntohs(First.Header.src) == Port);
    Find(&First, 2, 26);
    Find(&Other, 2, 26);
    Deliver(Piece(Other, 0, 2, 0), 12);
    HOST_CHECK(Received == 1 && Count == 1);
    HOST_CHECK(lwip_ntohl(Frames[0].Header.ackno) == lwip_ntohl(Other.Header.seqno) + 2);
    Deliver(Piece(Other, 2, 3, 1), 0);
    HOST_CHECK(Received == 1 && Count == 1);
    HOST_CHECK(lwip_ntohl(Frames[0].Header.ackno) == lwip_ntohl(Other.Header.seqno) + 5);
    if (Count)
    {
        Ack = Frames[0];
        Deliver(Ack, 5);
    }
    Count = 0;
    Client->nrtx = 1;
    tcp_fasttmr();
    HOST_CHECK(Count >= 1);
    if (!Count)
        return;
    Replayed = Frames[Count - 1];
    HOST_CHECK(Replayed.Header.src == Other.Header.src);
    HOST_CHECK(Replayed.Length == TCPH_HDRLEN_BYTES(&Replayed.Header) + 5);
    Deliver(Replayed, 6);
    HOST_CHECK(Received == 11 && !memcmp(Stream, Text, 11));
    Deliver(First, 11);
    HOST_CHECK(Received == 11 && !memcmp(Stream, Text, 11));
    HOST_CHECK(Count > 0);
    if (!Count)
        return;
    Ack = Frames[0];
    Ack.Header.seqno = lwip_htonl(Client->rcv_nxt);
    TCPH_FLAGS_SET(&Ack.Header, TCP_RST | TCP_ACK);
    Deliver(Ack, 5);
    HOST_CHECK(Promotions == 1 && JoinedClient != Client);
    if (!Promotions)
        return;
    HOST_CHECK(MpTcpPort(JoinedClient, 0) == Port && MpTcpPort(JoinedClient, 1) == 443);
    Count = 0;
    HOST_CHECK(tcp_write(JoinedClient, "z", 1, TCP_WRITE_FLAG_COPY) == ERR_OK);
    HOST_CHECK(tcp_output(JoinedClient) == ERR_OK && Count == 1);
    if (Count)
        Deliver(Frames[0], 6);
    HOST_CHECK(Received == 12 && Stream[11] == 'z');
}

static void CheckClose(struct tcp_pcb *Client)
{
    FRAME Ack, Fin;
    unsigned i;
    u16_t Original = Client->local_port;

    JoinedClient = Client;
    if (!Join(Client))
        return;
    Count = 0;
    HOST_CHECK(tcp_write(Client, "b", 1, TCP_WRITE_FLAG_COPY) == ERR_OK && Count == 1);
    Deliver(Frames[0], 5);
    HOST_CHECK(Received == 2 && Count == 1);
    Ack = Frames[0];
    Deliver(Piece(Ack, 0, 0, 1), 0);
    HOST_CHECK(!Client->unacked);
    Count = 0;
    HOST_CHECK(tcp_shutdown(Client, 0, 1) == ERR_OK);
    HOST_CHECK(Client->flags & TF_CLOSEPEND);
    for (i = 0; i < (unsigned)Client->rto * 2 + 2 && !Count; ++i)
        tcp_fasttmr();
    HOST_CHECK(Count == 1 && lwip_ntohs(Frames[0].Header.src) != Original);
    if (!Count)
        Deliver(Ack, 2);
    else
    {
        Deliver(Frames[0], 7);
        HOST_CHECK(Count == 1 && Received == 2);
        Deliver(Frames[0], 6);
    }
    Count = 0;
    tcp_fasttmr();
    HOST_CHECK(Count == 1 && (TCPH_FLAGS(&Frames[0].Header) & TCP_FIN));
    if (!Count)
        return;
    Deliver(Frames[0], 4);
    HOST_CHECK(Closed == 1 && Count > 0);
    HOST_CHECK(Server->rcv_wnd == TCP_WND_MAX(Server));
    Deliver(Frames[0], 3);
    HOST_CHECK(Client->state == FIN_WAIT_2);
    Count = 0;
    HOST_CHECK(tcp_shutdown(Server, 0, 1) == ERR_OK && Count == 1);
    Fin = Frames[0];
    Deliver(Piece(Fin, 0, 0, 1), 4);
    HOST_CHECK(Client->state != TIME_WAIT || JoinedClient != Client);
}

int main(void)
{
    struct tcp_pcb *Listener = tcp_new();
    struct tcp_pcb *Client;

    Link.mtu = 1500;
    ip_data.current_input_netif = ip_data.current_netif = &Link;
    IP_ADDR4(&Local, 192, 0, 2, 1);
    IP_ADDR4(&Remote, 192, 0, 2, 2);
    HOST_CHECK(tcp_bind(Listener, &Remote, 443) == ERR_OK);
    Listener = tcp_listen(Listener);
    if (!Listener)
        abort();
    HOST_CHECK(MpTcpListenerMatches(Listener, 0));
    HOST_CHECK(!MpTcpListenerMatches(Listener, 1));
    MpTcpListen(Listener);
    HOST_CHECK(MpTcpListenerMatches(Listener, 1));
    HOST_CHECK(!MpTcpListenerMatches(Listener, 0));
    tcp_accept(Listener, Accepted);
    Client = Open(Listener);
    CheckData(Client);
    tcp_abandon(Client, 0);
    tcp_abandon(Server, 0);
    Server = NULL;
    Connected = Received = Closed = 0;
    Client = Open(Listener);
    CheckStrippedAck(Client);
    tcp_abandon(Client, 0);
    tcp_abandon(Server, 0);
    Server = NULL;
    Connected = Received = Closed = 0;
    Client = Open(Listener);
    CheckSpanning(Client);
    tcp_abandon(Client, 0);
    tcp_abandon(Server, 0);
    Server = NULL;
    Connected = Received = Closed = 0;
    Client = Open(Listener);
    CheckPaths(Client);
    tcp_abandon(JoinedClient, 0);
    tcp_abandon(Server, 0);
    tcp_fasttmr();
    Server = NULL;
    Connected = Received = Closed = 0;
    Client = Open(Listener);
    CheckClose(Client);
    while (tcp_active_pcbs)
        tcp_abandon(tcp_active_pcbs, 0);
    while (tcp_tw_pcbs)
        tcp_abandon(tcp_tw_pcbs, 0);
    HOST_CHECK(tcp_close(Listener) == ERR_OK);
    HOST_CHECK(!tcp_listen_pcbs.pcbs && !tcp_active_pcbs && !Reserved);
    return HOST_CHECK_DONE();
}
