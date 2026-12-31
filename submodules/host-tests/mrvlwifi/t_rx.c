/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell miniport receive drain: multi-port aggregated reads of the ready data ports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "card.h"

#define MAX_PACKETS 16

static ULONG DataCount, DataPort[MAX_PACKETS];

/* The control packet is an event that shows in the adapter: the card went to sleep */
static ULONG Events(VOID) { return Adapter.PsState == MRVL_PS_PRE_SLEEP; }

static VOID Reset(ULONG CurRdPort)
{
    CardReset();
    Adapter.Ports.CurRdPort = CurRdPort;
    DataCount = 0;
}

/* A data packet with its port in the payload; a packet too long for one frame carries an A-MSDU of two frames */
static VOID Ready(ULONG Port, USHORT Length)
{
    static UCHAR Body[MRVL_FW_SCRATCH_SIZE], Packet[MRVL_FW_SCRATCH_SIZE + 64];
    ULONG BodyLength;

    if (Port == MRVL_CTRL_PORT)
    {
        static const UCHAR Sleep[4] = { (UCHAR)MRVL_EVENT_PS_SLEEP, (UCHAR)(MRVL_EVENT_PS_SLEEP >> 8), 0, 0 };

        CardOffer(Port, MRVL_SDIO_TYPE_EVENT, Sleep, sizeof(Sleep), Length);
        return;
    }
    RtlZeroMemory(Body, sizeof(Body));
    BodyLength = CardAddSubframe(Body, 0, CardStation, CardPeer, 0x30, (UCHAR)(0xA0 + Port), TRUE);
    if (Length > 2048)
        BodyLength = CardAddSubframe(Body, BodyLength, CardStation, CardPeer, 1500, (UCHAR)(0xA0 + Port), TRUE);
    CardMakeData(Packet, Length > 2048 ? MRVL_RX_PKT_TYPE_AMSDU : 0, Body, BodyLength);
    CardOffer(Port, MRVL_SDIO_TYPE_DATA, Packet + MRVL_SDIO_HDR_LEN, 20 + BodyLength, Length);
}

static VOID Retype(ULONG Port, UCHAR Type)
{
    Card.Port[Port][2] = Type;
}

static NTSTATUS Drain(VOID)
{
    PNET_BUFFER_LIST Nbl;
    BOOLEAN Got = TRUE;
    NTSTATUS Status = CardDrain(&Got);

    HOST_CHECK(Got == FALSE);
    for (Nbl = Adapter.RxHead; Nbl != NULL; Nbl = NET_BUFFER_LIST_NEXT_NBL(Nbl))
    {
        ULONG Port = CardFrame(Nbl)[MRVL_DOT11_HDR_LEN + MRVL_SNAP_LEN] - 0xA0;

        HOST_CHECK(Port < MRVL_MAX_PORTS);
        if (DataCount != 0 && DataPort[DataCount - 1] == Port)
            continue;
        if (DataCount < MAX_PACKETS)
            DataPort[DataCount] = Port;
        DataCount++;
    }
    CardReleaseRx();
    return Status;
}

static void TestThreeInOneRead(void)
{

    Reset(1);
    Ready(1, 1500);
    Ready(2, 600);
    Ready(3, 256);
    HOST_CHECK(Drain() == STATUS_SUCCESS);
    HOST_CHECK(Card.RegsReads == 1);
    HOST_CHECK(Card.PortReads == 1);
    HOST_CHECK(Card.ReadAddress[0] == (CARD_IO_PORT | MRVL_MPA_ADDR_BASE | (0x7 << 4)) + 1);
    HOST_CHECK(Card.ReadLength[0] == 1536 + 768 + 256);
    HOST_CHECK(DataCount == 3);
    HOST_CHECK(DataPort[0] == 1 && DataPort[1] == 2 && DataPort[2] == 3);
    HOST_CHECK(Adapter.Ports.CurRdPort == 4);
}

static void TestSingleUsesPlainPort(void)
{

    Reset(5);
    Ready(5, 300);
    HOST_CHECK(Drain() == STATUS_SUCCESS);
    HOST_CHECK(Card.PortReads == 1);
    HOST_CHECK(Card.ReadAddress[0] == CARD_IO_PORT + 5);
    HOST_CHECK(Card.ReadLength[0] == 512);
    HOST_CHECK(DataCount == 1 && DataPort[0] == 5);
}

static void TestControlFirstThenAggregate(void)
{

    Reset(1);
    Ready(MRVL_CTRL_PORT, 40);
    Retype(MRVL_CTRL_PORT, MRVL_SDIO_TYPE_EVENT);
    Ready(1, 1000);
    Ready(2, 1000);
    HOST_CHECK(Drain() == STATUS_SUCCESS);
    HOST_CHECK(Card.PortReads == 2);
    HOST_CHECK(Card.ReadAddress[0] == CARD_IO_PORT + MRVL_CTRL_PORT);
    HOST_CHECK(Card.ReadAddress[1] == (CARD_IO_PORT | MRVL_MPA_ADDR_BASE | (0x3 << 4)) + 1);
    HOST_CHECK(Events() == 1);
    HOST_CHECK(DataCount == 2);
}

static void TestWrapSkipsControlPort(void)
{

    Reset(14);
    Ready(14, 100);
    Ready(15, 100);
    Ready(1, 100);
    Ready(2, 100);
    HOST_CHECK(Drain() == STATUS_SUCCESS);
    HOST_CHECK(Card.PortReads == 1);
    HOST_CHECK(Card.ReadAddress[0] == (CARD_IO_PORT | MRVL_MPA_ADDR_BASE | (0x1B << 4)) + 14);
    HOST_CHECK(Card.ReadLength[0] == 4 * 256);
    HOST_CHECK(DataCount == 4);
    HOST_CHECK(DataPort[0] == 14 && DataPort[1] == 15 && DataPort[2] == 1 && DataPort[3] == 2);
    HOST_CHECK(Adapter.Ports.CurRdPort == 3);
}

static void TestPacketLimit(void)
{
    ULONG i;

    Reset(1);
    for (i = 1; i <= 10; i++)
    {
        Ready(i, 200);
    }
    HOST_CHECK(Drain() == STATUS_SUCCESS);
    HOST_CHECK(Card.PortReads == 2);
    HOST_CHECK(Card.ReadAddress[0] == (CARD_IO_PORT | MRVL_MPA_ADDR_BASE | (0xFF << 4)) + 1);
    HOST_CHECK(Card.ReadLength[0] == 8 * 256);
    HOST_CHECK(Card.ReadAddress[1] == (CARD_IO_PORT | MRVL_MPA_ADDR_BASE | (0x3 << 4)) + 9);
    HOST_CHECK(Card.ReadLength[1] == 2 * 256);
    HOST_CHECK(DataCount == 10);
    for (i = 0; i < 10 && i < MAX_PACKETS; i++)
    {
        HOST_CHECK(DataPort[i] == i + 1);
    }
}

static void TestBufferLimit(void)
{
    ULONG i;

    Reset(1);
    for (i = 1; i <= 8; i++)
    {
        Ready(i, 2304);
    }
    HOST_CHECK(Drain() == STATUS_SUCCESS);
    HOST_CHECK(Card.PortReads == 2);
    HOST_CHECK(Card.ReadLength[0] == 7 * 2304);
    HOST_CHECK(Card.ReadLength[0] <= MRVL_RX_AGGR_BUFFER_SIZE);
    HOST_CHECK(Card.ReadAddress[1] == CARD_IO_PORT + 8);
    HOST_CHECK(DataCount == 8);
}

static void TestPortSpan(void)
{
    ULONG i;

    Reset(12);
    for (i = 12; i <= 15; i++)
    {
        Ready(i, 100);
    }
    for (i = 1; i <= 4; i++)
    {
        Ready(i, 100);
    }
    HOST_CHECK(Drain() == STATUS_SUCCESS);
    HOST_CHECK(Card.PortReads == 2);
    HOST_CHECK(Card.ReadAddress[0] == (CARD_IO_PORT | MRVL_MPA_ADDR_BASE | (0xEF << 4)) + 12);
    HOST_CHECK(Card.ReadLength[0] == 7 * 256);
    HOST_CHECK(Card.ReadAddress[1] == CARD_IO_PORT + 4);
    HOST_CHECK(DataCount == 8);
    HOST_CHECK(DataPort[4] == 1 && DataPort[7] == 4);
}

static void TestReadFailure(void)
{

    Reset(1);
    Ready(1, 500);
    Ready(2, 500);
    Card.FailRead = 0;
    HOST_CHECK(Drain() == STATUS_IO_DEVICE_ERROR);
    HOST_CHECK(Card.PortReads == 1);
    HOST_CHECK(DataCount == 0);
}

static void TestNonDataDropped(void)
{

    Reset(1);
    Ready(1, 500);
    Ready(2, 500);
    Ready(3, 500);
    Retype(2, MRVL_SDIO_TYPE_CMD);
    HOST_CHECK(Drain() == STATUS_SUCCESS);
    HOST_CHECK(Card.PortReads == 1);
    HOST_CHECK(DataCount == 2);
    HOST_CHECK(DataPort[0] == 1 && DataPort[1] == 3);
}

static void TestUnalignedIoPortReadsSingly(void)
{

    Reset(1);
    Adapter.IoPort = CARD_IO_PORT + 0x10;
    Card.IoPort = Adapter.IoPort;
    Ready(1, 500);
    Ready(2, 500);
    HOST_CHECK(Drain() == STATUS_SUCCESS);
    HOST_CHECK(Card.PortReads == 2);
    HOST_CHECK(Card.ReadAddress[0] == CARD_IO_PORT + 0x10 + 1);
    HOST_CHECK(Card.ReadAddress[1] == CARD_IO_PORT + 0x10 + 2);
    HOST_CHECK(DataCount == 2);
}

/* Data ports carry up to 4 KiB (mwifiex MWIFIEX_RX_DATA_BUF_SIZE): a 3839-byte A-MSDU with its headers needs more
 * than the 2312 bytes of a command or event on the control port. */
static void TestLargeDataPort(void)
{

    Reset(1);
    Ready(1, 4 + 19 + 3839);
    Ready(2, 200);
    HOST_CHECK(Drain() == STATUS_SUCCESS);
    HOST_CHECK(Card.PortReads == 1);
    HOST_CHECK(Card.ReadLength[0] == 4096 + 256);
    HOST_CHECK(DataCount == 2);
    HOST_CHECK(DataPort[0] == 1 && DataPort[1] == 2);

    Reset(1);
    Ready(1, 4096);
    HOST_CHECK(Drain() == STATUS_SUCCESS);
    HOST_CHECK(DataCount == 1 && Card.ReadLength[0] == 4096);

    Reset(1);
    Ready(1, 4097);
    HOST_CHECK(Drain() == STATUS_DEVICE_PROTOCOL_ERROR);
    HOST_CHECK(Card.PortReads == 0 && DataCount == 0);

    Reset(1);
    Ready(MRVL_CTRL_PORT, MRVL_FW_UPLD_SIZE + 1);
    Retype(MRVL_CTRL_PORT, MRVL_SDIO_TYPE_EVENT);
    HOST_CHECK(Drain() == STATUS_DEVICE_PROTOCOL_ERROR);
    HOST_CHECK(Card.PortReads == 0 && Events() == 0);
}

static void TestAggrHelpers(void)
{
    MRVL_RX_AGGR G;
    ULONG i;

    MrvlRxAggrReset(&G);
    HOST_CHECK(G.Count == 0 && G.PortBits == 0 && G.Length == 0);
    HOST_CHECK(MrvlRxAggrAdd(&G, 3, 512));
    HOST_CHECK(G.StartPort == 3 && G.PortBits == 1 && G.Length == 512);
    HOST_CHECK(MrvlRxAggrAddress(&G, CARD_IO_PORT) == CARD_IO_PORT + 3);
    HOST_CHECK(!MrvlRxAggrAdd(&G, 3, 256));
    HOST_CHECK(!MrvlRxAggrAdd(&G, 2, 256));
    HOST_CHECK(MrvlRxAggrAdd(&G, 5, 256));
    HOST_CHECK(G.PortBits == 0x5 && G.Count == 2 && G.Length == 768);
    HOST_CHECK(!MrvlRxAggrAdd(&G, 4, 256));
    HOST_CHECK(!MrvlRxAggrAdd(&G, 11, 256));
    HOST_CHECK(MrvlRxAggrAdd(&G, 10, 256));
    HOST_CHECK(G.PortBits == 0x85);
    HOST_CHECK(MrvlRxAggrAddress(&G, CARD_IO_PORT) == (CARD_IO_PORT | MRVL_MPA_ADDR_BASE | (0x85 << 4)) + 3);

    MrvlRxAggrReset(&G);
    HOST_CHECK(MrvlRxAggrAdd(&G, 1, MRVL_RX_AGGR_BUFFER_SIZE - 256));
    HOST_CHECK(!MrvlRxAggrAdd(&G, 2, 512));
    HOST_CHECK(MrvlRxAggrAdd(&G, 2, 256));
    HOST_CHECK(G.Length == MRVL_RX_AGGR_BUFFER_SIZE);
    HOST_CHECK(!MrvlRxAggrAdd(&G, 3, 256));

    MrvlRxAggrReset(&G);
    for (i = 1; i <= MRVL_RX_AGGR_MAX_PACKETS; i++)
    {
        HOST_CHECK(MrvlRxAggrAdd(&G, i, 256));
    }
    HOST_CHECK(G.Count == MRVL_RX_AGGR_MAX_PACKETS);
    HOST_CHECK(!MrvlRxAggrAdd(&G, 9, 256));
    HOST_CHECK(G.Lengths[MRVL_RX_AGGR_MAX_PACKETS - 1] == 256);
}

int main(void)
{
    TestAggrHelpers();
    TestThreeInOneRead();
    TestSingleUsesPlainPort();
    TestControlFirstThenAggregate();
    TestWrapSkipsControlPort();
    TestPacketLimit();
    TestBufferLimit();
    TestPortSpan();
    TestReadFailure();
    TestNonDataDropped();
    TestUnalignedIoPortReadsSingly();
    TestLargeDataPort();
    return HOST_CHECK_DONE();
}
