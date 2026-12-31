/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell miniport receive path: data packets and A-MSDU deaggregation into Native 802.11 frames
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "card.h"

/* Reading the registers and one port */
#define BUS_MDLS 2

static VOID CheckFrame(PNET_BUFFER_LIST Nbl, const UCHAR *Da, const UCHAR *Sa, ULONG MsduLength, UCHAR Fill)
{
    PMRVL_RX_BUF Rb = Nbl->MiniportReserved[0];
    const UCHAR *F = Rb->Frame;

    HOST_CHECK(NET_BUFFER_DATA_LENGTH(NET_BUFFER_LIST_FIRST_NB(Nbl)) == 24 + MsduLength);
    HOST_CHECK(NET_BUFFER_LIST_INFO(Nbl, MediaSpecificInformation) == &Rb->Context);
    HOST_CHECK(Rb->Context.lRSSI == -40 && Rb->Context.usNumberOfMPDUsReceived == 1);
    HOST_CHECK(F[0] == 0x08 && F[1] == 0x02 && F[2] == 0 && F[3] == 0);
    HOST_CHECK(memcmp(F + 4, Da, 6) == 0);
    HOST_CHECK(memcmp(F + 10, CardBssid, 6) == 0);
    HOST_CHECK(memcmp(F + 16, Sa, 6) == 0);
    HOST_CHECK(F[22] == 0 && F[23] == 0);
    HOST_CHECK(memcmp(F + 24, CardSnapIp, 8) == 0);
    HOST_CHECK(F[32] == Fill && F[24 + MsduLength - 1] == Fill);
}

/* The card gives the packet on a data port */
static VOID Handle(const UCHAR *Packet, ULONG Length)
{
    BOOLEAN Got;

    CardOffer(1, MRVL_SDIO_TYPE_DATA, Packet + MRVL_SDIO_HDR_LEN, Length - MRVL_SDIO_HDR_LEN, Length);
    HOST_CHECK(CardDrain(&Got) == STATUS_SUCCESS && !Got);
}

static VOID TestPlainFrame(VOID)
{
    static UCHAR Eth[64], P[128];
    ULONG Len;

    CardReset();
    memcpy(Eth, CardStation, 6);
    memcpy(Eth + 6, CardPeer, 6);
    Eth[12] = 0; Eth[13] = 50;
    memcpy(Eth + 14, CardSnapIp, 8);
    memset(Eth + 22, 0x77, 42);
    Len = CardMakeData(P, 0, Eth, 64);
    Handle(P, Len);
    HOST_CHECK(Adapter.RxCount == 1 && Adapter.OutstandingRx == 1);
    HOST_CHECK(Adapter.RxHead != NULL && Adapter.RxHead == Adapter.RxTail);
    if (Adapter.RxHead != NULL)
    {
        CheckFrame(Adapter.RxHead, CardStation, CardPeer, 50, 0x77);
    }
    CardReleaseRx();
}

static VOID TestAmsduThreeSubframes(VOID)
{
    static UCHAR Body[4096], P[4200];
    ULONG Off, Len;
    PNET_BUFFER_LIST Nbl;

    CardReset();
    Off = CardAddSubframe(Body, 0, CardStation, CardPeer, 100, 0x11, TRUE);
    HOST_CHECK(Off == 116);
    Off = CardAddSubframe(Body, Off, CardStation, CardBssid, 61, 0x22, TRUE);
    HOST_CHECK(Off == 116 + 76);
    Off = CardAddSubframe(Body, Off, CardStation, CardPeer, 1508, 0x33, FALSE);
    Len = CardMakeData(P, MRVL_RX_PKT_TYPE_AMSDU, Body, Off);
    Handle(P, Len);

    HOST_CHECK(Adapter.RxCount == 3);
    HOST_CHECK(Adapter.OutstandingRx == 3);
    HOST_CHECK(Adapter.RxOkCount == 3);
    HOST_CHECK(KeReadStateEvent(&Adapter.RxDrained) == 0);
    Nbl = Adapter.RxHead;
    HOST_CHECK(Nbl != NULL);
    if (Nbl != NULL)
    {
        CheckFrame(Nbl, CardStation, CardPeer, 100, 0x11);
        Nbl = NET_BUFFER_LIST_NEXT_NBL(Nbl);
    }
    HOST_CHECK(Nbl != NULL);
    if (Nbl != NULL)
    {
        CheckFrame(Nbl, CardStation, CardBssid, 61, 0x22);
        Nbl = NET_BUFFER_LIST_NEXT_NBL(Nbl);
    }
    HOST_CHECK(Nbl != NULL && Nbl == Adapter.RxTail);
    if (Nbl != NULL)
    {
        CheckFrame(Nbl, CardStation, CardPeer, 1508, 0x33);
        HOST_CHECK(NET_BUFFER_LIST_NEXT_NBL(Nbl) == NULL);
    }
    CardReleaseRx();
}

static VOID TestAmsduMulticastAndTrailingPad(VOID)
{
    static const UCHAR Group[6] = { 0x01, 0x00, 0x5E, 0x00, 0x00, 0xFB };
    static UCHAR Body[256], P[300];
    ULONG Off, Len;

    CardReset();
    Off = CardAddSubframe(Body, 0, Group, CardPeer, 61, 0x44, TRUE);
    HOST_CHECK(Off == 76);
    Len = CardMakeData(P, MRVL_RX_PKT_TYPE_AMSDU, Body, Off);
    Handle(P, Len);
    HOST_CHECK(Adapter.RxCount == 1);
    if (Adapter.RxHead != NULL)
    {
        CheckFrame(Adapter.RxHead, Group, CardPeer, 61, 0x44);
    }
    CardReleaseRx();
}

/* A malformed A-MSDU is dropped whole: nothing indicated, nothing leaked. */
static VOID CheckDropped(const UCHAR *Body, ULONG BodyLength)
{
    static UCHAR P[4200];
    ULONG Len;

    CardReset();
    Len = CardMakeData(P, MRVL_RX_PKT_TYPE_AMSDU, Body, BodyLength);
    Handle(P, Len);
    HOST_CHECK(Adapter.RxHead == NULL && Adapter.RxCount == 0);
    HOST_CHECK(Adapter.OutstandingRx == 0 && Adapter.RxOkCount == 0);
    HOST_CHECK(Card.NblsAllocated == 0 && HostPoolAllocations == HostPoolFrees);
}

static VOID TestAmsduMalformed(VOID)
{
    static const UCHAR Rfc1042[6] = { 0xAA, 0xAA, 0x03, 0x00, 0x00, 0x00 };
    static UCHAR Body[4096];
    ULONG Off;

    Off = CardAddSubframe(Body, 0, CardStation, CardPeer, 100, 0x11, TRUE);
    Off = CardAddSubframe(Body, Off, CardStation, CardPeer, 100, 0x22, FALSE);
    CheckDropped(Body, Off - 1);

    Off = CardAddSubframe(Body, 0, CardStation, CardPeer, 100, 0x11, TRUE);
    CheckDropped(Body, Off + 13);

    Off = CardAddSubframe(Body, 0, CardStation, CardPeer, 1509, 0x11, FALSE);
    CheckDropped(Body, Off);

    Off = CardAddSubframe(Body, 0, CardStation, CardPeer, 0, 0x11, FALSE);
    CheckDropped(Body, Off);

    Off = CardAddSubframe(Body, 0, Rfc1042, CardPeer, 100, 0x11, TRUE);
    Off = CardAddSubframe(Body, Off, CardStation, CardPeer, 100, 0x22, FALSE);
    CheckDropped(Body, Off);

    Off = CardAddSubframe(Body, 0, CardStation, CardPeer, 100, 0x11, TRUE);
    Off = CardAddSubframe(Body, Off, Rfc1042, CardPeer, 100, 0x22, FALSE);
    CardReset();
    {
        static UCHAR P[4200];
        ULONG Len = CardMakeData(P, MRVL_RX_PKT_TYPE_AMSDU, Body, Off);

        Handle(P, Len);
        HOST_CHECK(Adapter.RxCount == 2);
        CardReleaseRx();
    }
}

static VOID TestAmsduAllocationFailure(VOID)
{
    static UCHAR Body[1024], P[1100];
    ULONG Off, Len;

    Off = CardAddSubframe(Body, 0, CardStation, CardPeer, 100, 0x11, TRUE);
    Off = CardAddSubframe(Body, Off, CardStation, CardPeer, 100, 0x22, TRUE);
    Off = CardAddSubframe(Body, Off, CardStation, CardPeer, 100, 0x33, FALSE);
    Len = CardMakeData(P, MRVL_RX_PKT_TYPE_AMSDU, Body, Off);

    CardReset();
    /* The first frame takes a buffer and an MDL, after the two MDLs of the bus */
    HostPoolFailAfter = BUS_MDLS + 2;
    Handle(P, Len);
    HOST_CHECK(Adapter.RxCount == 1 && Adapter.OutstandingRx == 1);
    if (Adapter.RxHead != NULL)
    {
        CheckFrame(Adapter.RxHead, CardStation, CardPeer, 100, 0x11);
    }
    CardReleaseRx();

    CardReset();
    Card.FailNbl = 3;
    Handle(P, Len);
    HOST_CHECK(Adapter.RxCount == 2 && Adapter.OutstandingRx == 2);
    CardReleaseRx();
}

static VOID TestAmsduNotAssociated(VOID)
{
    static UCHAR Body[256], P[300];
    ULONG Off, Len;

    CardReset();
    Adapter.Associated = FALSE;
    Off = CardAddSubframe(Body, 0, CardStation, CardPeer, 100, 0x11, FALSE);
    Len = CardMakeData(P, MRVL_RX_PKT_TYPE_AMSDU, Body, Off);
    Handle(P, Len);
    HOST_CHECK(Adapter.RxCount == 0 && HostPoolAllocations == BUS_MDLS);
    CardReleaseRx();
}

int main(void)
{
    TestPlainFrame();
    TestAmsduThreeSubframes();
    TestAmsduMulticastAndTrailingPad();
    TestAmsduMalformed();
    TestAmsduAllocationFailure();
    TestAmsduNotAssociated();
    return HOST_CHECK_DONE();
}
