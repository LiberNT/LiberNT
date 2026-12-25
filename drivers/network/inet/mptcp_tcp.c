/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bind RFC 8684 capability negotiation and data mappings to TCP sequence space
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <lwip/priv/tcp_priv.h>
#include <lwip/mem.h>
#include <string.h>
#include "mptcp.h"
#include "mptcp_tcp.h"

typedef struct
{
    MP_CONNECTION Connection;
    MP_COVERAGE Coverage;
    MP_OPTION Handshake;
    u32_t LocalIsn;
    u32_t RemoteIsn;
    u8_t Reserved;
} MP_PRIMARY;

static u8_t Slot = LWIP_TCP_PCB_NUM_EXT_ARG_ID_INVALID;
static u8_t ListenerMarker;

static MP_PRIMARY *
Primary(const struct tcp_pcb *Pcb)
{
    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    if (!Pcb || Slot == LWIP_TCP_PCB_NUM_EXT_ARG_ID_INVALID || Pcb->state == LISTEN)
        return NULL;
    return tcp_ext_arg_get(Pcb, Slot);
}

static void
Destroy(u8_t Id, void *Data)
{
    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    LWIP_ASSERT("primary slot", Id == Slot);
    LWIP_UNUSED_ARG(Id);
    LWIP_ASSERT("primary subflow", Data != NULL);
    MpClear(Data, sizeof(MP_PRIMARY));
    mem_free(Data);
}

static int
Attach(struct tcp_pcb *Pcb, const MP_OPTION *Syn)
{
    static const struct tcp_ext_arg_callbacks Callbacks = {Destroy, NULL};
    MP_PRIMARY *State = Primary(Pcb);

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    LWIP_ASSERT("primary state", Pcb->state == (Syn ? SYN_RCVD : CLOSED));
    if (State)
    {
        LWIP_ASSERT("active retry", !Syn);
        MpClear(State, sizeof(*State));
    }
    else
    {
        State = mem_calloc(1, sizeof(*State));
        if (!State)
            return 0;
        if (Slot == LWIP_TCP_PCB_NUM_EXT_ARG_ID_INVALID)
            Slot = tcp_ext_arg_alloc_id();
        tcp_ext_arg_set_callbacks(Pcb, Slot, &Callbacks);
        tcp_ext_arg_set(Pcb, Slot, State);
    }
    return MpOpen(&State->Connection, Syn, &State->Handshake);
}

int
MpTcpConnect(struct tcp_pcb *Pcb)
{
    return Pcb && Pcb->state == CLOSED && MpTcpCanHash() && Attach(Pcb, NULL);
}

void
MpTcpListen(struct tcp_pcb *Pcb)
{
    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    LWIP_ASSERT("listener", Pcb->state == LISTEN);
    if (Slot == LWIP_TCP_PCB_NUM_EXT_ARG_ID_INVALID)
        Slot = tcp_ext_arg_alloc_id();
    tcp_ext_arg_set(Pcb, Slot, &ListenerMarker);
}

int
MpTcpListenerMatches(const struct tcp_pcb *Listener, int Multipath)
{
    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    LWIP_ASSERT("listener", Listener->state == LISTEN);
    return (Slot != LWIP_TCP_PCB_NUM_EXT_ARG_ID_INVALID && tcp_ext_arg_get(Listener, Slot) == &ListenerMarker) == !!Multipath;
}

void
MpTcpPassive(struct tcp_pcb_listen *Listener, struct tcp_pcb *Child, const struct tcp_hdr *Header,
             u16_t First, const u8_t *Second, u16_t Length)
{
    MP_OPTION Syn;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    if (MpTcpListenerMatches((const struct tcp_pcb *)Listener, 1) &&
        MpFindOption((const u8_t *)(Header + 1), First, Second, Length, 0, &Syn) &&
        MpTcpCanHash() && Attach(Child, &Syn))
    {
        Primary(Child)->RemoteIsn = Header->seqno;
    }
}

int
MpTcpPending(const struct tcp_pcb *Pcb)
{
    MP_PRIMARY *State = Primary(Pcb);

    return State && (State->Connection.State == MpSynSent || State->Connection.State == MpSynReceived);
}

int
MpTcpEstablished(const struct tcp_pcb *Pcb)
{
    MP_PRIMARY *State = Primary(Pcb);

    return State && State->Connection.State == MpEstablished;
}

static uint64_t
Absolute(const MP_PEER *Peer, u32_t Relative, uint64_t Reference)
{
    u32_t Delta = (u32_t)Peer->Initial + Relative - (u32_t)Reference;

    return Delta <= INT32_MAX ? Reference + Delta : Reference - (0U - Delta);
}

static const u8_t *
Payload(const struct pbuf *Packet, u16_t Offset, int Checksum, void **Copy)
{
    u16_t Size;

    LWIP_ASSERT("TCP data offset", Offset <= Packet->tot_len);
    Size = Packet->tot_len - Offset;
    *Copy = NULL;
    if (!Size || !Checksum)
        return Packet->payload;
    if (Packet->len == Packet->tot_len)
        return (const u8_t *)Packet->payload + Offset;
    *Copy = mem_malloc(Size);
    if (!*Copy)
        return NULL;
    return pbuf_copy_partial(Packet, *Copy, Size, Offset) == Size ? *Copy : NULL;
}

static int
Validate(MP_PRIMARY *State, MP_CONNECTION *Connection, const MP_OPTION *Option, const struct pbuf *Packet, u32_t Relative, int Fin)
{
    void *Copy;
    uint64_t Sequence;
    const u8_t *Data;
    int Valid;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    LWIP_ASSERT("negotiated mapping", Connection->State == MpEstablished);
    LWIP_ASSERT("range count", State->Coverage.Count <= LWIP_ARRAYSIZE(State->Coverage.Ranges));
    Sequence = Absolute(&Connection->Remote, Relative, Connection->ReceiveNext);
    Data = Payload(Packet, 0, Connection->Checksum, &Copy);
    Valid = MpReadPrimary(Connection, &State->Coverage, Option, Data, Packet->tot_len, Sequence, Fin);
    LWIP_ASSERT("range capacity", State->Coverage.Count <= LWIP_ARRAYSIZE(State->Coverage.Ranges));
    if (Copy)
        mem_free(Copy);
    return Valid;
}

static void
Revert(struct tcp_pcb *Pcb, MP_PRIMARY *State, int Notify)
{
    MP_OPTION Final = {0};

    LWIP_ASSERT("established fallback", State->Connection.State == MpEstablished);
    if (Notify && MpSendInfinite(&State->Connection, &Final))
        tcp_ack_now(Pcb);
    MpClear(State, sizeof(*State));
    State->Connection.State = MpFallback;
    State->Handshake = Final;
    State->Reserved = 28;
}

int
MpTcpInput(struct tcp_pcb *Pcb, const struct tcp_hdr *Header, u16_t First,
           const u8_t *Second, u16_t Length, const struct pbuf *Packet)
{
    MP_PRIMARY *State = Primary(Pcb);
    MP_CONNECTION Next;
    MP_OPTION Option, Reply = {0};
    u8_t Flags = TCPH_FLAGS(Header);
    int Fin = !!(Flags & TCP_FIN);
    int Handshake;

    if (!State || State->Connection.State == MpFallback)
        return 1;
    Next = State->Connection;
    Handshake = Next.State == MpSynSent || Next.State == MpSynReceived;
    if (Handshake)
    {
        if (Next.State == MpSynReceived && Header->seqno != Pcb->rcv_nxt)
            return 0;
        if (!MpTcpCanHash())
            return 0;
        MpFindOption((const u8_t *)(Header + 1), First, Second, Length, 0, &Option);
        if (!MpConfirm(&Next, &Option, &Reply))
        {
            MpClear(State, sizeof(*State));
            State->Connection.State = MpFallback;
            return 1;
        }
        if (Next.Initiator)
            State->RemoteIsn = Header->seqno;
    }
    else
    {
        u32_t Start = Header->seqno;
        u32_t End = Start + Packet->tot_len + Fin;
        u32_t Right = Pcb->rcv_nxt + Pcb->rcv_wnd;

        if (!(Flags & TCP_ACK) || TCP_SEQ_GT(Header->ackno, Pcb->snd_nxt))
            return 0;
        if (Start == End)
        {
            if (Start != Pcb->rcv_nxt && (TCP_SEQ_LT(Start, Pcb->rcv_nxt) || TCP_SEQ_GEQ(Start, Right)))
                return 0;
        }
        else if (!Pcb->rcv_wnd || TCP_SEQ_GEQ(Start, Right) || TCP_SEQ_LEQ(End, Pcb->rcv_nxt))
            return 0;
        Next.ReceiveNext = Absolute(&Next.Remote, Pcb->rcv_nxt - State->RemoteIsn, Next.ReceiveNext);
        if (!MpFindOption((const u8_t *)(Header + 1), First, Second, Length, 2, &Option) &&
            !MpFindOption((const u8_t *)(Header + 1), First, Second, Length, 0, &Option))
        {
            if (!Next.Confirmed && TCP_SEQ_GT(Header->ackno, Pcb->lastack) && Next.SendUna == Next.Local.Initial + 1 &&
                Next.SendNext != Next.SendUna)
            {
                Revert(Pcb, State, 1);
                return 1;
            }
            if (!Next.Confirmed && Header->seqno == Pcb->rcv_nxt && (Packet->tot_len || Fin))
            {
                Revert(Pcb, State, 0);
                return 1;
            }
            if (!Packet->tot_len && !Fin)
                return 1;
            if (!Validate(State, &Next, NULL, Packet, Header->seqno - State->RemoteIsn, Fin))
                return 0;
            State->Connection = Next;
            return 1;
        }
        if (MpReadInfinite(&Next, &Option))
        {
            Revert(Pcb, State, 0);
            return 1;
        }
        if (!Packet->tot_len && !Fin && Option.Size == 20 && Option.Bytes[2] == 1)
            return 1;
    }
    if ((!Handshake || Packet->tot_len || Fin) &&
        !Validate(State, &Next, &Option, Packet, Header->seqno - State->RemoteIsn, Fin))
        return 0;
    if (Handshake)
        State->Handshake = Reply;
    State->Connection = Next;
    return 1;
}

u8_t
MpTcpLength(const struct tcp_pcb *Pcb, u8_t Base)
{
    MP_PRIMARY *State = Primary(Pcb);
    u8_t Extra;

    if (!State)
        return Base;
    if (State->Connection.State == MpFallback)
        return Base + State->Reserved;
    Extra = State->Connection.State == MpEstablished ? 28 : State->Handshake.Size;
    LWIP_ASSERT("TCP option capacity", Base + Extra <= 40);
    return Base + Extra;
}

static int
RepeatCapable(const MP_CONNECTION *Connection)
{
    return Connection->Initiator && !Connection->Confirmed && Connection->SendNext == Connection->Local.Initial + 1;
}

u8_t
MpTcpAckLength(const struct tcp_pcb *Pcb, u8_t Base)
{
    MP_PRIMARY *State = Primary(Pcb);

    if (State && State->Connection.State == MpFallback)
        return Base + (State->Handshake.Size ? 20 : 0);
    if (!State || State->Connection.State != MpEstablished)
        return MpTcpLength(Pcb, Base);
    return Base + (RepeatCapable(&State->Connection) ? 20 : 12);
}

static int
EncodeData(MP_PRIMARY *State, const struct tcp_hdr *Header, const struct pbuf *Packet, MP_OPTION *Output)
{
    MP_CONNECTION Next = State->Connection;
    MP_SUBFLOW Flow = {0};
    u16_t Offset = TCPH_HDRLEN_BYTES(Header);
    u16_t Size = Packet->tot_len - Offset;
    int Fin = !!(TCPH_FLAGS(Header) & TCP_FIN);
    u32_t Relative = lwip_ntohl(Header->seqno) - State->LocalIsn;
    u32_t Ack = lwip_ntohl(Header->ackno) - State->RemoteIsn;
    const u8_t *Data;
    void *Copy;
    int Result;

    if (!Size && !Fin && RepeatCapable(&Next))
    {
        *Output = State->Handshake;
        return 1;
    }
    Next.ReceiveNext = Absolute(&Next.Remote, Ack, Next.ReceiveNext);
    Next.SendNext = Absolute(&Next.Local, Relative, Next.SendNext);
    Next.SendFin = 0;
    Flow.State = MpEstablished;
    Flow.SendNext = Relative;
    Flow.Credit = UINT32_MAX;
    Data = Payload(Packet, Offset, Next.Checksum, &Copy);
    Result = MpMap(&Next, &Flow, Data, Size, Fin, Output);
    if (Copy)
        mem_free(Copy);
    if (!Result)
        return 0;
    if ((Size || Fin) && Next.SendNext - State->Connection.SendNext <= INT64_MAX)
    {
        State->Connection.SendNext = Next.SendNext;
        State->Connection.SendFin = Next.SendFin;
    }
    State->Connection.ReceiveNext = Next.ReceiveNext;
    return 1;
}

u32_t *
MpTcpOptions(struct pbuf *Packet, const struct tcp_hdr *Header, const struct tcp_pcb *Pcb, u32_t *Options)
{
    MP_PRIMARY *State = Primary(Pcb);
    MP_OPTION Output;
    u8_t Size;

    if (!State)
        return Options;
    Size = TCPH_HDRLEN_BYTES(Header) - (u8_t)((u8_t *)Options - (u8_t *)Packet->payload);
    LWIP_ASSERT("reserved TCP options", Size <= 40);
    if (Size > 40)
        return NULL;
    memset(Options, 1, Size);
    if (!(TCPH_FLAGS(Header) & TCP_RST))
    {
        if (State->Connection.State == MpFallback)
        {
            Output = State->Handshake;
            State->Handshake.Size = 0;
        }
        else if (TCPH_FLAGS(Header) & TCP_SYN)
        {
            State->LocalIsn = lwip_ntohl(Header->seqno);
            Output = State->Handshake;
        }
        else if (State->Connection.State != MpEstablished)
            Output.Size = 0;
        else if (!EncodeData(State, Header, Packet, &Output))
            return NULL;
        LWIP_ASSERT("MPTCP option fits", Output.Size <= Size);
        if (Output.Size > Size)
            return NULL;
        memcpy(Options, Output.Bytes, Output.Size);
    }
    return Options + Size / 4;
}
