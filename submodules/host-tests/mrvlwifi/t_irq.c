/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell miniport card interrupt: callback, drain before acknowledge, enable and teardown order
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "card.h"

static ULONG PendingInDrain;

static VOID InterruptInDrain(VOID)
{
    Card.OnRegsRead = NULL;
    CardInterrupt();
    PendingInDrain = Adapter.CardInterruptPending;
}

static VOID Register(VOID)
{
    HOST_CHECK(MrvlChipEnableInterrupts(&Adapter) == STATUS_SUCCESS);
    CardClearTrace();
}

static VOID OfferFrame(VOID)
{
    UCHAR Body[64], Packet[96];
    ULONG Length;

    CardAddSubframe(Body, 0, CardStation, CardPeer, 50, 0x77, FALSE);
    Length = CardMakeData(Packet, 0, Body, sizeof(Body));
    CardOffer(1, MRVL_SDIO_TYPE_DATA, Packet + MRVL_SDIO_HDR_LEN, Length - MRVL_SDIO_HDR_LEN, Length);
}

/* The bus calls back at DISPATCH_LEVEL: the callback only records the interrupt and wakes the service thread. */
static VOID TestCallback(VOID)
{
    CardReset();
    CardInterrupt();
    HOST_CHECK(Adapter.CardInterruptPending == 1);
    HOST_CHECK(KeReadStateEvent(&Adapter.ServiceWake) == 1);
    HOST_CHECK(Card.TraceLength == 0);
}

/* The service thread reads the card (which clears its interrupt status) before it acknowledges, so the bus unmasks
 * the card interrupt only once the card no longer asserts it for the work just done. Frames go up after that. */
static VOID TestDrainThenAcknowledge(VOID)
{
    CardReset();
    Register();
    OfferFrame();
    CardInterrupt();
    MrvlIoServiceOnce(&Adapter);
    HOST_CHECK_MSG(strcmp(Card.Trace, "dpai") == 0, "%s", Card.Trace);
    HOST_CHECK(Card.Acks == 1);
    HOST_CHECK(Card.IndicatedCount == 1);
    HOST_CHECK(Adapter.CardInterruptPending == 0);
    HOST_CHECK(KeReadStateMutex(&Adapter.CmdLock) == 1);
    CardReleaseRx();
}

/* A wake for a send, with no card interrupt, acknowledges nothing. */
static VOID TestNoInterruptNoAcknowledge(VOID)
{
    CARD_SEND Send;

    CardReset();
    Register();
    CardInitSend(&Send);
    MrvlIoQueueSend(&Adapter, &Send.Nbl, 0);
    HOST_CHECK(KeReadStateEvent(&Adapter.ServiceWake) == 1);
    MrvlIoServiceOnce(&Adapter);
    HOST_CHECK_MSG(strcmp(Card.Trace, "ddwc") == 0, "%s", Card.Trace);
    HOST_CHECK(Card.Acks == 0);
    HOST_CHECK(Card.SendsCompleted == 1 && Card.LastSendStatus == NDIS_STATUS_SUCCESS);
    CardReleaseRx();
}

/* A failed read of the card still acknowledges: otherwise the bus keeps the card interrupt masked for good. */
static VOID TestAcknowledgeAfterFailedDrain(VOID)
{
    CardReset();
    Register();
    Card.RegsStatus = STATUS_IO_DEVICE_ERROR;
    CardInterrupt();
    MrvlIoServiceOnce(&Adapter);
    HOST_CHECK(Card.Acks == 1);
    HOST_CHECK_MSG(strcmp(Card.Trace, "da") == 0, "%s", Card.Trace);
    HOST_CHECK(Adapter.LastIoStatus == STATUS_IO_DEVICE_ERROR);
}

/* An interrupt that arrives while the card is being read stays pending for the next pass: it is not lost. */
static VOID TestInterruptDuringDrain(VOID)
{
    CardReset();
    Register();
    CardInterrupt();
    KeClearEvent(&Adapter.ServiceWake);
    PendingInDrain = 0;
    Card.OnRegsRead = InterruptInDrain;
    MrvlIoServiceOnce(&Adapter);
    HOST_CHECK(PendingInDrain == 1);
    HOST_CHECK(Card.Acks == 1);
    HOST_CHECK(Adapter.CardInterruptPending == 1);
    HOST_CHECK(KeReadStateEvent(&Adapter.ServiceWake) == 1);
    MrvlIoServiceOnce(&Adapter);
    HOST_CHECK(Card.Acks == 2);
    HOST_CHECK(Adapter.CardInterruptPending == 0);
}

/* The callback is registered before the card may raise its interrupt, the function interrupt is enabled on the card
 * (SDP_FUNCTION_INT_ENABLE), and the card raises it for upload and download. */
static VOID TestEnable(VOID)
{
    CardReset();
    HOST_CHECK(MrvlChipEnableInterrupts(&Adapter) == STATUS_SUCCESS);
    HOST_CHECK_MSG(strcmp(Card.Trace, "rFM") == 0, "%s", Card.Trace);
    HOST_CHECK(Card.FunctionInterrupt);
    HOST_CHECK(Card.HostIntMask == (MRVL_INT_UP_LD | MRVL_INT_DN_LD));
    HOST_CHECK(Adapter.Sdio.InterruptRegistered);
    HOST_CHECK(Card.Callback == MrvlIoCardInterrupt);
    HOST_CHECK(Card.CallbackContext == &Adapter);

    /* The bus refuses the callback: bring-up fails, the card is never unmasked. */
    CardReset();
    Card.CallbackStatus = STATUS_NOT_SUPPORTED;
    HOST_CHECK(MrvlChipEnableInterrupts(&Adapter) == STATUS_NOT_SUPPORTED);
    HOST_CHECK_MSG(strcmp(Card.Trace, "r") == 0, "%s", Card.Trace);
    HOST_CHECK(Card.HostIntMask == 0);
    HOST_CHECK(!Adapter.Sdio.InterruptRegistered);

    /* The bus cannot enable the function interrupt: the callback is taken back, the card is never unmasked. */
    CardReset();
    Card.FunctionStatus = STATUS_IO_DEVICE_ERROR;
    HOST_CHECK(MrvlChipEnableInterrupts(&Adapter) == STATUS_IO_DEVICE_ERROR);
    HOST_CHECK_MSG(strcmp(Card.Trace, "rFu") == 0, "%s", Card.Trace);
    HOST_CHECK(Card.HostIntMask == 0);
    HOST_CHECK(!Card.FunctionInterrupt);
    HOST_CHECK(!Adapter.Sdio.InterruptRegistered && Card.Callback == NULL);

    /* The card mask write fails: the callback is taken back. */
    CardReset();
    Card.MaskStatus = STATUS_IO_DEVICE_ERROR;
    HOST_CHECK(MrvlChipEnableInterrupts(&Adapter) == STATUS_IO_DEVICE_ERROR);
    HOST_CHECK_MSG(strcmp(Card.Trace, "rFMmfu") == 0, "%s", Card.Trace);
    HOST_CHECK(!Card.FunctionInterrupt);
    HOST_CHECK(!Adapter.Sdio.InterruptRegistered && Card.Callback == NULL);
}

/* Teardown masks the card first, disables the function interrupt, then takes the callback back; a pending interrupt is
 * dropped; a second teardown or one without a callback touches nothing. */
static VOID TestDisable(VOID)
{
    CardReset();
    Register();
    CardInterrupt();
    MrvlChipDisableInterrupts(&Adapter);
    HOST_CHECK_MSG(strcmp(Card.Trace, "mfu") == 0, "%s", Card.Trace);
    HOST_CHECK(!Card.FunctionInterrupt);
    HOST_CHECK(Card.HostIntMask == 0);
    HOST_CHECK(!Adapter.Sdio.InterruptRegistered);
    HOST_CHECK(Adapter.CardInterruptPending == 0);

    CardClearTrace();
    MrvlChipDisableInterrupts(&Adapter);
    HOST_CHECK(Card.TraceLength == 0);
}

int main(void)
{
    TestCallback();
    TestDrainThenAcknowledge();
    TestNoInterruptNoAcknowledge();
    TestAcknowledgeAfterFailedDrain();
    TestInterruptDuringDrain();
    TestEnable();
    TestDisable();
    return HOST_CHECK_DONE();
}
