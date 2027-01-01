/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell block ack receive reordering and block ack command bodies
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/dd/mrvlwifi/reorder.c"
#include <hostrt.h>

#define MS (10000ULL)
#define PKT(tid, seq) ((PVOID)(uintptr_t)(0x100000 + (tid) * 0x10000 + (seq)))

static ULONG Delivered[256], DeliveredCount;
static ULONG Discarded[256], DiscardedCount;
static MRVL_REORDER R;

static VOID Deliver(PVOID Context, PVOID Packet)
{
    HOST_CHECK(Context == &R);
    if (DeliveredCount < 256) Delivered[DeliveredCount] = (ULONG)((uintptr_t)Packet & 0xFFFF);
    DeliveredCount++;
}

static VOID Discard(PVOID Context, PVOID Packet)
{
    HOST_CHECK(Context == &R);
    if (DiscardedCount < 256) Discarded[DiscardedCount] = (ULONG)((uintptr_t)Packet & 0xFFFF);
    DiscardedCount++;
}

static void Clear(void)
{
    DeliveredCount = DiscardedCount = 0;
}

static int Got(ULONG Count, ...)
{
    va_list Args;
    ULONG i;
    int Ok = DeliveredCount == Count;

    va_start(Args, Count);
    for (i = 0; i < Count; i++)
    {
        ULONG Seq = va_arg(Args, ULONG);
        if (i >= DeliveredCount || Delivered[i] != Seq) Ok = 0;
    }
    va_end(Args);
    if (!Ok)
    {
        printf("  delivered:");
        for (i = 0; i < DeliveredCount && i < 256; i++) printf(" %lu", (unsigned long)Delivered[i]);
        printf("\n");
    }
    return Ok;
}

static ULONG SumBuffered(void)
{
    ULONG i, j, Sum = 0, Slots;

    for (i = 0; i < MRVL_BA_MAX_TID; i++)
    {
        Slots = 0;
        for (j = 0; j < MRVL_BA_WIN_MAX; j++) Slots += R.Stream[i].Slot[j] != NULL;
        HOST_CHECK(Slots == R.Stream[i].Buffered);
        Sum += Slots;
    }
    return Sum;
}

static void Fresh(void)
{
    MrvlReorderInit(&R, Deliver, Discard, &R);
    Clear();
}

static void TestNoStream(void)
{
    Fresh();
    MrvlReorderRx(&R, 0, 5, PKT(0, 5), 0);
    MrvlReorderRx(&R, 0, 3, PKT(0, 3), 0);
    MrvlReorderRx(&R, 9, 7, PKT(9, 7), 0);
    HOST_CHECK(Got(3, 5, 3, 7));
    HOST_CHECK(DiscardedCount == 0 && SumBuffered() == 0 && R.Buffered == 0);
    MrvlReorderBar(&R, 0, 100);
    MrvlReorderExpire(&R, 1000 * MS);
    HOST_CHECK(DeliveredCount == 3 && DiscardedCount == 0);
}

static void TestInOrderAndHoles(void)
{
    Fresh();
    MrvlReorderStart(&R, 0, 100, 8);
    MrvlReorderRx(&R, 0, 100, PKT(0, 100), 0);
    MrvlReorderRx(&R, 0, 101, PKT(0, 101), 0);
    MrvlReorderRx(&R, 0, 102, PKT(0, 102), 0);
    HOST_CHECK(Got(3, 100, 101, 102));
    HOST_CHECK(R.Stream[0].WinStart == 103 && R.Buffered == 0);

    Clear();
    MrvlReorderRx(&R, 0, 105, PKT(0, 105), 0);
    MrvlReorderRx(&R, 0, 104, PKT(0, 104), 0);
    HOST_CHECK(DeliveredCount == 0 && R.Buffered == 2 && SumBuffered() == 2);
    MrvlReorderRx(&R, 0, 103, PKT(0, 103), 0);
    HOST_CHECK(Got(3, 103, 104, 105));
    HOST_CHECK(R.Stream[0].WinStart == 106 && R.Buffered == 0 && SumBuffered() == 0);

    /* A duplicate of a buffered frame and frames behind the window are dropped. */
    Clear();
    MrvlReorderRx(&R, 0, 108, PKT(0, 108), 0);
    MrvlReorderRx(&R, 0, 108, PKT(0, 108), 0);
    MrvlReorderRx(&R, 0, 105, PKT(0, 105), 0);
    MrvlReorderRx(&R, 0, (USHORT)(106 + 2048), PKT(0, 2154), 0);
    HOST_CHECK(DeliveredCount == 0 && DiscardedCount == 3);
    HOST_CHECK(Discarded[0] == 108 && Discarded[1] == 105 && Discarded[2] == 2154);
    HOST_CHECK(R.Buffered == 1 && SumBuffered() == 1 && R.Stream[0].WinStart == 106);

    /* Another TID is its own stream; without an agreement it is not reordered. */
    Clear();
    MrvlReorderRx(&R, 3, 1, PKT(3, 1), 0);
    HOST_CHECK(Got(1, 1));
}

static void TestWindowMove(void)
{
    Fresh();
    MrvlReorderStart(&R, 0, 106, 8);
    MrvlReorderRx(&R, 0, 107, PKT(0, 107), 0);
    MrvlReorderRx(&R, 0, 110, PKT(0, 110), 0);
    HOST_CHECK(DeliveredCount == 0);

    /* 116 is past WinEnd 113: WinEnd becomes 116, WinStart 109, and what is before 109 goes up. */
    MrvlReorderRx(&R, 0, 116, PKT(0, 116), 0);
    HOST_CHECK(Got(1, 107));
    HOST_CHECK(R.Stream[0].WinStart == 109 && R.Buffered == 2 && SumBuffered() == 2);
    MrvlReorderRx(&R, 0, 109, PKT(0, 109), 0);
    HOST_CHECK(Got(3, 107, 109, 110));
    HOST_CHECK(R.Stream[0].WinStart == 111);

    /* A jump of more than a window releases everything buffered, in order. */
    Clear();
    MrvlReorderRx(&R, 0, 112, PKT(0, 112), 0);
    MrvlReorderRx(&R, 0, 113, PKT(0, 113), 0);
    MrvlReorderRx(&R, 0, 111 + 2047, PKT(0, 2158), 0);
    HOST_CHECK(Got(3, 112, 113, 116));
    HOST_CHECK(R.Stream[0].WinStart == ((111 + 2047 - 8 + 1) & 0xFFF) && R.Buffered == 1 && SumBuffered() == 1);
    HOST_CHECK(DiscardedCount == 0);
}

static void TestWrap(void)
{
    Fresh();
    MrvlReorderStart(&R, 5, 4094, 4);
    MrvlReorderRx(&R, 5, 4095, PKT(5, 4095), 0);
    MrvlReorderRx(&R, 5, 0, PKT(5, 0), 0);
    HOST_CHECK(DeliveredCount == 0);
    MrvlReorderRx(&R, 5, 4094, PKT(5, 4094), 0);
    HOST_CHECK(Got(3, 4094, 4095, 0));
    MrvlReorderRx(&R, 5, 2, PKT(5, 2), 0);
    MrvlReorderRx(&R, 5, 1, PKT(5, 1), 0);
    HOST_CHECK(Got(5, 4094, 4095, 0, 1, 2));
    HOST_CHECK(R.Stream[5].WinStart == 3);

    /* 4095 is now behind the window. */
    MrvlReorderRx(&R, 5, 4095, PKT(5, 4095), 0);
    HOST_CHECK(DiscardedCount == 1 && Discarded[0] == 4095);

    /* A window size that does not divide 4096 still wraps. */
    Fresh();
    MrvlReorderStart(&R, 1, 4093, 5);
    MrvlReorderRx(&R, 1, 1, PKT(1, 1), 0);
    MrvlReorderRx(&R, 1, 4095, PKT(1, 4095), 0);
    MrvlReorderRx(&R, 1, 0, PKT(1, 0), 0);
    MrvlReorderRx(&R, 1, 4094, PKT(1, 4094), 0);
    HOST_CHECK(DeliveredCount == 0 && R.Buffered == 4);
    MrvlReorderRx(&R, 1, 4093, PKT(1, 4093), 0);
    HOST_CHECK(Got(5, 4093, 4094, 4095, 0, 1));
    MrvlReorderRx(&R, 1, 6, PKT(1, 6), 0);
    MrvlReorderRx(&R, 1, 3, PKT(1, 3), 0);
    MrvlReorderRx(&R, 1, 7, PKT(1, 7), 0);
    HOST_CHECK(Got(6, 4093, 4094, 4095, 0, 1, 3));
    HOST_CHECK(R.Stream[1].WinStart == 4 && R.Buffered == 2 && SumBuffered() == 2);
}

static void TestBar(void)
{
    Fresh();
    MrvlReorderStart(&R, 2, 10, 8);
    MrvlReorderRx(&R, 2, 12, PKT(2, 12), 0);
    MrvlReorderRx(&R, 2, 14, PKT(2, 14), 0);
    MrvlReorderRx(&R, 2, 15, PKT(2, 15), 0);

    /* An old BAR and a BAR at WinStart change nothing. */
    MrvlReorderBar(&R, 2, 5);
    MrvlReorderBar(&R, 2, 10);
    HOST_CHECK(DeliveredCount == 0 && R.Stream[2].WinStart == 10);

    /* BAR 14: everything before 14 goes up, then 14 and 15 are in order. */
    MrvlReorderBar(&R, 2, 14);
    HOST_CHECK(Got(3, 12, 14, 15));
    HOST_CHECK(R.Stream[2].WinStart == 16 && R.Buffered == 0);
    HOST_CHECK(DiscardedCount == 0);

    /* A BAR far ahead moves the window there. */
    Clear();
    MrvlReorderRx(&R, 2, 17, PKT(2, 17), 0);
    MrvlReorderBar(&R, 2, 300);
    HOST_CHECK(Got(1, 17));
    HOST_CHECK(R.Stream[2].WinStart == 300 && R.Buffered == 0);
}

static void TestExpire(void)
{
    Fresh();
    MrvlReorderStart(&R, 0, 0, 8);
    MrvlReorderRx(&R, 0, 1, PKT(0, 1), 0);
    MrvlReorderRx(&R, 0, 3, PKT(0, 3), 50 * MS);
    MrvlReorderRx(&R, 0, 4, PKT(0, 4), 60 * MS);
    MrvlReorderExpire(&R, 99 * MS);
    HOST_CHECK(DeliveredCount == 0);

    /* Frame 1 waited 100 ms: the hole at 0 is given up. 3 has not waited long enough. */
    MrvlReorderExpire(&R, 100 * MS);
    HOST_CHECK(Got(1, 1));
    HOST_CHECK(R.Stream[0].WinStart == 2 && R.Buffered == 2);

    /* Then 3 and 4 behind the hole at 2. */
    MrvlReorderExpire(&R, 160 * MS);
    HOST_CHECK(Got(3, 1, 3, 4));
    HOST_CHECK(R.Stream[0].WinStart == 5 && R.Buffered == 0 && SumBuffered() == 0);

    /* The given-up frames are behind the window now. */
    MrvlReorderRx(&R, 0, 2, PKT(0, 2), 200 * MS);
    MrvlReorderRx(&R, 0, 0, PKT(0, 0), 200 * MS);
    HOST_CHECK(DiscardedCount == 2);

    /* Only the expired frame and those before it go up, with later fresh frames kept. */
    Fresh();
    MrvlReorderStart(&R, 0, 0, 8);
    MrvlReorderRx(&R, 0, 2, PKT(0, 2), 0);
    MrvlReorderRx(&R, 0, 4, PKT(0, 4), 0);
    MrvlReorderRx(&R, 0, 6, PKT(0, 6), 90 * MS);
    MrvlReorderExpire(&R, 100 * MS);
    HOST_CHECK(Got(2, 2, 4));
    HOST_CHECK(R.Stream[0].WinStart == 5 && R.Buffered == 1);
}

static void TestStopResetRestart(void)
{
    Fresh();
    MrvlReorderStart(&R, 0, 0, 8);
    MrvlReorderStart(&R, 6, 50, 16);
    MrvlReorderRx(&R, 0, 2, PKT(0, 2), 0);
    MrvlReorderRx(&R, 0, 1, PKT(0, 1), 0);
    MrvlReorderRx(&R, 6, 52, PKT(6, 52), 0);
    HOST_CHECK(R.Buffered == 3 && SumBuffered() == 3);

    /* DELBA: the buffered frames go up in order and the TID is no longer reordered. */
    MrvlReorderStop(&R, 0);
    HOST_CHECK(Got(2, 1, 2));
    HOST_CHECK(!R.Stream[0].Active && R.Buffered == 1);
    MrvlReorderRx(&R, 0, 9, PKT(0, 9), 0);
    HOST_CHECK(Got(3, 1, 2, 9));
    MrvlReorderStop(&R, 0);
    HOST_CHECK(DeliveredCount == 3);

    /* A new ADDBA on an active TID releases what it held and starts at the new SSN. */
    Clear();
    MrvlReorderStart(&R, 6, 60, 4);
    HOST_CHECK(Got(1, 52));
    HOST_CHECK(R.Stream[6].Active && R.Stream[6].WinStart == 60 && R.Stream[6].WinSize == 4 && R.Buffered == 0);

    /* Disconnect and pause drop what is held and end every agreement. */
    Clear();
    MrvlReorderRx(&R, 6, 62, PKT(6, 62), 0);
    MrvlReorderStart(&R, 7, 0, 8);
    MrvlReorderRx(&R, 7, 3, PKT(7, 3), 0);
    MrvlReorderReset(&R);
    HOST_CHECK(DeliveredCount == 0 && DiscardedCount == 2);
    HOST_CHECK(R.Buffered == 0 && SumBuffered() == 0);
    HOST_CHECK(!R.Stream[6].Active && !R.Stream[7].Active);
    MrvlReorderRx(&R, 6, 99, PKT(6, 99), 0);
    HOST_CHECK(Got(1, 99));
}

static void TestBaBodies(void)
{
    static const UCHAR Addba[MRVL_BA_ADDBA_REQ_LENGTH] = {
        0, 0x24, 0x79, 0xef, 0x42, 0x77, 0x02, 5,
        0x0F, 0x08, 0x00, 0x00, 0x23, 0x01 };
    MRVL_BA_REQUEST Req;
    UCHAR Rsp[MRVL_BA_ADDBA_RSP_LENGTH], Del[MRVL_BA_DELBA_LENGTH], Peer[6];
    USHORT Win;
    ULONG Tid;
    BOOLEAN Flag;

    /* Param 0x080F: A-MSDU, immediate policy, TID 3, buffer 32. */
    HOST_CHECK(MrvlBaParseAddba(Addba, sizeof(Addba), &Req) == STATUS_SUCCESS);
    HOST_CHECK(memcmp(Req.Peer, "\x24\x79\xef\x42\x77\x02", 6) == 0);
    HOST_CHECK(Req.DialogToken == 5 && Req.Param == 0x080F && Req.Timeout == 0 && Req.Ssn == 0x123);
    HOST_CHECK(MrvlBaParseAddba(Addba, sizeof(Addba) - 1, &Req) == STATUS_DEVICE_PROTOCOL_ERROR);

    HOST_CHECK(MrvlBaParseAddba(Addba, sizeof(Addba), &Req) == STATUS_SUCCESS);
    memset(Rsp, 0xCC, sizeof(Rsp));
    HOST_CHECK(MrvlBaBuildAddbaRsp(&Req, Rsp, &Win) == MRVL_BA_STATUS_SUCCESS);
    HOST_CHECK(Win == 32);
    HOST_CHECK(Rsp[0] == 0 && memcmp(Rsp + 1, Req.Peer, 6) == 0 && Rsp[7] == 5);
    HOST_CHECK(Rsp[8] == 0 && Rsp[9] == 0);
    HOST_CHECK((Rsp[10] | (Rsp[11] << 8)) == ((32 << 6) | (3 << 2) | 0x2));
    HOST_CHECK(Rsp[12] == 0 && Rsp[13] == 0 && Rsp[14] == 0x23 && Rsp[15] == 0x01);

    /* No buffer size, or more than 64: our 64. */
    Req.Param = (USHORT)((3 << 2) | 0x2);
    HOST_CHECK(MrvlBaBuildAddbaRsp(&Req, Rsp, &Win) == MRVL_BA_STATUS_SUCCESS && Win == 64);
    HOST_CHECK((Rsp[10] | (Rsp[11] << 8)) == ((64 << 6) | (3 << 2) | 0x2));
    Req.Param = (USHORT)((1023 << 6) | (3 << 2) | 0x2);
    HOST_CHECK(MrvlBaBuildAddbaRsp(&Req, Rsp, &Win) == MRVL_BA_STATUS_SUCCESS && Win == 64);

    /* TSPEC TIDs 8-15 are declined. */
    Req.Param = (USHORT)((32 << 6) | (9 << 2) | 0x2);
    HOST_CHECK(MrvlBaBuildAddbaRsp(&Req, Rsp, &Win) == MRVL_BA_STATUS_DECLINED && Win == 0);
    HOST_CHECK((Rsp[8] | (Rsp[9] << 8)) == MRVL_BA_STATUS_DECLINED);

    /* ADDBA_RSP command response: result byte and status code both 0. */
    HOST_CHECK(MrvlBaBuildAddbaRsp(&Req, Rsp, &Win) == MRVL_BA_STATUS_DECLINED);
    Rsp[8] = Rsp[9] = 0;
    HOST_CHECK(MrvlBaParseAddbaRsp(Rsp, sizeof(Rsp)) == STATUS_SUCCESS);
    Rsp[0] = 2;
    HOST_CHECK(MrvlBaParseAddbaRsp(Rsp, sizeof(Rsp)) == STATUS_UNSUCCESSFUL);
    Rsp[0] = 0; Rsp[8] = 37;
    HOST_CHECK(MrvlBaParseAddbaRsp(Rsp, sizeof(Rsp)) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(MrvlBaParseAddbaRsp(Rsp, sizeof(Rsp) - 1) == STATUS_DEVICE_PROTOCOL_ERROR);

    /* DELBA event: TID in bits 12-15, initiator bit 11. */
    memset(Del, 0, sizeof(Del));
    Del[7] = 0x00; Del[8] = 0x58;
    HOST_CHECK(MrvlBaParseDelba(Del, sizeof(Del), &Tid, &Flag) == STATUS_SUCCESS && Tid == 5 && Flag);
    Del[8] = 0x50;
    HOST_CHECK(MrvlBaParseDelba(Del, sizeof(Del), &Tid, &Flag) == STATUS_SUCCESS && Tid == 5 && !Flag);
    HOST_CHECK(MrvlBaParseDelba(Del, 8, &Tid, &Flag) == STATUS_DEVICE_PROTOCOL_ERROR);

    /* BA stream timeout event: TID, peer, originator. */
    {
        static const UCHAR Ev[MRVL_BA_TIMEOUT_EVENT_LENGTH] = { 6, 1, 2, 3, 4, 5, 6, 0 };

        HOST_CHECK(MrvlBaParseTimeout(Ev, sizeof(Ev), &Tid, Peer, &Flag) == STATUS_SUCCESS);
        HOST_CHECK(Tid == 6 && memcmp(Peer, Ev + 1, 6) == 0 && !Flag);
        HOST_CHECK(MrvlBaParseTimeout(Ev, sizeof(Ev) - 1, &Tid, Peer, &Flag) == STATUS_DEVICE_PROTOCOL_ERROR);
    }

    /* DELBA command for a receive stream that timed out: we are the recipient. */
    memset(Del, 0xCC, sizeof(Del));
    MrvlBaBuildDelba(6, Peer, FALSE, MRVL_BA_REASON_TIMEOUT, Del);
    HOST_CHECK(Del[0] == 0 && memcmp(Del + 1, Peer, 6) == 0);
    HOST_CHECK((Del[7] | (Del[8] << 8)) == (6 << 12));
    HOST_CHECK((Del[9] | (Del[10] << 8)) == 39 && Del[11] == 0);
    MrvlBaBuildDelba(6, Peer, TRUE, MRVL_BA_REASON_TIMEOUT, Del);
    HOST_CHECK((Del[7] | (Del[8] << 8)) == ((6 << 12) | 0x0800));
}

static void TxBaRsp(UCHAR *Rsp, UCHAR Result, USHORT Status, ULONG Tid)
{
    memset(Rsp, 0, MRVL_BA_ADDBA_RSP_LENGTH);
    Rsp[0] = Result;
    Rsp[8] = (UCHAR)Status;
    Rsp[9] = (UCHAR)(Status >> 8);
    Rsp[10] = (UCHAR)((64 << 6) | (Tid << 2) | 0x2);
    Rsp[11] = (UCHAR)(((64 << 6) | (Tid << 2) | 0x2) >> 8);
}

static ULONG TxBaCountTo(MRVL_TX_BA *T, ULONG Tid, ULONG Packets)
{
    ULONG i, Fired = 0;

    for (i = 0; i < Packets; i++)
        if (MrvlTxBaCount(T, Tid))
            Fired++;
    return Fired;
}

/* Transmit block ack as originator (mwifiex 11n.c/wmm.c, facts only): a TID asks for a stream after 16 frames, at
 * most 2 streams, never TID 6; the request carries window 64, immediate policy, timeout 0xFFFF and SSN 0. The
 * firmware's reply: result 2 is a timeout and may be retried, any other refusal ends the TID for the association. */
static void TestTxBa(void)
{
    static const UCHAR Peer[6] = { 0x24, 0x79, 0xef, 0x42, 0x77, 0x02 };
    MRVL_TX_BA T;
    UCHAR Body[MRVL_BA_ADDBA_REQ_LENGTH], Rsp[MRVL_BA_ADDBA_RSP_LENGTH];
    ULONG Tid, i;

    memset(&T, 0xCC, sizeof(T));
    MrvlTxBaReset(&T, FALSE);
    HOST_CHECK(TxBaCountTo(&T, 0, 100) == 0);
    for (i = 0; i < MRVL_BA_MAX_TID; i++) HOST_CHECK(T.State[i] == MrvlTxBaIdle);
    HOST_CHECK(!MrvlTxBaNextRequest(&T, Peer, &Tid, Body));

    MrvlTxBaReset(&T, TRUE);
    HOST_CHECK(TxBaCountTo(&T, 0, 15) == 0 && T.State[0] == MrvlTxBaIdle);
    HOST_CHECK(MrvlTxBaCount(&T, 0) && T.State[0] == MrvlTxBaWanted);
    HOST_CHECK(TxBaCountTo(&T, 0, 50) == 0 && T.State[0] == MrvlTxBaWanted);
    HOST_CHECK(TxBaCountTo(&T, 6, 100) == 0 && T.State[6] == MrvlTxBaIdle);
    HOST_CHECK(TxBaCountTo(&T, 8, 100) == 0);

    memset(Body, 0xCC, sizeof(Body));
    HOST_CHECK(MrvlTxBaNextRequest(&T, Peer, &Tid, Body) && Tid == 0 && T.State[0] == MrvlTxBaRequested);
    HOST_CHECK(Body[0] == 0 && memcmp(Body + 1, Peer, 6) == 0 && Body[7] != 0);
    HOST_CHECK((Body[8] | (Body[9] << 8)) == ((64 << 6) | (0 << 2) | 0x2));
    HOST_CHECK(Body[10] == 0xFF && Body[11] == 0xFF && Body[12] == 0 && Body[13] == 0);
    HOST_CHECK(!MrvlTxBaNextRequest(&T, Peer, &Tid, Body));

    /* A reply for another TID, or a short one, is a refusal; a stale reply after the state moved on changes nothing. */
    TxBaRsp(Rsp, 0, 0, 0);
    MrvlTxBaRequestDone(&T, 0, STATUS_SUCCESS, Rsp, sizeof(Rsp));
    HOST_CHECK(T.State[0] == MrvlTxBaActive);
    MrvlTxBaRequestDone(&T, 0, STATUS_IO_TIMEOUT, NULL, 0);
    HOST_CHECK(T.State[0] == MrvlTxBaActive);
    HOST_CHECK(TxBaCountTo(&T, 0, 100) == 0);

    /* Second stream on TID 5; a third (TID 3) waits for a free slot. */
    HOST_CHECK(TxBaCountTo(&T, 5, 16) == 1);
    HOST_CHECK(MrvlTxBaNextRequest(&T, Peer, &Tid, Body) && Tid == 5);
    HOST_CHECK((Body[8] | (Body[9] << 8)) == ((64 << 6) | (5 << 2) | 0x2));
    TxBaRsp(Rsp, 0, 0, 5);
    MrvlTxBaRequestDone(&T, 5, STATUS_SUCCESS, Rsp, sizeof(Rsp));
    HOST_CHECK(T.State[5] == MrvlTxBaActive);
    HOST_CHECK(TxBaCountTo(&T, 3, 40) == 0 && T.State[3] == MrvlTxBaIdle);

    /* The recipient ends TID 5: the slot frees and TID 3 gets it on its next frame. */
    MrvlTxBaStop(&T, 5);
    HOST_CHECK(T.State[5] == MrvlTxBaIdle);
    HOST_CHECK(MrvlTxBaCount(&T, 3) && T.State[3] == MrvlTxBaWanted);

    /* Timeout reply (result 2), or no reply at all: back to idle, asked again after 16 more frames. */
    HOST_CHECK(MrvlTxBaNextRequest(&T, Peer, &Tid, Body) && Tid == 3);
    TxBaRsp(Rsp, 2, 0, 3);
    MrvlTxBaRequestDone(&T, 3, STATUS_SUCCESS, Rsp, sizeof(Rsp));
    HOST_CHECK(T.State[3] == MrvlTxBaIdle);
    HOST_CHECK(TxBaCountTo(&T, 3, 15) == 0 && MrvlTxBaCount(&T, 3));
    HOST_CHECK(MrvlTxBaNextRequest(&T, Peer, &Tid, Body) && Tid == 3);
    MrvlTxBaRequestDone(&T, 3, STATUS_IO_TIMEOUT, NULL, 0);
    HOST_CHECK(T.State[3] == MrvlTxBaIdle);

    /* The peer declines (status 37), the firmware fails the command, or the reply is malformed: no retry. */
    HOST_CHECK(TxBaCountTo(&T, 3, 16) == 1 && MrvlTxBaNextRequest(&T, Peer, &Tid, Body));
    TxBaRsp(Rsp, 0, 37, 3);
    MrvlTxBaRequestDone(&T, 3, STATUS_SUCCESS, Rsp, sizeof(Rsp));
    HOST_CHECK(T.State[3] == MrvlTxBaRefused && TxBaCountTo(&T, 3, 100) == 0);
    MrvlTxBaStop(&T, 3);
    HOST_CHECK(T.State[3] == MrvlTxBaRefused);
    HOST_CHECK(TxBaCountTo(&T, 1, 16) == 1 && MrvlTxBaNextRequest(&T, Peer, &Tid, Body) && Tid == 1);
    MrvlTxBaRequestDone(&T, 1, STATUS_UNSUCCESSFUL, NULL, 0);
    HOST_CHECK(T.State[1] == MrvlTxBaRefused);
    HOST_CHECK(TxBaCountTo(&T, 2, 16) == 1 && MrvlTxBaNextRequest(&T, Peer, &Tid, Body) && Tid == 2);
    TxBaRsp(Rsp, 0, 0, 4);
    MrvlTxBaRequestDone(&T, 2, STATUS_SUCCESS, Rsp, sizeof(Rsp));
    HOST_CHECK(T.State[2] == MrvlTxBaRefused);
    HOST_CHECK(TxBaCountTo(&T, 4, 16) == 1 && MrvlTxBaNextRequest(&T, Peer, &Tid, Body) && Tid == 4);
    TxBaRsp(Rsp, 0, 0, 4);
    MrvlTxBaRequestDone(&T, 4, STATUS_SUCCESS, Rsp, sizeof(Rsp) - 1);
    HOST_CHECK(T.State[4] == MrvlTxBaRefused);

    /* Our stream timed out: only an active stream is torn down, once, then counts from zero again. */
    HOST_CHECK(!MrvlTxBaTimeout(&T, 5));
    HOST_CHECK(!MrvlTxBaTimeout(&T, 9));
    HOST_CHECK(MrvlTxBaTimeout(&T, 0) && T.State[0] == MrvlTxBaTeardown);
    HOST_CHECK(!MrvlTxBaTimeout(&T, 0));
    HOST_CHECK(TxBaCountTo(&T, 0, 100) == 0);
    HOST_CHECK(MrvlTxBaNextTeardown(&T, &Tid) && Tid == 0 && T.State[0] == MrvlTxBaIdle);
    HOST_CHECK(!MrvlTxBaNextTeardown(&T, &Tid));
    HOST_CHECK(TxBaCountTo(&T, 0, 15) == 0 && MrvlTxBaCount(&T, 0));

    /* Dialog tokens differ per request and skip 0 when they wrap. */
    {
        UCHAR Last;

        MrvlTxBaReset(&T, TRUE);
        T.DialogToken = 0xFF;
        HOST_CHECK(TxBaCountTo(&T, 0, 16) == 1 && MrvlTxBaNextRequest(&T, Peer, &Tid, Body));
        HOST_CHECK(Body[7] == 1);
        Last = Body[7];
        MrvlTxBaRequestDone(&T, 0, STATUS_IO_TIMEOUT, NULL, 0);
        HOST_CHECK(TxBaCountTo(&T, 0, 16) == 1 && MrvlTxBaNextRequest(&T, Peer, &Tid, Body));
        HOST_CHECK(Body[7] == Last + 1);
    }

    /* A new association clears every TID, refusals included, and keeps the token running. */
    T.State[3] = MrvlTxBaRefused;
    i = T.DialogToken;
    MrvlTxBaReset(&T, TRUE);
    HOST_CHECK(T.DialogToken == i);
    for (i = 0; i < MRVL_BA_MAX_TID; i++) HOST_CHECK(T.State[i] == MrvlTxBaIdle && T.Packets[i] == 0);
}

int main(void)
{
    TestNoStream();
    TestInOrderAndHoles();
    TestWindowMove();
    TestWrap();
    TestBar();
    TestExpire();
    TestStopResetRestart();
    TestBaBodies();
    TestTxBa();
    return HOST_CHECK_DONE();
}
