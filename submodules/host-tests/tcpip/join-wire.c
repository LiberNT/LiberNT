/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check subflow admission through complete TCP input and output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "tcp-core.h"

/* A connection of the test carries 28 bytes of path options; every other one asks the driver */
static u8_t TestOptionLength(const struct tcp_pcb *Pcb, u8_t Length);
static u32_t *TestOptions(struct pbuf *Packet, const struct tcp_hdr *Header, const struct tcp_pcb *Pcb, u32_t *Options);
#undef LWIP_HOOK_TCP_OUT_TCPOPT_LENGTH
#undef LWIP_HOOK_TCP_OUT_ADD_TCPOPTS
#define LWIP_HOOK_TCP_OUT_TCPOPT_LENGTH TestOptionLength
#define LWIP_HOOK_TCP_OUT_ADD_TCPOPTS TestOptions
#include "drivers/network/tcpip/lwip/src/core/tcp_out.c"

static unsigned Responses;
static struct tcp_hdr Response;
static unsigned char Wire[40];

err_t ip4_output_if(struct pbuf *Packet, const ip4_addr_t *Source, const ip4_addr_t *Destination,
                    u8_t Ttl, u8_t Tos, u8_t Protocol, struct netif *Netif)
{
    HOST_CHECK(Netif == &Link);
    HOST_CHECK(Protocol == IP_PROTO_TCP);
    HOST_CHECK(inet_chksum_pseudo(Packet, IP_PROTO_TCP, Packet->tot_len, Source, Destination) == 0);
    HOST_CHECK(Packet->tot_len >= TCP_HLEN && Packet->tot_len <= TCP_HLEN + sizeof(Wire));
    memcpy(&Response, Packet->payload, TCP_HLEN);
    memset(Wire, 0, sizeof(Wire));
    pbuf_copy_partial(Packet, Wire, sizeof(Wire), TCP_HLEN);
    Responses++;
    return ERR_OK;
}

static void Deliver(const unsigned char *Options, u16_t Size, u16_t Split, u16_t Port)
{
    struct pbuf *Packet = pbuf_alloc(PBUF_RAW, TCP_HLEN + Split, PBUF_RAM);
    struct tcp_hdr *Header;
    u32_t Seq = 0xffffffff;

    if (!Packet)
        abort();
    Header = Packet->payload;
    memset(Header, 0, TCP_HLEN);
    Header->src = lwip_htons(51515);
    Header->dest = lwip_htons(Port);
    Header->seqno = lwip_htonl(Seq);
    Header->wnd = lwip_htons(8192);
    TCPH_HDRLEN_FLAGS_SET(Header, 5 + Size / 4, TCP_SYN);
    memcpy(Header + 1, Options, Split);
    if (Split < Size)
    {
        struct pbuf *Tail = pbuf_alloc(PBUF_RAW, Size - Split, PBUF_RAM);
        if (!Tail)
            abort();
        memcpy(Tail->payload, Options + Split, Size - Split);
        pbuf_cat(Packet, Tail);
    }
    Header->chksum = ip_chksum_pseudo(Packet, IP_PROTO_TCP, Packet->tot_len, ip_current_src_addr(), ip_current_dest_addr());
    Responses = 0;
    tcp_input(Packet, &Link);
    HOST_CHECK(Responses == 1);
    HOST_CHECK(!Response.ackno);
    HOST_CHECK(Response.dest == lwip_htons(51515));
    HOST_CHECK(Response.src == lwip_htons(Port));
}

static void CheckJoin(u16_t Port)
{
    static const unsigned char Options[] = {2, 4, 5, 180, 1, 1, 30, 12, 0x11, 3, 1, 2, 3, 4, 5, 6, 7, 8, 0, 0};
    static const unsigned char Refused[] = {30, 4, 0x80, 1};

    for (size_t Split = 0; Split <= sizeof(Options); ++Split)
    {
        Deliver(Options, sizeof(Options), (u16_t)Split, Port);
        HOST_CHECK(TCPH_FLAGS(&Response) == (TCP_RST | TCP_ACK));
        HOST_CHECK(TCPH_HDRLEN_BYTES(&Response) == TCP_HLEN + sizeof(Refused));
        HOST_CHECK(!memcmp(Wire, Refused, sizeof(Refused)));
        HOST_CHECK(tcp_active_pcbs == NULL);
        if (tcp_active_pcbs)
            tcp_abandon(tcp_active_pcbs, 0);
    }
}

static const struct tcp_pcb *Mapped;

static u8_t TestOptionLength(const struct tcp_pcb *Pcb, u8_t Length)
{
    return Mapped && Pcb == Mapped ? Length + 28 : MpTcpLength(Pcb, Length);
}

static u32_t *TestOptions(struct pbuf *Packet, const struct tcp_hdr *Header, const struct tcp_pcb *Pcb, u32_t *Options)
{
    if (!Mapped || Pcb != Mapped)
        return MpTcpOptions(Packet, Header, Pcb, Options);
    memset(Options, 1, 28);
    return Options + 7;
}

static void CheckProbe(u16_t Mss)
{
    struct tcp_pcb *Pcb = tcp_new();
    u8_t Data[] = {0xda, 0xbc};
    err_t Result;

    if (!Pcb)
        abort();
    Mapped = Pcb;
    Pcb->state = ESTABLISHED;
    Pcb->snd_wnd_max = 54;
    Pcb->local_ip = *ip_current_dest_addr();
    Pcb->remote_ip = *ip_current_src_addr();
    TCP_REG_ACTIVE(Pcb);
    Pcb->mss = Mss;
    Result = tcp_write(Pcb, Data, sizeof(Data), 0);
    if (Mss == 28)
    {
        HOST_CHECK(Result == ERR_VAL);
        HOST_CHECK(!Pcb->unsent && !Pcb->snd_queuelen);
        tcp_abandon(Pcb, 0);
        Mapped = NULL;
        return;
    }
    HOST_CHECK(Result == ERR_OK);
    HOST_CHECK(Pcb->unsent && Pcb->unsent->len == 1 && Pcb->unsent->next && Pcb->unsent->next->len == 1);
    Responses = 0;
    for (unsigned i = 1; i <= 2; ++i)
    {
        Result = tcp_zero_window_probe(Pcb);
        HOST_CHECK(Result == ERR_OK);
        HOST_CHECK(Responses == i);
        HOST_CHECK(TCPH_HDRLEN_BYTES(&Response) == TCP_HLEN + 28);
        HOST_CHECK(Wire[0] == 1 && Wire[27] == 1);
        HOST_CHECK(Wire[28] == Data[0]);
    }
    tcp_abandon(Pcb, 0);
    Mapped = NULL;
}

static void CheckSplit(void)
{
    u8_t Data[160], Copy[160];
    struct tcp_pcb *Pcb = tcp_new();
    struct tcp_seg *Head, *Tail;
    err_t Result;
    u32_t Next;

    if (!Pcb)
        abort();
    for (unsigned i = 0; i < sizeof(Data); ++i)
        Data[i] = (u8_t)i;
    Mapped = Pcb;
    Pcb->state = ESTABLISHED;
    Pcb->mss = 512;
    Pcb->snd_wnd_max = 4096;
    Pcb->snd_lbb = 0xfffffff0;
    TCP_REG_ACTIVE(Pcb);
    Result = tcp_write(Pcb, Data, sizeof(Data), TCP_WRITE_FLAG_COPY);
    HOST_CHECK(Result == ERR_OK);
    Next = Pcb->snd_lbb;
    Head = Pcb->unsent;
    HOST_CHECK(Head && Head->len == sizeof(Data) && !Head->next);
    if (!Head || Head->next)
        goto Close;
    Result = tcp_split_unsent_seg(Pcb, 61);
    HOST_CHECK(Result == ERR_OK);
    Tail = Head->next;
    HOST_CHECK(Head->len == 61 && Tail && Tail->len == sizeof(Data) - 61);
    if (!Tail)
        goto Close;
    HOST_CHECK(Pcb->snd_lbb == Next);
    HOST_CHECK(lwip_ntohl(Tail->tcphdr->seqno) == 45);
    HOST_CHECK(TCPH_HDRLEN_BYTES(Head->tcphdr) == TCP_HLEN + 28);
    HOST_CHECK(TCPH_HDRLEN_BYTES(Tail->tcphdr) == TCP_HLEN + 28);
    memset(Copy, 0, sizeof(Copy));
    HOST_CHECK(pbuf_copy_partial(Head->p, Copy, 61, TCP_HLEN + 28) == 61);
    HOST_CHECK(pbuf_copy_partial(Tail->p, Copy + 61, sizeof(Data) - 61, TCP_HLEN + 28) == sizeof(Data) - 61);
    HOST_CHECK(!memcmp(Data, Copy, sizeof(Data)));
Close:
    tcp_abandon(Pcb, 0);
    Mapped = NULL;
}

static void CheckMss(unsigned Network, u16_t Mtu, u16_t Offer, u16_t Advertised, u16_t Accepted)
{
    unsigned char Options[] = {2, 4, (unsigned char)(Offer >> 8), (unsigned char)Offer};
    struct tcp_pcb *Server = tcp_new();
    struct tcp_pcb *Listener;
    err_t Result;

    HOST_CHECK(Server != NULL);
    if (!Server)
        return;
    Link.mtu = Mtu;
    IP_ADDR4(ip_current_src_addr(), Network, 0, 0, 2);
    IP_ADDR4(ip_current_dest_addr(), Network, 0, 0, 1);
    Result = tcp_bind(Server, ip_current_dest_addr(), 443);
    HOST_CHECK(Result == ERR_OK);
    Listener = Result == ERR_OK ? tcp_listen(Server) : NULL;
    HOST_CHECK(Listener != NULL);
    if (!Listener)
    {
        tcp_close(Server);
        return;
    }
    Deliver(Options, sizeof(Options), 3, 443);
    HOST_CHECK(TCPH_FLAGS(&Response) == (TCP_SYN | TCP_ACK));
    HOST_CHECK(Wire[0] == 2 && Wire[1] == 4);
    HOST_CHECK(((Wire[2] << 8) | Wire[3]) == Advertised);
    HOST_CHECK(tcp_active_pcbs && tcp_active_pcbs->mss == Accepted);
    if (tcp_active_pcbs)
        tcp_abandon(tcp_active_pcbs, 0);
    Result = tcp_close(Listener);
    HOST_CHECK(Result == ERR_OK);
    HOST_CHECK(!tcp_listen_pcbs.pcbs && !tcp_active_pcbs);
}

static void CheckWindowUpdate(void)
{
    struct tcp_pcb *Pcb = tcp_new();

    if (!Pcb)
        abort();
    Pcb->state = ESTABLISHED;
    Pcb->local_ip = *ip_current_dest_addr();
    Pcb->remote_ip = *ip_current_src_addr();
    Pcb->flags |= TF_WND_SCALE;
    Pcb->rcv_scale = TCP_RCV_SCALE;
    Pcb->mss = TCP_MSS;
    Pcb->rcv_nxt = 0xfffc0000U;
    Pcb->rcv_wnd = Pcb->rcv_ann_wnd = TCP_WND * 3 / 4;
    Pcb->rcv_ann_right_edge = Pcb->rcv_nxt + Pcb->rcv_wnd;
    TCP_REG_ACTIVE(Pcb);
    Responses = 0;
    for (unsigned i = 0; i < 8; ++i)
        tcp_recved(Pcb, TCP_WND / 32);
    HOST_CHECK(Responses == 1);
    HOST_CHECK(Pcb->rcv_wnd == TCP_WND);
    HOST_CHECK(lwip_ntohs(Response.wnd) == TCP_WND >> TCP_RCV_SCALE);
    Pcb->rcv_wnd = Pcb->rcv_ann_wnd = 0;
    Pcb->rcv_ann_right_edge = Pcb->rcv_nxt;
    Responses = 0;
    tcp_recved(Pcb, TCP_WND_UPDATE_THRESHOLD);
    HOST_CHECK(Responses == 1);
    HOST_CHECK(lwip_ntohs(Response.wnd) == TCP_WND_UPDATE_THRESHOLD >> TCP_RCV_SCALE);
    tcp_abandon(Pcb, 0);
}

int main(void)
{
    static const unsigned char Ordinary[] = {2, 4, 5, 180};
    static const unsigned char Capable[] = {30, 4, 1, 129};
    static const unsigned char End[] = {0, 30, 12, 0x10};
    struct tcp_pcb *Server = tcp_new();
    err_t Result;

    Link.mtu = 1500;
    ip_data.current_input_netif = ip_data.current_netif = &Link;
    IP_ADDR4(ip_current_src_addr(), 192, 0, 2, 1);
    IP_ADDR4(ip_current_dest_addr(), 192, 0, 2, 2);
    Result = tcp_bind(Server, ip_current_dest_addr(), 443);
    HOST_CHECK(Result == ERR_OK);
    Server = tcp_listen(Server);
    HOST_CHECK(Server != NULL);
    MP_OPTION Option;
    const unsigned char Truncated[] = {1, 30, 12, 0x10};

    HOST_CHECK(!MpFindOption(NULL, 1, NULL, 1, 1, &Option));
    HOST_CHECK(!MpFindOption(Truncated, 4, NULL, 3, 1, &Option));
    HOST_CHECK(!MpFindOption(Truncated, 4, NULL, 4, 1, &Option));
    HOST_CHECK(!MpFindOption(Truncated, 4, NULL, 8, 1, &Option));
    HOST_CHECK(!MpFindOption(Truncated, 4, Truncated, 41, 1, &Option));
    HOST_CHECK(!Option.Size);
    const unsigned char Ended[] = {0, 4, 1, 1, 30, 4, 0x10, 1};

    HOST_CHECK(!MpFindOption(Ended, 8, NULL, 8, 1, &Option) && MpFindOption(Ended + 4, 4, NULL, 4, 1, &Option));
    CheckProbe(28);
    CheckProbe(512);
    CheckSplit();
    CheckJoin(443);
    CheckJoin(444);
    Deliver(Ordinary, sizeof(Ordinary), 4, 444);
    HOST_CHECK(TCPH_FLAGS(&Response) == (TCP_RST | TCP_ACK));
    HOST_CHECK(TCPH_HDRLEN_BYTES(&Response) == TCP_HLEN);
    for (unsigned i = 0; i < 3; ++i)
    {
        Deliver(i == 0 ? Ordinary : (i == 1 ? Capable : End), 4, 2, 443);
        HOST_CHECK(TCPH_FLAGS(&Response) == (TCP_SYN | TCP_ACK));
        HOST_CHECK(tcp_active_pcbs && tcp_active_pcbs->state == SYN_RCVD);
        if (tcp_active_pcbs)
            tcp_abandon(tcp_active_pcbs, 0);
    }
    Result = tcp_close(Server);
    HOST_CHECK(Result == ERR_OK);
    HOST_CHECK(!tcp_listen_pcbs.pcbs && !tcp_active_pcbs);
    CheckMss(127, 65535, 65535, 65495, 65495);
    CheckMss(127, 16384, 65535, 16344, 16344);
    CheckMss(127, 16384, 1200, 16344, 1200);
    CheckMss(127, 16384, 0, 16344, 1460);
    CheckMss(127, 1280, 65535, 1240, 1240);
    CheckMss(10, 16384, 65535, 1460, 1460);
    CheckMss(10, 1500, 0, 1460, 1460);
    CheckWindowUpdate();
    return HOST_CHECK_DONE();
}
