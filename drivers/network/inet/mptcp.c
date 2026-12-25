/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RFC 8684 capability negotiation, join authentication and data mappings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mptcp.h"
#include <string.h>

#define MP_KIND 30
#define MP_VERSION 1
#define MP_CHECKSUM 0x80
#define MP_EXTENDED 0x40
#define MP_NO_JOIN 0x20
#define MP_SHA256 1
#define MP_JOIN 0x10
#define MP_DSS 0x20
#define MP_FAIL 0x60
#define MP_ADD_ADDR 0x30
#define MP_ACK 1
#define MP_ACK64 2
#define MP_MAP 4
#define MP_DSN64 8
#define MP_FIN 16

static void
WriteNumber(uint8_t *Bytes, uint64_t Number, unsigned Size)
{
    while (Size)
    {
        Bytes[--Size] = (uint8_t)Number;
        Number >>= 8;
    }
}

static uint64_t
ReadNumber(const uint8_t *Bytes, unsigned Size)
{
    uint64_t Value = 0;

    while (Size--)
        Value = (Value << 8) | *Bytes++;
    return Value;
}

static int
Equal(const uint8_t *First, const uint8_t *Second, unsigned Size)
{
    volatile uint8_t Difference = 0;

    while (Size--)
        Difference |= *First++ ^ *Second++;
    return Difference == 0;
}

static int
Decode(const MP_OPTION *Option, uint8_t Size, uint8_t Type)
{
    return Option && Size >= 4 && Size <= sizeof(Option->Bytes) && Option->Size == Size &&
           Option->Bytes[0] == MP_KIND && Option->Bytes[1] == Size && (Option->Bytes[2] & 0xf0) == Type;
}

static void
Encode(MP_OPTION *Option, uint8_t Size, uint8_t Type, uint8_t Flags)
{
    Option->Size = Size;
    Option->Bytes[0] = MP_KIND;
    Option->Bytes[1] = Size;
    Option->Bytes[2] = Type;
    Option->Bytes[3] = Flags;
}

static int
Identify(MP_PEER *Peer)
{
    uint8_t Hash[32];

    if (!MpDigest(NULL, 0, Peer->Key, sizeof(Peer->Key), Hash))
        return 0;
    memcpy(Peer->Token, Hash, 4);
    Peer->Initial = ReadNumber(Hash + 24, 8);
    MpClear(Hash, sizeof(Hash));
    return 1;
}

static int
Fallback(MP_CONNECTION *Connection)
{
    MpClear(Connection, sizeof(*Connection));
    Connection->State = MpFallback;
    return 0;
}

static int
Capable(const MP_OPTION *Option, uint8_t Size)
{
    return Decode(Option, Size, 0) && Option->Bytes[2] == MP_VERSION &&
           (Option->Bytes[3] & (MP_EXTENDED | MP_SHA256)) == MP_SHA256;
}

static uint8_t
CapabilityFlags(const MP_CONNECTION *Connection)
{
    return MP_SHA256 | (Connection->Checksum ? MP_CHECKSUM : 0);
}

int
MpOpen(MP_CONNECTION *Connection, const MP_OPTION *Syn, MP_OPTION *Output)
{
    Output->Size = 0;
    if (Connection->State != MpClosed)
        return 0;
    if ((Syn && !Capable(Syn, 4)) || !MpRandom(Connection->Local.Key, 8) || !Identify(&Connection->Local))
        return Fallback(Connection);
    Connection->SendNext = Connection->SendUna = Connection->Local.Initial + 1;
    Connection->Checksum = Connection->Checksum || (Syn && (Syn->Bytes[3] & MP_CHECKSUM));
    Encode(Output, Syn ? 12 : 4, MP_VERSION, CapabilityFlags(Connection));
    if (Syn)
    {
        Connection->RemoteNoJoin = Syn->Bytes[3] & MP_NO_JOIN;
        memcpy(Output->Bytes + 4, Connection->Local.Key, 8);
    }
    Connection->Initiator = !Syn;
    Connection->State = Syn ? MpSynReceived : MpSynSent;
    return 1;
}

int
MpConfirm(MP_CONNECTION *Connection, const MP_OPTION *Input, MP_OPTION *Output)
{
    int Active = Connection->State == MpSynSent;

    Output->Size = 0;
    if (!Active && Connection->State != MpSynReceived)
        return 0;
    if (!(Active ? Capable(Input, 12) : (Capable(Input, 20) || Capable(Input, Connection->Checksum ? 24 : 22))) ||
        (!Active && !!(Input->Bytes[3] & MP_CHECKSUM) != Connection->Checksum) ||
        (Input->Bytes[3] & 0x1f) != MP_SHA256 ||
        (!Active && !Equal(Input->Bytes + 12, Connection->Local.Key, 8)))
        return Fallback(Connection);
    memcpy(Connection->Remote.Key, Input->Bytes + 4, 8);
    if (!Identify(&Connection->Remote))
        return Fallback(Connection);
    Connection->ReceiveNext = Connection->Remote.Initial + 1;
    if (Active)
    {
        Connection->RemoteNoJoin = Input->Bytes[3] & MP_NO_JOIN;
        Connection->Checksum = Connection->Checksum || (Input->Bytes[3] & MP_CHECKSUM);
        Encode(Output, 20, MP_VERSION, CapabilityFlags(Connection));
        memcpy(Output->Bytes + 4, Connection->Local.Key, 8);
        memcpy(Output->Bytes + 12, Connection->Remote.Key, 8);
    }
    Connection->State = MpEstablished;
    return 1;
}

static int
AddressTag(const MP_CONNECTION *Connection, int Outbound, const uint8_t *Fields, uint8_t Size, uint8_t *Tag)
{
    uint8_t Key[16], Input[19] = {0}, Digest[32];
    int Result;

    if (Size != 5 && Size != 7 && Size != 17 && Size != 19)
        return 0;
    memcpy(Key, Outbound ? Connection->Local.Key : Connection->Remote.Key, 8);
    memcpy(Key + 8, Outbound ? Connection->Remote.Key : Connection->Local.Key, 8);
    memcpy(Input, Fields, Size);
    Result = MpDigest(Key, sizeof(Key), Input, Size <= 7 ? 7 : 19, Digest);
    if (Result)
        memcpy(Tag, Digest + 24, 8);
    MpClear(Key, sizeof(Key));
    MpClear(Digest, sizeof(Digest));
    return Result;
}

int
MpAdvertise(const MP_CONNECTION *Connection, uint8_t Id, const void *Address, uint8_t Size, MP_OPTION *Output)
{
    return MpAdvertisePort(Connection, Id, Address, Size, 0, Output);
}

int
MpAdvertisePort(const MP_CONNECTION *Connection, uint8_t Id, const void *Address, uint8_t Size, uint16_t Port, MP_OPTION *Output)
{
    Output->Size = 0;
    if (Connection->State != MpEstablished || !Id || (Size != 4 && Size != 16))
        return 0;
    Encode(Output, 12 + Size + (Port ? 2 : 0), MP_ADD_ADDR, Id);
    memcpy(Output->Bytes + 4, Address, Size);
    if (Port)
    {
        Output->Bytes[4 + Size] = (uint8_t)(Port >> 8);
        Output->Bytes[5 + Size] = (uint8_t)Port;
        Size += 2;
    }
    if (AddressTag(Connection, 1, Output->Bytes + 3, 1 + Size, Output->Bytes + 4 + Size))
        return 1;
    Output->Size = 0;
    return 0;
}

int
MpCheckAddress(const MP_CONNECTION *Connection, const MP_OPTION *Option)
{
    uint8_t Tag[8];
    int Valid;

    if (Connection->State != MpEstablished || !Decode(Option, Option->Size, MP_ADD_ADDR) ||
        (Option->Bytes[2] & 1) || Option->Size < 16)
        return 0;
    Valid = AddressTag(Connection, 0, Option->Bytes + 3, Option->Size - 11, Tag) &&
            Equal(Tag, Option->Bytes + Option->Size - 8, sizeof(Tag));
    MpClear(Tag, sizeof(Tag));
    return Valid;
}

static int
Proof(const MP_CONNECTION *Connection, const MP_SUBFLOW *Flow, int Local, uint8_t *Result)
{
    uint8_t Keys[16], Nonces[8];
    int Success;

    memcpy(Keys, Local ? Connection->Local.Key : Connection->Remote.Key, 8);
    memcpy(Keys + 8, Local ? Connection->Remote.Key : Connection->Local.Key, 8);
    memcpy(Nonces, Local ? Flow->LocalNonce : Flow->RemoteNonce, 4);
    memcpy(Nonces + 4, Local ? Flow->RemoteNonce : Flow->LocalNonce, 4);
    Success = MpDigest(Keys, sizeof(Keys), Nonces, sizeof(Nonces), Result);
    MpClear(Keys, sizeof(Keys));
    MpClear(Nonces, sizeof(Nonces));
    return Success;
}

int
MpJoin(MP_CONNECTION *Connection, MP_SUBFLOW *Flow, const MP_OPTION *Syn, MP_OPTION *Output)
{
    uint8_t Hash[32];

    Output->Size = 0;
    if (Connection->State != MpEstablished || !Connection->Confirmed || Flow->State != MpClosed ||
        (!Syn && Connection->RemoteNoJoin))
        return 0;
    if ((Syn && (!Decode(Syn, 12, MP_JOIN) || !Equal(Syn->Bytes + 4, Connection->Local.Token, 4))) ||
        !MpRandom(Flow->LocalNonce, 4))
        goto Reject;
    if (!Syn)
    {
        Encode(Output, 12, MP_JOIN | !!Flow->Backup, Flow->LocalId);
        memcpy(Output->Bytes + 4, Connection->Remote.Token, 4);
        memcpy(Output->Bytes + 8, Flow->LocalNonce, 4);
        Flow->State = MpSynSent;
    }
    else
    {
        Flow->RemoteId = Syn->Bytes[3];
        memcpy(Flow->RemoteNonce, Syn->Bytes + 8, 4);
        if (!Proof(Connection, Flow, 1, Hash))
            goto Reject;
        Encode(Output, 16, MP_JOIN | !!Flow->Backup, Flow->LocalId);
        memcpy(Output->Bytes + 4, Hash, 8);
        MpClear(Hash, sizeof(Hash));
        memcpy(Output->Bytes + 12, Flow->LocalNonce, 4);
        Flow->Backup = Syn->Bytes[2] & 1;
        Flow->State = MpSynReceived;
    }
    return 1;
Reject:
    Flow->State = MpRejected;
    return 0;
}

int
MpAuthenticate(MP_CONNECTION *Connection, MP_SUBFLOW *Flow, const MP_OPTION *Input, MP_OPTION *Output)
{
    int Active = Flow->State == MpSynSent;
    uint8_t Hash[32];

    Output->Size = 0;
    if (Connection->State != MpEstablished || (!Active && Flow->State != MpSynReceived))
        return 0;
    if (!Decode(Input, Active ? 16 : 24, MP_JOIN))
        goto Reject;
    if (Active)
    {
        Flow->RemoteId = Input->Bytes[3];
        Flow->Backup = Input->Bytes[2] & 1;
        memcpy(Flow->RemoteNonce, Input->Bytes + 12, 4);
    }
    if (!Proof(Connection, Flow, 0, Hash) || !Equal(Hash, Input->Bytes + 4, Active ? 8 : 20))
        goto Reject;
    if (Active)
    {
        if (!Proof(Connection, Flow, 1, Hash))
            goto Reject;
        Encode(Output, 24, MP_JOIN, 0);
        memcpy(Output->Bytes + 4, Hash, 20);
    }
    MpClear(Hash, sizeof(Hash));
    Flow->State = Active ? MpPreEstablished : MpEstablished;
    Flow->SendNext = 1;
    return 1;
Reject:
    MpClear(Hash, sizeof(Hash));
    Flow->State = MpRejected;
    return 0;
}

int
MpRetryJoin(const MP_CONNECTION *Connection, const MP_SUBFLOW *Flow, MP_OPTION *Output)
{
    uint8_t Hash[32];
    int Success;

    Output->Size = 0;
    if (Connection->State != MpEstablished || Flow->State != MpPreEstablished)
        return 0;
    Success = Proof(Connection, Flow, 1, Hash);
    if (Success)
    {
        Encode(Output, 24, MP_JOIN, 0);
        memcpy(Output->Bytes + 4, Hash, 20);
    }
    MpClear(Hash, sizeof(Hash));
    return Success;
}

int
MpJoinAcknowledged(const MP_CONNECTION *Connection, MP_SUBFLOW *Flow)
{
    if (Connection->State != MpEstablished || Flow->State != MpPreEstablished)
        return 0;
    Flow->State = MpEstablished;
    return 1;
}

static uint32_t
CoupledIncrease(const MP_SUBFLOW *Flows, size_t Count, uint32_t Window, uint64_t Budget)
{
    uint32_t Fastest = UINT32_MAX;
    uint64_t Total = 0, Peak = 0, Increase, Limit;
    size_t i;

    Limit = Budget / Window;
    if (Limit <= 1)
        return 1;
    for (i = 0; i < Count; ++i)
    {
        const MP_SUBFLOW *Flow = &Flows[i];

        if (Flow->State == MpEstablished && Flow->InFlight && Flow->Rtt && Flow->Rtt < Fastest)
            Fastest = Flow->Rtt;
    }
    for (i = 0; i < Count; ++i)
    {
        const MP_SUBFLOW *Flow = &Flows[i];
        uint32_t Flight = Flow->InFlight;
        uint64_t Rate, Weight;

        if (Flow->State != MpEstablished || !Flight || !Flow->Rtt)
            continue;
        if (Flow->Recovery && Flight > Flow->SlowStartThreshold)
            Flight = Flow->SlowStartThreshold;
        Rate = (uint64_t)Flight * Fastest / Flow->Rtt;
        Weight = Rate * Fastest / Flow->Rtt;
        if (Weight > Peak)
            Peak = Weight;
        if (Total > UINT64_MAX - Rate)
            return 1;
        Total += Rate;
    }
    if (!Peak)
        return (uint32_t)Limit;
    if (Total > Budget)
        return 1;
    Increase = (Budget / Total) * Peak;
    if (Total <= UINT32_MAX)
        Increase += (Budget % Total) * Peak / Total;
    Increase /= Total;
    if (!Increase)
        return 1;
    return (uint32_t)(Increase < Limit ? Increase : Limit);
}

int
MpSubflowAck(MP_SUBFLOW *Flows, size_t Count, size_t Index, uint32_t Bytes, uint16_t Mss)
{
    MP_SUBFLOW *Flow;
    uint32_t Window, Increase;

    if (!Flows || Index >= Count || !Bytes || !Mss)
        return 0;
    Flow = &Flows[Index];
    if (Flow->State != MpEstablished || Bytes > Flow->InFlight ||
        Flow->Credit > UINT32_MAX - Flow->InFlight)
        return 0;
    Window = Flow->Credit + Flow->InFlight;
    if (Flow->Recovery)
        Increase = 0;
    else if (Window < Flow->SlowStartThreshold)
        Increase = Bytes < Mss ? Bytes : Mss;
    else
        Increase = CoupledIncrease(Flows, Count, Window, (uint64_t)Bytes * Mss);
    if (Increase > UINT32_MAX - Window)
        Increase = UINT32_MAX - Window;
    Flow->InFlight -= Bytes;
    Flow->Credit += Bytes + Increase;
    return 1;
}

MP_SUBFLOW *
MpSelect(MP_SUBFLOW *Flows, size_t Count, uint32_t Size)
{
    MP_SUBFLOW *Best = NULL;
    uint64_t BestCost = 0;
    uint32_t BestRemainder = 0;
    size_t i;

    for (i = 0; i < Count; i++)
    {
        MP_SUBFLOW *Flow = &Flows[i];
        uint64_t Weighted, Cost;
        uint32_t Remainder;

        if (Flow->State != MpEstablished || Flow->Credit < Size || !Flow->Credit || Flow->InFlight > UINT32_MAX - Size ||
            (Best && !Best->Backup && Flow->Backup))
            continue;
        Weighted = ((uint64_t)Flow->InFlight + Size) * (Flow->Rtt ? Flow->Rtt : 1);
        Cost = Weighted / Flow->Credit;
        Remainder = (uint32_t)(Weighted % Flow->Credit);
        if (!Best || (Best->Backup && !Flow->Backup) || Cost < BestCost ||
            (Cost == BestCost && (uint64_t)Remainder * Best->Credit < (uint64_t)BestRemainder * Flow->Credit))
        {
            Best = Flow;
            BestCost = Cost;
            BestRemainder = Remainder;
        }
    }
    return Best;
}

static uint16_t
Checksum(const MP_MAPPING *Mapping, const uint8_t *Bytes, uint16_t Size)
{
    uint64_t Sequence = Mapping->Sequence;
    uint32_t Sum = Mapping->Length + (Mapping->Relative >> 16) + (Mapping->Relative & 65535);
    unsigned i;

    for (i = 0; i < 4; i++, Sequence >>= 16)
        Sum += Sequence & 65535;
    while (Size >= 2)
    {
        Sum += ((unsigned)Bytes[0] << 8) | Bytes[1];
        Bytes += 2;
        Size -= 2;
    }
    if (Size)
        Sum += (unsigned)*Bytes << 8;
    while (Sum >> 16)
        Sum = (Sum & 65535) + (Sum >> 16);
    return (uint16_t)~Sum;
}

static int
Transmit(MP_CONNECTION *Connection, MP_SUBFLOW *Flow, uint64_t Sequence, const uint8_t *Data, uint16_t Size, int Fin, MP_OPTION *Output)
{
    MP_MAPPING Map = {0};

    Output->Size = 0;
    if (Connection->State != MpEstablished || Flow->State != MpEstablished)
        return 0;
    if (!Size && !Fin)
    {
        Encode(Output, 12, MP_DSS, MP_ACK | MP_ACK64);
        WriteNumber(Output->Bytes + 4, Connection->ReceiveNext, 8);
        return 1;
    }
    if ((Fin && Size == UINT16_MAX) || (Size && !Data) ||
        Flow->Credit < Size || Flow->InFlight > UINT32_MAX - Size)
        return 0;
    Map.Sequence = Sequence;
    Map.Relative = Size ? Flow->SendNext : 0;
    Map.Length = (uint16_t)(Size + !!Fin);
    if (Size && Connection->Initiator && !Connection->Confirmed && Sequence == Connection->Local.Initial + 1)
    {
        if (Fin || Map.Relative != 1)
            return 0;
        Encode(Output, Connection->Checksum ? 24 : 22, MP_VERSION, CapabilityFlags(Connection));
        memcpy(Output->Bytes + 4, Connection->Local.Key, 8);
        memcpy(Output->Bytes + 12, Connection->Remote.Key, 8);
        WriteNumber(Output->Bytes + 20, Map.Length, 2);
        if (Connection->Checksum)
            WriteNumber(Output->Bytes + 22, Checksum(&Map, Data, Size), 2);
    }
    else
    {
        Encode(Output, Connection->Checksum ? 28 : 26, MP_DSS, MP_ACK | MP_ACK64 | MP_MAP | MP_DSN64 | (Fin ? MP_FIN : 0));
        WriteNumber(Output->Bytes + 4, Connection->ReceiveNext, 8);
        WriteNumber(Output->Bytes + 12, Map.Sequence, 8);
        WriteNumber(Output->Bytes + 20, Map.Relative, 4);
        WriteNumber(Output->Bytes + 24, Map.Length, 2);
        if (Connection->Checksum)
            WriteNumber(Output->Bytes + 26, Checksum(&Map, Data, Size), 2);
    }
    Flow->SendNext += Size;
    Flow->Credit -= Size;
    Flow->InFlight += Size;
    return 1;
}

int
MpMap(MP_CONNECTION *Connection, MP_SUBFLOW *Flow, const uint8_t *Data, uint16_t Size, int Fin, MP_OPTION *Output)
{
    Output->Size = 0;
    if (Connection->SendFin && (Size || Fin))
        return 0;
    if (!Transmit(Connection, Flow, Connection->SendNext, Data, Size, Fin, Output))
        return 0;
    Connection->SendNext += Size + !!Fin;
    if (Fin)
        Connection->SendFin = 1;
    return 1;
}

int
MpReinject(MP_CONNECTION *Connection, MP_SUBFLOW *Flow, uint64_t Sequence, const uint8_t *Data, uint16_t Size, int Fin, MP_OPTION *Output)
{
    uint64_t Outstanding = Connection->SendNext - Connection->SendUna;
    uint64_t Offset = Sequence - Connection->SendUna;
    uint32_t Length = Size + !!Fin;

    Output->Size = 0;
    if (!Length || Offset >= Outstanding || Length > Outstanding - Offset)
        return 0;
    if (!!Fin != (Connection->SendFin && Length == Outstanding - Offset))
        return 0;
    return Transmit(Connection, Flow, Sequence, Data, Size, Fin, Output);
}

static uint64_t
Expand(const uint8_t *Bytes, int Wide, uint64_t Reference)
{
    uint32_t Delta;

    if (Wide)
        return ReadNumber(Bytes, 8);
    Delta = (uint32_t)ReadNumber(Bytes, 4) - (uint32_t)Reference;
    if (Delta <= INT32_MAX)
        return Reference + Delta;
    return Reference - (uint32_t)(0U - Delta);
}

int
MpSendInfinite(const MP_CONNECTION *Connection, MP_OPTION *Output)
{
    Output->Size = 0;
    if (Connection->State != MpEstablished)
        return 0;
    Encode(Output, Connection->Checksum ? 20 : 18, MP_DSS, MP_MAP | MP_DSN64);
    WriteNumber(Output->Bytes + 4, Connection->SendUna, 8);
    WriteNumber(Output->Bytes + 12, Connection->SendUna - Connection->Local.Initial, 4);
    memset(Output->Bytes + 16, 0, Output->Size - 16);
    return 1;
}

int
MpReadInfinite(const MP_CONNECTION *Connection, const MP_OPTION *Input)
{
    uint64_t Sequence;

    if (Connection->State != MpEstablished || !Decode(Input, Connection->Checksum ? 20 : 18, MP_DSS) ||
        Input->Bytes[3] != (MP_MAP | MP_DSN64) || ReadNumber(Input->Bytes + 16, Input->Size - 16))
        return 0;
    Sequence = ReadNumber(Input->Bytes + 4, 8);
    return Connection->ReceiveNext - Sequence <= INT32_MAX &&
           ReadNumber(Input->Bytes + 12, 4) == (uint32_t)(Sequence - Connection->Remote.Initial);
}

static int
ReadMapping(MP_CONNECTION *Connection, const MP_OPTION *Input, const uint8_t *Data, uint16_t Size, MP_MAPPING *Mapping, int Partial)
{
    MP_MAPPING Map = {0};
    uint8_t Flags;
    unsigned AckSize, SequenceSize;
    const uint8_t *Field;

    if (Connection->State != MpEstablished || !Input)
        return 0;
    if (!Connection->Initiator && Capable(Input, Connection->Checksum ? 24 : 22))
    {
        Map.Sequence = Connection->Remote.Initial + 1;
        Map.Relative = 1;
        Map.Length = (uint16_t)ReadNumber(Input->Bytes + 20, 2);
        if (!Size || !Data || (Input->Bytes[3] & (MP_CHECKSUM | 0x1f)) != CapabilityFlags(Connection) ||
            !Equal(Input->Bytes + 4, Connection->Remote.Key, 8) ||
            !Equal(Input->Bytes + 12, Connection->Local.Key, 8) ||
            (Partial ? Map.Length < Size : Map.Length != Size) ||
            !Map.Length)
            return 0;
        if (Connection->Checksum)
        {
            Map.Checksum = (uint16_t)ReadNumber(Input->Bytes + 22, 2);
            if (!Partial && !MpVerifyMapping(&Map, Data, Size))
                return 0;
        }
        Connection->Confirmed = 1;
        *Mapping = Map;
        return 1;
    }
    if (!Decode(Input, Input->Size, MP_DSS))
        return 0;
    Flags = Input->Bytes[3];
    AckSize = Flags & MP_ACK ? (Flags & MP_ACK64 ? 8 : 4) : 0;
    SequenceSize = Flags & MP_MAP ? (Flags & MP_DSN64 ? 8 : 4) : 0;
    if ((!AckSize && !SequenceSize) || (!SequenceSize && ((!Partial && Size) || (Flags & MP_FIN))) ||
        Input->Size != 4 + AckSize + (SequenceSize ? SequenceSize + (Connection->Checksum ? 8 : 6) : 0))
        return 0;
    Field = Input->Bytes + 4;
    if (AckSize)
    {
        Map.HasAck = 1;
        Map.Ack = Expand(Field, AckSize == 8, Connection->SendUna);
        if (Map.Ack - Connection->SendUna <= INT64_MAX &&
            Map.Ack - Connection->SendUna > Connection->SendNext - Connection->SendUna)
            return 0;
        Field += AckSize;
    }
    if (SequenceSize)
    {
        Map.Sequence = Expand(Field, SequenceSize == 8, Connection->ReceiveNext);
        Field += SequenceSize;
        Map.Relative = (uint32_t)ReadNumber(Field, 4);
        Map.Length = (uint16_t)ReadNumber(Field + 4, 2);
        Map.Fin = !!(Flags & MP_FIN);
        if (!Map.Length || (Partial ? Map.Length < Size + Map.Fin : Map.Length != Size + Map.Fin) ||
            (Size && !Data))
            return 0;
        if (Connection->Checksum)
        {
            Map.Checksum = (uint16_t)ReadNumber(Field + 6, 2);
            if (!Partial && !MpVerifyMapping(&Map, Data, Size))
                return 0;
        }
    }
    if (Map.HasAck && Map.Ack - Connection->SendUna <= INT64_MAX)
        Connection->SendUna = Map.Ack;
    Connection->Confirmed = 1;
    *Mapping = Map;
    return 1;
}

int
MpVerifyMapping(const MP_MAPPING *Map, const uint8_t *Data, uint16_t Size)
{
    return Map->Length == (uint32_t)Size + Map->Fin && (!Size || Data) && Map->Checksum == Checksum(Map, Data, Size);
}

int
MpReadFragment(MP_CONNECTION *Connection, const MP_OPTION *Input, const uint8_t *Data, uint16_t Size, MP_MAPPING *Mapping)
{
    return Connection->Checksum && Size && Data && ReadMapping(Connection, Input, Data, Size, Mapping, 1);
}

void
MpFailure(uint64_t Sequence, MP_OPTION *Output)
{
    Encode(Output, 12, MP_FAIL, 0);
    WriteNumber(Output->Bytes + 4, Sequence, 8);
}

int
MpReadFailure(const MP_CONNECTION *Connection, const MP_OPTION *Input)
{
    if (!Connection->Checksum || Connection->State != MpEstablished || !Decode(Input, 12, MP_FAIL))
        return 0;
    return ReadNumber(Input->Bytes + 4, 8) - Connection->SendUna <= Connection->SendNext - Connection->SendUna;
}

int
MpReadMapping(MP_CONNECTION *Connection, const MP_OPTION *Input, const uint8_t *Data, uint16_t Size, MP_MAPPING *Mapping)
{
    return ReadMapping(Connection, Input, Data, Size, Mapping, 0);
}

int
MpReadSpan(MP_CONNECTION *Connection, MP_MAPPING *Span, const MP_OPTION *Input, const uint8_t *Data,
           uint16_t Size, uint32_t Relative, MP_MAPPING *Part)
{
    MP_MAPPING Map = {0};
    MP_CONNECTION Next = *Connection;
    uint32_t Offset, Left;

    if (Input && !ReadMapping(&Next, Input, Data, Size, &Map, !Next.Checksum))
        return 0;
    if (!Size)
    {
        if (Map.Length && (!Map.Fin || Map.Length != 1 || Map.Relative))
            return 0;
        *Part = Map;
        *Connection = Next;
        return 1;
    }
    if (!Data || (Next.Checksum && !Map.Length))
        return 0;
    if (!Map.Length)
        Map = *Span;
    Offset = Relative - Map.Relative;
    if (Offset >= Map.Length || Size > Map.Length - Offset - Map.Fin ||
        (Span->Length && (Span->Relative != Relative || Span->Sequence != Map.Sequence + Offset ||
                          Span->Length != Map.Length - Offset || Span->Fin != Map.Fin)))
        return 0;
    Left = Map.Length - Offset - Size;
    Map.Relative = Relative;
    Map.Sequence += Offset;
    *Part = Map;
    Part->Fin = Map.Fin && Left == 1;
    Part->Length = (uint16_t)(Size + Part->Fin);
    Map.Sequence += Size;
    Map.Relative += Size;
    Map.Length = (uint16_t)(Left - Part->Fin);
    *Span = Map;
    *Connection = Next;
    return 1;
}

static int
Before(uint64_t Left, uint64_t Right)
{
    return Left - Right > INT64_MAX;
}

static int
Covered(const MP_COVERAGE *Coverage, uint64_t Sequence, uint32_t Span, int Fin)
{
    for (unsigned i = 0; i < Coverage->Count; ++i)
    {
        const MP_RANGE *Range = &Coverage->Ranges[i];
        uint64_t Offset = Sequence - Range->Start;

        if (Offset < Range->End - Range->Start && Span <= Range->End - Sequence)
            return !!Fin == (Coverage->Fin && Sequence + Span == Coverage->Highest);
    }
    return 0;
}

static int
Remember(MP_COVERAGE *Coverage, uint64_t Next, const MP_MAPPING *Map)
{
    MP_RANGE Range = {Map->Sequence, Map->Sequence + Map->Length};
    unsigned Limit = sizeof(Coverage->Ranges) / sizeof(Coverage->Ranges[0]);
    unsigned First = 0, Last, Count = Coverage->Count;

    if (Coverage->Fin)
    {
        if (Map->Fin ? Range.End != Coverage->Highest : !Before(Range.End, Coverage->Highest))
            return 0;
    }
    else if (Map->Fin && Coverage->Valid && !Before(Coverage->Highest, Range.End))
        return 0;

    while (First < Count && !Before(Next, Coverage->Ranges[First].End))
        ++First;
    if (First)
    {
        Count -= First;
        if (Count)
            memmove(Coverage->Ranges, Coverage->Ranges + First, Count * sizeof(Range));
    }
    First = 0;
    while (First < Count && Before(Coverage->Ranges[First].End, Range.Start))
        ++First;
    Last = First;
    while (Last < Count && !Before(Range.End, Coverage->Ranges[Last].Start))
    {
        if (Before(Coverage->Ranges[Last].Start, Range.Start))
            Range.Start = Coverage->Ranges[Last].Start;
        if (Before(Range.End, Coverage->Ranges[Last].End))
            Range.End = Coverage->Ranges[Last].End;
        ++Last;
    }
    if (First == Last && Count == Limit)
    {
        if (First == Limit)
            return 0;
        --Count;
    }
    if (Last < Count)
        memmove(Coverage->Ranges + First + 1, Coverage->Ranges + Last, (Count - Last) * sizeof(Range));
    Coverage->Ranges[First] = Range;
    Coverage->Count = (uint8_t)(Count - (Last - First) + 1);
    if (!Coverage->Valid || Before(Coverage->Highest, Range.End))
        Coverage->Highest = Range.End;
    Coverage->Valid = 1;
    Coverage->Fin |= Map->Fin;
    return 1;
}

int
MpReadPrimary(MP_CONNECTION *Connection, MP_COVERAGE *Coverage, const MP_OPTION *Input, const uint8_t *Data,
              uint16_t Size, uint64_t Sequence, int Fin)
{
    MP_CONNECTION Next = *Connection;
    MP_MAPPING Map = {0};
    uint32_t Span = (uint32_t)Size + !!Fin;

    if (Next.State != MpEstablished || (Size && !Data) ||
        Coverage->Count > sizeof(Coverage->Ranges) / sizeof(Coverage->Ranges[0]))
        return 0;
    if (Input && !ReadMapping(&Next, Input, Data, Size, &Map, !Next.Checksum))
        return 0;
    if (!Span)
    {
        if (!Input || Map.Length)
            return 0;
    }
    else if (Map.Length)
    {
        uint64_t Offset = Sequence - Map.Sequence;

        if (Offset >= Map.Length || Span > Map.Length - Offset ||
            !!Fin != (Map.Fin && Offset + Span == Map.Length) ||
            Map.Relative != (Map.Length == Map.Fin ? 0 : (uint32_t)(Map.Sequence - Next.Remote.Initial)))
            return 0;
        if (Next.Checksum && (Offset || (uint32_t)Size + Map.Fin != Map.Length))
            return 0;
        if (!Remember(Coverage, Next.ReceiveNext, &Map))
            return 0;
    }
    else if (Next.Checksum || !Covered(Coverage, Sequence, Span, Fin))
        return 0;
    *Connection = Next;
    return 1;
}

int
MpWindow(MP_WINDOW *Window, uint8_t *Storage, uint32_t Size)
{
    uint32_t Capacity = (Size / 9) * 8;

    if (!Storage || !Capacity || Capacity > INT32_MAX)
        return 0;
    memset(Window, 0, sizeof(*Window));
    Window->Capacity = Capacity;
    Window->Data = Storage;
    Window->Present = Storage + Capacity;
    memset(Window->Present, 0, Capacity / 8);
    return 1;
}

static uint32_t
Slot(const MP_WINDOW *Window, uint32_t Offset)
{
    uint32_t Index = Window->Head + Offset;

    return Index >= Window->Capacity ? Index - Window->Capacity : Index;
}

int
MpReceive(MP_CONNECTION *Connection, MP_WINDOW *Window, const MP_MAPPING *Mapping, const uint8_t *Data, uint16_t Size)
{
    uint64_t Base = Connection->ReceiveNext - Window->Ready;
    uint64_t Offset = Mapping->Sequence - Base;
    uint32_t End, i, SlotIndex;

    if (Connection->State != MpEstablished || Connection->ReceiveFin || !Window->Capacity ||
        !Mapping->Length || Mapping->Length != Size + !!Mapping->Fin || (Size && !Data))
        return 0;
    if (Offset > INT64_MAX)
    {
        uint64_t Skip = Base - Mapping->Sequence;

        if (Skip >= Mapping->Length)
            return 0;
        Data += (uint16_t)Skip;
        Size -= (uint16_t)Skip;
        Offset = 0;
    }
    if (Offset > Window->Capacity || Size > Window->Capacity - Offset)
        return 0;
    End = (uint32_t)Offset + Size;
    if ((Window->Fin && End > Window->Span) || (Mapping->Fin && End < Window->Span))
        return 0;
    for (i = 0; i < Size; i++)
    {
        uint8_t Mask;
        SlotIndex = Slot(Window, (uint32_t)Offset + i);
        Mask = (uint8_t)(1U << (SlotIndex & 7));
        if (!(Window->Present[SlotIndex / 8] & Mask))
        {
            Window->Data[SlotIndex] = Data[i];
            Window->Present[SlotIndex / 8] |= Mask;
            ++Window->Buffered;
        }
    }
    if (End > Window->Span)
        Window->Span = End;
    if (Mapping->Fin)
        Window->Fin = 1;
    while (Window->Ready < Window->Span)
    {
        SlotIndex = Slot(Window, Window->Ready);
        if (!(Window->Present[SlotIndex / 8] & (1U << (SlotIndex & 7))))
            break;
        Window->Ready++;
    }
    Connection->ReceiveFin = Window->Fin && Window->Ready == Window->Span;
    Connection->ReceiveNext = Base + Window->Ready + Connection->ReceiveFin;
    return 1;
}

uint32_t
MpDrain(MP_WINDOW *Window, uint8_t *Buffer, uint32_t Size)
{
    uint32_t First, i;

    if (!Buffer || !Window->Ready || !Size)
        return 0;
    if (Size > Window->Ready)
        Size = Window->Ready;
    First = Window->Capacity - Window->Head;
    if (First > Size)
        First = Size;
    memcpy(Buffer, Window->Data + Window->Head, First);
    if (Size > First)
        memcpy(Buffer + First, Window->Data, Size - First);
    for (i = 0; i < Size; i++)
    {
        uint32_t Index = Slot(Window, i);

        Window->Present[Index / 8] &= (uint8_t)~(1U << (Index & 7));
    }
    Window->Head = Slot(Window, Size);
    Window->Ready -= Size;
    Window->Buffered -= Size;
    Window->Span -= Size;
    return Size;
}
