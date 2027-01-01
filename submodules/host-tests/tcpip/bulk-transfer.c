/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     Exercise bulk TDI transfers with scaled TCP windows
 */

#define REAL_STREAM_DATA
#include "wfp-glue.h"
#include <lwip/inet_chksum.h>
#include <lwip/prot/ip4.h>

static UCHAR Data[TCP_SND_BUF + 1];

static ULONG Credited, Updates;
static int CopiesBeforeFailure = -1;

static void ReturnCredit(PTCP_PCB Pcb, u16_t Length)
{
    HOST_CHECK(Pcb && Length);
    Credited += Length;
    ++Updates;
    tcp_recved(Pcb, Length);
}

static u16_t Copy(const struct pbuf *Buffer, void *Output, u16_t Length, u16_t Offset)
{
    if (CopiesBeforeFailure == 0)
        return 0;
    if (CopiesBeforeFailure > 0)
        CopiesBeforeFailure--;
    return pbuf_copy_partial(Buffer, Output, Length, Offset);
}

#define pbuf_copy_partial Copy
#define tcp_recved ReturnCredit
/* The events are what this test counts */
#define StreamDrainReadsLocked DriverDrainReads
#define TCPRecvEventHandler DriverReceiveEvent
#define TCPSendEventHandler DriverSendEvent
#include "drivers/network/tcpip/ip/stream/data.c"
#undef StreamDrainReadsLocked
#undef TCPRecvEventHandler
#undef TCPSendEventHandler
#undef tcp_recved
#undef pbuf_copy_partial
#include "drivers/network/tcpip/ip/lwip_glue/input.c"

static MDL Describe(void *Buffer, ULONG Size)
{
    MDL Mdl = {0};

    Mdl.MdlFlags = MDL_MAPPED_TO_SYSTEM_VA;
    Mdl.MappedSystemVa = Buffer;
    Mdl.ByteCount = Size;
    return Mdl;
}

static void CheckRead(void)
{
    CONNECTION_ENDPOINT Connection;
    PTCP_PCB Pcb = Open(&Connection, ESTABLISHED);
    static UCHAR Output[6 * 16384];
    MDL Mdl = Describe(Output, sizeof(Output));
    ULONG Count;
    NTSTATUS Status;

    Pcb->flags |= TF_WND_SCALE;
    Pcb->rcv_wnd = TCP_WND - 5 * 16384;
    Answer = WfpShimStreamPermit;
    for (size_t i = 0; i < 6; ++i)
    {
        struct pbuf *Buffer;

        if (i == 1)
        {
            Status = LibTCPWfpQueueReceive(&Connection, Data + i * 16384, 16384);
            HOST_CHECK(Status == STATUS_SUCCESS);
            continue;
        }
        Buffer = pbuf_alloc(PBUF_RAW, 16384, PBUF_RAM);
        if (!Buffer)
            abort();
        memcpy(Buffer->payload, Data + i * 16384, 16384);
        HOST_CHECK(StreamReceive(&Connection, Pcb, Buffer, ERR_OK) == ERR_OK);
    }
    LockObject(&Connection);
    Status = ReadStream(&Connection, &Mdl, sizeof(Output), TDI_RECEIVE_PEEK, &Count);
    HOST_CHECK(Status == STATUS_SUCCESS && Count == sizeof(Output));
    HOST_CHECK(!memcmp(Output, Data, Count) && !Credited && !Updates);
    HOST_CHECK(Entries == 6);
    Status = ReadStream(&Connection, &Mdl, sizeof(Output) - 1, 0, &Count);
    HOST_CHECK(Status == STATUS_SUCCESS && Count == sizeof(Output) - 1);
    HOST_CHECK(!memcmp(Output, Data, Count) && Entries == 1);
    HOST_CHECK(Credited == 5 * 16384 - 1 && Pcb->rcv_wnd == TCP_WND - 1);
    HOST_CHECK(Updates == 2);
    Status = ReadStream(&Connection, &Mdl, 1, 0, &Count);
    HOST_CHECK(Status == STATUS_SUCCESS && Count == 1 && Output[0] == Data[sizeof(Output) - 1]);
    HOST_CHECK(Credited == 5 * 16384 && Pcb->rcv_wnd == TCP_WND);
    HOST_CHECK(!Entries && IsListEmpty(&Connection.PacketQueue));
    UnlockObject(&Connection);
    ClosePcb(Pcb);
}

static void CheckReadFailure(void)
{
    CONNECTION_ENDPOINT Connection;
    PTCP_PCB Pcb = Open(&Connection, ESTABLISHED);
    UCHAR Output[10] = {0};
    MDL Mdl = Describe(Output, sizeof(Output));
    PLIST_ENTRY Last;
    NTSTATUS Status;
    ULONG Count;

    Credited = Updates = 0;
    Answer = WfpShimStreamPermit;
    for (size_t i = 0; i < 2; ++i)
    {
        struct pbuf *Buffer = pbuf_alloc(PBUF_RAW, 5, PBUF_RAM);
        if (!Buffer)
            abort();
        memcpy(Buffer->payload, Data + 5 * i, 5);
        Pcb->urg_in_data = i != 0;
        Pcb->urg_offset = 2;
        HOST_CHECK(StreamReceive(&Connection, Pcb, Buffer, ERR_OK) == ERR_OK);
    }
    LockObject(&Connection);
    Last = Connection.PacketQueue.Blink;
    HOST_CHECK(Last != &Connection.PacketQueue && Last != Connection.PacketQueue.Flink);
    CopiesBeforeFailure = 0;
    Status = ReadStream(&Connection, &Mdl, sizeof(Output), 0, &Count);
    HOST_CHECK(Status == STATUS_DATA_ERROR && !Count && !Credited && Entries == 2);
    CopiesBeforeFailure = 1;
    Status = ReadStream(&Connection, &Mdl, sizeof(Output), 0, &Count);
    HOST_CHECK(Status == STATUS_SUCCESS && Count == 5 && Credited == 5 && Entries == 1);
    HOST_CHECK(Connection.PacketQueue.Flink == Last && Connection.PacketQueue.Blink == Last);
    HOST_CHECK(Last->Flink == &Connection.PacketQueue && Last->Blink == &Connection.PacketQueue);
    CopiesBeforeFailure = -1;
    Status = ReadStream(&Connection, &Mdl, sizeof(Output), 0, &Count);
    HOST_CHECK(Status == STATUS_SUCCESS && Count == 2 && Credited == 7 && Output[0] == Data[5]);
    Status = ReadStream(&Connection, &Mdl, sizeof(Output), 0, &Count);
    HOST_CHECK(Status == STATUS_RECEIVE_EXPEDITED && Count == 1 && Credited == 8 && Output[0] == Data[7]);
    Status = ReadStream(&Connection, &Mdl, sizeof(Output), 0, &Count);
    HOST_CHECK(Status == STATUS_SUCCESS && Count == 2 && Credited == 10 && Output[0] == Data[8]);
    HOST_CHECK(!Entries && IsListEmpty(&Connection.PacketQueue));
    UnlockObject(&Connection);
    ClosePcb(Pcb);
}

static void
CheckWrite(unsigned Peer, ULONG Length, ULONG Flags, BOOLEAN Filter, int FailAfter, ULONG Expected)
{
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Open(&Connection, ESTABLISHED);
    struct tcp_seg *Segment;
    ULONG Offset = 0, Count = 0;
    NTSTATUS Status;

    IP_ADDR4(&Pcb->remote_ip, Peer, 0, 0, 1);
    Pcb->mss = tcp_mss_limit(Pcb);
    Pcb->snd_wnd_max = TCP_WND;
    Pcb->flags |= TF_TIMESTAMP | TF_WND_SCALE;
    StreamActive = Filter;
    Answer = WfpShimStreamPermit;
    WritesBeforeFailure = FailAfter;
    LockObject(&Connection);
    Status = WriteStream(&Connection, Data, Length, Flags, &Count);
    UnlockObject(&Connection);
    HOST_CHECK(Status == (FailAfter == 0 ? STATUS_PENDING : STATUS_SUCCESS));
    if (FailAfter == 0)
        HOST_CHECK(Pcb->poll != NULL);
    HOST_CHECK(Count == Expected);
    HOST_CHECK(Count <= Length);
    HOST_CHECK(Pcb->snd_buf == TCP_SND_BUF - Count);
    HOST_CHECK(Classified == 1);
    for (Segment = Pcb->unsent; Segment; Segment = Segment->next)
    {
        u16_t Header = Segment->p->tot_len - Segment->len;
        HOST_CHECK(Segment->len > 0);
        HOST_CHECK(Segment->len <= Pcb->mss);
        HOST_CHECK(Offset + Segment->len <= Count);
        HOST_CHECK(pbuf_memcmp(Segment->p, Header, Data + Offset, Segment->len) == 0);
        Offset += Segment->len;
    }
    HOST_CHECK(Offset == Count);
    ClosePcb(Pcb);
}

static void
CheckLocalDelivery(unsigned Case)
{
    CONNECTION_ENDPOINT Sender, Receiver;
    struct tcp_pcb *Tx = Open(&Sender, ESTABLISHED);
    struct tcp_pcb *Rx = Open(&Receiver, ESTABLISHED);
    static UCHAR Output[256 * 1024];
    MDL Mdl = Describe(Output, sizeof(Output));
    ULONG Count = 0, Size = sizeof(Output);
    u32_t Start = UINT32_MAX - 100000;
    NTSTATUS Status;

    Tx->local_port = Rx->remote_port = 1234;
    Tx->remote_port = Rx->local_port = 4321;
    Rx->remote_ip = Tx->local_ip;
    Rx->local_ip = Tx->remote_ip;
    tcp_recv(Tx, StreamReceive);
    tcp_recv(Rx, StreamReceive);
    Tx->flags = Rx->flags = TF_WND_SCALE | TF_TIMESTAMP;
    Tx->snd_lbb = Tx->lastack = Tx->snd_nxt = Rx->rcv_nxt = Start;
    Rx->snd_lbb = Rx->lastack = Rx->snd_nxt = Tx->rcv_nxt = 200;
    Tx->snd_wnd_max = Tx->snd_wnd = Rx->rcv_wnd = Rx->rcv_ann_wnd = TCP_WND;
    Rx->rcv_ann_right_edge = Rx->rcv_nxt + TCP_WND;
    Tx->mss = Rx->mss = tcp_mss_limit(Tx);
    StreamActive = FALSE;
    Answer = WfpShimStreamPermit;
    WritesBeforeFailure = -1;
    switch (Case)
    {
        case 1: StreamActive = TRUE; break;
        case 2: Rx->rcv_wnd = 0; break;
        case 3: Rx->rcv_nxt++; break;
        case 4: Receiver.Closing = TRUE; break;
        case 5: Rx->flags |= TF_RXCLOSED; break;
        case 6: Rx->remote_port++; break;
        case 7: AllocationsLeft = 1; break;
        case 8: tcp_input_pcb = Tx; break;
        case 9: Receiver.WfpReceiveFinHeld = TRUE; break;
        case 10: Tx->flags |= TF_FIN; break;
        default: HOST_CHECK(Case == 0); break;
    }
    LockObject(&Sender);
    Status = WriteStream(&Sender, Data, Size, 0, &Count);
    UnlockObject(&Sender);
    tcp_input_pcb = NULL;
    AllocationsLeft = -1;
    HOST_CHECK(!IsLocked(&Receiver) && !IsLocked(&Sender));
    if (!Case)
    {
        HOST_CHECK(Status == STATUS_SUCCESS && Count == Size);
        HOST_CHECK(Tx->lastack == Start + Size && Tx->snd_lbb == Start + Size && Tx->snd_nxt == Start + Size);
        HOST_CHECK(Tx->snd_buf == TCP_SND_BUF && !Tx->unsent && !Tx->unacked);
        HOST_CHECK(Rx->rcv_nxt == Start + Size && Rx->rcv_wnd == TCP_WND - Size);
        HOST_CHECK(Queued(&Receiver) == Size && RecvEvents == 1);
        Credited = Updates = 0;
        LockObject(&Receiver);
        Status = ReadStream(&Receiver, &Mdl, Size, 0, &Count);
        UnlockObject(&Receiver);
        HOST_CHECK(Status == STATUS_SUCCESS && Count == Size && !memcmp(Data, Output, Size));
        HOST_CHECK(!Credited && Rx->rcv_wnd == TCP_WND && Tx->snd_wnd == TCP_WND);
        LockObject(&Sender);
        Status = WriteStream(&Sender, Data, TCP_WND, 0, &Count);
        HOST_CHECK(Status == STATUS_SUCCESS && Count == TCP_WND && Rx->rcv_wnd == 0);
        Status = WriteStream(&Sender, Data, Size, 0, &Count);
        HOST_CHECK(Status == STATUS_PENDING && !Count && !Tx->unsent && !Tx->unacked);
        UnlockObject(&Sender);
        StreamResumeLocalSend(Rx);
        HOST_CHECK(!SendEvents);
        LockObject(&Receiver);
        Status = ReadStream(&Receiver, &Mdl, Size, TDI_RECEIVE_PEEK, &Count);
        HOST_CHECK(Status == STATUS_SUCCESS);
        HOST_CHECK(!Rx->rcv_wnd && !Tx->snd_wnd && Count == Size && !memcmp(Output, Data, Size));
        Status = ReadStream(&Receiver, &Mdl, Size, 0, &Count);
        HOST_CHECK(Status == STATUS_SUCCESS);
        HOST_CHECK(Rx->rcv_wnd == Size && Tx->snd_wnd == Size && Count == Size);
        UnlockObject(&Receiver);
        StreamResumeLocalSend(Rx);
        HOST_CHECK(SendEvents == 1);
        LockObject(&Sender);
        Status = WriteStream(&Sender, Data, Size, 0, &Count);
        HOST_CHECK(Status == STATUS_SUCCESS && Count == Size && !Tx->snd_wnd);
        UnlockObject(&Sender);
        LockObject(&Receiver);
        Status = ReadStream(&Receiver, &Mdl, Size, 0, &Count);
        HOST_CHECK(Status == STATUS_SUCCESS && Count == Size && !memcmp(Output, Data + Size, Size));
        Status = ReadStream(&Receiver, &Mdl, Size, 0, &Count);
        HOST_CHECK(Status == STATUS_SUCCESS && Count == Size && !memcmp(Output, Data, Size));
        UnlockObject(&Receiver);
        HOST_CHECK(Tx->snd_wnd == TCP_WND && Rx->rcv_wnd == TCP_WND);
        HOST_CHECK(IsListEmpty(&Receiver.PacketQueue) && !Entries);
    }
    else
    {
        HOST_CHECK(Queued(&Receiver) == 0 && !RecvEvents);
        HOST_CHECK(Tx->lastack == Start && Rx->rcv_nxt == Start + (Case == 3));
    }
    FreeReceived(&Receiver);
    HOST_CHECK(!Entries);
    ClosePcb(Tx);
    ClosePcb(Rx);
}

static void
SetChecksums(struct pbuf *Packet)
{
    struct ip_hdr *Ip = Packet->payload;
    struct tcp_hdr *Tcp = (struct tcp_hdr *)(Ip + 1);
    ip4_addr_t Source = { Ip->src.addr }, Destination = { Ip->dest.addr };

    Ip->_chksum = 0;
    Ip->_chksum = inet_chksum(Ip, IP_HLEN);
    HOST_CHECK(!pbuf_remove_header(Packet, IP_HLEN));
    Tcp->chksum = 0;
    Tcp->chksum = inet_chksum_pseudo(Packet, IP_PROTO_TCP, Packet->tot_len, &Source, &Destination);
    HOST_CHECK(!pbuf_add_header(Packet, IP_HLEN));
}

static struct pbuf *
Segment(PTCP_PCB Pcb, unsigned Offset, unsigned Size, unsigned Flags)
{
    struct pbuf *Packet = pbuf_alloc(PBUF_RAW, IP_HLEN + TCP_HLEN + Size, PBUF_RAM);
    struct ip_hdr *Ip;
    struct tcp_hdr *Tcp;

    if (!Packet)
        abort();
    Ip = Packet->payload;
    Tcp = (struct tcp_hdr *)(Ip + 1);
    memset(Ip, 0, IP_HLEN + TCP_HLEN);
    IPH_VHL_SET(Ip, 4, 5);
    IPH_LEN_SET(Ip, lwip_htons(Packet->len));
    IPH_PROTO_SET(Ip, IP_PROTO_TCP);
    IPH_TTL_SET(Ip, 64);
    Ip->src.addr = ip_2_ip4(&Pcb->remote_ip)->addr;
    Ip->dest.addr = ip_2_ip4(&Pcb->local_ip)->addr;
    Tcp->src = lwip_htons(Pcb->remote_port);
    Tcp->dest = lwip_htons(Pcb->local_port);
    Tcp->seqno = lwip_htonl(Pcb->rcv_nxt + Offset);
    Tcp->ackno = lwip_htonl(Pcb->lastack);
    Tcp->wnd = lwip_htons(8192);
    TCPH_HDRLEN_FLAGS_SET(Tcp, 5, Flags);
    memcpy(Tcp + 1, Data + Offset, Size);
    SetChecksums(Packet);
    return Packet;
}

static void
CheckJoinedChecksum(void)
{
    CONNECTION_ENDPOINT Receiver;
    PTCP_PCB Pcb = Open(&Receiver, ESTABLISHED);
    struct netif Interface = {0};
    static const unsigned Sizes[] = {2, 1, 3, 1460, 1459, 1460, 7, 9, 31745, 29349};
    struct pbuf *Head;
    unsigned Length = Sizes[0];

    Pcb->local_port = 445;
    Pcb->remote_port = 54321;
    Pcb->rcv_nxt = UINT32_MAX - 1000;
    Pcb->rcv_wnd = TCP_WND;
    StreamActive = FALSE;
    Head = Segment(Pcb, 0, Length, TCP_ACK);
    for (unsigned i = 1; i < sizeof(Sizes) / sizeof(Sizes[0]); ++i)
    {
        unsigned Flags = TCP_ACK | (i + 1 == sizeof(Sizes) / sizeof(Sizes[0]) ? TCP_PSH : 0);
        struct pbuf *Next = Segment(Pcb, Length, Sizes[i], Flags);
        HOST_CHECK(JoinInputSegments(&Interface, Head, Next));
        Length += Sizes[i];
        HOST_CHECK(Head->tot_len == IP_HLEN + TCP_HLEN + Length);
        HOST_CHECK(!InputTcpChecksum(Head));
    }
    HOST_CHECK(Head->tot_len == MAXUSHORT);
    FinishInputSegments(Head);
    HOST_CHECK(!inet_chksum(Head->payload, IP_HLEN) && !InputTcpChecksum(Head));
    HOST_CHECK(pbuf_free(Head) == sizeof(Sizes) / sizeof(Sizes[0]));
    ClosePcb(Pcb);
}

static void
CheckInputJoin(unsigned Case)
{
    CONNECTION_ENDPOINT Receiver, Other;
    PTCP_PCB Recent = NULL;
    PTCP_PCB Pcb = Open(&Receiver, ESTABLISHED);
    struct netif Interface = {0};
    struct pbuf *Head, *Next;
    struct ip_hdr *Ip;
    struct tcp_hdr *Tcp;
    UCHAR Output[4096], Before[1600];
    unsigned Size = Case == 18 ? 33000 : 1459;
    BOOLEAN Joined;

    Pcb->local_port = 445;
    Pcb->remote_port = 54321;
    Pcb->flags = TF_WND_SCALE;
    Pcb->rcv_nxt = UINT32_MAX - 1000;
    Pcb->rcv_wnd = TCP_WND;
    StreamActive = FALSE;
    Head = Segment(Pcb, 0, Size, TCP_ACK);
    Next = Segment(Pcb, Size, Size, TCP_ACK);
    Ip = Next->payload;
    Tcp = (struct tcp_hdr *)(Ip + 1);
    switch (Case)
    {
        case 1: Tcp->seqno = lwip_htonl(Pcb->rcv_nxt + Size - 1); break;
        case 2: Tcp->seqno = lwip_htonl(Pcb->rcv_nxt + Size + 1); break;
        case 3: Tcp->dest++; break;
        case 4: Tcp->ackno++; break;
        case 5: Tcp->wnd++; break;
        case 6: TCPH_SET_FLAG(Tcp, TCP_FIN); break;
        case 7: TCPH_HDRLEN_SET(Tcp, 8); break;
        case 8: IPH_OFFSET_SET(Ip, lwip_htons(IP_MF)); break;
        case 9: IPH_VHL_SET(Ip, 4, 6); break;
        case 10: Ip->src.addr++; break;
        case 11: IPH_TOS_SET(Ip, 1); break;
        case 12: Pcb->rcv_wnd = Size * 2 - 1; break;
        case 13: StreamActive = TRUE; break;
        case 14: Pcb->rcv_nxt++; break;
        case 19: IPH_LEN_SET(Ip, lwip_htons(Next->len - 1)); break;
        case 20: Pcb->netif_idx = 2; break;
        case 21: TCPH_SET_FLAG(Tcp, TCP_RST); break;
        case 22: TCPH_SET_FLAG(Tcp, TCP_URG); break;
        case 23:
            Recent = Open(&Other, ESTABLISHED);
            Recent->local_port = Pcb->local_port;
            Recent->remote_port = Pcb->remote_port + 1;
            HOST_CHECK(tcp_active_pcbs == Recent && Recent->next == Pcb);
            break;
        default: HOST_CHECK(Case == 0 || (Case >= 15 && Case <= 18)); break;
    }
    SetChecksums(Next);
    if (Case == 15) Ip->_chksum ^= 1;
    if (Case == 16) ((UCHAR *)Next->payload)[Next->len - 1] ^= 1;
    if (Case == 17) ((UCHAR *)Head->payload)[Head->len - 1] ^= 1;
    if (Next->len <= sizeof(Before))
        memcpy(Before, Next->payload, Next->len);
    Joined = JoinInputSegments(&Interface, Head, Next);
    HOST_CHECK_MSG(Joined == (Case == 0 || Case == 23), "case %u", Case);
    if (!Joined)
    {
        HOST_CHECK(!Head->next && Head->tot_len == IP_HLEN + TCP_HLEN + Size);
        HOST_CHECK(!Next->next && Next->tot_len == IP_HLEN + TCP_HLEN + Size);
        HOST_CHECK(Next->payload == Ip && Next->ref == 1 && Head->ref == 1);
        if (Next->len <= sizeof(Before))
            HOST_CHECK(!memcmp(Before, Next->payload, Next->len));
        pbuf_free(Next);
    }
    else
    {
        struct pbuf *Last = Segment(Pcb, Size * 2, 1, TCP_ACK | TCP_PSH);
        struct pbuf *After = Segment(Pcb, Size * 2 + 1, 23, TCP_ACK);
        HOST_CHECK(JoinInputSegments(&Interface, Head, Last));
        HOST_CHECK(!JoinInputSegments(&Interface, Head, After));
        pbuf_free(After);
        FinishInputSegments(Head);
        Ip = Head->payload;
        Tcp = (struct tcp_hdr *)(Ip + 1);
        HOST_CHECK(Head->tot_len == IP_HLEN + TCP_HLEN + Size * 2 + 1);
        HOST_CHECK(lwip_ntohs(IPH_LEN(Ip)) == Head->tot_len);
        HOST_CHECK(!inet_chksum(Ip, IP_HLEN) && !InputTcpChecksum(Head));
        HOST_CHECK(TCPH_FLAGS(Tcp) == (TCP_ACK | TCP_PSH));
        HOST_CHECK(pbuf_copy_partial(Head, Output, sizeof(Output), IP_HLEN + TCP_HLEN) == Size * 2 + 1);
        HOST_CHECK(!memcmp(Output, Data, Size * 2 + 1));
    }
    HOST_CHECK(pbuf_free(Head) == (Joined ? 3 : 1));
    if (Recent)
    {
        HOST_CHECK(tcp_active_pcbs == Recent && Recent->next == Pcb);
        ClosePcb(Recent);
    }
    ClosePcb(Pcb);
}

int main(void)
{
    for (unsigned i = 0; i < sizeof(Data); ++i)
        Data[i] = (UCHAR)(i ^ (i >> 8) ^ (i >> 16));
    CheckRead();
    CheckReadFailure();
    CheckWrite(127, 65535, 0, FALSE, -1, 65535);
    CheckWrite(127, 65536, 0, FALSE, -1, 65536);
    CheckWrite(127, sizeof(Data), 0, FALSE, -1, TCP_SND_BUF);
    CheckWrite(127, sizeof(Data), 0, FALSE, 0, 0);
    CheckWrite(127, sizeof(Data), 0, FALSE, 1, 65535);
    CheckWrite(127, sizeof(Data), TDI_SEND_EXPEDITED, FALSE, -1, 65535);
    CheckWrite(127, sizeof(Data), 0, TRUE, -1, 65535);
    CheckWrite(10, sizeof(Data), 0, FALSE, -1, 65535);
    for (unsigned i = 0; i <= 10; ++i)
        CheckLocalDelivery(i);
    for (unsigned i = 0; i <= 23; ++i)
        CheckInputJoin(i);
    CheckJoinedChecksum();
    return HOST_CHECK_DONE();
}
