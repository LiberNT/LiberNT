/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bind RFC 8684 capability negotiation and data mappings to TCP sequence space
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mptcp_internal.h"

static u8_t Slot = LWIP_TCP_PCB_NUM_EXT_ARG_ID_INVALID;
static u8_t ListenerMarker;
static MP_PRIMARY *Registry[256];

MP_LEG *
MpLeg(const struct tcp_pcb *Pcb)
{
    MP_LEG *Leg;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    if (!Pcb || Slot == LWIP_TCP_PCB_NUM_EXT_ARG_ID_INVALID || Pcb->state == LISTEN)
        return NULL;
    Leg = tcp_ext_arg_get(Pcb, Slot);
    LWIP_ASSERT("subflow owner", !Leg || Leg->Pcb == Pcb);
    return Leg;
}

static MP_PRIMARY *
Primary(const struct tcp_pcb *Pcb)
{
    MP_LEG *Leg = MpLeg(Pcb);

    return Leg ? Leg->Root : NULL;
}

MP_PRIMARY *
MpLookup(const u8_t *Token)
{
    MP_PRIMARY *State;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    for (State = Registry[*Token]; State; State = State->Next)
    {
        LWIP_ASSERT("registered connection", State->Registered);
        if (!memcmp(State->Connection.Local.Token, Token, 4))
            return State;
    }
    return NULL;
}

static void
Unregister(MP_PRIMARY *State)
{
    MP_PRIMARY **Link;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    if (!State->Registered)
        return;
    Link = &Registry[State->Connection.Local.Token[0]];
    while (*Link != State)
    {
        LWIP_ASSERT("token is present", *Link != NULL);
        Link = &(*Link)->Next;
    }
    *Link = State->Next;
    State->Registered = 0;
    State->Next = NULL;
}

static void
Destroy(u8_t Id, void *Data)
{
    MP_LEG *Leg = Data;
    MP_PRIMARY *State = Leg->Root;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    LWIP_ASSERT("subflow slot", Id == Slot);
    LWIP_ASSERT("attached subflow", Leg->Pcb != NULL);
    LWIP_UNUSED_ARG(Id);
    if (Leg->Index == State->Owner)
        Unregister(State);
    LWIP_ASSERT("live path", State->Alive && Leg->Index < MP_PATH_COUNT);
    if (Leg->BoundPort)
        MpTcpReleasePort(Leg->Pcb, Leg->BoundPort);
    --State->Alive;
    Leg->Pcb = NULL;
    if (State->Paths)
        MpDetachPath(Leg);
    if (!State->Alive)
    {
        LWIP_ASSERT("retired token", !State->Registered);
        MpClear(State, sizeof(*State));
        mem_free(State);
    }
}

void
MpInstall(MP_PRIMARY *State, struct tcp_pcb *Pcb, u8_t Index)
{
    static const struct tcp_ext_arg_callbacks Callbacks = {Destroy, NULL};
    MP_LEG *Leg;

    LWIP_ASSERT("path index", Index < MP_PATH_COUNT);
    Leg = &State->Leg[Index];

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    LWIP_ASSERT("free slot", !Leg->Pcb);
    if (Slot == LWIP_TCP_PCB_NUM_EXT_ARG_ID_INVALID)
        Slot = tcp_ext_arg_alloc_id();
    LWIP_ASSERT("subflow count", State->Alive < MP_PATH_COUNT);
    ++State->Alive;
    Leg->Pcb = Pcb;
    Leg->Root = State;
    Leg->Index = Index;
    tcp_ext_arg_set_callbacks(Pcb, Slot, &Callbacks);
    tcp_ext_arg_set(Pcb, Slot, Leg);
}

static void
ResetPrimary(MP_PRIMARY *State)
{
    MP_LEG Original = State->Leg[0];

    LWIP_ASSERT("no joined flow", !State->Paths);
    Unregister(State);
    MpClear(State, sizeof(*State));
    State->Leg[0] = Original;
    State->Alive = 1;
}

static int
Attach(struct tcp_pcb *Pcb, const MP_OPTION *Syn)
{
    MP_PRIMARY *State = Primary(Pcb);
    MP_PRIMARY **Bucket;
    unsigned Attempt;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    LWIP_ASSERT("primary state", Pcb->state == (Syn ? SYN_RCVD : CLOSED));
    if (State)
    {
        LWIP_ASSERT("active retry", !Syn);
        ResetPrimary(State);
    }
    else
    {
        State = mem_calloc(1, sizeof(*State));
        if (!State)
            return 0;
        MpInstall(State, Pcb, 0);
    }
    for (Attempt = 0; Attempt < 4; ++Attempt)
    {
        if (!MpOpen(&State->Connection, Syn, &State->Handshake))
            return 0;
        if (!MpLookup(State->Connection.Local.Token))
        {
            Bucket = &Registry[State->Connection.Local.Token[0]];
            State->Next = *Bucket;
            *Bucket = State;
            State->Registered = 1;
            return 1;
        }
        ResetPrimary(State);
    }
    State->Connection.State = MpFallback;
    return 0;
}

void
MpTcpPin(struct tcp_pcb *Pcb)
{
    MP_PRIMARY *State = Primary(Pcb);

    LWIP_ASSERT("primary state", State && !State->Paths);
    State->Pinned = 1;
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
        MpLeg(Child)->RemoteIsn = Header->seqno;
        if (!ip_addr_isany(&Listener->local_ip))
            MpTcpPin(Child);
    }
}

int
MpTcpPending(const struct tcp_pcb *Pcb)
{
    MP_PRIMARY *State = Primary(Pcb);

    return State && (State->Connection.State == MpSynSent || State->Connection.State == MpSynReceived ||
                     (State->Paths && MpTcpJoined(Pcb) && (Pcb->state == SYN_SENT || Pcb->state == SYN_RCVD)));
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

const u8_t *
MpPayload(const struct pbuf *Packet, u16_t Offset, int Checksum, void **Copy)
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
    Data = MpPayload(Packet, 0, Connection->Checksum, &Copy);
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
    ResetPrimary(State);
    State->Connection.State = MpFallback;
    State->Handshake = Final;
    State->Reserved = 28;
}

int
MpTcpDataFin(struct tcp_pcb *Pcb, int TcpFin)
{
    MP_PRIMARY *State = Primary(Pcb);

    if (!State || State->Paths)
        return TcpFin;
    /* A mapped DATA_FIN consumes one DSN, even when this subflow stays
     * open. Wait for TCP to close any gap before acknowledging the FIN. */
    if (!State->Connection.ReceiveFin && State->Coverage.Fin)
    {
        MP_CONNECTION *Connection = &State->Connection;
        u32_t Relative = Pcb->rcv_nxt - State->Leg[0].RemoteIsn;
        uint64_t End = Absolute(&Connection->Remote, Relative, Connection->ReceiveNext);

        if (End + !TcpFin == State->Coverage.Highest)
        {
            Connection->ReceiveNext = State->Coverage.Highest;
            Connection->ReceiveFin = 1;
            tcp_ack_now(Pcb);
        }
    }
    if (!State->Connection.ReceiveFin)
        return TcpFin;
    if (State->EofDelivered || (!TcpFin && Pcb->refused_data))
        return 0;
    State->EofDelivered = 1;
    return 1;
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
    if (State->Paths)
        return MpPathInput(MpLeg(Pcb), Header, First, Second, Length, Packet);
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
            ResetPrimary(State);
            State->Connection.State = MpFallback;
            return 1;
        }
        if (Next.Initiator)
            State->Leg[0].RemoteIsn = Header->seqno;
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
        if (Start == Pcb->rcv_nxt && !Packet->tot_len && !Fin)
            MpPathSignal(&State->Leg[0], Header, First, Second, Length);
        if (Next.ReceiveFin && Packet->tot_len)
            return 0;
        if (!Next.ReceiveFin)
            Next.ReceiveNext = Absolute(&Next.Remote, Pcb->rcv_nxt - State->Leg[0].RemoteIsn, Next.ReceiveNext);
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
            if (!Packet->tot_len && (!Fin || Next.ReceiveFin))
                return 1;
            if (!Validate(State, &Next, NULL, Packet, Header->seqno - State->Leg[0].RemoteIsn, Fin))
                return 0;
            State->Connection = Next;
            return 1;
        }
        if (!Packet->tot_len && (!Fin || Next.ReceiveFin) && Option.Size >= 4 &&
            (Option.Bytes[2] >> 4) == 2 && (Option.Bytes[3] & 0x10))
        {
            MP_MAPPING Mapping;

            if (Pcb->refused_data || Header->seqno != Pcb->rcv_nxt || !MpReadMapping(&Next, &Option, NULL, 0, &Mapping) ||
                Mapping.Relative || Mapping.Length != 1 || !Mapping.Fin ||
                Mapping.Sequence != Next.ReceiveNext - Next.ReceiveFin)
                return 0;
            Next.ReceiveNext = Mapping.Sequence + 1;
            Next.ReceiveFin = 1;
            State->Connection = Next;
            tcp_ack_now(Pcb);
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
        !Validate(State, &Next, &Option, Packet, Header->seqno - State->Leg[0].RemoteIsn, Fin && !Next.ReceiveFin))
        return 0;
    if (Handshake)
        State->Handshake = Reply;
    if (!Handshake && Option.Size && (Option.Bytes[2] >> 4) == 2)
        State->DssReceived = 1;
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
    if (State->Paths)
        return Base + MpPathLength(MpLeg(Pcb), 0);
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

    if (State && State->Signal.Size && State->Leg[State->Owner].Pcb == Pcb)
        return Base + ((State->Signal.Size + 3) & ~3U);
    if (State && State->Paths)
        return Base + MpPathLength(MpLeg(Pcb), 1);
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
    u32_t Relative = lwip_ntohl(Header->seqno) - State->Leg[0].LocalIsn;
    u32_t Ack = lwip_ntohl(Header->ackno) - State->Leg[0].RemoteIsn;
    const u8_t *Data;
    void *Copy;
    int Result;

    if (!Size && !Fin && RepeatCapable(&Next))
    {
        *Output = State->Handshake;
        return 1;
    }
    if (!Next.ReceiveFin)
        Next.ReceiveNext = Absolute(&Next.Remote, Ack, Next.ReceiveNext);
    Next.SendNext = Absolute(&Next.Local, Relative, Next.SendNext);
    Next.SendFin = 0;
    Flow.State = MpEstablished;
    Flow.SendNext = Relative;
    Flow.Credit = UINT32_MAX;
    Data = MpPayload(Packet, Offset, Next.Checksum, &Copy);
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
        if (State->Signal.Size && State->Leg[State->Owner].Pcb == Pcb && Packet->tot_len == TCPH_HDRLEN_BYTES(Header) &&
            (TCPH_FLAGS(Header) & (TCP_ACK | TCP_FIN | TCP_SYN)) == TCP_ACK)
            Output = State->Signal;
        else if (State->Paths)
        {
            if (!MpPathOutput(MpLeg(Pcb), Header, Packet, &Output))
                return NULL;
        }
        else if (State->Connection.State == MpFallback)
        {
            Output = State->Handshake;
            State->Handshake.Size = 0;
        }
        else if (TCPH_FLAGS(Header) & TCP_SYN)
        {
            State->Leg[0].LocalIsn = lwip_ntohl(Header->seqno);
            Output = State->Handshake;
        }
        else if (State->Connection.State != MpEstablished)
            Output.Size = 0;
        else if (!EncodeData(State, Header, Packet, &Output))
            return NULL;
        LWIP_ASSERT("MPTCP option fits", Output.Size <= Size);
        if (Output.Size > Size)
            return NULL;
        if (Output.Size && (Output.Bytes[2] >> 4) == 2)
            State->DssSent = 1;
        memcpy(Options, Output.Bytes, Output.Size);
    }
    return Options + Size / 4;
}
