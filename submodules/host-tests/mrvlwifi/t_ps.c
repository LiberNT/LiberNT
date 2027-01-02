/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell miniport power save: PS_MODE_ENH bodies, sleep confirm, host wake, no card access while asleep
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "card.h"

static BOOLEAN AnswerConfirm, SleepBeforeResponse;
static USHORT ConfirmResult, CommandResult;
static ULONG Confirms, ConfirmBodyLength, Commands;
static USHORT ConfirmSequence, LastCmd;
static UCHAR ConfirmBody[MRVL_PS_SLEEP_CONFIRM_BODY_LENGTH], LastBody[64];
static ULONG LastBodyLength;
static CARD_SEND Sends[4];
static ULONG SendsUsed;

static USHORT Le16(const UCHAR *P) { return (USHORT)(P[0] | (P[1] << 8)); }

/* The card sleeps once the host has read the response to an accepted sleep confirm */
static VOID Command(USHORT Cmd, USHORT Sequence, const UCHAR *Body, ULONG BodyLength)
{
    if (Cmd == MRVL_CMD_802_11_PS_MODE_ENH && Le16(Body) == MRVL_PS_ACTION_SLEEP_CONFIRM)
    {
        Confirms++;
        ConfirmSequence = Sequence;
        ConfirmBodyLength = BodyLength;
        RtlCopyMemory(ConfirmBody, Body, sizeof(ConfirmBody));
        if (AnswerConfirm)
        {
            CardPushResponse(Cmd, Sequence, ConfirmResult, NULL, 0, ConfirmResult == 0);
            CardInterrupt();
        }
        return;
    }
    Commands++;
    LastCmd = Cmd;
    LastBodyLength = BodyLength;
    HOST_CHECK(BodyLength <= sizeof(LastBody));
    RtlCopyMemory(LastBody, Body, min(BodyLength, sizeof(LastBody)));
    if (SleepBeforeResponse)
        CardPushEvent(MRVL_EVENT_PS_SLEEP);
    CardPushResponse(Cmd, Sequence, CommandResult, NULL, 0, FALSE);
}

static VOID CardEvent(ULONG Id)
{
    CardPushEvent(Id);
    CardInterrupt();
}

static VOID Reset(LONG State)
{
    CardReset();
    HOST_CHECK(MrvlChipEnableInterrupts(&Adapter) == STATUS_SUCCESS);
    CardClearTrace();
    Card.OnCommand = Command;
    Card.Asleep = State == MRVL_PS_ASLEEP || State == MRVL_PS_WAKING;
    Adapter.PsState = State;
    Adapter.PowerSavingLevel = DOT11_POWER_SAVING_MAX_PSP;
    AnswerConfirm = TRUE;
    SleepBeforeResponse = FALSE;
    ConfirmResult = CommandResult = 0;
    Confirms = ConfirmBodyLength = Commands = 0;
    LastCmd = 0;
    LastBodyLength = 0;
    SendsUsed = 0;
}

static VOID QueueSend(VOID)
{
    CardInitSend(&Sends[SendsUsed]);
    MrvlIoQueueSend(&Adapter, &Sends[SendsUsed++].Nbl, 0);
}

static VOID Service(PCSTR Expected)
{
    CardClearTrace();
    MrvlIoServiceOnce(&Adapter);
    HOST_CHECK_MSG(strcmp(Card.Trace, Expected) == 0, "'%s' instead of '%s'", Card.Trace, Expected);
    HOST_CHECK(KeReadStateMutex(&Adapter.CmdLock) == 1);
}

/* PS_MODE_ENH bodies (mwifiex fw.h, cmdevt.c, init.c): enable is EN_AUTO_PS with the station PS bitmap and the
 * PS_PARAM TLV (null packet interval, multiple DTIMs, beacon miss timeout, listen interval, ad hoc wake period, mode,
 * delay to PS) at mwifiex's defaults; disable is DIS_AUTO_PS with the same bitmap and no TLV. */
static VOID TestBuild(VOID)
{
    static const UCHAR Enable[MRVL_PS_ENABLE_BODY_LENGTH] = {
        0xFF, 0x00, 0x10, 0x00, 0x72, 0x01, 0x0E, 0x00,
        0x00, 0x00, 0x01, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0xE8, 0x03 };
    static const UCHAR Disable[MRVL_PS_DISABLE_BODY_LENGTH] = { 0xFE, 0x00, 0x10, 0x00 };
    static const ULONG Valid[] = { 0, 8, 16, 24 };
    static const ULONG Invalid[] = { 1, 7, 9, 15, 17, 23, 25, 32, 0x80000000U, 0xFFFFFFFFU };
    UCHAR Body[MRVL_PS_ENABLE_BODY_LENGTH + 4];
    ULONG i;

    memset(Body, 0xEE, sizeof(Body));
    HOST_CHECK(MrvlPsBuildMode(TRUE, Body) == MRVL_PS_ENABLE_BODY_LENGTH);
    HOST_CHECK(memcmp(Body, Enable, sizeof(Enable)) == 0);
    HOST_CHECK(Body[MRVL_PS_ENABLE_BODY_LENGTH] == 0xEE);

    memset(Body, 0xEE, sizeof(Body));
    HOST_CHECK(MrvlPsBuildMode(FALSE, Body) == MRVL_PS_DISABLE_BODY_LENGTH);
    HOST_CHECK(memcmp(Body, Disable, sizeof(Disable)) == 0);
    HOST_CHECK(Body[MRVL_PS_DISABLE_BODY_LENGTH] == 0xEE);

    for (i = 0; i < sizeof(Valid) / sizeof(Valid[0]); i++)
        HOST_CHECK(MrvlPsValidLevel(Valid[i]));
    for (i = 0; i < sizeof(Invalid) / sizeof(Invalid[0]); i++)
        HOST_CHECK(!MrvlPsValidLevel(Invalid[i]));
}

/* PS_SLEEP: the driver answers with the 12-byte sleep confirm (PS_MODE_ENH, action SLEEP_CONFIRM, response needed) on
 * the control port. The response to it is not a command response; result 0 puts the card to sleep, after which a
 * service pass with no card interrupt reads nothing. */
static VOID TestSleep(VOID)
{
    Reset(MRVL_PS_AWAKE);
    CardEvent(MRVL_EVENT_PS_SLEEP);
    Service("dpaC");
    HOST_CHECK(Adapter.PsState == MRVL_PS_SLEEP_CONFIRM);
    HOST_CHECK(Confirms == 1);
    HOST_CHECK(ConfirmBodyLength == MRVL_PS_SLEEP_CONFIRM_BODY_LENGTH);
    HOST_CHECK(ConfirmSequence == 1);
    HOST_CHECK(Le16(ConfirmBody) == MRVL_PS_ACTION_SLEEP_CONFIRM);
    HOST_CHECK(Le16(ConfirmBody + 2) == MRVL_PS_RESP_NEEDED);
    HOST_CHECK(Adapter.CmdSequence == 1);

    Service("dpa");
    HOST_CHECK(Adapter.PsState == MRVL_PS_ASLEEP);
    HOST_CHECK(Card.Asleep);
    HOST_CHECK(Card.Acks == 2);

    Service("");
    HOST_CHECK(Card.AsleepAccesses == 0);
    HOST_CHECK(Card.WakeWrites == 0);
    HOST_CHECK(Adapter.PsState == MRVL_PS_ASLEEP);

    /* The firmware refuses the confirm: the card stays awake and is read again. */
    Reset(MRVL_PS_AWAKE);
    ConfirmResult = 1;
    CardEvent(MRVL_EVENT_PS_SLEEP);
    Service("dpaC");
    Service("dpa");
    HOST_CHECK(Adapter.PsState == MRVL_PS_AWAKE);
    HOST_CHECK(!Card.Asleep);
    Service("d");
    HOST_CHECK(Card.AsleepAccesses == 0);

    /* Until the card answers the confirm it may already sleep: no read and no second confirm without its interrupt. */
    Reset(MRVL_PS_PRE_SLEEP);
    AnswerConfirm = FALSE;
    Service("dC");
    HOST_CHECK(Adapter.PsState == MRVL_PS_SLEEP_CONFIRM);
    Service("");
    HOST_CHECK(Confirms == 1);

    /* PS_AWAKE cancels a pre-sleep, as in mwifiex: no confirm follows. */
    Reset(MRVL_PS_PRE_SLEEP);
    CardEvent(MRVL_EVENT_PS_AWAKE);
    Service("dpa");
    HOST_CHECK(Adapter.PsState == MRVL_PS_AWAKE);
    HOST_CHECK(Confirms == 0);
}

/* A send while the card sleeps writes HOST_POWER_UP once and waits for the card's interrupt, with no read in between;
 * that interrupt means the card is awake, and the send goes out in the same pass. */
static VOID TestSendWakes(VOID)
{
    Reset(MRVL_PS_ASLEEP);
    QueueSend();
    Service("W");
    HOST_CHECK(Adapter.PsState == MRVL_PS_WAKING);
    HOST_CHECK(Adapter.PsWakeStart == KeQueryInterruptTime());
    HOST_CHECK(Card.SendsCompleted == 0);

    QueueSend();
    Service("");
    HOST_CHECK(Card.WakeWrites == 1);
    HOST_CHECK(Card.SendsCompleted == 0);

    CardWake();
    Service("dpadwcdwc");
    HOST_CHECK(Adapter.PsState == MRVL_PS_AWAKE);
    HOST_CHECK(Card.SendsCompleted == 2);
    HOST_CHECK(Card.LastSendStatus == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Card.AsleepAccesses == 0);

    /* With nothing to send, a sleeping card is left alone. */
    Reset(MRVL_PS_ASLEEP);
    Service("");
    HOST_CHECK(Card.WakeWrites == 0);

    /* The wake write fails: the sends fail, the card is still asleep and the next send tries again. */
    Reset(MRVL_PS_ASLEEP);
    Card.WakeStatus = STATUS_IO_DEVICE_ERROR;
    QueueSend();
    Service("Wc");
    HOST_CHECK(Adapter.PsState == MRVL_PS_ASLEEP);
    HOST_CHECK(Card.SendsCompleted == 1);
    HOST_CHECK(Card.LastSendStatus == NDIS_STATUS_FAILURE);
    Card.WakeStatus = STATUS_SUCCESS;
    QueueSend();
    Service("W");
    HOST_CHECK(Adapter.PsState == MRVL_PS_WAKING);
    HOST_CHECK(Card.AsleepAccesses == 0);
}

/* A card that does not wake within mwifiex's 3 s: the waiting sends fail and the next send writes HOST_POWER_UP again.
 * The service thread polls while a wake is pending, so the deadline is seen without a card interrupt. */
static VOID TestWakeTimeout(VOID)
{
    Reset(MRVL_PS_ASLEEP);
    HOST_CHECK(!MrvlIoNeedsPoll(&Adapter));
    QueueSend();
    Service("W");
    HOST_CHECK(MrvlIoNeedsPoll(&Adapter));
    HostSetInterruptTime(KeQueryInterruptTime() + MRVL_PS_WAKE_TIMEOUT_100NS - 1);
    Service("");
    HOST_CHECK(Card.SendsCompleted == 0);
    HostSetInterruptTime(KeQueryInterruptTime() + 1);
    Service("c");
    HOST_CHECK(Adapter.PsState == MRVL_PS_ASLEEP);
    HOST_CHECK(Card.SendsCompleted == 1);
    HOST_CHECK(Card.LastSendStatus == NDIS_STATUS_FAILURE);
    HOST_CHECK(!MrvlIoNeedsPoll(&Adapter));

    QueueSend();
    Service("W");
    HOST_CHECK(Card.WakeWrites == 2);
    HOST_CHECK(Adapter.PsState == MRVL_PS_WAKING);
    HOST_CHECK(Card.AsleepAccesses == 0);

    Reset(MRVL_PS_AWAKE);
    HOST_CHECK(!MrvlIoNeedsPoll(&Adapter));
    Adapter.ReorderPending = 1;
    HOST_CHECK(MrvlIoNeedsPoll(&Adapter));
}

/* After PS_SLEEP nothing is sent before the confirm, as in mwifiex: the card goes to sleep, then is woken for the
 * waiting send. */
static VOID TestPreSleepHoldsSends(VOID)
{
    Reset(MRVL_PS_AWAKE);
    QueueSend();
    CardEvent(MRVL_EVENT_PS_SLEEP);
    Service("dpaC");
    HOST_CHECK(Card.SendsCompleted == 0);
    Service("dpaW");
    HOST_CHECK(Adapter.PsState == MRVL_PS_WAKING);
    HOST_CHECK(Card.SendsCompleted == 0);
    CardWake();
    Service("dpadwc");
    HOST_CHECK(Card.SendsCompleted == 1);
    HOST_CHECK(Card.LastSendStatus == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Card.AsleepAccesses == 0);
}

/* A command to a sleeping card wakes it first and is written only once the card's interrupt arrived; one to a card
 * in pre-sleep confirms the sleep first, as mwifiex does. */
static VOID TestExchangeWakes(VOID)
{
    UCHAR Body[4] = { 1, 2, 3, 4 };

    Reset(MRVL_PS_ASLEEP);
    Card.WakesOnDelay = TRUE;
    HOST_CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, sizeof(Body), NULL, 0, NULL) == STATUS_SUCCESS);
    HOST_CHECK_MSG(strcmp(Card.Trace, "WdpaXdp") == 0, "%s", Card.Trace);
    HOST_CHECK(Adapter.PsState == MRVL_PS_AWAKE);
    HOST_CHECK(Commands == 1);
    HOST_CHECK(Card.Acks == 1);
    HOST_CHECK(Adapter.CardInterruptPending == 0);
    HOST_CHECK(Card.AsleepAccesses == 0);
    HOST_CHECK(KeReadStateMutex(&Adapter.CmdLock) == 1);

    Reset(MRVL_PS_PRE_SLEEP);
    Card.WakesOnDelay = TRUE;
    HOST_CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, sizeof(Body), NULL, 0, NULL) == STATUS_SUCCESS);
    HOST_CHECK_MSG(strcmp(Card.Trace, "CdpaWdpaXdp") == 0, "%s", Card.Trace);
    HOST_CHECK(Adapter.PsState == MRVL_PS_AWAKE);
    HOST_CHECK(Commands == 1);
    HOST_CHECK(Card.AsleepAccesses == 0);

    /* An awake card costs nothing extra. */
    Reset(MRVL_PS_AWAKE);
    HOST_CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, sizeof(Body), NULL, 0, NULL) == STATUS_SUCCESS);
    HOST_CHECK_MSG(strcmp(Card.Trace, "Xdp") == 0, "%s", Card.Trace);
    HOST_CHECK(Card.Delays == 0);

    /* PS_SLEEP read while polling for the response: the service thread is woken to confirm it. */
    Reset(MRVL_PS_AWAKE);
    SleepBeforeResponse = TRUE;
    HOST_CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, sizeof(Body), NULL, 0, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Adapter.PsState == MRVL_PS_PRE_SLEEP);
    HOST_CHECK(KeReadStateEvent(&Adapter.ServiceWake) == 1);
    HOST_CHECK(Confirms == 0);
}

/* The card does not wake: the command is never written, STATUS_IO_TIMEOUT after the command's own timeout, and the
 * card is taken as asleep again so the next request writes HOST_POWER_UP again. */
static VOID TestExchangeWakeTimeout(VOID)
{
    UCHAR Body[4] = { 1, 2, 3, 4 };

    Reset(MRVL_PS_ASLEEP);
    HOST_CHECK(MrvlCmdExchangeTimeout(&Adapter, MRVL_CMD_MAC_CONTROL, Body, sizeof(Body), NULL, 0, NULL, 100) == STATUS_IO_TIMEOUT);
    HOST_CHECK(Commands == 0);
    HOST_CHECK(Card.WakeWrites == 1);
    HOST_CHECK(Card.Delays == 100 / (MRVL_CMD_POLL_DELAY_US / 1000));
    HOST_CHECK(Adapter.PsState == MRVL_PS_ASLEEP);
    HOST_CHECK(KeReadStateMutex(&Adapter.CmdLock) == 1);
    HOST_CHECK(Card.AsleepAccesses == 0);

    /* The wake write itself fails: its status, nothing written. */
    Reset(MRVL_PS_ASLEEP);
    Card.WakeStatus = STATUS_IO_DEVICE_ERROR;
    HOST_CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, sizeof(Body), NULL, 0, NULL) == STATUS_IO_DEVICE_ERROR);
    HOST_CHECK(Commands == 0);
    HOST_CHECK(Adapter.PsState == MRVL_PS_ASLEEP);
    HOST_CHECK(KeReadStateMutex(&Adapter.CmdLock) == 1);
}

/* OID_DOT11_POWER_MGMT_REQUEST levels: only the four windot11.h levels are accepted; the firmware is told only when
 * power saving turns on or off, and a failed command keeps the level. */
static VOID TestSetLevel(VOID)
{
    static const UCHAR Enable[MRVL_PS_ENABLE_BODY_LENGTH] = {
        0xFF, 0x00, 0x10, 0x00, 0x72, 0x01, 0x0E, 0x00,
        0x00, 0x00, 0x01, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0xE8, 0x03 };
    static const UCHAR Disable[MRVL_PS_DISABLE_BODY_LENGTH] = { 0xFE, 0x00, 0x10, 0x00 };
    static const ULONG Invalid[] = { 1, 7, 9, 17, 25, 32, 0xFFFFFFFFU };
    ULONG i;

    Reset(MRVL_PS_AWAKE);
    Adapter.PowerSavingLevel = DOT11_POWER_SAVING_NO_POWER_SAVING;
    HOST_CHECK(MrvlPsSetLevel(&Adapter, DOT11_POWER_SAVING_MAX_PSP) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Commands == 1);
    HOST_CHECK(LastCmd == MRVL_CMD_802_11_PS_MODE_ENH);
    HOST_CHECK(LastBodyLength == sizeof(Enable));
    HOST_CHECK(memcmp(LastBody, Enable, sizeof(Enable)) == 0);
    HOST_CHECK(Adapter.PowerSavingLevel == DOT11_POWER_SAVING_MAX_PSP);

    HOST_CHECK(MrvlPsSetLevel(&Adapter, DOT11_POWER_SAVING_FAST_PSP) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(MrvlPsSetLevel(&Adapter, DOT11_POWER_SAVING_MAXIMUM_LEVEL) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Commands == 1);
    HOST_CHECK(Adapter.PowerSavingLevel == DOT11_POWER_SAVING_MAXIMUM_LEVEL);

    for (i = 0; i < sizeof(Invalid) / sizeof(Invalid[0]); i++)
        HOST_CHECK(MrvlPsSetLevel(&Adapter, Invalid[i]) == NDIS_STATUS_INVALID_DATA);
    HOST_CHECK(Commands == 1);
    HOST_CHECK(Adapter.PowerSavingLevel == DOT11_POWER_SAVING_MAXIMUM_LEVEL);

    /* Turning it off wakes a sleeping card first. */
    Adapter.PsState = MRVL_PS_ASLEEP;
    Card.Asleep = TRUE;
    Card.WakesOnDelay = TRUE;
    CardClearTrace();
    HOST_CHECK(MrvlPsSetLevel(&Adapter, DOT11_POWER_SAVING_NO_POWER_SAVING) == NDIS_STATUS_SUCCESS);
    HOST_CHECK_MSG(strcmp(Card.Trace, "WdpaXdp") == 0, "%s", Card.Trace);
    HOST_CHECK(Commands == 2);
    HOST_CHECK(LastBodyLength == sizeof(Disable));
    HOST_CHECK(memcmp(LastBody, Disable, sizeof(Disable)) == 0);
    HOST_CHECK(Adapter.PowerSavingLevel == DOT11_POWER_SAVING_NO_POWER_SAVING);
    HOST_CHECK(Adapter.PsState == MRVL_PS_AWAKE);
    HOST_CHECK(MrvlPsSetLevel(&Adapter, DOT11_POWER_SAVING_NO_POWER_SAVING) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Commands == 2);
    HOST_CHECK(Card.AsleepAccesses == 0);

    /* The firmware refuses: failure, level kept. */
    CommandResult = 1;
    HOST_CHECK(MrvlPsSetLevel(&Adapter, DOT11_POWER_SAVING_FAST_PSP) == NDIS_STATUS_FAILURE);
    HOST_CHECK(Commands == 3);
    HOST_CHECK(Adapter.PowerSavingLevel == DOT11_POWER_SAVING_NO_POWER_SAVING);
}

int main(void)
{
    TestBuild();
    TestSleep();
    TestSendWakes();
    TestWakeTimeout();
    TestPreSleepHoldsSends();
    TestExchangeWakes();
    TestExchangeWakeTimeout();
    TestSetLevel();
    return HOST_CHECK_DONE();
}
