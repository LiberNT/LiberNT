/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Authenticated TCP subflows, data scheduling and loss recovery
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mptcp_internal.h"
#include <lwip/ip.h>

#define MP_LINK_DOWN 1
#define MP_RETIRED 2
#define MP_RX_BYTES (64U * 1024U)
#define MP_TX_BYTES (256U * 1024U)

typedef struct _MP_TX
{
    struct _MP_TX *Next;
    uint64_t Sequence;
    u32_t Start[MP_PATH_COUNT];
    u16_t Size;
    u8_t Started;
    u8_t Sent;
    u8_t Flags;
    u8_t Data[1];
} MP_TX;

struct _MP_PATHS
{
    MP_SUBFLOW Flow[MP_PATH_COUNT];
    ip_addr_t Local;
    ip_addr_t Remote;
    MP_WINDOW Window;
    MP_TX *Head;
    MP_TX *Tail;
    MP_TX *Pending;
    uint64_t End;
    u32_t Bytes;
    u16_t LocalPort;
    u16_t RemotePort;
    u8_t Writing;
    u8_t Eof;
    u8_t ReturningCredit;
    u32_t DataAge;
    u8_t Storage[MP_RX_BYTES + MP_RX_BYTES / 8];
};

const ip_addr_t *
MpTcpAddress(const struct tcp_pcb *Pcb, int Remote)
{
    MP_LEG *Leg = MpLeg(Pcb);

    if (Leg && Leg->Root->Paths)
        return Remote ? &Leg->Root->Paths->Remote : &Leg->Root->Paths->Local;
    return Remote ? &Pcb->remote_ip : &Pcb->local_ip;
}

static int
FreeSlot(MP_PRIMARY *State)
{
    for (unsigned i = 1; i < MP_PATH_COUNT; ++i)
        if (!State->Leg[i].Pcb)
            return i;
    return 0;
}

static u8_t
LocalId(MP_PRIMARY *State, const ip_addr_t *Address)
{
    if (ip_addr_cmp(Address, MpTcpAddress(State->Leg[State->Owner].Pcb, 0)))
        return 0;
    for (unsigned i = 0; i < LWIP_ARRAYSIZE(State->Local); ++i)
        if (ip_addr_cmp(&State->Local[i].Address, Address))
            return State->Local[i].Id;
    for (unsigned i = 0; i < LWIP_ARRAYSIZE(State->Local); ++i)
    {
        if (ip_addr_isany_val(State->Local[i].Address))
        {
            MP_ENDPOINTS Table;

            /* Reserve IDs even when the configured interface is offline. */
            MpReadEndpoints(State->Policy, &Table);
            for (unsigned Id = 1; Id <= LWIP_ARRAYSIZE(State->Local) + Table.Count; ++Id)
            {
                unsigned j;

                for (j = 0; j < Table.Count && Table.Items[j].Id != Id; ++j)
                    ;
                if (j < Table.Count)
                    continue;
                for (j = 0; j < LWIP_ARRAYSIZE(State->Local) && State->Local[j].Id != Id; ++j)
                    ;
                if (j < LWIP_ARRAYSIZE(State->Local))
                    continue;
                State->Local[i].Address = *Address;
                State->Local[i].Id = (u8_t)Id;
                return (u8_t)Id;
            }
            LWIP_ASSERT("free local entry has an available id", 0);
            return 0;
        }
    }
    return 0;
}

static const void *
AddressBytes(const ip_addr_t *Address)
{
#if LWIP_IPV6
    if (IP_IS_V6(Address))
        return ip_2_ip6(Address)->addr;
#endif
    return &ip_2_ip4(Address)->addr;
}

void
MpPathEvent(MP_LEG *Leg, u8_t Kind, const MP_TARGET *Target)
{
    MP_PRIMARY *State = Leg->Root;
    MP_EVENT Event = {0};
    struct tcp_pcb *Pcb = Leg->Pcb;
    u8_t Size;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    if (!State->Policy)
        return;
    Event.Kind = Kind;
    memcpy(&Event.Token, State->Connection.Local.Token, sizeof(Event.Token));
    Event.Token = lwip_ntohl(Event.Token);
    Event.Server = !State->Connection.Initiator;
    Event.Ipv6 = IP_IS_V6_VAL(Pcb->local_ip);
    Size = Event.Ipv6 ? 16 : 4;
    Event.LocalPort = lwip_htons(Pcb->local_port);
    Event.RemotePort = lwip_htons(Target ? Target->Port : Pcb->remote_port);
    memcpy(Event.Local, AddressBytes(&Pcb->local_ip), Size);
    memcpy(Event.Remote, AddressBytes(Target ? &Target->Address : &Pcb->remote_ip), Size);
    if (Target)
        Event.RemoteId = Target->Id;
    else if (State->Paths)
    {
        MP_SUBFLOW *Flow = &State->Paths->Flow[Leg->Index];

        Event.LocalId = Flow->LocalId;
        Event.RemoteId = Flow->RemoteId;
        Event.Backup = Flow->Backup || Leg->LocalBackup;
        Event.Interface = Leg->Interface;
    }
    MpPublish(State->Policy, &Event);
}

static MP_LOCAL *
FindLocal(MP_PRIMARY *State, u8_t Id)
{
    for (unsigned i = 0; i < LWIP_ARRAYSIZE(State->Local); ++i)
        if (State->Local[i].Id == Id)
            return &State->Local[i];
    return NULL;
}

static void
SignalControl(MP_PRIMARY *State, u8_t Index, u8_t Subtype, u8_t Id)
{
    MP_OPTION *Option = &State->Signal;

    LWIP_ASSERT("signal path index", Index < MP_PATH_COUNT);
    if (Index >= MP_PATH_COUNT)
        return;
    LWIP_ASSERT("signal path", State->Leg[Index].Pcb != NULL);
    Option->Size = Id ? 4 : 3;
    Option->Bytes[0] = 30;
    Option->Bytes[1] = Option->Size;
    Option->Bytes[2] = Subtype;
    Option->Bytes[3] = Id;
    State->SignalLeg = Index;
    tcp_send_empty_ack(State->Leg[Index].Pcb);
    State->SignalLeg = State->Owner;
    Option->Size = 0;
}

static int
EndpointMatches(const MP_LOCAL *Local, const MP_ENDPOINT *Endpoint)
{
    return Local->Id == Endpoint->Id && IP_IS_V6_VAL(Local->Address) == Endpoint->Ipv6 &&
           Local->Port == Endpoint->Port && Local->Interface == Endpoint->Interface &&
           memcmp(AddressBytes(&Local->Address), Endpoint->Address, Endpoint->Ipv6 ? 16 : 4) == 0;
}

static void
UpdateEndpoints(MP_PRIMARY *State, struct tcp_pcb *Owner)
{
    MP_ENDPOINTS Table;
    u8_t Present[MP_MAX_ENDPOINTS] = {0};

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    if (!State->Policy || State->Userspace || State->Pinned || !State->Connection.Confirmed || Owner->state != ESTABLISHED)
        return;
    MpReadEndpoints(State->Policy, &Table);
    for (unsigned i = 0; i < Table.Count; ++i)
    {
        const MP_ENDPOINT *Endpoint = &Table.Items[i];
        MP_LOCAL *Local = FindLocal(State, Endpoint->Id);
        ip_addr_t Address;
        unsigned Position = 0;

        if (Endpoint->Ipv6 != IP_IS_V6_VAL(Owner->local_ip))
            continue;
        if (Local && Local->Managed)
        {
            if (!EndpointMatches(Local, Endpoint))
                continue;
        }
        else
        {
            if (Local)
                continue;
            while (MpTcpAlternate(Owner, Position++, &Address, Endpoint->NtIndex))
            {
                if (ip_addr_cmp(&Address, &Owner->local_ip) || memcmp(AddressBytes(&Address), Endpoint->Address, Endpoint->Ipv6 ? 16 : 4) != 0)
                    continue;
                Local = FindLocal(State, 0);
                if (Local)
                {
                    Local->Address = Address;
                    Local->Id = Endpoint->Id;
                    Local->Port = Endpoint->Port;
                    Local->Managed = 1;
                    Local->Interface = Endpoint->Interface;
                }
                break;
            }
            if (!Local)
                continue;
        }
        Present[Local - State->Local] = 1;
        Local->Flags = (u8_t)Endpoint->Flags;
    }
    for (unsigned i = 0; i < LWIP_ARRAYSIZE(State->Local); ++i)
    {
        MP_LOCAL *Local = &State->Local[i];

        if (!Local->Managed)
            continue;
        if (State->Paths)
        {
            for (unsigned j = 1; j < MP_PATH_COUNT; ++j)
            {
                MP_LEG *Leg = &State->Leg[j];
                u8_t Backup = !!(Local->Flags & MP_ENDPOINT_BACKUP);

                if (!Leg->Pcb || State->Paths->Flow[j].LocalId != Local->Id)
                    continue;
                if (!Present[i])
                    Leg->Down |= MP_RETIRED;
                else if (Leg->Joined && Leg->LocalBackup != Backup)
                {
                    Leg->LocalBackup = Backup;
                    SignalControl(State, Leg->Index, 0x50 | Backup, 0);
                    MpPathEvent(Leg, MpEventSubPriority, NULL);
                }
            }
        }
        if (!Present[i])
        {
            if (Local->Attempts)
                SignalControl(State, State->Owner, 0x40, Local->Id);
            memset(Local, 0, sizeof(*Local));
        }
    }
}

static void Advertise(MP_PRIMARY *State, struct tcp_pcb *Pcb);

void
MpPathSignal(MP_LEG *Leg, const struct tcp_hdr *Header, u16_t First, const u8_t *Second, u16_t Length)
{
    MP_OPTION Option;
    MP_PRIMARY *State = Leg->Root;
    struct tcp_pcb *Owner = State->Leg[State->Owner].Pcb;
    MP_TARGET *Free = NULL;
    ip_addr_t Address;
    u16_t Port;
    u8_t Id, Size, Accepted;

    if (!Owner)
        return;
    if (State->Paths && MpFindOption((const u8_t *)(Header + 1), First, Second, Length, 5, &Option) && Option.Size == 3)
    {
        MP_SUBFLOW *Flow = &State->Paths->Flow[Leg->Index];

        if (Flow->Backup != (Option.Bytes[2] & 1))
        {
            Flow->Backup = Option.Bytes[2] & 1;
            MpPathEvent(Leg, MpEventSubPriority, NULL);
        }
    }
    if (MpFindOption((const u8_t *)(Header + 1), First, Second, Length, 4, &Option))
    {
        for (unsigned j = 3; j < Option.Size; ++j)
        {
            for (unsigned i = 0; i < LWIP_ARRAYSIZE(State->Remote); ++i)
            {
                MP_TARGET *Target = &State->Remote[i];

                if (!Target->Id || Target->Id != Option.Bytes[j])
                    continue;
                if (State->Paths)
                    for (unsigned k = 1; k < MP_PATH_COUNT; ++k)
                    {
                        MP_LEG *Other = &State->Leg[k];

                        if (Other->Pcb && (Other->Joined ? State->Paths->Flow[k].RemoteId == Target->Id :
                            (ip_addr_cmp(&Other->Pcb->remote_ip, &Target->Address) && Other->Pcb->remote_port == Target->Port)))
                            Other->Down |= MP_RETIRED;
                    }
                MpPathEvent(Leg, MpEventRemoved, Target);
                memset(Target, 0, sizeof(*Target));
            }
        }
    }
    if (!MpFindOption((const u8_t *)(Header + 1), First, Second, Length, 3, &Option) ||
        Option.Size < 8 || !MpTcpCanHash())
        return;
    Id = Option.Bytes[3];
    Size = IP_IS_V6_VAL(Owner->remote_ip) ? 16 : 4;
    if (Option.Bytes[2] & 1)
    {
        MP_LOCAL *Local = Id ? FindLocal(State, Id) : NULL;

        if (Local && Local->Attempts && !Local->Acked && Option.Size == Size + (Local->Port ? 6 : 4) &&
            (!Local->Port || Local->Port == ((Option.Bytes[4 + Size] << 8) | Option.Bytes[5 + Size])) &&
            !memcmp(AddressBytes(&Local->Address), Option.Bytes + 4, Size))
        {
            Local->Acked = 1;
            if (State->Policy)
            {
                UpdateEndpoints(State, Owner);
                Advertise(State, Owner);
            }
        }
        return;
    }
    if (!Id || (Option.Size != Size + 12 && Option.Size != Size + 14) ||
        !MpCheckAddress(&State->Connection, &Option))
        return;
    ip_addr_set_zero(&Address);
    IP_SET_TYPE_VAL(Address, IP_GET_TYPE(&Owner->remote_ip));
#if LWIP_IPV6
    if (IP_IS_V6_VAL(Address))
        memcpy(ip_2_ip6(&Address)->addr, Option.Bytes + 4, Size);
    else
#endif
        memcpy(&ip_2_ip4(&Address)->addr, Option.Bytes + 4, 4);
    Port = MpTcpPort(Owner, 1);
    if (Option.Size == Size + 14)
        Port = (u16_t)((Option.Bytes[4 + Size] << 8) | Option.Bytes[5 + Size]);
    if (!Port || ip_addr_isany_val(Address) || ip_addr_ismulticast(&Address) ||
        ip_addr_isloopback(&Address) || ip_addr_isloopback(&Owner->remote_ip))
        return;
    Accepted = State->Userspace ? LWIP_ARRAYSIZE(State->Remote) : MpPolicyRead(State->Policy).Accepted;
    for (unsigned i = 0; i < LWIP_ARRAYSIZE(State->Remote); ++i)
    {
        MP_TARGET *Target = &State->Remote[i];

        if (!Target->Id && !Free && i < Accepted)
            Free = Target;
        if (Target->Id == Id)
        {
            if (Target->Port != Port || !ip_addr_cmp(&Target->Address, &Address))
                return;
            Free = NULL;
            break;
        }
        if (Target->Port == Port && ip_addr_cmp(&Target->Address, &Address))
            return;
    }
    if (Free)
    {
        Free->Address = Address;
        Free->Port = Port;
        Free->Id = Id;
        MpPathEvent(Leg, MpEventAnnounced, Free);
    }
    State->SignalLeg = State->Owner;
    State->Signal = Option;
    State->Signal.Bytes[2] = 0x31;
    State->Signal.Size -= 8;
    State->Signal.Bytes[1] = State->Signal.Size;
    tcp_send_empty_ack(Owner);
    State->Signal.Size = 0;
}

static int
Ready(MP_PRIMARY *State, MP_LIMITS Limits)
{
    struct tcp_pcb *Owner = State->Leg[State->Owner].Pcb;
    MP_CONNECTION *Connection = &State->Connection;

    if (!Owner || Owner->state != ESTABLISHED || Connection->State != MpEstablished || !Connection->Confirmed ||
        Connection->SendFin || Connection->ReceiveFin || (Owner->flags & (TF_RXCLOSED | TF_CLOSEPEND)) ||
        !MpTcpCanHash() || !FreeSlot(State) || State->Alive > Limits.Subflows)
        return 0;
    if (State->Paths)
        return 1;
    return State->DssReceived && !State->Leg[0].Staged && !Owner->refused_data && !Owner->unsent && !Owner->unacked &&
           Connection->SendUna == Connection->SendNext &&
           (!State->Coverage.Valid || State->Coverage.Highest == Connection->ReceiveNext) &&
#if TCP_QUEUE_OOSEQ
           !Owner->ooseq &&
#endif
           (u32_t)(Connection->ReceiveNext - Connection->Remote.Initial) == Owner->rcv_nxt - State->Leg[0].RemoteIsn;
}

static MP_PATHS *
EnablePaths(MP_PRIMARY *State, struct tcp_pcb *Owner)
{
    MP_PATHS *Paths = State->Paths;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    LWIP_ASSERT("path owner", Owner == State->Leg[State->Owner].Pcb);
    if (!Paths)
    {
        Paths = mem_calloc(1, sizeof(*Paths));
        if (!Paths)
            return NULL;
        if (!MpWindow(&Paths->Window, Paths->Storage, sizeof(Paths->Storage)))
        {
            mem_free(Paths);
            return NULL;
        }
        Paths->Flow[0].State = MpEstablished;
        Paths->LocalPort = Owner->local_port;
        Paths->RemotePort = Owner->remote_port;
        Paths->Local = Owner->local_ip;
        Paths->Remote = Owner->remote_ip;
        Paths->End = State->Connection.SendNext;
        State->Paths = Paths;
    }
    return Paths;
}

static void
Advertise(MP_PRIMARY *State, struct tcp_pcb *Pcb)
{
    unsigned i;
    ip_addr_t Address;

    if ((!State->Policy && State->Connection.Initiator) || (State->Pinned && !State->Userspace) || !State->DssReceived ||
        !Ready(State, MpPolicyRead(State->Userspace ? NULL : State->Policy)))
        return;
    for (i = 0; i < LWIP_ARRAYSIZE(State->Local); ++i)
    {
        MP_LOCAL *Local = &State->Local[i];
        u8_t Size;

        if (State->Policy && !(Local->Flags & MP_ENDPOINT_SIGNAL))
            continue;
        if (Local->Acked || Local->Attempts >= TCP_SYNMAXRTX)
            continue;
        if (Local->Retry)
            --Local->Retry;
        if (Local->Retry)
            return;
        if (ip_addr_isany_val(Local->Address))
        {
            if (!MpTcpAlternate(Pcb, i, &Address, 0))
                return;
            if (LocalId(State, &Address) != i + 1)
                continue;
        }
        /* Track primary writes before an incoming MP_JOIN can race them. */
        if (!EnablePaths(State, Pcb))
            return;
        Size = IP_IS_V6_VAL(Local->Address) ? 16 : 4;
        State->SignalLeg = State->Owner;
        if (MpAdvertisePort(&State->Connection, Local->Id, AddressBytes(&Local->Address), Size, Local->Port, &State->Signal))
        {
            ++Local->Attempts;
            Local->Retry = (u16_t)((1000U / TCP_FAST_INTERVAL) << LWIP_MIN(Local->Attempts - 1, 5));
            tcp_send_empty_ack(Pcb);
            State->Signal.Size = 0;
        }
        return;
    }
}

static MP_LEG *
Prepare(MP_PRIMARY *State, struct tcp_pcb *Child, const ip_addr_t *Local, const MP_OPTION *Request, const MP_LOCAL *Source)
{
    MP_PATHS *Paths;
    struct tcp_pcb *Owner = State->Leg[State->Owner].Pcb;
    unsigned Index = FreeSlot(State);
    MP_LEG *Leg;
    MP_SUBFLOW Flow = {0};

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    LWIP_ASSERT("slot available", Index != 0 && !State->Leg[Index].Pcb);
    Leg = &State->Leg[Index];
    MpClear(Leg, sizeof(*Leg));
    Flow.LocalId = Source ? Source->Id : LocalId(State, Local);
    if (!Flow.LocalId && !ip_addr_cmp(Local, MpTcpAddress(Owner, 0)))
        return NULL;
    if (Source || Flow.LocalId)
    {
        const MP_LOCAL *Endpoint = Source ? Source : FindLocal(State, Flow.LocalId);

        LWIP_ASSERT("local id", Endpoint != NULL);
        if (!Endpoint)
            return NULL;
        Leg->LocalBackup = Flow.Backup = !!(Endpoint->Flags & MP_ENDPOINT_BACKUP);
        Leg->Interface = Endpoint->Interface;
    }
    if (!MpJoin(&State->Connection, &Flow, Request, &Leg->Join))
        return NULL;
    Paths = EnablePaths(State, Owner);
    if (!Paths)
        return NULL;
    if (tcp_nagle_disabled(Owner))
        tcp_nagle_disable(Child);
    Paths->Flow[Index] = Flow;
    MpInstall(State, Child, (u8_t)Index);
    return Leg;
}

static int HasPair(MP_PRIMARY *State, const ip_addr_t *Local, const ip_addr_t *Remote, u16_t Port);

static int
Start(MP_PRIMARY *State, MP_TARGET *Target, MP_LOCAL *Source, u16_t SourcePort)
{
    struct tcp_pcb *Owner = State->Leg[State->Owner].Pcb;
    struct tcp_pcb *Child;
    ip_addr_t Local = Owner->local_ip;
    ip_addr_t Remote = Target ? Target->Address : *MpTcpAddress(Owner, 1);
    u16_t Port = Target ? Target->Port : MpTcpPort(Owner, 1);
    MP_LEG *Leg;

    if (Source)
        Local = Source->Address;
    else if (Target)
    {
        LWIP_ASSERT("no duplicate join", !Target->Slot);
        Target->Retry = (u16_t)((1000U / TCP_FAST_INTERVAL) << LWIP_MIN(Target->Attempts, 5));
        if (Target->Attempts < TCP_SYNMAXRTX)
            ++Target->Attempts;
        if (!MpTcpSource(Owner, &Remote, &Local))
            return 0;
    }
    if ((State->Pinned && !ip_addr_cmp(&Local, &Owner->local_ip)) ||
        (State->Policy && !State->Userspace && HasPair(State, &Local, &Remote, Port)))
        return 0;
    Child = tcp_alloc_spare(Owner->prio);
    if (!Child)
        return 0;
    Child->netif_idx = Owner->netif_idx;
    Child->tos = Owner->tos;
    Child->ttl = Owner->ttl;
    IP_SET_TYPE_VAL(Child->local_ip, IP_GET_TYPE(&Local));
    Child->remote_ip = Remote;
    Child->remote_port = Port;
    State->Attempted = 1;
    if (tcp_bind(Child, &Local, SourcePort) != ERR_OK || !MpTcpAllowPath(Owner, Child))
    {
        tcp_abandon(Child, 0);
        return 0;
    }
    Leg = Prepare(State, Child, &Local, NULL, Source);
    if (!Leg)
    {
        MpTcpReleasePort(Child, Child->local_port);
        tcp_abandon(Child, 0);
        return 0;
    }
    Leg->BoundPort = Child->local_port;
    if (Target && !Source)
        Target->Slot = Leg->Index;
    if (tcp_connect(Child, &Remote, Port, NULL) != ERR_OK)
    {
        tcp_abandon(Child, 0);
        return 0;
    }
    return 1;
}

static int
HasPair(MP_PRIMARY *State, const ip_addr_t *Local, const ip_addr_t *Remote, u16_t Port)
{
    for (unsigned i = 0; i < MP_PATH_COUNT; ++i)
    {
        const struct tcp_pcb *Path = State->Leg[i].Pcb;

        if (Path && Path->remote_port == Port && ip_addr_cmp(Local, &Path->local_ip) && ip_addr_cmp(Remote, &Path->remote_ip))
            return 1;
    }
    return 0;
}

static int
OpenEndpoints(MP_PRIMARY *State, MP_LIMITS Limits, int Timer)
{
    struct tcp_pcb *Owner = State->Leg[State->Owner].Pcb;
    int Mesh = 0;

    for (unsigned i = 0; i < LWIP_ARRAYSIZE(State->Local); ++i)
    {
        MP_LOCAL *Local = &State->Local[i];
        int Full = !!(Local->Flags & MP_ENDPOINT_FULLMESH);

        if (!Local->Managed || !(Local->Flags & (MP_ENDPOINT_SUBFLOW | MP_ENDPOINT_FULLMESH)))
            continue;
        Mesh |= Full;
        if (Timer && Local->JoinRetry)
            --Local->JoinRetry;
        if (Local->JoinRetry)
            continue;
        for (unsigned j = 0; j <= (Full ? Limits.Accepted : 0); ++j)
        {
            MP_TARGET *Target = j ? &State->Remote[j - 1] : NULL;
            const ip_addr_t *Peer = Target ? &Target->Address : MpTcpAddress(Owner, 1);
            u16_t Port = Target ? Target->Port : MpTcpPort(Owner, 1);

            if (State->Alive > Limits.Subflows || !FreeSlot(State))
                return Mesh;
            if ((Target && !Target->Id) || HasPair(State, &Local->Address, Peer, Port))
                continue;
            Start(State, Target, Local, 0);
            Local->JoinRetry = 1000U / TCP_FAST_INTERVAL;
        }
    }
    return Mesh;
}

static void
OpenPaths(MP_PRIMARY *State, int AllowSame)
{
    MP_LIMITS Limits = MpPolicyRead(State->Policy);

    if (State->Userspace || !State->Connection.Initiator || State->Connection.RemoteNoJoin || !Ready(State, Limits))
        return;
    if (!State->DssSent)
    {
        if (AllowSame)
            tcp_send_empty_ack(State->Leg[State->Owner].Pcb);
        return;
    }
    LWIP_ASSERT("remote limit", Limits.Accepted <= LWIP_ARRAYSIZE(State->Remote));
    if (State->Policy && OpenEndpoints(State, Limits, AllowSame))
        return;
    for (unsigned i = 0; i < LWIP_ARRAYSIZE(State->Remote) && i < Limits.Accepted && State->Alive <= Limits.Subflows && FreeSlot(State); ++i)
    {
        MP_TARGET *Target = &State->Remote[i];

        if (!Target->Id || Target->Slot)
            continue;
        if (AllowSame && Target->Retry)
            --Target->Retry;
        if (Target->Retry)
            continue;
        Start(State, Target, NULL, 0);
    }
    if (AllowSame && !State->Policy && !State->Attempted && !State->Paths)
        Start(State, NULL, NULL, 0);
}

struct tcp_pcb *
MpTcpJoin(struct tcp_pcb_listen *Listener, const struct tcp_hdr *Header, u16_t First, const u8_t *Second, u16_t Length)
{
    MP_PRIMARY *State;
    struct tcp_pcb *Owner, *Child;
    MP_LEG *Leg;
    MP_OPTION Request;
    u8_t Id = 0;

    if (!MpTcpListenerMatches((struct tcp_pcb *)Listener, 1) ||
        !MpFindOption((const u8_t *)(Header + 1), First, Second, Length, 1, &Request) || Request.Size != 12)
        return NULL;
    State = MpLookup(Request.Bytes + 4);
    if (!State || State->Policy != MpListenerPolicy(Listener) || !Ready(State, MpPolicyRead(State->Userspace ? NULL : State->Policy)))
        return NULL;
    Owner = State->Leg[State->Owner].Pcb;
    if (IP_GET_TYPE(&Owner->local_ip) != IP_GET_TYPE(ip_current_dest_addr()) ||
        ip_addr_isloopback(&Owner->remote_ip) != ip_addr_isloopback(ip_current_src_addr()))
        return NULL;
    if (MpTcpPort(Owner, 0) != Header->dest || !ip_addr_cmp(MpTcpAddress(Owner, 0), ip_current_dest_addr()))
    {
        unsigned i;
        for (i = 0; i < LWIP_ARRAYSIZE(State->Local); ++i)
            if (State->Local[i].Attempts && ip_addr_cmp(&State->Local[i].Address, ip_current_dest_addr()) &&
                Header->dest == (State->Local[i].Port ? State->Local[i].Port : MpTcpPort(Owner, 0)))
                break;
        if (i == LWIP_ARRAYSIZE(State->Local))
            return NULL;
        Id = State->Local[i].Id;
        if (State->Policy && !State->Userspace)
        {
            MP_ENDPOINTS Table;
            unsigned j;

            /* A delete/re-add can race the next timer's cached advertisements. */
            MpReadEndpoints(State->Policy, &Table);
            for (j = 0; j < Table.Count; ++j)
                if ((Table.Items[j].Flags & MP_ENDPOINT_SIGNAL) && EndpointMatches(&State->Local[i], &Table.Items[j]))
                    break;
            if (j == Table.Count)
                return NULL;
        }
    }
    Child = tcp_alloc_spare(Owner->prio);
    if (!Child)
        return NULL;
    Leg = Prepare(State, Child, ip_current_dest_addr(), &Request, Id ? FindLocal(State, Id) : NULL);
    if (!Leg)
    {
        tcp_abandon(Child, 0);
        return NULL;
    }
    Leg->RemoteIsn = Header->seqno;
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

    return Leg && Leg->Index != 0;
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
    /* A replacement subflow reuses the slot but starts a new TCP sequence space. */
    for (MP_TX *Tx = Paths->Head; Tx && Tx->Started; Tx = Tx->Next)
        Tx->Sent &= (u8_t)~(1U << Leg->Index);
    for (unsigned i = 0; Leg->Index && i < LWIP_ARRAYSIZE(State->Remote); ++i)
    {
        MP_TARGET *Target = &State->Remote[i];

        if (Target->Slot == Leg->Index)
        {
            Target->Slot = 0;
            if (Paths->Flow[Leg->Index].State == MpEstablished)
            {
                Target->Attempts = 0;
                Target->Retry = 1000U / TCP_FAST_INTERVAL;
            }
        }
    }
    Paths->Flow[Leg->Index].State = MpClosed;
    if (State->Policy && Paths->Flow[Leg->Index].LocalId)
    {
        MP_LOCAL *Local = FindLocal(State, Paths->Flow[Leg->Index].LocalId);

        if (Local && !Local->Managed)
        {
            unsigned i;

            for (i = 1; i < MP_PATH_COUNT; ++i)
                if (State->Leg[i].Pcb && Paths->Flow[i].LocalId == Local->Id)
                    break;
            if (i == MP_PATH_COUNT)
                memset(Local, 0, sizeof(*Local));
        }
    }
    if (!State->Alive)
    {
        FreeList(Paths->Head);
        MpClear(Paths, offsetof(MP_PATHS, Storage));
        mem_free(Paths);
        State->Paths = NULL;
    }
}

static int
Available(MP_PRIMARY *State, unsigned Index)
{
    MP_LEG *Leg = &State->Leg[Index];

    return Leg->Pcb && !Leg->Down && Leg->Pcb->state == ESTABLISHED && State->Paths->Flow[Index].State == MpEstablished;
}

void
MpTcpSnapshot(const struct tcp_pcb *Pcb, MP_SOCKET_INFO *Info)
{
    MP_LEG *Owner = MpLeg(Pcb);
    MP_PRIMARY *State = Owner ? Owner->Root : NULL;
    const MP_CONNECTION *Connection;
    u32_t Now;
    const u32_t TickUs = TCP_SLOW_INTERVAL * 1000U;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    LWIP_ASSERT("snapshot output", Info != NULL);
    memset(Info, 0, sizeof(*Info));
    if (!State || State->Connection.State != MpEstablished)
        return;

    Connection = &State->Connection;
    Now = sys_now();
    Info->Established = 1;
    Info->Retransmitted = State->Retransmitted;
    Info->Retransmits = State->Retransmits;
    Info->LastSent = Now - State->LastSent;
    Info->LastReceived = Now - State->LastReceived;
    Info->LastAck = Now - State->LastAck;
    Info->Checksum = Connection->Checksum;
    Info->SendNext = Connection->SendNext;
    Info->SendUna = Connection->SendUna;
    Info->ReceiveNext = MpReceiveSequence(State);
    Info->Sent = Connection->SendNext - Connection->Local.Initial - 1 - Connection->SendFin;
    Info->Received = Info->ReceiveNext - Connection->Remote.Initial - 1 - Connection->ReceiveFin;
    Info->Acked = Connection->SendUna - Connection->Local.Initial - 1;
    if (Connection->SendFin && Connection->SendUna == Connection->SendNext)
        --Info->Acked;
    memcpy(&Info->Token, Connection->Local.Token, sizeof(Info->Token));
    Info->Token = lwip_ntohl(Info->Token);
    for (unsigned i = 0; i < LWIP_ARRAYSIZE(State->Remote); ++i)
    {
        Info->Accepted += !!State->Remote[i].Id;
    }
    for (unsigned i = 0; i < LWIP_ARRAYSIZE(State->Local); ++i)
    {
        Info->Announced += !!State->Local[i].Attempts;
    }
    for (unsigned i = 0; i < MP_PATH_COUNT; ++i)
    {
        const MP_LEG *Leg = &State->Leg[i];
        const struct tcp_pcb *Path = Leg->Pcb;
        MP_PATH_INFO *Row;

        if (!Path || Leg->Down || (i != State->Owner && (!State->Paths || !Available(State, i))))
            continue;
        LWIP_ASSERT("path index", Leg->Index == i);
        LWIP_ASSERT("path capacity", Info->Count < LWIP_ARRAYSIZE(Info->Paths));
        if (State->Paths && State->Paths->Flow[i].LocalId)
        {
            unsigned j;

            for (j = 0; j < i; ++j)
                if (Available(State, j) && State->Paths->Flow[j].LocalId == State->Paths->Flow[i].LocalId)
                    break;
            if (j == i)
                ++Info->LocalUsed;
        }
        Row = &Info->Paths[Info->Count++];
        Row->Id = (u8_t)(i + 1);
        Row->Ipv6 = IP_IS_V6_VAL(Path->local_ip);
        memcpy(Row->Local, AddressBytes(&Path->local_ip), Row->Ipv6 ? 16 : 4);
        memcpy(Row->Remote, AddressBytes(&Path->remote_ip), Row->Ipv6 ? 16 : 4);
        Row->LocalPort = lwip_htons(Path->local_port);
        Row->RemotePort = lwip_htons(Path->remote_port);
        Row->Traffic = Leg->Traffic;
        Row->Traffic.LastSent = Now - Leg->Traffic.LastSent;
        Row->Traffic.LastReceived = Now - Leg->Traffic.LastReceived;
        Row->Traffic.LastAck = Now - Leg->Traffic.LastAck;
        Row->Traffic.Received += Path->rcv_nxt - Leg->RemoteIsn - 1 - (u32_t)Leg->Traffic.Received;
        if (Path->state == CLOSE_WAIT && Row->Traffic.Received)
            --Row->Traffic.Received;
        Row->SendWindow = Path->snd_wnd;
        Row->ReceiveWindow = Path->rcv_wnd;
        if (TCP_SEQ_GT(Path->snd_lbb, Path->snd_nxt))
            Row->Pending = Path->snd_lbb - Path->snd_nxt;
        Row->Retries = Path->nrtx;
        Row->Mss = Path->mss;
        if (Row->Mss)
        {
            Row->Cwnd = Path->cwnd / Row->Mss;
            Row->Ssthresh = Path->ssthresh / Row->Mss;
            if (TCP_SEQ_GT(Path->snd_nxt, Path->lastack))
                Row->Unacked = (Path->snd_nxt - Path->lastack + Row->Mss - 1) / Row->Mss;
        }
        if (Path->rto > 0)
            Row->Rto = (u32_t)Path->rto * TickUs;
        if (Leg->Rtt)
        {
            Row->Rtt = Leg->Rtt;
            Row->RttVariance = Leg->Deviation;
        }
        else if (Path->sa > 0)
        {
            Row->Rtt = (u32_t)Path->sa * (TickUs / 8);
            if (Path->sv > 0)
                Row->RttVariance = (u32_t)Path->sv * (TickUs / 4);
        }
    }
}

static void
PromotePath(struct tcp_pcb *Pcb, u8_t ExcludeId)
{
    MP_LEG *Leg = MpLeg(Pcb);
    MP_PRIMARY *State;
    MP_LEG *Other = NULL;

    if (!Leg || !Leg->Root->Paths)
        return;
    State = Leg->Root;
    if (State->Paths->Eof || State->Owner != Leg->Index || Pcb->refused_data || (Pcb->flags & TF_RXCLOSED))
        return;
    for (unsigned i = 0; i < MP_PATH_COUNT; ++i)
    {
        if (i == Leg->Index || !Available(State, i) || (ExcludeId && State->Paths->Flow[i].LocalId == ExcludeId))
            continue;
        Other = &State->Leg[i];
        if (!State->Paths->Flow[i].Backup && !Other->LocalBackup)
            break;
    }
    if (Other && MpTcpPromote(Pcb, Other->Pcb))
    {
        State->Owner = Other->Index;
        tcp_arg(Pcb, NULL);
        tcp_recv(Pcb, NULL);
        tcp_err(Pcb, NULL);
        tcp_sent(Pcb, NULL);
        tcp_poll(Pcb, NULL, 0);
    }
}

void
MpTcpLost(struct tcp_pcb *Pcb)
{
    PromotePath(Pcb, 0);
}

void
MpTcpLinkState(const ip_addr_t *Local, int Up)
{
    struct tcp_pcb *Pcb;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    if (ip_addr_isany(Local))
        return;
    for (Pcb = tcp_active_pcbs; Pcb; Pcb = Pcb->next)
    {
        MP_LEG *Leg = MpLeg(Pcb);

        if (Leg && ip_addr_cmp(&Pcb->local_ip, Local))
            Leg->Down = (Leg->Down & MP_RETIRED) | (Up ? 0 : MP_LINK_DOWN);
    }
}

static void
Retire(MP_PRIMARY *State)
{
    MP_PATHS *Paths = State->Paths;
    MP_TX *Tx;

    while ((Tx = Paths->Head) != NULL && Tx->Started &&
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
        Flow->Backup |= State->Leg[i].LocalBackup;
        Flow->Credit = 0;
        if (!Pcb || State->Leg[i].Down || Flow->State != MpEstablished || (Pcb->state != ESTABLISHED && Pcb->state != CLOSE_WAIT))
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
    unsigned Active = 0;
    for (unsigned i = 0; i < MP_PATH_COUNT; ++i)
        Active += Flows[i].State == MpEstablished;
    if (Active < 2 || Flow->State != MpEstablished || Flow->Credit < Acked)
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
    if (!Tx->Started)
    {
        Tx->Started = 1;
        LWIP_ASSERT("in sequence", State->Connection.SendNext == Tx->Sequence);
        State->Connection.SendNext += Tx->Size;
        Paths->Pending = Tx->Next;
    }
    else
    {
        ++State->Retransmits;
        State->Retransmitted += Tx->Size;
    }
    Tx->Start[Index] = Start;
    Tx->Sent |= (u8_t)(1U << Index);
    tcp_output(Pcb);
    return 1;
}

static MP_SUBFLOW *
SelectMapping(MP_PRIMARY *State, MP_SUBFLOW *Flows, const MP_TX *Tx)
{
    MP_SUBFLOW *Best = MpSelect(Flows, MP_PATH_COUNT, Tx->Size);

    if (Best)
        return Best;
    for (unsigned i = 0; i < MP_PATH_COUNT; ++i)
    {
        const struct tcp_pcb *Pcb = State->Leg[i].Pcb;

        /* TCP can segment a mapping for a smaller surviving path. */
        if (Flows[i].State != MpEstablished || Flows[i].InFlight || !Flows[i].Credit ||
            Flows[i].Credit < Pcb->mss || Pcb->snd_buf < Tx->Size)
            continue;
        LWIP_ASSERT("idle subflow", !Pcb->unsent);
        if (!Best || (Best->Backup && !Flows[i].Backup))
            Best = &Flows[i];
    }
    return Best;
}

static void
Pump(MP_PRIMARY *State)
{
    MP_PATHS *Paths = State->Paths;
    MP_TX *Tx;
    MP_SUBFLOW Flows[MP_PATH_COUNT], *Best;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    Retire(State);
    for (Tx = Paths->Head; Tx && Tx->Started; Tx = Tx->Next)
    {
        int Outstanding = 0;

        if (State->Connection.SendUna - (Tx->Sequence + Tx->Size) <= INT64_MAX)
            continue;
        for (unsigned i = 0; i < MP_PATH_COUNT; ++i)
        {
            struct tcp_pcb *Original = State->Leg[i].Pcb;

            if ((Tx->Sent & (1U << i)) && Available(State, i) && !Original->nrtx &&
                !(Original->flags & TF_INFR))
            {
                Outstanding = 1;
                break;
            }
        }
        if (Outstanding)
            continue;
        Measure(State, Flows, 1);
        for (unsigned i = 0; i < MP_PATH_COUNT; ++i)
            if (Tx->Sent & (1U << i))
                Flows[i].Credit = 0;
        Best = SelectMapping(State, Flows, Tx);
        if (!Best || !Send(State, Tx, (unsigned)(Best - Flows)))
            break;
    }
    while ((Tx = Paths->Pending) != NULL)
    {
        Measure(State, Flows, 1);
        Best = SelectMapping(State, Flows, Tx);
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

static int
CommandAddress(const MP_ENDPOINT *Endpoint, const ip_addr_t *Reference, ip_addr_t *Address)
{
    LWIP_ASSERT("endpoint address", Endpoint != NULL);
    LWIP_ASSERT("address family", Reference != NULL);
    LWIP_ASSERT("address output", Address != NULL);
    if (Endpoint->Ipv6 != IP_IS_V6_VAL(*Reference))
        return 0;
    ip_addr_set_zero(Address);
    IP_SET_TYPE_VAL(*Address, IP_GET_TYPE(Reference));
#if LWIP_IPV6
    if (Endpoint->Ipv6)
        memcpy(ip_2_ip6(Address)->addr, Endpoint->Address, 16);
    else
#endif
        memcpy(&ip_2_ip4(Address)->addr, Endpoint->Address, 4);
    return !ip_addr_isany_val(*Address) && !ip_addr_ismulticast(Address) &&
           ip_addr_isloopback(Address) == ip_addr_isloopback(Reference);
}

static int
DestroyPath(MP_PRIMARY *State, const ip_addr_t *Local, u16_t Port, const MP_TARGET *Remote)
{
    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    if (!State->Paths || !Port)
        return 0;
    for (unsigned i = 0; i < MP_PATH_COUNT; ++i)
    {
        struct tcp_pcb *Pcb = State->Leg[i].Pcb;

        if (!Pcb || Pcb->local_port != Port || Pcb->remote_port != Remote->Port ||
            !ip_addr_cmp(&Pcb->local_ip, Local) || !ip_addr_cmp(&Pcb->remote_ip, &Remote->Address))
            continue;
        MpTcpLost(Pcb);
        if (State->Owner == i)
            return 0;
        LWIP_ASSERT("retained owner", State->Leg[State->Owner].Pcb != NULL);
        tcp_abandon(Pcb, 1);
        Pump(State);
        return 1;
    }
    return 0;
}

int
MpTcpManage(const MP_COMMAND *Command)
{
    u32_t Token = lwip_htonl(Command->Token);
    MP_PRIMARY *State;
    struct tcp_pcb *Owner;
    const MP_ENDPOINT *Endpoint = &Command->Local;
    MP_TARGET Remote = {0};
    MP_LOCAL *Local, Previous;
    ip_addr_t Address;
    int Announce = Command->Command == MpPmAnnounce;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    State = MpLookup((const u8_t *)&Token);
    if (!State || !State->Userspace || !Command->Policy || Command->Policy != State->Policy ||
        State->Connection.State != MpEstablished || !State->Connection.Confirmed || !MpTcpCanHash())
        return 0;
    Owner = State->Leg[State->Owner].Pcb;
    if (!Owner || Owner->state != ESTABLISHED || State->Connection.SendFin || State->Connection.ReceiveFin)
        return 0;
    Local = Endpoint->Id ? FindLocal(State, Endpoint->Id) : NULL;
    if (Command->Command == MpPmRemove)
    {
        if (!Local)
            return 0;
        if (State->Paths && State->Paths->Flow[State->Owner].LocalId == Local->Id)
        {
            PromotePath(Owner, Local->Id);
            if (Owner == State->Leg[State->Owner].Pcb)
                return 0;
            LWIP_ASSERT("retained endpoint", State->Paths->Flow[State->Owner].LocalId != Local->Id);
        }
        if (Local->Attempts)
            SignalControl(State, State->Owner, 0x40, Local->Id);
        if (State->Paths)
            for (unsigned i = 1; i < MP_PATH_COUNT; ++i)
                if (State->Leg[i].Pcb && State->Paths->Flow[i].LocalId == Local->Id)
                    State->Leg[i].Down |= MP_RETIRED;
        memset(Local, 0, sizeof(*Local));
        return 1;
    }
    if (!CommandAddress(Endpoint, &Owner->local_ip, &Address))
        return 0;
    if (!Announce)
    {
        Remote.Port = Command->Remote.Port;
        if (!Remote.Port || !CommandAddress(&Command->Remote, &Owner->remote_ip, &Remote.Address))
            return 0;
        if (Command->Command == MpPmDestroy)
            return DestroyPath(State, &Address, Endpoint->Port, &Remote);
        if (Command->Command != MpPmCreate || State->Connection.RemoteNoJoin)
            return 0;
    }
    if (Announce && (!(Endpoint->Flags & MP_ENDPOINT_SIGNAL) || !Endpoint->Id))
        return 0;
    if (!ip_addr_cmp(MpTcpAddress(Owner, 0), &Address) && !Endpoint->Id)
        return 0;
    if (Endpoint->NtIndex || !ip_addr_cmp(&Owner->local_ip, &Address))
    {
        ip_addr_t Candidate;
        unsigned Position = 0;

        if (State->Pinned && !ip_addr_cmp(&Owner->local_ip, &Address))
            return 0;
        do
        {
            if (!MpTcpAlternate(Owner, Position++, &Candidate, Endpoint->NtIndex))
                return 0;
        } while (!ip_addr_cmp(&Address, &Candidate));
    }
    if (Local && !EndpointMatches(Local, Endpoint))
        return 0;
    if (Local && Announce && (Local->Flags & MP_ENDPOINT_SIGNAL))
        return 1;
    if (!Ready(State, MpPolicyRead(NULL)))
        return 0;
    if (!Endpoint->Id)
    {
        MP_LOCAL Primary = {0};

        Primary.Address = Address;
        Primary.Interface = Endpoint->Interface;
        Primary.Flags = (u8_t)(Endpoint->Flags & MP_ENDPOINT_BACKUP);
        return Start(State, &Remote, &Primary, Endpoint->Port);
    }
    if (!Local)
        Local = FindLocal(State, 0);
    if (!Local)
        return 0;
    Previous = *Local;
    Local->Id = Endpoint->Id;
    Local->Address = Address;
    Local->Interface = Endpoint->Interface;
    Local->Port = Endpoint->Port;
    Local->Flags |= (u8_t)(Endpoint->Flags & MP_ENDPOINT_BACKUP);
    if (Announce)
    {
        Local->Flags |= MP_ENDPOINT_SIGNAL;
        Local->Managed = 1;
        if (EnablePaths(State, Owner))
        {
            Advertise(State, Owner);
            return 1;
        }
    }
    else if (Start(State, &Remote, Local, Endpoint->Port))
        return 1;
    *Local = Previous;
    return 0;
}

int
MpTcpWrite(struct tcp_pcb *Pcb, const void *Data, u16_t Size, u8_t Flags, err_t *Result)
{
    MP_LEG *Leg = MpLeg(Pcb);
    MP_PATHS *Paths;
    MP_TX *First = NULL, *Last = NULL;
    u32_t Offset = 0, Bytes = 0;
    u16_t Limit;
    u32_t Window = 0;

    if (Leg && !Leg->Root->Paths && Size)
    {
        MP_PRIMARY *State = Leg->Root;

        /* A busy stream can be quiescent only between a data ACK and this write. */
        if (State->Policy && Ready(State, MpPolicyRead(State->Policy)))
        {
            UpdateEndpoints(State, Pcb);
            Advertise(State, Pcb);
            OpenPaths(State, 0);
        }
        else if (!State->Policy && !State->Connection.Initiator)
            Advertise(State, Pcb);
        else if (!State->Policy && State->Remote[0].Id)
            OpenPaths(State, 0);
    }
    Paths = Leg ? Leg->Root->Paths : NULL;
    if (!Paths || Paths->Writing || !Size)
        return 0;
    *Result = ERR_CONN;
    if (Leg->Index != Leg->Root->Owner || Leg->Root->Connection.SendFin ||
        (Pcb->state != ESTABLISHED && Pcb->state != CLOSE_WAIT))
        return 1;
    Retire(Leg->Root);
    Limit = Pcb->mss > 40 ? Pcb->mss - 40 : 1;
    for (unsigned i = 0; i < MP_PATH_COUNT; ++i)
    {
        const MP_LEG *Path = &Leg->Root->Leg[i];

        if (Path->Pcb && !Path->Down && Paths->Flow[i].State == MpEstablished)
            Window = LWIP_MAX(Window, LWIP_MIN(Path->Pcb->snd_wnd, Path->Pcb->cwnd));
    }
    if (Window && Window < Limit && (Size + Window - 1) / Window <= 1024)
        Limit = (u16_t)Window;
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
    if (!MpAuthenticate(&State->Connection, Flow, Request, &Leg->Join))
        return 0;
    if (Active)
    {
        Leg->RemoteIsn = Header->seqno;
        Leg->Retry = 1;
    }
    else
    {
        Leg->Proof = *Request;
        Leg->Joined = 1;
        MpPathEvent(Leg, MpEventSubEstablished, NULL);
    }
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
        (Header->seqno != Pcb->rcv_nxt && (!Leg->Staged || Pcb->rcv_nxt - Header->seqno >= Size)) ||
        Size + !!(Flags & TCP_FIN) - (Pcb->rcv_nxt - Header->seqno) > Pcb->rcv_wnd)
        return 0;
    if (Flow->State == MpPreEstablished)
    {
        if (Header->ackno != Pcb->snd_nxt || Size || (Flags & TCP_FIN) ||
            !MpJoinAcknowledged(&Next, Flow))
            return 0;
        Leg->Join.Size = 0;
        Leg->Joined = 1;
        MpPathEvent(Leg, MpEventSubEstablished, NULL);
    }
    if (Flow->State != MpEstablished)
        return 0;
    if (MpFindOption((const u8_t *)(Header + 1), First, Second, Length, 1, &Option))
    {
        if (!Leg->Index || Size || Option.Size != Leg->Proof.Size || memcmp(Option.Bytes, Leg->Proof.Bytes, Option.Size) != 0)
            return 0;
        tcp_ack_now(Pcb);
        return 1;
    }
    if (!Size && !(Flags & TCP_FIN))
        MpPathSignal(Leg, Header, First, Second, Length);
    MpFindOption((const u8_t *)(Header + 1), First, Second, Length, 2, &Option);
    Data = MpPayload(Packet, 0, 1, &Copy);
    if (Next.Checksum && Size)
    {
        Valid = MpStageMapping(Leg, &Next, &Option, Data, Size, Header->seqno - Leg->RemoteIsn, !!(Flags & TCP_FIN), &Map);
        if (Valid && Map.Length && Leg->Staged)
        {
            Data = Leg->Staged->payload;
            Size = Leg->Staged->len;
        }
    }
    else
    {
        Valid = MpReadSpan(&Next, &Span, Option.Size ? &Option : NULL, Data, Size, Header->seqno - Leg->RemoteIsn, &Map);
        if (Valid && Leg->Staged && ((Flags & TCP_FIN) || Map.Length))
            Valid = 0;
    }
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
        if (!Next.Checksum)
            Leg->Span = Span;
        else if (Map.Length && Leg->Staged)
        {
            pbuf_free(Leg->Staged);
            Leg->Staged = NULL;
            Leg->Filled = 0;
        }
        if (Next.SendUna != State->Connection.SendUna)
            Paths->DataAge = 0;
        State->Connection = Next;
    }
    return Valid;
}

u8_t
MpPathLength(MP_LEG *Leg, int Ack)
{
    if (Leg->Index && Leg->Join.Size)
        return Leg->Join.Size;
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

    if (Leg->Index && Leg->Join.Size)
    {
        if (TCPH_FLAGS(Header) & TCP_SYN)
            Leg->LocalIsn = Sequence;
        *Output = Leg->Join;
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
    for (unsigned i = 0; i < MP_PATH_COUNT && Length; ++i)
    {
        Other = Leg->Root->Leg[i].Pcb;
        if (Other == Pcb || !Other || Other->state != ESTABLISHED)
            continue;
        u32_t Held = Leg->Root->Leg[i].Filled;
        u32_t Used = TCP_WND_MAX(Other) - Other->rcv_wnd;

        if (Used <= Held)
            continue;
        Credit = (u16_t)LWIP_MIN(Length, Used - Held);
        if (Credit)
            tcp_recved(Other, Credit);
        Length -= Credit;
    }
    return Length;
}

void
MpTcpResume(struct tcp_pcb *Pcb)
{
    MP_LEG *Leg = MpLeg(Pcb);
    MP_PRIMARY *State = Leg ? Leg->Root : NULL;

    LWIP_ASSERT("TCP core lock", MpTcpCoreHeld());
    if (State && State->Paths && State->Paths->Pending && State->Leg[State->Owner].Pcb)
        Pump(State);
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
    Owner = State->Leg[State->Owner].Pcb;
    if (Leg->Down && Owner == Pcb)
    {
        MpTcpLost(Pcb);
        Owner = State->Leg[State->Owner].Pcb;
    }
    if (Owner == Pcb && (Leg->Down & MP_RETIRED))
    {
        tcp_abort(Pcb);
        return;
    }
    if (Owner != Pcb && Leg->Down)
    {
        tcp_abandon(Pcb, 0);
        return;
    }
    if (Owner == Pcb && !Leg->Down)
    {
        UpdateEndpoints(State, Pcb);
        Advertise(State, Pcb);
        OpenPaths(State, 1);
        Paths = State->Paths;
    }
    if (!Paths)
        return;
    if (Owner != Pcb)
    {
        MP_SUBFLOW *Flow = &Paths->Flow[Leg->Index];

        if (!Owner || Owner->state == TIME_WAIT || Flow->State == MpRejected)
        {
            tcp_abandon(Pcb, 0);
            return;
        }
        if (Flow->State == MpPreEstablished && Leg->Retry)
            --Leg->Retry;
        if (Flow->State == MpPreEstablished && !Leg->Retry)
        {
            if (Leg->Retries >= TCP_SYNMAXRTX)
            {
                tcp_abandon(Pcb, 1);
                return;
            }
            ++Leg->Retries;
            Leg->Retry = (u16_t)(1U << LWIP_MIN(Leg->Retries, 7));
            tcp_send_empty_ack(Pcb);
        }
        return;
    }
    if (!State->Connection.SendFin && Paths->Head && Paths->Head->Started && State->Connection.SendUna != State->Connection.SendNext &&
        ++Paths->DataAge >= (u32_t)LWIP_MAX(Pcb->rto, 1) * (TCP_SLOW_INTERVAL / TCP_FAST_INTERVAL))
    {
        MP_TX *Tx = Paths->Head;
        MP_SUBFLOW Flows[MP_PATH_COUNT];

        while (Tx && State->Connection.SendUna - (Tx->Sequence + Tx->Size) <= INT64_MAX)
            Tx = Tx->Next;
        LWIP_ASSERT("outstanding data", Tx && Tx->Started);
        if (Tx && Tx->Started)
        {
            MP_SUBFLOW *Best;

            Measure(State, Flows, 1);
            for (unsigned i = 0; i < MP_PATH_COUNT; ++i)
                if (Tx->Sent & (1U << i))
                    Flows[i].Credit = 0;
            Best = SelectMapping(State, Flows, Tx);
            if (!Best)
            {
                Measure(State, Flows, 1);
                for (unsigned i = 0; i < MP_PATH_COUNT; ++i)
                {
                    struct tcp_pcb *Other = State->Leg[i].Pcb;

                    if ((Tx->Sent & (1U << i)) && Other && TCP_SEQ_LT(Other->lastack, Tx->Start[i] + Tx->Size))
                        Flows[i].Credit = 0;
                }
                Best = SelectMapping(State, Flows, Tx);
            }
            if (Best && Send(State, Tx, (unsigned)(Best - Flows)))
                Paths->DataAge = 0;
        }
    }
    Pump(State);
    MpTcpDeliver(Pcb);
}
