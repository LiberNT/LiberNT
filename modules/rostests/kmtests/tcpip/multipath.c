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
    STEP(MpReadMapping(Server, &First, Data, 3, &Map));
    STEP(MpMap(Client, Flows, Data + 3, 5, 1, &Second));
    STEP(Second.Size == 26);
    Retry = Second;
    Retry.Bytes[1] = Retry.Size = 28;
    STEP(!MpReadMapping(Server, &Retry, Data + 3, 5, &Map));
    STEP(MpReadMapping(Server, &Second, Data + 3, 5, &Map));
    STEP(Map.Relative == 4 && Map.Length == 6 && Map.Fin);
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
    MpClear(&Client, sizeof(Client));
    MpClear(&Server, sizeof(Server));
    return STATUS_SUCCESS;
}
