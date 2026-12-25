/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Authenticated same-address subflows, data scheduling and loss recovery
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mptcp_internal.h"
#include <lwip/ip.h>

#define MP_RX_BYTES (64U * 1024U)
#define MP_TX_BYTES (256U * 1024U)
#define MP_PATH_COUNT 2

typedef struct _MP_TX
{
    struct _MP_TX *Next;
    uint64_t Sequence;
    u32_t Start[MP_PATH_COUNT];
    u16_t Size;
    u8_t Sent;
    u8_t Flags;
    u8_t Data[1];
} MP_TX;

struct _MP_PATHS
{
    MP_SUBFLOW Flow[MP_PATH_COUNT];
    MP_OPTION Join;
    MP_OPTION Proof;
    MP_WINDOW Window;
    MP_TX *Head;
    MP_TX *Tail;
    MP_TX *Pending;
    uint64_t End;
    u32_t Bytes;
    u16_t LocalPort;
    u16_t RemotePort;
    u16_t Retry;
    u8_t Retries;
    u8_t Writing;
    u8_t Eof;
    u8_t ReturningCredit;
    u32_t DataAge;
    u8_t Storage[MP_RX_BYTES + MP_RX_BYTES / 8];
};

static int
Ready(MP_PRIMARY *State)
{
    struct tcp_pcb *Owner = State->Leg[0].Pcb;
    MP_CONNECTION *Connection = &State->Connection;

    return Owner && Owner->state == ESTABLISHED && !State->Paths && State->DssReceived &&
           Connection->State == MpEstablished && Connection->Confirmed &&
           !Connection->SendFin && !Connection->ReceiveFin && !Owner->refused_data &&
           !Owner->unsent && !Owner->unacked && Connection->SendUna == Connection->SendNext &&
           (!State->Coverage.Valid || State->Coverage.Highest == Connection->ReceiveNext) &&
           (u32_t)(Connection->ReceiveNext - Connection->Remote.Initial) == Owner->rcv_nxt - State->Leg[0].RemoteIsn &&
#if TCP_QUEUE_OOSEQ
           !Owner->ooseq &&
#endif
           !(Owner->flags & (TF_RXCLOSED | TF_CLOSEPEND)) && MpTcpCanHash();
}

static int
Prepare(MP_PRIMARY *State, struct tcp_pcb *Child, const MP_OPTION *Request)
{
    MP_PATHS *Paths = mem_calloc(1, sizeof(*Paths));
    struct tcp_pcb *Owner = State->Leg[0].Pcb;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    LWIP_ASSERT("unpaired", !State->Paths && !State->Leg[1].Pcb);
    if (!Paths)
        return 0;
    if (!MpWindow(&Paths->Window, Paths->Storage, sizeof(Paths->Storage)) ||
        !MpJoin(&State->Connection, &Paths->Flow[1], Request, &Paths->Join))
    {
        MpClear(Paths, offsetof(MP_PATHS, Storage));
        mem_free(Paths);
        return 0;
    }
    Paths->Flow[0].State = MpEstablished;
    Paths->LocalPort = Owner->local_port;
    Paths->RemotePort = Owner->remote_port;
    Paths->End = State->Connection.SendNext;
    if (tcp_nagle_disabled(Owner))
        tcp_nagle_disable(Child);
    State->Paths = Paths;
    MpInstall(State, Child, 1);
    return 1;
}

static void
Start(MP_PRIMARY *State)
{
    struct tcp_pcb *Owner = State->Leg[0].Pcb;
    struct tcp_pcb *Child;

    if (!State->DssSent)
    {
        tcp_send_empty_ack(Owner);
        return;
    }
    Child = tcp_alloc_spare(Owner->prio);
    if (!Child)
        return;
    Child->netif_idx = Owner->netif_idx;
    Child->tos = Owner->tos;
    Child->ttl = Owner->ttl;
    IP_SET_TYPE_VAL(Child->local_ip, IP_GET_TYPE(&Owner->local_ip));
    IP_SET_TYPE_VAL(Child->remote_ip, IP_GET_TYPE(&Owner->remote_ip));
    State->Attempted = 1;
    if (tcp_bind(Child, &Owner->local_ip, 0) != ERR_OK || !MpTcpAllowPath(Owner, Child))
    {
        tcp_abandon(Child, 0);
        return;
    }
    if (!Prepare(State, Child, NULL))
    {
        MpTcpReleasePort(Child, Child->local_port);
        tcp_abandon(Child, 0);
        return;
    }
    State->BoundPort = Child->local_port;
    if (tcp_connect(Child, &Owner->remote_ip, Owner->remote_port, NULL) != ERR_OK)
        tcp_abandon(Child, 0);
}

struct tcp_pcb *
MpTcpJoin(struct tcp_pcb_listen *Listener, const struct tcp_hdr *Header, u16_t First, const u8_t *Second, u16_t Length)
{
    MP_PRIMARY *State;
    struct tcp_pcb *Owner, *Child;
    MP_OPTION Request;

    if (!MpTcpListenerMatches((struct tcp_pcb *)Listener, 1) ||
        !MpFindOption((const u8_t *)(Header + 1), First, Second, Length, 1, &Request) || Request.Size != 12)
        return NULL;
    State = MpLookup(Request.Bytes + 4);
    if (!State || !Ready(State))
        return NULL;
    Owner = State->Leg[0].Pcb;
    if (Owner->local_port != Header->dest || !ip_addr_cmp(&Owner->local_ip, ip_current_dest_addr()) ||
        !ip_addr_cmp(&Owner->remote_ip, ip_current_src_addr()))
        return NULL;
    Child = tcp_alloc_spare(Owner->prio);
    if (!Child)
        return NULL;
    if (!Prepare(State, Child, &Request))
    {
        tcp_abandon(Child, 0);
        return NULL;
    }
    State->Leg[1].RemoteIsn = Header->seqno;
    return Child;
}

u16_t
MpTcpPort(const struct tcp_pcb *Pcb, int Remote)
{
    MP_LEG *Leg = MpLeg(Pcb);

    if (Leg && Leg->Root->Paths)
        return Remote ? Leg->Root->Paths->RemotePort : Leg->Root->Paths->LocalPort;
    return Remote ? Pcb->remote_port : Pcb->local_port;
}

int
MpTcpJoined(const struct tcp_pcb *Pcb)
{
    MP_LEG *Leg = MpLeg(Pcb);

    return Leg && Leg->Index == 1;
}

int
MpTcpPaired(const struct tcp_pcb *Pcb)
{
    MP_LEG *Leg = MpLeg(Pcb);

    return Leg && Leg->Root->Paths;
}

static void
FreeList(MP_TX *Tx)
{
    while (Tx)
    {
        MP_TX *Next = Tx->Next;

        mem_free(Tx);
        Tx = Next;
    }
}

void
MpDetachPath(MP_LEG *Leg)
{
    MP_PRIMARY *State = Leg->Root;
    MP_PATHS *Paths = State->Paths;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    LWIP_ASSERT("detached", !Leg->Pcb);
    Paths->Flow[Leg->Index].State = MpClosed;
    if (!State->Leg[1 - Leg->Index].Pcb)
    {
        FreeList(Paths->Head);
        MpClear(Paths, offsetof(MP_PATHS, Storage));
        mem_free(Paths);
        State->Paths = NULL;
    }
}

void
MpTcpLost(struct tcp_pcb *Pcb)
{
    MP_LEG *Leg = MpLeg(Pcb);
    MP_PRIMARY *State;
    MP_LEG *Other;

    if (!Leg || !Leg->Root->Paths)
        return;
    State = Leg->Root;
    Other = &State->Leg[1 - Leg->Index];
    if (!State->Paths->Eof && State->Owner == Leg->Index && Other->Pcb && Other->Pcb->state == ESTABLISHED &&
        State->Paths->Flow[Other->Index].State == MpEstablished && !Pcb->refused_data &&
        !(Pcb->flags & TF_RXCLOSED) && MpTcpPromote(Pcb, Other->Pcb))
    {
        State->Owner = Other->Index;
        tcp_arg(Pcb, NULL);
        tcp_recv(Pcb, NULL);
        tcp_err(Pcb, NULL);
        tcp_sent(Pcb, NULL);
        tcp_poll(Pcb, NULL, 0);
    }
}

static void
Retire(MP_PRIMARY *State)
{
    MP_PATHS *Paths = State->Paths;
    MP_TX *Tx;

    while ((Tx = Paths->Head) != NULL && Tx->Sent &&
           State->Connection.SendUna - (Tx->Sequence + Tx->Size) <= INT64_MAX)
    {
        unsigned i;

        for (i = 0; i < MP_PATH_COUNT; ++i)
        {
            struct tcp_pcb *Pcb = State->Leg[i].Pcb;

            if ((Tx->Sent & (1U << i)) && Pcb && TCP_SEQ_LT(Pcb->lastack, Tx->Start[i] + Tx->Size))
                return;
        }
        LWIP_ASSERT("accounted mapping", Paths->Bytes >= sizeof(*Tx) + Tx->Size);
        Paths->Bytes -= (u32_t)sizeof(*Tx) + Tx->Size;
        Paths->Head = Tx->Next;
        if (!Paths->Head)
            Paths->Tail = NULL;
        mem_free(Tx);
    }
}

static void
Measure(MP_PRIMARY *State, MP_SUBFLOW *Flows, int Sending)
{
    unsigned i;

    for (i = 0; i < MP_PATH_COUNT; ++i)
    {
        struct tcp_pcb *Pcb = State->Leg[i].Pcb;
        MP_SUBFLOW *Flow = &Flows[i];
        u32_t Window;

        *Flow = State->Paths->Flow[i];
        Flow->Credit = 0;
        if (!Pcb || Flow->State != MpEstablished || (Pcb->state != ESTABLISHED && Pcb->state != CLOSE_WAIT))
        {
            Flow->State = MpClosed;
            continue;
        }
        Flow->Rtt = Pcb->sa > 0 ? (u32_t)Pcb->sa : 8;
        Flow->InFlight = Pcb->snd_lbb - Pcb->lastack;
        Flow->SlowStartThreshold = Pcb->ssthresh;
        Flow->Recovery = !!(Pcb->flags & (TF_INFR | TF_RTO));
        Window = Pcb->cwnd;
        if (Sending)
        {
            if (Pcb->unsent)
                continue;
            Window = LWIP_MIN(Window, Pcb->snd_wnd);
        }
        if (Window > Flow->InFlight)
            Flow->Credit = Window - Flow->InFlight;
        if (Sending)
            Flow->Credit = LWIP_MIN(Flow->Credit, Pcb->snd_buf);
    }
}

int
MpTcpIncrease(struct tcp_pcb *Pcb, u32_t Acked)
{
    MP_LEG *Leg = MpLeg(Pcb);
    MP_SUBFLOW Flows[MP_PATH_COUNT], *Flow;

    if (!Leg || !Leg->Root->Paths)
        return 0;
    Measure(Leg->Root, Flows, 0);
    Flow = &Flows[Leg->Index];
    if (Flows[1 - Leg->Index].State != MpEstablished || Flow->Credit < Acked)
        return 0;
    Flow->InFlight += Acked;
    Flow->Credit -= Acked;
    if (!MpSubflowAck(Flows, MP_PATH_COUNT, Leg->Index, Acked, Pcb->mss))
        return 0;
    Pcb->cwnd = (tcpwnd_size_t)LWIP_MIN(TCP_WND_MAX(Pcb), Flow->Credit + Flow->InFlight);
    return 1;
}

static int
Send(MP_PRIMARY *State, MP_TX *Tx, unsigned Index)
{
    struct tcp_pcb *Pcb = State->Leg[Index].Pcb;
    MP_PATHS *Paths = State->Paths;
    err_t Error;
    u32_t Start = Pcb->snd_lbb;

    LWIP_ASSERT("ready path", Pcb && !Pcb->unsent);
    LWIP_ASSERT("mapping reusable", !(Tx->Sent & (1U << Index)) || TCP_SEQ_GEQ(Pcb->lastack, Tx->Start[Index] + Tx->Size));
    Paths->Writing = 1;
    Error = tcp_write(Pcb, Tx->Data, Tx->Size, Tx->Flags | TCP_WRITE_FLAG_COPY);
    Paths->Writing = 0;
    if (Error != ERR_OK)
        return 0;
    if (!Tx->Sent)
    {
        LWIP_ASSERT("in sequence", State->Connection.SendNext == Tx->Sequence);
        State->Connection.SendNext += Tx->Size;
        Paths->Pending = Tx->Next;
    }
    Tx->Start[Index] = Start;
    Tx->Sent |= (u8_t)(1U << Index);
    tcp_output(Pcb);
    return 1;
}

static void
Pump(MP_PRIMARY *State)
{
    MP_PATHS *Paths = State->Paths;
    MP_TX *Tx;
    MP_SUBFLOW Flows[MP_PATH_COUNT], *Best;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    Retire(State);
    for (Tx = Paths->Head; Tx && Tx->Sent; Tx = Tx->Next)
    {
        unsigned From = Tx->Sent == 1 ? 0 : 1;
        struct tcp_pcb *Original = State->Leg[From].Pcb;

        if (Tx->Sent == 3 || (Original && !Original->nrtx && !(Original->flags & TF_INFR)) ||
            State->Connection.SendUna - (Tx->Sequence + Tx->Size) <= INT64_MAX)
            continue;
        Measure(State, Flows, 1);
        if (Flows[1 - From].Credit < Tx->Size || !Send(State, Tx, 1 - From))
            break;
    }
    while ((Tx = Paths->Pending) != NULL)
    {
        Measure(State, Flows, 1);
        Best = MpSelect(Flows, MP_PATH_COUNT, Tx->Size);
        if (!Best)
        {
            for (unsigned i = 0; i < MP_PATH_COUNT; ++i)
            {
                struct tcp_pcb *Pcb = State->Leg[i].Pcb;

                if (Flows[i].State == MpEstablished && !Flows[i].InFlight && !Pcb->unsent &&
                    Pcb->snd_wnd < Tx->Size && Pcb->cwnd >= Tx->Size)
                {
                    Best = &Flows[i];
                    break;
                }
            }
        }
        if (!Best || !Send(State, Tx, (unsigned)(Best - Flows)))
            break;
    }
}

int
MpTcpWrite(struct tcp_pcb *Pcb, const void *Data, u16_t Size, u8_t Flags, err_t *Result)
{
    MP_LEG *Leg = MpLeg(Pcb);
    MP_PATHS *Paths;
    MP_TX *First = NULL, *Last = NULL;
    u32_t Offset = 0, Bytes = 0;
    u16_t Limit;
    MP_SUBFLOW Flows[MP_PATH_COUNT];
    u32_t Available;

    Paths = Leg ? Leg->Root->Paths : NULL;
    if (!Paths || Paths->Writing || !Size)
        return 0;
    *Result = ERR_CONN;
    if (Leg->Index != Leg->Root->Owner || Leg->Root->Connection.SendFin ||
        (Pcb->state != ESTABLISHED && Pcb->state != CLOSE_WAIT))
        return 1;
    Retire(Leg->Root);
    Limit = Pcb->mss > 40 ? Pcb->mss - 40 : 1;
    Measure(Leg->Root, Flows, 1);
    Available = LWIP_MAX(Flows[0].Credit, Flows[1].Credit);
    if (Available && Available < Limit && (Size + Available - 1) / Available <= 1024)
        Limit = (u16_t)Available;
    *Result = ERR_MEM;
    while (Offset < Size)
    {
        u16_t Chunk = (u16_t)LWIP_MIN(Size - Offset, Limit);
        MP_TX *Tx;

        Bytes += (u32_t)sizeof(*Tx) + Chunk;
        Tx = Bytes <= MP_TX_BYTES - Paths->Bytes ? mem_calloc(1, sizeof(*Tx) + Chunk) : NULL;
        if (!Tx)
        {
            FreeList(First);
            return 1;
        }
        Tx->Sequence = Paths->End + Offset;
        Tx->Size = Chunk;
        Tx->Flags = Flags;
        memcpy(Tx->Data, (const u8_t *)Data + Offset, Chunk);
        if (Last)
            Last->Next = Tx;
        else
            First = Tx;
        Last = Tx;
        Offset += Chunk;
    }
    if (Paths->Tail)
        Paths->Tail->Next = First;
    else
        Paths->Head = First;
    Paths->Tail = Last;
    if (!Paths->Pending)
        Paths->Pending = First;
    Paths->Bytes += Bytes;
    Paths->End += Size;
    Pump(Leg->Root);
    *Result = ERR_OK;
    return 1;
}

int
MpTcpDeferFin(struct tcp_pcb *Pcb)
{
    MP_LEG *Leg = MpLeg(Pcb);

    return Leg && Leg->Root->Paths && Leg->Index == Leg->Root->Owner &&
           Leg->Root->Paths->End != Leg->Root->Connection.SendUna && !Leg->Root->Connection.SendFin;
}

static int
Authenticate(MP_LEG *Leg, const struct tcp_hdr *Header, const MP_OPTION *Request)
{
    MP_PRIMARY *State = Leg->Root;
    MP_PATHS *Paths = State->Paths;
    MP_SUBFLOW *Flow = &Paths->Flow[Leg->Index];
    int Active = Flow->State == MpSynSent;

    if ((!Active && Header->seqno != Leg->Pcb->rcv_nxt) || !MpTcpCanHash())
        return 0;
    if (!MpAuthenticate(&State->Connection, Flow, Request, &Paths->Join))
        return 0;
    if (Active)
    {
        Leg->RemoteIsn = Header->seqno;
        Paths->Retry = 1;
    }
    else
        Paths->Proof = *Request;
    return 1;
}

int
MpPathInput(MP_LEG *Leg, const struct tcp_hdr *Header, u16_t First, const u8_t *Second, u16_t Length, const struct pbuf *Packet)
{
    MP_PRIMARY *State = Leg->Root;
    MP_PATHS *Paths = State->Paths;
    MP_SUBFLOW *Flow = &Paths->Flow[Leg->Index];
    struct tcp_pcb *Pcb = Leg->Pcb;
    MP_CONNECTION Next = State->Connection;
    MP_MAPPING Map, Span = Leg->Span;
    MP_OPTION Option;
    const u8_t *Data;
    void *Copy;
    u16_t Size = Packet->tot_len;
    u8_t Flags = TCPH_FLAGS(Header);
    int Valid;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    if (Flow->State == MpSynSent || Flow->State == MpSynReceived)
    {
        if (Size || (Flags & TCP_FIN) || !MpFindOption((const u8_t *)(Header + 1), First, Second, Length, 1, &Option))
            return 0;
        return Authenticate(Leg, Header, &Option);
    }
    if (!(Flags & TCP_ACK) || TCP_SEQ_GT(Header->ackno, Pcb->snd_nxt) ||
        Header->seqno != Pcb->rcv_nxt || Size + !!(Flags & TCP_FIN) > Pcb->rcv_wnd)
        return 0;
    if (Flow->State == MpPreEstablished)
    {
        if (Header->ackno != Pcb->snd_nxt || Size || (Flags & TCP_FIN) ||
            !MpJoinAcknowledged(&Next, Flow))
            return 0;
        Paths->Join.Size = 0;
    }
    if (Flow->State != MpEstablished)
        return 0;
    if (MpFindOption((const u8_t *)(Header + 1), First, Second, Length, 1, &Option))
    {
        if (!Leg->Index || Size || Option.Size != Paths->Proof.Size || memcmp(Option.Bytes, Paths->Proof.Bytes, Option.Size) != 0)
            return 0;
        tcp_ack_now(Pcb);
        return 1;
    }
    MpFindOption((const u8_t *)(Header + 1), First, Second, Length, 2, &Option);
    Data = MpPayload(Packet, 0, 1, &Copy);
    Valid = MpReadSpan(&Next, &Span, Option.Size ? &Option : NULL, Data, Size, Header->seqno - Leg->RemoteIsn, &Map);
    if (Valid && Map.Length)
    {
        u32_t Buffered = Paths->Window.Buffered;

        if (Next.ReceiveNext - (Map.Sequence + Map.Length) > INT64_MAX)
            Valid = MpReceive(&Next, &Paths->Window, &Map, Data, Size);
        if (Valid)
        {
            LWIP_ASSERT("unique receive bytes", Paths->Window.Buffered - Buffered <= Size);
            Leg->Duplicate = (u16_t)(Size - (Paths->Window.Buffered - Buffered));
            tcp_ack_now(Pcb);
        }
    }
    if (Copy)
        mem_free(Copy);
    if (Valid)
    {
        Leg->Span = Span;
        if (Next.SendUna != State->Connection.SendUna)
            Paths->DataAge = 0;
        State->Connection = Next;
    }
    return Valid;
}

u8_t
MpPathLength(MP_LEG *Leg, int Ack)
{
    MP_PATHS *Paths = Leg->Root->Paths;

    if (Leg->Index && Paths->Join.Size)
        return Paths->Join.Size;
    return Ack ? 12 : 28;
}

int
MpPathOutput(MP_LEG *Leg, const struct tcp_hdr *Header, const struct pbuf *Packet, MP_OPTION *Output)
{
    MP_PRIMARY *State = Leg->Root;
    MP_PATHS *Paths = State->Paths;
    MP_CONNECTION Next = State->Connection;
    MP_SUBFLOW Flow = Paths->Flow[Leg->Index];
    u32_t Sequence = lwip_ntohl(Header->seqno);
    u16_t Offset = TCPH_HDRLEN_BYTES(Header);
    u16_t Size = Packet->tot_len - Offset;
    int Fin = !!(TCPH_FLAGS(Header) & TCP_FIN) && Leg->Index == State->Owner;
    const u8_t *Data;
    void *Copy;
    int Valid;

    if (Leg->Index && Paths->Join.Size)
    {
        if (TCPH_FLAGS(Header) & TCP_SYN)
            Leg->LocalIsn = Sequence;
        *Output = Paths->Join;
        return !Size;
    }
    if (Size)
    {
        MP_TX *Tx;

        for (Tx = Paths->Head; Tx; Tx = Tx->Next)
        {
            u32_t Skip = Sequence - Tx->Start[Leg->Index];

            if ((Tx->Sent & (1U << Leg->Index)) && Skip < Tx->Size && Size <= Tx->Size - Skip)
            {
                Next.SendNext = Tx->Sequence + Skip;
                break;
            }
        }
        if (!Tx)
            return 0;
    }
    else if (Fin)
        Next.SendNext = Paths->End;
    Next.SendFin = 0;
    Flow.Credit = UINT32_MAX;
    Flow.SendNext = Sequence - Leg->LocalIsn;
    Data = MpPayload(Packet, Offset, Next.Checksum, &Copy);
    Valid = MpMap(&Next, &Flow, Data, Size, Fin, Output);
    if (Copy)
        mem_free(Copy);
    if (Valid && Fin)
    {
        State->Connection.SendNext = Next.SendNext;
        State->Connection.SendFin = 1;
    }
    return Valid;
}

u16_t
MpTcpCredit(struct tcp_pcb *Pcb, u16_t Length)
{
    MP_LEG *Leg = MpLeg(Pcb);
    struct tcp_pcb *Other;
    u16_t Credit;

    if (!Leg || !Leg->Root->Paths || Leg->Root->Paths->ReturningCredit || Leg->Index != Leg->Root->Owner)
        return Length;
    Other = Leg->Root->Leg[1 - Leg->Index].Pcb;
    if (!Other || Other->state != ESTABLISHED)
        return Length;
    Credit = (u16_t)LWIP_MIN(Length, TCP_WND_MAX(Other) - Other->rcv_wnd);
    if (Credit)
        tcp_recved(Other, Credit);
    return Length - Credit;
}

err_t
MpTcpDeliver(struct tcp_pcb *Pcb)
{
    MP_LEG *Leg = MpLeg(Pcb);
    MP_PRIMARY *State = Leg->Root;
    MP_PATHS *Paths = State->Paths;
    struct tcp_pcb *Owner = State->Leg[State->Owner].Pcb;
    MP_WINDOW *Window = &Paths->Window;
    err_t Error = ERR_OK;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    if (Leg->Duplicate)
    {
        Paths->ReturningCredit = 1;
        tcp_recved(Pcb, Leg->Duplicate);
        Paths->ReturningCredit = 0;
        Leg->Duplicate = 0;
    }
    if (Owner && Paths->Pending)
        Pump(State);
    if (!Owner || Owner->refused_data || (Owner->flags & TF_RXCLOSED))
        return ERR_OK;
    while (Window->Ready)
    {
        u16_t Size = (u16_t)LWIP_MIN(Window->Ready, 16384U);
        struct pbuf *Buffer = pbuf_alloc(PBUF_RAW, Size, PBUF_RAM);
        u32_t Drained;

        if (!Buffer)
            return ERR_MEM;
        LWIP_ASSERT("contiguous receive buffer", Buffer->len == Size);
        Drained = MpDrain(Window, Buffer->payload, Size);
        LWIP_ASSERT("complete delivery", Drained == Size);
        LWIP_UNUSED_ARG(Drained);
        TCP_EVENT_RECV(Owner, Buffer, ERR_OK, Error);
        if (Error == ERR_ABRT)
            return Owner == Pcb ? ERR_ABRT : ERR_OK;
        if (Error != ERR_OK)
        {
            Owner->refused_data = Buffer;
            return Error;
        }
    }
    if (State->Connection.ReceiveFin && !Paths->Eof)
    {
        Paths->Eof = 1;
        TCP_EVENT_CLOSED(Owner, Error);
    }
    return Owner == Pcb ? Error : ERR_OK;
}

void
MpTcpTimer(struct tcp_pcb *Pcb)
{
    MP_LEG *Leg = MpLeg(Pcb);
    MP_PRIMARY *State;
    MP_PATHS *Paths;
    struct tcp_pcb *Owner;

    if (!Leg)
        return;
    State = Leg->Root;
    Paths = State->Paths;
    if (!Paths)
    {
        if (State->Connection.Initiator && !State->Connection.RemoteNoJoin && !State->Attempted && Ready(State))
            Start(State);
        return;
    }
    Owner = State->Leg[State->Owner].Pcb;
    if (Owner != Pcb)
    {
        MP_SUBFLOW *Flow = &Paths->Flow[Leg->Index];

        if (!Owner || Owner->state == TIME_WAIT || Flow->State == MpRejected)
        {
            tcp_abandon(Pcb, 0);
            return;
        }
        if (Flow->State == MpPreEstablished && Paths->Retry)
            --Paths->Retry;
        if (Flow->State == MpPreEstablished && !Paths->Retry)
        {
            if (Paths->Retries >= TCP_SYNMAXRTX)
            {
                tcp_abandon(Pcb, 1);
                return;
            }
            ++Paths->Retries;
            Paths->Retry = (u16_t)(1U << LWIP_MIN(Paths->Retries, 7));
            tcp_send_empty_ack(Pcb);
        }
        return;
    }
    if (!State->Connection.SendFin && Paths->Head && Paths->Head->Sent && State->Connection.SendUna != State->Connection.SendNext &&
        ++Paths->DataAge >= (u32_t)LWIP_MAX(Pcb->rto, 1) * (TCP_SLOW_INTERVAL / TCP_FAST_INTERVAL))
    {
        MP_TX *Tx = Paths->Head;
        MP_SUBFLOW Flows[MP_PATH_COUNT];

        while (Tx && State->Connection.SendUna - (Tx->Sequence + Tx->Size) <= INT64_MAX)
            Tx = Tx->Next;
        LWIP_ASSERT("outstanding data", Tx && Tx->Sent);
        Measure(State, Flows, 1);
        for (unsigned i = 0; Tx && Tx->Sent && i < MP_PATH_COUNT; ++i)
        {
            unsigned Target = Tx->Sent == 1 ? 1 - i : i;
            struct tcp_pcb *Other = State->Leg[Target].Pcb;

            if (Flows[Target].Credit < Tx->Size)
                continue;
            if (Tx->Sent & (1U << Target))
            {
                if (TCP_SEQ_LT(Other->lastack, Tx->Start[Target] + Tx->Size))
                    continue;
            }
            if (Send(State, Tx, Target))
                Paths->DataAge = 0;
            break;
        }
    }
    Pump(State);
    MpTcpDeliver(Pcb);
}
