/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive MPTCP negotiation, loss recovery and delivery with the kernel provider
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "tcpip.h"
#include "mptcp.h"

static BOOLEAN
CheckExchange(MP_CONNECTION *Client, MP_CONNECTION *Server)
{
    static const UCHAR Data[] = {0, 1, 2, 3, 4, 5, 6, 7};
    MP_SUBFLOW Flows[2] = {0}, Peer = {0}, Invalid;
    MP_OPTION Syn, Reply, Ack, First, Second, Retry, Out;
    MP_MAPPING Map;
    MP_COVERAGE Coverage = {0};
    MP_WINDOW Window;
    UCHAR Storage[32], Bytes[sizeof(Data)];
    int Result;

#define STEP(expr) do { Result = !!(expr); ok(Result, "%s failed\n", #expr); if (!Result) return FALSE; } while (0)
    STEP(MpWindow(&Window, Storage, sizeof(Storage)));
    STEP(MpOpen(Client, NULL, &Syn));
    STEP(Syn.Size == 4 && Syn.Bytes[0] == 30 && Syn.Bytes[2] == 1);
    STEP(MpOpen(Server, &Syn, &Reply));
    STEP(Reply.Size == 12);
    Reply.Bytes[3] &= 0x7f;
    STEP(MpConfirm(Client, &Reply, &Ack));
    STEP(Ack.Size == 20 && (Ack.Bytes[3] & 0x80));
    STEP(MpConfirm(Server, &Ack, &Out));
    STEP(Client->SendNext == Server->ReceiveNext);
    STEP(Client->ReceiveNext == Server->SendNext);
    Flows[0].State = MpEstablished;
    Flows[0].Credit = 100;
    Flows[0].Rtt = 20;
    Flows[0].SendNext = 1;
    STEP(!MpJoin(Client, &Flows[1], NULL, &Syn));
    STEP(MpMap(Client, Flows, Data, 3, 0, &First));
    ok(First.Size == 24 && First.Bytes[2] == 1, "First data must repeat MP_CAPABLE, size %u type %u\n", First.Size, First.Bytes[2]);
    Retry = First;
    Retry.Bytes[Retry.Size - 1] ^= 1;
    STEP(!MpReadPrimary(Server, &Coverage, &First, Data, 2, Server->ReceiveNext, 0));
    STEP(!Coverage.Count && !Server->Confirmed);
    STEP(!MpReadMapping(Server, &Retry, Data, 3, &Map));
    STEP(MpReadMapping(Server, &First, Data, 3, &Map));
    STEP(Map.Relative == 1 && Map.Sequence == Server->ReceiveNext);
    STEP(MpReceive(Server, &Window, &Map, Data, 3));
    STEP(MpMap(Server, Flows, NULL, 0, 0, &Ack));
    STEP(MpReadMapping(Client, &Ack, NULL, 0, &Map));
    STEP(Client->SendUna == Client->SendNext);
    STEP(Flows[0].InFlight == 3 && Flows[0].Credit == 97);
    STEP(MpSubflowAck(Flows, 2, 0, 3, 10));
    STEP(Flows[0].InFlight == 0 && Flows[0].Credit == 101);
    {
        MP_CONNECTION Source = *Client, Target = *Server;
        MP_SUBFLOW Path = Flows[0];
        MP_COVERAGE Ranges = {0};

        STEP(MpMap(&Source, &Path, Data + 3, 2, 1, &Retry));
        STEP(!MpReadPrimary(&Target, &Ranges, &Retry, Data + 3, 1, Target.ReceiveNext, 0));
        STEP(MpReadPrimary(&Target, &Ranges, &Retry, Data + 3, 2, Target.ReceiveNext, 0));
        STEP(Ranges.Fin && Ranges.Highest == Target.ReceiveNext + 3);
    }
    Flows[1].LocalId = 1;
    STEP(MpJoin(Client, &Flows[1], NULL, &Syn));
    for (USHORT Split = 0; Split <= Syn.Size; Split++)
    {
        STEP(MpFindOption(Syn.Bytes, Split, Syn.Bytes + Split, Syn.Size, 1, &Retry));
        STEP(Retry.Size == Syn.Size && RtlEqualMemory(Retry.Bytes, Syn.Bytes, Syn.Size));
    }
    STEP(MpJoin(Server, &Peer, &Retry, &Reply));
    Invalid = Flows[1];
    Retry = Reply;
    Retry.Bytes[4] ^= 1;
    STEP(!MpAuthenticate(Client, &Invalid, &Retry, &Out));
    STEP(Invalid.State == MpRejected);
    STEP(MpAuthenticate(Client, &Flows[1], &Reply, &Ack));
    STEP(MpRetryJoin(Client, &Flows[1], &Retry));
    STEP(Retry.Size == Ack.Size && RtlEqualMemory(Retry.Bytes, Ack.Bytes, Ack.Size));
    STEP(MpAuthenticate(Server, &Peer, &Retry, &Out));
    Flows[1].Credit = 100;
    Flows[1].Rtt = 10;
    STEP(MpSelect(Flows, 2, 2) == Flows);
    STEP(MpJoinAcknowledged(Client, &Flows[1]));
    STEP(MpSelect(Flows, 2, 2) == &Flows[1]);
    STEP(MpMap(Client, &Flows[1], Data + 3, 2, 0, &First));
    STEP(MpMap(Client, Flows, Data + 5, 3, 1, &Second));
    STEP(MpSubflowAck(Flows, 2, 0, 3, 10));
    STEP(!MpSubflowAck(Flows, 2, 0, 3, 10));
    STEP(MpReadMapping(Server, &Second, Data + 5, 3, &Map));
    STEP(MpReceive(Server, &Window, &Map, Data + 5, 3));
    STEP(Window.Ready == 3 && !Server->ReceiveFin);
    Flows[1].State = MpClosed;
    STEP(MpReinject(Client, Flows, Client->SendUna, Data + 3, 2, 0, &Retry));
    STEP(MpReadMapping(Server, &Retry, Data + 3, 2, &Map));
    STEP(MpReceive(Server, &Window, &Map, Data + 3, 2));
    STEP(Server->ReceiveFin && Server->ReceiveNext == Client->SendNext);
    STEP(MpDrain(&Window, Bytes, sizeof(Bytes)) == sizeof(Bytes));
    STEP(RtlEqualMemory(Bytes, Data, sizeof(Data)));
    STEP(!MpDrain(&Window, Bytes, sizeof(Bytes)));
    STEP(MpMap(Server, &Peer, NULL, 0, 0, &Ack));
    STEP(MpReadMapping(Client, &Ack, NULL, 0, &Map));
    STEP(Client->SendUna == Client->SendNext);
    MpClear(Client, sizeof(*Client));
    STEP(MpOpen(Client, NULL, &Syn));
    STEP(!MpConfirm(Client, NULL, &Out) && Client->State == MpFallback);
    MpClear(Client, sizeof(*Client));
    MpClear(Server, sizeof(*Server));
    STEP(MpOpen(Client, NULL, &Syn));
    STEP(Syn.Bytes[3] == 1);
    STEP(MpOpen(Server, &Syn, &Reply));
    STEP(MpConfirm(Client, &Reply, &Ack));
    STEP(Ack.Bytes[3] == 1);
    RtlZeroMemory(Flows, sizeof(Flows));
    Flows[0].State = MpEstablished;
    Flows[0].Credit = sizeof(Data);
    Flows[0].SendNext = 1;
    STEP(MpMap(Client, Flows, Data, 3, 0, &First));
    STEP(First.Size == 22);
    STEP(MpConfirm(Server, &First, &Out));
    STEP(!MpReadMapping(Server, &First, Data, 1, &Map));
    STEP(MpReadPrimary(Server, &Coverage, &First, Data, 1, Server->ReceiveNext, 0));
    STEP(Coverage.Count == 1 && Coverage.Ranges[0].Start == Server->ReceiveNext && Coverage.Highest == Server->ReceiveNext + 3);
    STEP(MpReadPrimary(Server, &Coverage, NULL, Data + 1, 2, Server->ReceiveNext + 1, 0));
    STEP(!MpReadPrimary(Server, &Coverage, NULL, Data + 1, 3, Server->ReceiveNext + 1, 0));
    STEP(MpReadMapping(Server, &First, Data, 3, &Map));
    STEP(MpMap(Client, Flows, Data + 3, 5, 1, &Second));
    STEP(Second.Size == 26);
    Retry = Second;
    Retry.Bytes[1] = Retry.Size = 28;
    STEP(!MpReadMapping(Server, &Retry, Data + 3, 5, &Map));
    STEP(MpReadMapping(Server, &Second, Data + 3, 5, &Map));
    STEP(Map.Relative == 4 && Map.Length == 6 && Map.Fin);
    Server->ReceiveNext += 3;
    STEP(!MpReadMapping(Server, &Second, Data + 3, 2, &Map));
    STEP(MpReadPrimary(Server, &Coverage, &Second, Data + 3, 2, Server->ReceiveNext, 0));
    STEP(Coverage.Count == 1 && Coverage.Highest == Server->ReceiveNext + 6 && Coverage.Fin);
    {
        MP_COVERAGE Saved = Coverage;

        Retry = Second;
        Retry.Bytes[3] &= ~0x10;
        ok(!MpReadPrimary(Server, &Coverage, &Retry, Data + 5, 1, Server->ReceiveNext + 2, 0),
           "A repeated mapping removed DATA_FIN\n");
        ok(!MpReadPrimary(Server, &Coverage, NULL, Data, 1, Server->ReceiveNext + 5, 0),
           "Payload replaced the DATA_FIN byte\n");
        RtlZeroMemory(&Coverage, sizeof(Coverage));
        STEP(MpReadPrimary(Server, &Coverage, &Retry, Data + 3, 2, Server->ReceiveNext, 0));
        ok(!MpReadPrimary(Server, &Coverage, &Second, Data + 5, 1, Server->ReceiveNext + 2, 0),
           "DATA_FIN truncated a known mapping\n");
        Coverage = Saved;
    }
    STEP(!MpReadPrimary(Server, &Coverage, NULL, Data + 5, 1, Server->ReceiveNext + 2, 1));
    STEP(!MpReadPrimary(Server, &Coverage, NULL, Data + 3, 1, Server->ReceiveNext + 5, 0));
    STEP(MpReadPrimary(Server, &Coverage, &Second, Data + 5, 3, Server->ReceiveNext + 2, 1));
    STEP(MpReadPrimary(Server, &Coverage, NULL, NULL, 0, Server->ReceiveNext + 5, 1));
    STEP(!MpReadPrimary(Server, &Coverage, NULL, NULL, 0, Server->ReceiveNext + 6, 1));
    Server->ReceiveNext -= 3;
    {
        MP_CONNECTION Source = *Client, Target = *Server;
        MP_SUBFLOW Path = {.State = MpEstablished, .SendNext = MAXULONG - 2, .Credit = 32};
        MP_COVERAGE Ranges = {0};
        MP_OPTION A, B, C, DataAck, Prefix;
        MP_COVERAGE Snapshot;
        UINT64 Una;
        UINT64 Start = UINT64_MAX - 4;

        Source.SendFin = 0;
        Source.Confirmed = 1;
        Source.SendNext = Source.SendUna = Target.ReceiveNext = Start;
        Source.Local.Initial = Target.Remote.Initial = Start - Path.SendNext;
        STEP(MpMap(&Source, &Path, Data, 4, 0, &A));
        STEP(MpMap(&Source, &Path, Data, 4, 0, &B));
        STEP(MpMap(&Source, &Path, Data, 4, 0, &C));
        STEP(MpMap(&Source, &Path, NULL, 0, 0, &DataAck));
        STEP(MpReadPrimary(&Target, &Ranges, &A, Data, 2, Start, 0));
        STEP(MpReadPrimary(&Target, &Ranges, &C, Data, 2, Start + 8, 0));
        ok(MpReadPrimary(&Target, &Ranges, &DataAck, Data, 2, Start + 2, 0), "Data ACK lost first suffix\n");
        ok(!MpReadPrimary(&Target, &Ranges, NULL, Data, 1, Start + 4, 0), "Unmapped gap accepted\n");
        STEP(MpReadPrimary(&Target, &Ranges, &B, Data, 2, Start + 4, 0));
        ok(MpReadPrimary(&Target, &Ranges, NULL, Data, 2, Start + 6, 0), "Middle suffix missing\n");
        ok(MpReadPrimary(&Target, &Ranges, NULL, Data, 2, Start + 10, 0), "Last suffix missing\n");
        ok(MpReadPrimary(&Target, &Ranges, NULL, Data, 6, Start + 3, 0), "Coalesced payload rejected\n");
        ok(!MpReadPrimary(&Target, &Ranges, NULL, Data, 1, Start + 12, 0), "Range overrun accepted\n");
        STEP(Ranges.Count == 1 && Ranges.Ranges[0].Start == Start && Ranges.Ranges[0].End == Start + 12);
        Path.Credit = 128;
        Target.ReceiveNext = Start + 12;
        STEP(MpMap(&Source, &Path, Data, 4, 0, &Prefix));
        for (unsigned i = 0; i < RTL_NUMBER_OF(Ranges.Ranges); ++i)
        {
            STEP(MpMap(&Source, &Path, Data, 4, 0, &A));
            STEP(MpMap(&Source, &Path, Data, 4, 0, &B));
            STEP(MpReadPrimary(&Target, &Ranges, &B, Data, 1, Source.SendNext - 4, 0));
        }
        STEP(Ranges.Count == RTL_NUMBER_OF(Ranges.Ranges));
        Snapshot = Ranges;
        Una = Target.SendUna;
        Target.SendNext = Source.ReceiveNext = Una + 1;
        STEP(MpMap(&Source, &Path, Data, 4, 0, &A));
        STEP(MpMap(&Source, &Path, Data, 4, 0, &B));
        STEP(!MpReadPrimary(&Target, &Ranges, &B, Data, 1, Source.SendNext - 4, 0));
        STEP(Target.SendUna == Una && Snapshot.Highest == Ranges.Highest);
        STEP(Snapshot.Count == Ranges.Count && Snapshot.Fin == Ranges.Fin && Snapshot.Valid == Ranges.Valid);
        for (unsigned i = 0; i < RTL_NUMBER_OF(Ranges.Ranges); ++i)
            STEP(Snapshot.Ranges[i].Start == Ranges.Ranges[i].Start && Snapshot.Ranges[i].End == Ranges.Ranges[i].End);
        STEP(MpReadPrimary(&Target, &Ranges, &Prefix, Data, 1, Target.ReceiveNext, 0));
        STEP(Ranges.Count == RTL_NUMBER_OF(Ranges.Ranges) && Ranges.Ranges[0].Start == Target.ReceiveNext);
        STEP(MpReadPrimary(&Target, &Ranges, NULL, Data, 3, Target.ReceiveNext + 1, 0));
        STEP(!MpReadPrimary(&Target, &Ranges, NULL, Data, 1, Snapshot.Highest - 1, 0));
        Target.ReceiveNext = Snapshot.Highest;
        STEP(MpReadPrimary(&Target, &Ranges, &B, Data, 1, Source.SendNext - 4, 0));
        STEP(Ranges.Count == 1 && Target.SendUna == Una + 1);
        Ranges.Count = RTL_NUMBER_OF(Ranges.Ranges) + 1;
        STEP(!MpReadPrimary(&Target, &Ranges, &DataAck, NULL, 0, Target.ReceiveNext, 0));
    }
    STEP(MpSendInfinite(Client, &Out));
    STEP(Out.Size == 18 && MpReadInfinite(Server, &Out));
    Out.Bytes[15] ^= 1;
    STEP(!MpReadInfinite(Server, &Out));
    Client->Checksum = Server->Checksum = 1;
    STEP(MpSendInfinite(Client, &Out));
    STEP(Out.Size == 20 && MpReadInfinite(Server, &Out));
    Out.Bytes[19] = 1;
    STEP(!MpReadInfinite(Server, &Out));
#undef STEP
    return TRUE;
}

void TestMptcpPackets(void);
KMT_MESSAGE_HANDLER TestMptcp;

NTSTATUS
TestMptcp(PDEVICE_OBJECT DeviceObject, ULONG ControlCode, PVOID Buffer, SIZE_T InLength, PSIZE_T OutLength)
{
    MP_CONNECTION Client = {.Checksum = 1}, Server = {0};

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(ControlCode);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(InLength);
    UNREFERENCED_PARAMETER(OutLength);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    CheckExchange(&Client, &Server);
    TestMptcpPackets();
    MpClear(&Client, sizeof(Client));
    MpClear(&Server, sizeof(Server));
    return STATUS_SUCCESS;
}
