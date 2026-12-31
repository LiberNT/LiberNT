/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell polled host command exchange and hardware specification parsing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "card.h"

/* The response to the last written command shows up when the registers are read for the given time */
static ULONG Writes, RespondOnDrain, RespBodyLength;
static USHORT LastCommand, LastSequence, RespSeqDelta, RespResult;
static UCHAR RespBody[128];

static USHORT Le16(const UCHAR *P) { return (USHORT)(P[0] | (P[1] << 8)); }

static VOID Command(USHORT Cmd, USHORT Sequence, const UCHAR *Body, ULONG BodyLength)
{
    Writes++;
    LastCommand = Cmd;
    LastSequence = Sequence;
}

static VOID Respond(VOID)
{
    if (Card.RegsReads == RespondOnDrain)
        CardPushResponse(LastCommand, (USHORT)(LastSequence + RespSeqDelta), RespResult, RespBody, RespBodyLength, FALSE);
}

static VOID Reset(VOID)
{
    CardReset();
    Card.OnCommand = Command;
    Card.OnRegsRead = Respond;
    Writes = 0;
    RespondOnDrain = 1;
    RespSeqDelta = RespResult = 0;
    RespBodyLength = 0;
}

static VOID TestExchange(VOID)
{
    UCHAR Body[4] = { 1, 2, 3, 4 };
    UCHAR Out[8];
    ULONG OutLength;
    ULONG i;

    /* The response arrives on the third poll: success, body copied, polls bounded by the delay between them. */
    Reset();
    /* Frames read while polling for the response go up once the command lock is free */
    CardOfferSequence(0, 0x10);
    RespondOnDrain = 3;
    RespBodyLength = 6;
    for (i = 0; i < 6; i++)
        RespBody[i] = (UCHAR)(0xA0 + i);
    memset(Out, 0xEE, sizeof(Out));
    HOST_CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, 4, Out, sizeof(Out), &OutLength) == STATUS_SUCCESS);
    HOST_CHECK(Writes == 1);
    HOST_CHECK(Card.WriteAddress == Adapter.IoPort + MRVL_CTRL_PORT);
    HOST_CHECK(Card.RegsReads == 3);
    HOST_CHECK(Card.Delays == 2);
    HOST_CHECK(OutLength == 6);
    HOST_CHECK(memcmp(Out, RespBody, 6) == 0);
    HOST_CHECK(Out[6] == 0xEE);
    HOST_CHECK(Adapter.CmdSequence == 1);
    HOST_CHECK(KeReadStateMutex(&Adapter.CmdLock) == 1);
    HOST_CHECK(Card.IndicatedCount == 1);
    CardReleaseRx();

    /* A longer response is cut to the caller's buffer. */
    Reset();
    RespBodyLength = 12;
    HOST_CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, 4, Out, 4, &OutLength) == STATUS_SUCCESS);
    HOST_CHECK(OutLength == 4);

    /* Each command takes the next sequence number. */
    Card.RegsReads = 0;
    HOST_CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, 4, NULL, 0, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Adapter.CmdSequence == 2);
    HOST_CHECK(Le16(Adapter.CmdBuffer + 8) == 2);

    /* No response: STATUS_IO_TIMEOUT after the poll budget of the timeout, lock released, no output. */
    Reset();
    CardOfferSequence(0, 0x10);
    RespondOnDrain = 0;
    OutLength = 99;
    HOST_CHECK(MrvlCmdExchangeTimeout(&Adapter, MRVL_CMD_MAC_CONTROL, Body, 4, Out, sizeof(Out), &OutLength, 100) == STATUS_IO_TIMEOUT);
    HOST_CHECK(Card.RegsReads == 100 / (MRVL_CMD_POLL_DELAY_US / 1000) + 1);
    HOST_CHECK(Card.Delays == 100 / (MRVL_CMD_POLL_DELAY_US / 1000));
    HOST_CHECK(OutLength == 0);
    HOST_CHECK(KeReadStateMutex(&Adapter.CmdLock) == 1);
    HOST_CHECK(Card.IndicatedCount == 1);
    CardReleaseRx();

    /* The command write fails: no poll. */
    Reset();
    Card.WriteStatus = STATUS_DEVICE_NOT_READY;
    HOST_CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, 4, Out, sizeof(Out), &OutLength) == STATUS_DEVICE_NOT_READY);
    HOST_CHECK(Card.RegsReads == 0);
    HOST_CHECK(KeReadStateMutex(&Adapter.CmdLock) == 1);

    /* A poll fails: its status comes back. */
    Reset();
    Card.RegsStatus = STATUS_DEVICE_NOT_READY;
    HOST_CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, 4, NULL, 0, NULL) == STATUS_DEVICE_NOT_READY);
    HOST_CHECK(Card.RegsReads == 1);
    HOST_CHECK(KeReadStateMutex(&Adapter.CmdLock) == 1);

    /* The firmware reports a failure: STATUS_UNSUCCESSFUL and nothing copied. */
    Reset();
    RespResult = 1;
    RespBodyLength = 6;
    OutLength = 99;
    HOST_CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, 4, Out, sizeof(Out), &OutLength) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(OutLength == 0);

    /* A response for another sequence number (a late answer to an earlier command) is not taken as this one's. */
    Reset();
    RespSeqDelta = 0xFFFF;
    RespBodyLength = 6;
    OutLength = 99;
    HOST_CHECK(!NT_SUCCESS(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, 4, Out, sizeof(Out), &OutLength)));
    HOST_CHECK(OutLength == 0);
    HOST_CHECK(KeReadStateMutex(&Adapter.CmdLock) == 1);
}

static VOID TestHardwareSpec(VOID)
{
    ULONG i;

    Reset();
    RespBodyLength = MRVL_HW_SPEC_BODY_LENGTH;
    memset(RespBody, 0, sizeof(RespBody));
    for (i = 0; i < 6; i++)
        RespBody[MRVL_HW_SPEC_ADDRESS_OFFSET + i] = (UCHAR)(0x10 + i);
    RespBody[MRVL_HW_SPEC_FW_RELEASE_OFFSET + 0] = 0x3B;
    RespBody[MRVL_HW_SPEC_FW_RELEASE_OFFSET + 1] = 0x1D;
    RespBody[MRVL_HW_SPEC_FW_RELEASE_OFFSET + 2] = 0x44;
    RespBody[MRVL_HW_SPEC_FW_RELEASE_OFFSET + 3] = 0x0E;
    RespBody[MRVL_HW_SPEC_MP_END_PORT_OFFSET] = 16;
    HOST_CHECK(MrvlGetHardwareSpec(&Adapter) == STATUS_SUCCESS);
    for (i = 0; i < 6; i++)
    {
        HOST_CHECK(Adapter.PermanentAddress[i] == 0x10 + i);
        HOST_CHECK(Adapter.CurrentAddress[i] == 0x10 + i);
    }
    HOST_CHECK(Adapter.FwRelease == 0x0E441D3B);
    HOST_CHECK(Adapter.MpEndPort == 16);
    HOST_CHECK(Adapter.Ports.EndPort == 16);

    /* Too short to hold the end port: protocol error, the adapter keeps no address. */
    Reset();
    RespBodyLength = MRVL_HW_SPEC_MIN_LENGTH - 1;
    HOST_CHECK(MrvlGetHardwareSpec(&Adapter) == STATUS_DEVICE_PROTOCOL_ERROR);
    HOST_CHECK(Adapter.PermanentAddress[0] == 0);

    /* An end port the port scheme cannot use fails the bring-up. */
    Reset();
    RespBodyLength = MRVL_HW_SPEC_BODY_LENGTH;
    memset(RespBody, 0, sizeof(RespBody));
    RespBody[MRVL_HW_SPEC_MP_END_PORT_OFFSET] = MRVL_MAX_PORTS + 1;
    HOST_CHECK(MrvlGetHardwareSpec(&Adapter) == STATUS_INVALID_PARAMETER);
}

static VOID TestHardwareSpecHt(VOID)
{
    /* GET_HW_SPEC body the Surface RT 88W8797 returned (W14.68.29.p59), address zeroed. */
    static const UCHAR Surface[MRVL_HW_SPEC_BODY_LENGTH] = {
        0x02, 0x00, 0x10, 0x00, 0x00, 0x00, 0x40, 0x00, 0, 0, 0, 0, 0, 0, 0x30, 0x00,
        0x02, 0x00, 0x1d, 0x44, 0x0e, 0x3b, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0xa3, 0x0f, 0x00, 0x00, 0x33, 0x00, 0x83, 0x25, 0x22, 0x10, 0x00, 0x0e, 0x00, 0x00,
    };

    Reset();
    RespBodyLength = MRVL_HW_SPEC_BODY_LENGTH;
    memset(RespBody, 0, sizeof(RespBody));
    memcpy(RespBody, Surface, sizeof(Surface));
    HOST_CHECK(MrvlGetHardwareSpec(&Adapter) == STATUS_SUCCESS);
    HOST_CHECK(Adapter.FwCapInfo == 0x00000FA3);
    HOST_CHECK(Adapter.Dot11nDevCap == 0x25830033);
    HOST_CHECK(Adapter.DevMcsSupport == 0x22);
    HOST_CHECK(Adapter.MpEndPort == 16);
    HOST_CHECK(Adapter.FwRelease == 0x3b0e441d);

    /* The shortest body still carries the 11n capabilities, which end before the end port. */
    Reset();
    RespBodyLength = MRVL_HW_SPEC_MIN_LENGTH;
    memcpy(RespBody, Surface, sizeof(Surface));
    HOST_CHECK(MrvlGetHardwareSpec(&Adapter) == STATUS_SUCCESS);
    HOST_CHECK(Adapter.FwCapInfo == 0x00000FA3 && Adapter.Dot11nDevCap == 0x25830033 && Adapter.DevMcsSupport == 0x22);
}

static VOID TestSequenceBss(VOID)
{
    UCHAR Body[4] = { 0 };
    ULONG i, Bad = 0, Failed = 0;
    USHORT Prev, Seq;

    /* Bits 8-15 of the sequence field select the firmware BSS (number, then type): every command addresses station BSS 0, past 255 and 4095 commands too. */
    Reset();
    Prev = 0;
    for (i = 0; i < 0x1100; i++)
    {
        Card.RegsReads = Card.PortReads = 0;
        if (MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, 4, NULL, 0, NULL) != STATUS_SUCCESS)
            Failed++;
        Seq = Le16(Adapter.CmdBuffer + 8);
        if ((Seq & 0xFF00) != 0 || Seq == Prev)
            Bad++;
        Prev = Seq;
    }
    HOST_CHECK(Failed == 0);
    HOST_CHECK(Bad == 0);
}

int main(void)
{
    TestExchange();
    TestSequenceBss();
    TestHardwareSpec();
    TestHardwareSpecHt();
    return HOST_CHECK_DONE();
}
