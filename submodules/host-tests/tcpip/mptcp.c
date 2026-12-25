/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify MPTCP v1 options, authentication, fallback and data ordering
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <openssl/hmac.h>
#include <openssl/sha.h>
#include "mptcp.h"

static unsigned Next;
static int Fail;

int MpRandom(uint8_t *Buffer, uint32_t Size)
{
    if (Fail) return 0;
    while (Size--) *Buffer++ = (uint8_t)Next++;
    return 1;
}

void MpClear(void *Buffer, size_t Size)
{
    memset(Buffer, 0, Size);
}

int MpDigest(const uint8_t *Key, uint32_t KeySize, const uint8_t *Bytes, uint32_t Size, uint8_t *Hash)
{
    if (Key)
        return HMAC(EVP_sha256(), Key, (int)KeySize, Bytes, Size, Hash, NULL) != NULL;
    return SHA256(Bytes, Size, Hash) != NULL;
}

static void CheckCongestion(void)
{
    MP_SUBFLOW Flows[2] = {
        {.State = MpEstablished, .InFlight = 10000, .Rtt = 20},
        {.State = MpEstablished, .InFlight = 10000, .Rtt = 20}
    };
    MP_SUBFLOW Initial = Flows[0];

    assert(!MpSubflowAck(Flows, 2, 0, 0, 1000));
    assert(!MpSubflowAck(Flows, 2, 0, 10001, 1000));
    assert(!MpSubflowAck(Flows, 2, 2, 1000, 1000));
    assert(!Flows[0].Credit && Flows[0].InFlight == Initial.InFlight && Flows[0].State == MpEstablished);
    assert(MpSubflowAck(Flows, 2, 0, 1000, 1000));
    assert(Flows[0].InFlight == 9000 && Flows[0].Credit == 1025);
    assert(!Flows[1].Credit && Flows[1].InFlight == Initial.InFlight && Flows[1].State == MpEstablished);
    Flows[0] = Initial;
    Flows[1].Rtt = 40;
    assert(MpSubflowAck(Flows, 2, 0, 1000, 1000));
    assert(Flows[0].Credit == 1044);
    Flows[0] = Flows[1] = Initial;
    Flows[1].Recovery = 1;
    Flows[1].SlowStartThreshold = 5000;
    assert(MpSubflowAck(Flows, 2, 0, 1000, 1000));
    assert(Flows[0].Credit == 1044);
    assert(MpSubflowAck(Flows, 2, 1, 1000, 1000));
    assert(Flows[1].Credit == 1000);
    Flows[0] = Initial;
    Flows[1].State = MpClosed;
    assert(MpSubflowAck(Flows, 2, 0, 1000, 1000));
    assert(Flows[0].Credit == 1100);
    Flows[0] = Initial;
    Flows[0].SlowStartThreshold = 20000;
    assert(MpSubflowAck(Flows, 2, 0, 1500, 1000));
    assert(Flows[0].Credit == 2500);
    Flows[0] = Initial;
    Flows[0].InFlight = UINT32_MAX;
    Flows[0].Rtt = UINT32_MAX;
    Flows[1] = Flows[0];
    assert(MpSubflowAck(Flows, 2, 0, UINT32_MAX, UINT16_MAX));
    assert(Flows[0].Credit == UINT32_MAX && !Flows[0].InFlight);
    assert(MpSubflowAck(Flows, 2, 1, 1, 1));
    assert(Flows[1].Credit == 1);
}

static void CheckScheduler(void)
{
    MP_SUBFLOW Flows[2] = {
        {.State = MpEstablished, .Credit = 65535, .Rtt = 80},
        {.State = MpEstablished, .Credit = 65535, .Rtt = 10}
    };

    assert(MpSelect(Flows, 2, 1) == Flows + 1);
    Flows[1].Backup = 1;
    assert(MpSelect(Flows, 2, 1) == Flows);
    Flows[1].Backup = 0;
    Flows[0].Rtt = UINT32_MAX;
    Flows[1].Rtt = UINT32_MAX - 1;
    Flows[0].InFlight = Flows[1].InFlight = UINT32_MAX - 65535;
    assert(MpSelect(Flows, 2, 1000) == Flows + 1);
}

static void CheckChecksums(void)
{
    static const uint8_t Payload[] = {7, 8, 9};

    for (unsigned Flags = 0; Flags < 4; ++Flags)
    {
        MP_CONNECTION A = {.Checksum = Flags & 1}, B = {.Checksum = Flags >> 1}, Waiting;
        MP_SUBFLOW Flow = {.State = MpEstablished, .SendNext = 1, .Credit = 100};
        MP_OPTION Syn, Reply, Ack, First, Second, Wrong, Ignored;
        MP_MAPPING Map;
        unsigned Extra = Flags ? 2 : 0;

        assert(MpOpen(&A, NULL, &Syn));
        assert(Syn.Bytes[3] == ((Flags & 1) ? 0x81 : 1));
        assert(MpOpen(&B, &Syn, &Reply));
        assert(Reply.Bytes[3] == (Flags ? 0x81 : 1));
        assert(MpConfirm(&A, &Reply, &Ack));
        assert(Ack.Bytes[3] == (Flags ? 0x81 : 1));
        Waiting = B;
        Wrong = Ack;
        Wrong.Bytes[3] ^= 0x80;
        assert(!MpConfirm(&Waiting, &Wrong, &Ignored) && Waiting.State == MpFallback);
        Waiting = B;
        assert(MpConfirm(&B, &Ack, &Ignored));
        assert(MpMap(&A, &Flow, Payload, sizeof(Payload), 0, &First));
        assert(First.Size == 22 + Extra && First.Bytes[1] == First.Size);
        assert(MpConfirm(&Waiting, &First, &Ignored));
        assert(MpReadMapping(&Waiting, &First, Payload, sizeof(Payload), &Map));
        assert(Map.Relative == 1 && Map.Sequence == B.ReceiveNext);
        Wrong = First;
        Wrong.Bytes[1] = Wrong.Size = Flags ? 22 : 24;
        assert(!MpReadMapping(&B, &Wrong, Payload, sizeof(Payload), &Map) && !B.Confirmed);
        assert(MpReadMapping(&B, &First, Payload, sizeof(Payload), &Map));
        assert(MpMap(&A, &Flow, Payload, sizeof(Payload), 1, &Second));
        assert(Second.Size == 26 + Extra && Second.Bytes[1] == Second.Size);
        Wrong = Second;
        Wrong.Bytes[1] = Wrong.Size = Flags ? 26 : 28;
        assert(!MpReadMapping(&B, &Wrong, Payload, sizeof(Payload), &Map));
        assert(MpReadMapping(&B, &Second, Payload, sizeof(Payload), &Map));
        assert(Map.Fin && Map.Relative == 4 && Map.Length == 4);
    }
}

static void CheckFirstData(void)
{
    static const uint8_t Payload[] = {1, 2, 3};
    MP_CONNECTION Client = {.Checksum = 1}, Server = {0}, Waiting;
    MP_SUBFLOW Path = {.State = MpEstablished, .SendNext = 1, .Credit = 100};
    MP_OPTION Syn, Reply, Ack, First, Bad, Ignored;
    MP_MAPPING Mapping;
    MP_WINDOW Window;
    uint8_t Bytes[16];

    assert(MpOpen(&Client, NULL, &Syn));
    assert(MpOpen(&Server, &Syn, &Reply));
    assert(MpConfirm(&Client, &Reply, &Ack));
    Waiting = Server;
    assert(MpConfirm(&Server, &Ack, &Ignored));
    assert(MpMap(&Client, &Path, Payload, sizeof(Payload), 0, &First));
    assert(First.Size == 24 && First.Bytes[1] == 24 && First.Bytes[2] == 1);
    assert(!memcmp(First.Bytes + 4, Ack.Bytes + 4, 16));
    assert(First.Bytes[20] == 0 && First.Bytes[21] == sizeof(Payload));
    assert(MpConfirm(&Waiting, &First, &Ignored));
    assert(MpReadMapping(&Waiting, &First, Payload, sizeof(Payload), &Mapping));
    assert(Mapping.Relative == 1 && Mapping.Sequence == Waiting.ReceiveNext && !Mapping.HasAck);
    for (unsigned i = 4; i < First.Size; i++)
    {
        Bad = First;
        Bad.Bytes[i] ^= 1;
        assert(!MpReadMapping(&Server, &Bad, Payload, sizeof(Payload), &Mapping));
        assert(Server.ReceiveNext == Server.Remote.Initial + 1 && !Server.Confirmed);
    }
    assert(MpReadMapping(&Server, &First, Payload, sizeof(Payload), &Mapping));
    assert(MpWindow(&Window, Bytes, sizeof(Bytes)));
    assert(MpReceive(&Server, &Window, &Mapping, Payload, sizeof(Payload)));
    assert(MpReadMapping(&Server, &First, Payload, sizeof(Payload), &Mapping));
    assert(MpReceive(&Server, &Window, &Mapping, Payload, sizeof(Payload)));
    assert(Window.Ready == sizeof(Payload));
    assert(MpMap(&Client, &Path, Payload, sizeof(Payload), 0, &Ack));
    assert(Ack.Bytes[2] == 0x20 && Ack.Size == 28);
}

static void CheckWrap(void)
{
    MP_CONNECTION C = {.State = MpEstablished, .ReceiveNext = UINT64_MAX - 2};
    MP_MAPPING Map = {.Sequence = UINT64_MAX - 2, .Length = 6};
    MP_WINDOW Window;
    uint8_t Storage[9], Output[8];
    const uint8_t Data[] = "abcdefghi";

    assert(!MpWindow(&Window, Storage, 8));
    assert(MpWindow(&Window, Storage, sizeof(Storage)));
    assert(MpReceive(&C, &Window, &Map, Data, 6));
    assert(C.ReceiveNext == 3 && Window.Ready == 6);
    Map.Sequence = 3;
    Map.Length = 3;
    assert(!MpReceive(&C, &Window, &Map, Data + 6, 3));
    assert(MpDrain(&Window, Output, 5) == 5 && !memcmp(Output, Data, 5));
    Map.Sequence = 1;
    Map.Length = 5;
    assert(MpReceive(&C, &Window, &Map, Data + 4, 5));
    assert(C.ReceiveNext == 6 && Window.Ready == 4);
    assert(MpDrain(&Window, Output, 8) == 4 && !memcmp(Output, Data + 5, 4));
    assert(!MpReceive(&C, &Window, &Map, Data + 4, 5));
    Map.Sequence = 7;
    Map.Length = Map.Fin = 1;
    assert(MpReceive(&C, &Window, &Map, NULL, 0));
    assert(!C.ReceiveFin && !Window.Ready);
    Map.Sequence = 6;
    Map.Fin = 0;
    assert(MpReceive(&C, &Window, &Map, Data, 1));
    assert(C.ReceiveFin && C.ReceiveNext == 8);
    assert(MpDrain(&Window, Output, 8) == 1 && Output[0] == Data[0]);
}

int main(void)
{
    MP_CONNECTION A = {.Checksum = 1}, B = {0}, Plain = {0};
    MP_SUBFLOW Paths[2] = {{.State = MpEstablished, .SendNext = 1, .Credit = 100, .Rtt = 100}};
    MP_SUBFLOW Receiver = {0}, Failed = {0};
    MP_OPTION Syn, Reply, Ack, Empty, First, Second, Bad;
    MP_MAPPING Map, Before, After;
    const uint8_t Bytes[] = "abcdefg";
    uint8_t Storage[9], Stream[8];
    MP_WINDOW Window;

    CheckWrap();
    assert(MpWindow(&Window, Storage, sizeof(Storage)));

    assert(MpOpen(&A, NULL, &Syn));
    assert(Syn.Size == 4 && !memcmp(Syn.Bytes, "\x1e\x04\x01\x81", 4));
    assert(!memcmp(A.Local.Token, "\x8a\x85\x1f\xf8", 4));
    assert(MpOpen(&B, &Syn, &Reply));
    assert(Reply.Size == 12);
    Reply.Bytes[3] &= 0x7f;
    assert(MpConfirm(&A, &Reply, &Ack));
    assert(Ack.Size == 20 && (Ack.Bytes[3] & 0x80) && MpConfirm(&B, &Ack, &Empty));
    assert(A.SendNext == B.ReceiveNext && B.SendNext == A.ReceiveNext);
    assert(!MpJoin(&A, Paths + 1, NULL, &Syn));
    Failed.State = MpEstablished;
    Failed.InFlight = UINT32_MAX;
    Failed.Credit = 8;
    assert(!MpSelect(&Failed, 1, 1));

    assert(MpMap(&A, Paths, NULL, 0, 0, &Ack));
    assert(MpReadMapping(&B, &Ack, NULL, 0, &Map));
    assert(MpMap(&B, Paths, NULL, 0, 0, &Ack));
    assert(MpReadMapping(&A, &Ack, NULL, 0, &Map));
    Paths[1].LocalId = 1;
    assert(MpJoin(&A, Paths + 1, NULL, &Syn));
    assert(Syn.Size == 12 && !memcmp(Syn.Bytes + 4, B.Local.Token, 4));
    assert(MpJoin(&B, &Receiver, &Syn, &Reply));
    assert(Reply.Size == 16);
    assert(!memcmp(Reply.Bytes + 4, "\xba\xdc\xac\x50\x46\x3a\x68\xb7", 8));
    Failed = Paths[1];
    Bad = Reply;
    Bad.Bytes[4] ^= 1;
    assert(!MpAuthenticate(&A, &Failed, &Bad, &Ack) && Failed.State == MpRejected);
    assert(MpAuthenticate(&A, Paths + 1, &Reply, &Ack));
    assert(Ack.Size == 24);
    Paths[1].Credit = 100;
    assert(!MpSelect(Paths + 1, 1, 3));
    assert(!MpMap(&A, Paths + 1, Bytes, 3, 0, &Bad));
    assert(!memcmp(Ack.Bytes + 4, "\x20\x07\x22\x8f\x39\x18\xcc\x9a\xbc\xcc\xfd\x16\x78\x34\x2b\x27\xca\xe4\xc9\xa8", 20));
    Failed = Receiver;
    Bad = Ack;
    Bad.Bytes[23] ^= 1;
    assert(!MpAuthenticate(&B, &Failed, &Bad, &Empty) && Failed.State == MpRejected);
    assert(MpAuthenticate(&B, &Receiver, &Ack, &Empty));
    assert(Receiver.RemoteId == Paths[1].LocalId);
    assert(MpRetryJoin(&A, Paths + 1, &Bad));
    assert(Bad.Size == Ack.Size && !memcmp(Bad.Bytes, Ack.Bytes, Ack.Size));
    assert(MpJoinAcknowledged(&A, Paths + 1));
    assert(!MpJoinAcknowledged(&A, Paths + 1));
    assert(!MpRetryJoin(&A, Paths + 1, &Bad));
    Paths[1].Rtt = 100;
    assert(MpSelect(Paths, 2, 3) == Paths);
    assert(MpMap(&A, Paths, Bytes, 3, 0, &First));
    assert(MpSelect(Paths, 2, 4) == Paths + 1);
    Paths[1].Backup = 1;
    assert(MpSelect(Paths, 2, 4) == Paths);
    Paths[0].Credit = 0;
    assert(MpSelect(Paths, 2, 4) == Paths + 1);
    assert(MpMap(&A, Paths + 1, Bytes + 3, 4, 1, &Second));
    assert(!MpMap(&A, Paths + 1, Bytes, 1, 0, &Bad));
    assert(MpReadMapping(&B, &Second, Bytes + 3, 4, &After));
    assert(MpReceive(&B, &Window, &After, Bytes + 3, 4));
    assert(!MpDrain(&Window, Stream, sizeof(Stream)) && !B.ReceiveFin);
    assert(MpReceive(&B, &Window, &After, Bytes + 3, 4));
    assert(!Window.Ready);
    assert(!MpReadMapping(&B, &First, Bytes + 1, 3, &Before));
    for (unsigned i = 0; i < First.Size; i++)
    {
        Bad = First;
        Bad.Size = i;
        assert(!MpReadMapping(&B, &Bad, Bytes, 3, &Before));
    }
    assert(MpReadMapping(&B, &First, Bytes, 3, &Before));
    uint64_t NextSequence = A.SendNext;
    assert(MpReinject(&A, Paths + 1, Before.Sequence, Bytes, 3, 0, &Bad));
    assert(MpReadMapping(&B, &Bad, Bytes, 3, &Map));
    assert(Map.Sequence == Before.Sequence && Map.Relative != Before.Relative && A.SendNext == NextSequence);
    assert(MpReceive(&B, &Window, &Map, Bytes, 3));
    assert(!MpReceive(&B, &Window, &Before, Bytes, 3));
    assert(MpDrain(&Window, Stream, 2) == 2);
    assert(MpDrain(&Window, Stream + 2, 6) == 5 && !memcmp(Stream, Bytes, 7));
    assert(!MpDrain(&Window, Stream, 8));
    assert(B.ReceiveFin && B.ReceiveNext == A.SendNext);
    assert(MpMap(&B, &Receiver, NULL, 0, 0, &Ack));
    assert(MpReadMapping(&A, &Ack, NULL, 0, &Map) && A.SendUna == A.SendNext);

    assert(!MpReinject(&A, Paths + 1, Before.Sequence, Bytes, 3, 0, &Bad));
    assert(MpWindow(&Window, Storage, sizeof(Storage)));
    Receiver.Credit = 8;
    assert(MpMap(&B, &Receiver, Bytes, 1, 0, &Bad));
    for (unsigned i = 0; i < 8; i++)
        Bad.Bytes[4 + i] = (uint8_t)((A.SendUna - 1) >> (56 - 8 * i));
    assert(MpReadMapping(&A, &Bad, Bytes, 1, &Map));
    assert(A.SendUna == A.SendNext);
    assert(MpReceive(&A, &Window, &Map, Bytes, 1));
    for (unsigned i = 0; i < 8; i++)
        Bad.Bytes[4 + i] = (uint8_t)((A.SendUna + 1) >> (56 - 8 * i));
    assert(!MpReadMapping(&A, &Bad, Bytes, 1, &Map));
    assert(A.SendUna == A.SendNext);

    assert(MpOpen(&Plain, NULL, &Syn));
    assert(!MpConfirm(&Plain, NULL, &Empty) && Plain.State == MpFallback);
    MpClear(&Plain, sizeof(Plain));
    CheckCongestion();
    CheckScheduler();
    CheckFirstData();
    CheckChecksums();
    Fail = 1;
    assert(!MpOpen(&Plain, NULL, &Syn) && Plain.State == MpFallback && !Syn.Size);
    puts("MP_CAPABLE, MP_JOIN, DSS, DATA_FIN, fallback, reinjection and reordering passed");
    return 0;
}
