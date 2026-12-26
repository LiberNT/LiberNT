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
RetireEvents(MP_LEG *Leg)
{
    MP_PRIMARY *State = Leg->Root;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    if (Leg->Joined)
    {
        Leg->Joined = 0;
        MpPathEvent(Leg, MpEventSubClosed, NULL);
    }
    if (State->Created && Leg->Index == State->Owner)
    {
        State->Created = 0;
        MpPathEvent(Leg, MpEventClosed, NULL);
    }
}

void
MpTcpTimeWait(struct tcp_pcb *Pcb)
{
    MP_LEG *Leg = MpLeg(Pcb);

    LWIP_ASSERT("retiring socket", Pcb->state == TIME_WAIT);
    if (Leg)
        RetireEvents(Leg);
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
    if (Leg->Staged)
        pbuf_free(Leg->Staged);
    if (Leg->BoundPort)
        MpTcpReleasePort(Leg->Pcb, Leg->BoundPort);
    RetireEvents(Leg);
    --State->Alive;
    Leg->Pcb = NULL;
    if (State->Paths)
        MpDetachPath(Leg);
    if (!State->Alive)
    {
        LWIP_ASSERT("retired token", !State->Registered);
        MpPolicyRelease(State->Policy);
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
    Leg->Traffic.LastSent = Leg->Traffic.LastReceived = Leg->Traffic.LastAck = sys_now();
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
    if (Original.Staged)
    {
        pbuf_free(Original.Staged);
        Original.Staged = NULL;
        Original.Filled = 0;
    }
    if (State->Created)
        MpPathEvent(&State->Leg[0], MpEventClosed, NULL);
    Unregister(State);
    MpPolicyRelease(State->Policy);
    MpClear(State, sizeof(*State));
    MpClear(&Original.Traffic, sizeof(Original.Traffic));
    Original.HighSequence = 0;
    Original.Measuring = 0;
    Original.Rtt = Original.Deviation = 0;
    State->Leg[0] = Original;
    State->Alive = 1;
}

static int
Attach(struct tcp_pcb *Pcb, const MP_OPTION *Syn, int Pinned)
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
            MP_TRAFFIC *Traffic = &State->Leg[0].Traffic;

            State->LastSent = State->LastReceived = State->LastAck = sys_now();
            Traffic->LastSent = Traffic->LastReceived = Traffic->LastAck = State->LastAck;
            State->Pinned = !!Pinned;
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

int
MpTcpConnect(struct tcp_pcb *Pcb, int Pinned)
{
    return Pcb && Pcb->state == CLOSED && MpTcpCanHash() && Attach(Pcb, NULL, Pinned);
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

static void
FreePolicy(u8_t Id, void *Data)
{
    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    LWIP_ASSERT("listener slot", Id == Slot);
    LWIP_ASSERT("listener policy", Data != &ListenerMarker);
    LWIP_UNUSED_ARG(Id);
    MpPolicyRelease(((MP_MANAGER *)Data)->Policy);
}

void
MpTcpSetPolicy(struct tcp_pcb *Pcb, MP_POLICY *Policy, int Userspace)
{
    static const struct tcp_ext_arg_callbacks Callbacks = {FreePolicy, NULL};

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    if (!Policy)
        return;
    MpPolicyReference(Policy);
    if (Pcb->state == LISTEN)
    {
        LWIP_ASSERT("new listener", tcp_ext_arg_get(Pcb, Slot) == &ListenerMarker);
        tcp_ext_arg_set_callbacks(Pcb, Slot, &Callbacks);
        LWIP_ASSERT("listener manager", Policy->Managers[!!Userspace].Policy == Policy);
        tcp_ext_arg_set(Pcb, Slot, &Policy->Managers[!!Userspace]);
    }
    else
    {
        MP_PRIMARY *State = Primary(Pcb);

        LWIP_ASSERT("new primary", State != NULL);
        LWIP_ASSERT("policy assigned once", !State->Policy);
        State->Policy = Policy;
        State->Userspace = !!Userspace;
    }
}

int
MpTcpListenerMatches(const struct tcp_pcb *Listener, int Multipath)
{
    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    LWIP_ASSERT("listener", Listener->state == LISTEN);
    return (Slot != LWIP_TCP_PCB_NUM_EXT_ARG_ID_INVALID && tcp_ext_arg_get(Listener, Slot) != NULL) == !!Multipath;
}

static MP_MANAGER *
ListenerManager(const struct tcp_pcb_listen *Listener)
{
    const struct tcp_pcb *Pcb = (const struct tcp_pcb *)Listener;
    void *Policy;

    LWIP_ASSERT("multipath listener", MpTcpListenerMatches(Pcb, 1));
    Policy = tcp_ext_arg_get(Pcb, Slot);
    return Policy == &ListenerMarker ? NULL : Policy;
}

MP_POLICY *
MpListenerPolicy(const struct tcp_pcb_listen *Listener)
{
    MP_MANAGER *Manager = ListenerManager(Listener);

    return Manager ? Manager->Policy : NULL;
}

void
MpTcpPassive(struct tcp_pcb_listen *Listener, struct tcp_pcb *Child, const struct tcp_hdr *Header,
             u16_t First, const u8_t *Second, u16_t Length)
{
    MP_OPTION Syn;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    if (MpTcpListenerMatches((const struct tcp_pcb *)Listener, 1) &&
        MpFindOption((const u8_t *)(Header + 1), First, Second, Length, 0, &Syn) &&
        MpTcpCanHash() && Attach(Child, &Syn, !ip_addr_isany(&Listener->local_ip)))
    {
        MP_MANAGER *Manager = ListenerManager(Listener);

        if (Manager)
            MpTcpSetPolicy(Child, Manager->Policy, Manager->Userspace);
        MpLeg(Child)->RemoteIsn = Header->seqno;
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

uint64_t
MpReceiveSequence(const MP_PRIMARY *State)
{
    const MP_CONNECTION *Connection = &State->Connection;
    const MP_LEG *PrimaryLeg = &State->Leg[0];

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    if (State->Paths || Connection->ReceiveFin || PrimaryLeg->Staged)
        return Connection->ReceiveNext;
    LWIP_ASSERT("primary receive sequence", PrimaryLeg->Pcb != NULL);
    return Absolute(&Connection->Remote, PrimaryLeg->Pcb->rcv_nxt - PrimaryLeg->RemoteIsn, Connection->ReceiveNext);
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

/* TCP may acknowledge a prefix before the checksum permits a Data ACK. */
int
MpStageMapping(MP_LEG *Leg, MP_CONNECTION *Next, const MP_OPTION *Option, const u8_t *Data,
               u16_t Size, u32_t Relative, int Fin, MP_MAPPING *Map)
{
    MP_MAPPING Fragment = {0};
    struct tcp_pcb *Pcb = Leg->Pcb;
    u16_t Length;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    LWIP_ASSERT("negotiated checksum", Next->Checksum && Size);
    LWIP_ASSERT("incomplete mapping", !Leg->Staged || Leg->Filled < Leg->Staged->len);
    if (!Data || (Option && Option->Size && !MpReadFragment(Next, Option, Data, Size, &Fragment)))
        return 0;
    if (Leg->Staged)
    {
        const MP_MAPPING *Saved = &Leg->Span;

        if (Fragment.Length && (Fragment.Sequence != Saved->Sequence || Fragment.Relative != Saved->Relative ||
            Fragment.Length != Saved->Length || Fragment.Fin != Saved->Fin || Fragment.Checksum != Saved->Checksum))
            return 0;
        /* TCP retransmits can include the prefix that lwIP will trim. */
        u32_t Offset = Relative - Saved->Relative;
        if (Offset > Leg->Filled || Leg->Filled - Offset >= Size)
            return 0;
        Data += Leg->Filled - Offset;
        Size -= Leg->Filled - Offset;
        Relative = Saved->Relative + Leg->Filled;
        Fragment = *Saved;
    }
    if (!Fragment.Length || Relative != Fragment.Relative + Leg->Filled ||
        (!Leg->Root->Paths && Fragment.Sequence != Next->ReceiveNext))
        return 0;
    Length = Fragment.Length - Fragment.Fin;
    if (Leg->Filled >= Length || Size > Length - Leg->Filled ||
        (Fin && (Leg->Filled + Size != Length || (!Leg->Root->Paths && !Fragment.Fin))))
        return 0;
    if (!Leg->Staged && Size < Length)
    {
        Leg->Staged = pbuf_alloc(PBUF_RAW, Length, PBUF_RAM);
        if (!Leg->Staged)
            return 0;
        LWIP_ASSERT("contiguous mapping", Leg->Staged->len == Length);
        Leg->Span = Fragment;
    }
    if (Leg->Staged)
    {
        memcpy((u8_t *)Leg->Staged->payload + Leg->Filled, Data, Size);
        if (Leg->Filled + Size < Length)
        {
            Leg->Filled += Size;
            Map->Length = 0;
            tcp_ack_now(Pcb);
            return 1;
        }
        Data = Leg->Staged->payload;
    }
    if (!MpVerifyMapping(&Fragment, Data, Length))
    {
        if (Leg->Root->Paths)
        {
            MpFailure(Fragment.Sequence, &Leg->Join);
            Leg->Failed = 1;
        }
        else
        {
            MpFailure(Fragment.Sequence, &Leg->Root->Signal);
            tcp_send_empty_ack(Pcb);
            Leg->Root->Signal.Size = 0;
        }
        return 0;
    }
    *Map = Fragment;
    return 1;
}

err_t
MpTcpVerified(struct tcp_pcb *Pcb, struct pbuf **Packet, int Fin)
{
    MP_LEG *Leg = MpLeg(Pcb);

    if (!Leg)
        return ERR_OK;
    if (Leg->Failed)
    {
        LWIP_ASSERT("invalid mapping discarded", !*Packet);
        MpTcpLost(Pcb);
        tcp_abort(Pcb);
        return ERR_ABRT;
    }
    if (Leg->Staged && Leg->Root->Connection.State == MpFallback)
    {
        struct pbuf *Prefix = Leg->Staged;

        /* TCP trims the acknowledged prefix on retransmission, so recheck it with the new suffix. */
        LWIP_ASSERT("pending suffix", Leg->Filled < Prefix->len);
        if (*Packet)
        {
            u16_t Take = LWIP_MIN(Prefix->len - Leg->Filled, (*Packet)->tot_len);
            u16_t Copied = pbuf_copy_partial(*Packet, (u8_t *)Prefix->payload + Leg->Filled, Take, 0);

            LWIP_ASSERT("in-order TCP data", Copied == Take);
            Leg->Filled += Copied;
            *Packet = pbuf_free_header(*Packet, Copied);
        }
        if (Leg->Filled < Prefix->len && !Fin)
            return ERR_OK;
        if (Leg->Filled != Prefix->len || !MpVerifyMapping(&Leg->Span, Prefix->payload, Prefix->len))
        {
            if (*Packet)
            {
                pbuf_free(*Packet);
                *Packet = NULL;
            }
            tcp_abort(Pcb);
            return ERR_ABRT;
        }
        if (*Packet)
            pbuf_cat(Prefix, *Packet);
        *Packet = Prefix;
        Leg->Staged = NULL;
        Leg->Filled = 0;
    }
    else if (*Packet && Leg->Staged && !Leg->Root->Paths)
    {
        pbuf_free(*Packet);
        *Packet = NULL;
        if (Leg->Filled == Leg->Staged->len)
        {
            *Packet = Leg->Staged;
            Leg->Staged = NULL;
            Leg->Filled = 0;
        }
    }
    return ERR_OK;
}

static int
CheckedPrimary(MP_PRIMARY *State, MP_CONNECTION *Next, const MP_OPTION *Option, const struct pbuf *Packet, u32_t Sequence, int Fin)
{
    MP_LEG *Leg = &State->Leg[0];
    struct tcp_pcb *Pcb = Leg->Pcb;
    MP_MAPPING Map;
    const u8_t *Data;
    void *Copy;
    int Valid;

    if ((Sequence != Pcb->rcv_nxt && (!Leg->Staged || Pcb->rcv_nxt - Sequence >= Packet->tot_len)) ||
        Packet->tot_len + Fin - (Pcb->rcv_nxt - Sequence) > Pcb->rcv_wnd)
        return 0;
    Data = MpPayload(Packet, 0, 1, &Copy);
    Valid = MpStageMapping(Leg, Next, Option, Data, Packet->tot_len, Sequence - Leg->RemoteIsn, Fin, &Map);
    if (Copy)
        mem_free(Copy);
    if (Valid && Map.Length)
    {
        Next->ReceiveNext = Map.Sequence + Map.Length;
        Next->ReceiveFin = Map.Fin;
        if (Leg->Staged)
            Leg->Filled = Leg->Staged->len;
        tcp_ack_now(Pcb);
    }
    return Valid;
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
    MP_LEG *Leg = &State->Leg[0];
    struct pbuf *Prefix = Leg->Staged;

    LWIP_ASSERT("established fallback", State->Connection.State == MpEstablished);
    if (Notify && MpSendInfinite(&State->Connection, &Final))
        tcp_ack_now(Pcb);
    if (Prefix)
    {
        LWIP_ASSERT("TCP-ACKed prefix", Leg->Filled && Leg->Filled < Prefix->len);
        Leg->Staged = NULL;
    }
    ResetPrimary(State);
    Leg->Staged = Prefix;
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
    /* DATA_FIN consumes one DSN even when the TCP subflow stays open. */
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

static int
ProcessInput(struct tcp_pcb *Pcb, const struct tcp_hdr *Header, u16_t First,
           const u8_t *Second, u16_t Length, const struct pbuf *Packet)
{
    MP_PRIMARY *State = Primary(Pcb);
    MP_CONNECTION Next;
    MP_OPTION Option, Reply = {0};
    u8_t Flags = TCPH_FLAGS(Header);
    int Fin = !!(Flags & TCP_FIN);
    int Handshake;

    if (!State)
        return 1;
    if (State->Connection.State == MpFallback)
    {
        /* An ACK carrying the infinite mapping can be lost before the first TCP retransmission. */
        if (State->Handshake.Size && Header->seqno == Pcb->rcv_nxt && (Flags & TCP_ACK) &&
            TCP_SEQ_LEQ(Header->ackno, Pcb->snd_nxt))
        {
            if (MpFindOption((const u8_t *)(Header + 1), First, Second, Length, 6, &Option))
                tcp_ack_now(Pcb);
            else if (TCP_SEQ_GT(Header->ackno, Pcb->lastack))
                State->Handshake.Size = 0;
        }
        return 1;
    }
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
        if (!Next.ReceiveFin && !State->Leg[0].Staged)
            Next.ReceiveNext = Absolute(&Next.Remote, Pcb->rcv_nxt - State->Leg[0].RemoteIsn, Next.ReceiveNext);
        if (State->Leg[0].Staged && !Packet->tot_len && Fin)
            return 0;
        if (Next.Checksum && !Packet->tot_len && !Fin && Start == Pcb->rcv_nxt &&
            MpFindOption((const u8_t *)(Header + 1), First, Second, Length, 6, &Option))
        {
            if (!MpReadFailure(&Next, &Option))
                return 0;
            MpFailure(Next.ReceiveNext, &State->Signal);
            tcp_send_empty_ack(Pcb);
            State->Signal.Size = 0;
            Revert(Pcb, State, 1);
            return 1;
        }
        if (!MpFindOption((const u8_t *)(Header + 1), First, Second, Length, 2, &Option) &&
            !MpFindOption((const u8_t *)(Header + 1), First, Second, Length, 0, &Option) &&
            !(State->Leg[0].Staged && Packet->tot_len))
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

            if (State->Leg[0].Staged || Pcb->refused_data || Header->seqno != Pcb->rcv_nxt || !MpReadMapping(&Next, &Option, NULL, 0, &Mapping) ||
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
    if (Next.Checksum && Packet->tot_len)
    {
        if (!CheckedPrimary(State, &Next, &Option, Packet, Header->seqno, Fin))
            return 0;
    }
    else if ((!Handshake || Packet->tot_len || Fin) &&
             !Validate(State, &Next, &Option, Packet, Header->seqno - State->Leg[0].RemoteIsn, Fin && !Next.ReceiveFin))
        return 0;
    if (Handshake)
        State->Handshake = Reply;
    if (!Handshake && Option.Size && (Option.Bytes[2] >> 4) == 2)
        State->DssReceived = 1;
    State->Connection = Next;
    return 1;
}

int
MpTcpInput(struct tcp_pcb *Pcb, const struct tcp_hdr *Header, u16_t First,
           const u8_t *Second, u16_t Length, const struct pbuf *Packet)
{
    MP_LEG *Leg = MpLeg(Pcb);
    u16_t Size = Packet->tot_len;
    int Result = ProcessInput(Pcb, Header, First, Second, Length, Packet);

    if (Result && Leg && Leg->Root->Connection.State == MpEstablished)
    {
        MP_TRAFFIC *Traffic = &Leg->Traffic;
        u32_t Now = sys_now();

        if (!Leg->Root->Created && !Leg->Index)
        {
            Leg->Root->Created = 1;
            MpPathEvent(Leg, MpEventCreated, NULL);
        }
        if (!Leg->Root->Established && Leg->Root->Connection.Confirmed)
        {
            Leg->Root->Established = 1;
            MpPathEvent(Leg, MpEventEstablished, NULL);
        }
        ++Traffic->SegmentsIn;
        if (TCPH_FLAGS(Header) & TCP_ACK)
        {
            u32_t Ack = Header->ackno - Leg->LocalIsn - 1;
            uint64_t Sent = Traffic->Sent - Traffic->Retransmitted;

            if (Leg->Measuring && TCP_SEQ_GEQ(Header->ackno, Leg->SampleEnd) &&
                TCP_SEQ_LEQ(Header->ackno, Pcb->snd_nxt))
            {
                u32_t Elapsed = Now - Leg->SampleStart;
                u32_t Sample = LWIP_MAX(Elapsed, 1U) * 1000U;

                Leg->Measuring = 0;
                if (Elapsed <= UINT32_MAX / 1000U)
                {
                    if (!Leg->Rtt)
                    {
                        Leg->Rtt = Sample;
                        Leg->Deviation = Sample / 2;
                    }
                    else
                    {
                        u32_t Delta = Sample > Leg->Rtt ? Sample - Leg->Rtt : Leg->Rtt - Sample;

                        Leg->Deviation = (u32_t)((3ULL * Leg->Deviation + Delta) / 4);
                        Leg->Rtt = (u32_t)((7ULL * Leg->Rtt + Sample) / 8);
                    }
                }
            }
            if (TCP_SEQ_GT(Ack, (u32_t)Traffic->Acked))
                Traffic->Acked += LWIP_MIN(Ack - (u32_t)Traffic->Acked, Sent - Traffic->Acked);
            Traffic->LastAck = Leg->Root->LastAck = Now;
        }
        if (Size)
        {
            ++Traffic->DataIn;
            Traffic->LastReceived = Leg->Root->LastReceived = Now;
            Traffic->Received += Pcb->rcv_nxt - Leg->RemoteIsn - 1 - (u32_t)Traffic->Received;
        }
    }
    return Result;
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

    if (State && State->Signal.Size && State->Leg[State->SignalLeg].Pcb == Pcb)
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
    if (!Next.ReceiveFin && !State->Leg[0].Staged)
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

void
MpTcpSent(const struct tcp_pcb *Pcb, u32_t Seq, u16_t Size)
{
    MP_LEG *Leg = MpLeg(Pcb);
    MP_TRAFFIC *Traffic;

    if (!Leg)
        return;
    Traffic = &Leg->Traffic;
    ++Traffic->SegmentsOut;
    if (!Size)
        return;
    Traffic->LastSent = Leg->Root->LastSent = sys_now();
    if (Traffic->DataOut && TCP_SEQ_LT(Seq, Leg->HighSequence))
    {
        u32_t Repeated = LWIP_MIN(Leg->HighSequence - Seq, Size);

        ++Traffic->Retransmits;
        Traffic->Retransmitted += Repeated;
        Leg->Measuring = 0;
    }
    else if (!Leg->Measuring)
    {
        Leg->SampleStart = Traffic->LastSent;
        Leg->SampleEnd = Seq + Size;
        Leg->Measuring = 1;
    }
    if (!Traffic->DataOut || TCP_SEQ_GT(Seq + Size, Leg->HighSequence))
        Leg->HighSequence = Seq + Size;
    ++Traffic->DataOut;
    Traffic->Sent += Size;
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
    if ((TCPH_FLAGS(Header) & TCP_RST) && MpLeg(Pcb)->Failed)
    {
        MP_LEG *Leg = MpLeg(Pcb);

        LWIP_ASSERT("MP_FAIL space", Leg->Join.Size == 12 && Leg->Join.Size <= Size);
        if (Leg->Join.Size > Size)
            return NULL;
        memcpy(Options, Leg->Join.Bytes, Leg->Join.Size);
    }
    else if (!(TCPH_FLAGS(Header) & TCP_RST))
    {
        if (State->Signal.Size && State->Leg[State->SignalLeg].Pcb == Pcb && Packet->tot_len == TCPH_HDRLEN_BYTES(Header) &&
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
            if (Output.Size != 20)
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
