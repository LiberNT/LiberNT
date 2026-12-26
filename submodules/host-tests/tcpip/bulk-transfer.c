/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     Exercise bulk TDI transfers with scaled TCP windows
 */

#include "wfp-glue.h"
#include <lwip/inet_chksum.h>
#include <lwip/prot/ip4.h>

static UCHAR Data[TCP_SND_BUF + 1];

u32_t sys_now(void) { return 0; }

typedef UCHAR *PUCHAR;
typedef struct { PUCHAR Data; ULONG Size; } MDL, *PMDL;
#define MmGetMdlByteCount(m) ((m)->Size)
#define MmGetSystemAddressForMdlSafe(m,p) ((m)->Data)
#define MAXUSHORT UINT16_MAX
#define TDI_RECEIVE_PEEK 0x80
#define STATUS_RECEIVE_EXPEDITED ((NTSTATUS)0x40000010)
#define STATUS_DATA_ERROR ((NTSTATUS)0xC000003E)
#define STATUS_INVALID_BUFFER_SIZE ((NTSTATUS)0xC0000206)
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
#include "stream-read.h"
#undef tcp_recved
#undef pbuf_copy_partial

static void CheckRead(void)
{
    CONNECTION_ENDPOINT Connection;
    PTCP_PCB Pcb = Open(&Connection, ESTABLISHED);
    static UCHAR Output[6 * 16384];
    MDL Mdl = {Output, sizeof(Output)};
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
    MDL Mdl = {Output, sizeof(Output)};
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
    MDL Mdl = {Output, sizeof(Output)};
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
    HOST_CHECK(!Receiver.Locked && !Sender.Locked);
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
    return HOST_CHECK_DONE();
}
