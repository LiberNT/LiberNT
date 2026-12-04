/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Unit tests for iwlax RX buffer framing and command completion
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "IwlaxTest.h"

#define IwlRead32               Real_IwlRead32
#define IwlWrite32              Real_IwlWrite32
#define IwlAllocateDma          Real_IwlAllocateDma
#define IwlFreeDma              Real_IwlFreeDma
#define IwlTransOpen            Real_IwlTransOpen
#define IwlTransClose           Real_IwlTransClose
#define IwlTransStartHardware   Real_IwlTransStartHardware
#define IwlTransStartFirmware   Real_IwlTransStartFirmware
#define IwlTransStopDevice      Real_IwlTransStopDevice
#define IwlTransFirmwareAlive   Real_IwlTransFirmwareAlive
#define IwlTransSendCommand     Real_IwlTransSendCommand
#define IwlArmNotification      Real_IwlArmNotification
#define IwlWaitNotification     Real_IwlWaitNotification

#include "../../../../drivers/network/dd/iwlax/trans.c"

static
ULONG
PutRxPacket(
    _Out_writes_bytes_(IWL_RX_BUFFER_SIZE) PUCHAR Base,
    _In_ ULONG Offset,
    _In_ UCHAR Group,
    _In_ UCHAR Command,
    _In_ USHORT Sequence,
    _In_ ULONG BodyLength,
    _In_ UCHAR FillByte)
{
    PIWL_RX_PACKET Pkt = (PIWL_RX_PACKET)(Base + Offset);
    ULONG FrameSize = sizeof(IWL_CMD_HEADER) + BodyLength;

    Pkt->LengthAndFlags = FrameSize;
    Pkt->Header.Group = Group;
    Pkt->Header.Command = Command;
    Pkt->Header.Sequence = Sequence;
    if (BodyLength != 0)
        RtlFillMemory(Pkt->Data, BodyLength, FillByte);

    return Offset + ALIGN_UP_BY(sizeof(ULONG) + FrameSize, FH_RSCSR_FRAME_ALIGN);
}

static
VOID
MarkRxEnd(
    _Out_writes_bytes_(IWL_RX_BUFFER_SIZE) PUCHAR Base,
    _In_ ULONG Offset)
{
    if (Offset + sizeof(ULONG) <= IWL_RX_BUFFER_SIZE)
        *(PULONG)(Base + Offset) = FH_RSCSR_FRAME_INVALID;
}

START_TEST(RxTrans)
{
    static IWL_ADAPTER Adapter;
    UCHAR RbMem[IWL_RX_BUFFER_SIZE];
    IWL_DMA Buffer;
    ULONG Offset;

    Buffer.Va = RbMem;
    Buffer.Pa.QuadPart = 0x100000;
    Buffer.Length = sizeof(RbMem);

    TestResetHarness(&Adapter);
    TestSetCurrentIrql(DISPATCH_LEVEL);
    RtlFillMemory(RbMem, sizeof(RbMem), 0xAA);

    Offset = 0;
    Offset = PutRxPacket(RbMem, Offset, IWL_LONG_GROUP, IWL_SCAN_COMPLETE_UMAC,
                         SEQ_RX_FRAME | 1, 56, 0x11);
    ok_int((int)Offset, 64);

    Offset = PutRxPacket(RbMem, Offset, IWL_LONG_GROUP, IWL_SCAN_COMPLETE_UMAC,
                         SEQ_RX_FRAME | 2, 57, 0x22);
    ok_int((int)Offset, 192);
    *(PULONG)(RbMem + 128) = 0x00001409;

    Offset = PutRxPacket(RbMem, Offset, IWL_LEGACY_GROUP, IWL_REPLY_RX_MPDU_CMD,
                         SEQ_RX_FRAME | 3, 60, 0x33);
    ok_int((int)Offset, 320);
    *(PULONG)(RbMem + 256) = 0x00001409;

    Offset = PutRxPacket(RbMem, Offset, IWL_LEGACY_GROUP, IWL_REPLY_RX_MPDU_CMD,
                         SEQ_RX_FRAME | 4, 124, 0x44);
    ok_int((int)Offset, 512);
    *(PULONG)(RbMem + 448) = 0x00001409;

    MarkRxEnd(RbMem, Offset);

    IwlRxHandleBuffer(&Adapter, &Buffer);
    ok_int((int)g_Test.RxNotifCount, 4);
    ok_int(g_Test.LastNotifGroup, IWL_LEGACY_GROUP);
    ok_int(g_Test.LastNotifCommand, IWL_REPLY_RX_MPDU_CMD);
    ok_int((int)g_Test.LastNotifLength, 124);

    TestResetHarness(&Adapter);
    TestSetCurrentIrql(DISPATCH_LEVEL);
    RtlFillMemory(RbMem, sizeof(RbMem), 0);

    Adapter.CmdPending = TRUE;
    Adapter.CmdPendingSequence = QUEUE_TO_SEQ(IWL_CMD_QUEUE_ID) | INDEX_TO_SEQ(5);
    Adapter.CmdReadPtr = 5;

    Offset = 0;
    Offset = PutRxPacket(RbMem, Offset, IWL_LEGACY_GROUP, IWL_TX_CMD,
                         Adapter.CmdPendingSequence, 16, 0x55);
    Offset = PutRxPacket(RbMem, Offset, IWL_LEGACY_GROUP, IWL_REPLY_RX_MPDU_CMD,
                         Adapter.CmdPendingSequence, 24, 0x66);
    MarkRxEnd(RbMem, Offset);

    IwlRxHandleBuffer(&Adapter, &Buffer);
    ok(Adapter.CmdPending == TRUE, "TX_CMD or RX_MPDU stole CmdPending\n");
    ok_int((int)Adapter.CmdReadPtr, 5);

    Offset = 0;
    Offset = PutRxPacket(RbMem, Offset, IWL_LEGACY_GROUP, IWL_MAC_PM_POWER_TABLE,
                         Adapter.CmdPendingSequence, 8, 0x7E);
    MarkRxEnd(RbMem, Offset);

    IwlRxHandleBuffer(&Adapter, &Buffer);
    ok(Adapter.CmdPending == FALSE, "Expected command response to complete CmdPending\n");
    ok_int((int)Adapter.CmdReadPtr, 6);
    ok_int((int)Adapter.CmdResponseLength, 8);
    ok_int(Adapter.CmdResponse[0], 0x7E);
    ok(Adapter.CmdEvent.Header.SignalState != 0, "Expected CmdEvent signaled\n");

    TestResetHarness(&Adapter);
    TestSetCurrentIrql(DISPATCH_LEVEL);
    RtlZeroMemory(RbMem, sizeof(RbMem));
    Adapter.SessionWait.Group = IWL_MAC_CONF_GROUP;
    Adapter.SessionWait.Command = IWL_SESSION_PROTECTION_NOTIF;
    Adapter.SessionWait.Armed = TRUE;

    Offset = PutRxPacket(RbMem, 0, IWL_MAC_CONF_GROUP, IWL_SESSION_PROTECTION_NOTIF,
                         SEQ_RX_FRAME | 9, 12, 0x3C);
    *(PULONG)(RbMem + Offset) = 0x00001409;

    IwlRxHandleBuffer(&Adapter, &Buffer);
    ok_int((int)g_Test.RxNotifCount, 1);
    ok(Adapter.SessionWait.Received == TRUE, "SessionWait was not completed\n");
    ok_int((int)Adapter.SessionWait.Length, 12);
    ok_int(Adapter.SessionWait.Data[0], 0x3C);

    TestResetHarness(&Adapter);
    TestSetCurrentIrql(DISPATCH_LEVEL);
    RtlFillMemory(RbMem, sizeof(RbMem), 0xFF);
    Adapter.InitCompleteWait.Group = IWL_LEGACY_GROUP;
    Adapter.InitCompleteWait.Command = IWL_INIT_COMPLETE_NOTIF;
    Adapter.InitCompleteWait.Armed = TRUE;
    {
        ULONG Pos;

        for (Pos = 0; Pos < 4032; Pos += FH_RSCSR_FRAME_ALIGN)
            PutRxPacket(RbMem, Pos, IWL_SYSTEM_GROUP, 0xFE, SEQ_RX_FRAME | 1, 0, 0);
        PutRxPacket(RbMem, 4032, IWL_LEGACY_GROUP, IWL_INIT_COMPLETE_NOTIF, SEQ_RX_FRAME | 10, 56, 0xAB);
    }
    Buffer.Va = RbMem;
    IwlRxHandleBuffer(&Adapter, &Buffer);
    ok(Adapter.InitCompleteWait.Received == TRUE, "Exact end-of-RB notification at offset 4032..4096 failed\n");
    ok_int((int)Adapter.InitCompleteWait.Length, 56);
    TestSetCurrentIrql(PASSIVE_LEVEL);

    {
        ULONG Regs[0x800];
        PIWL_RB_STATUS RbStatus;
        PULONG UsedRing;
        ULONG CmdPayload = 0x12345678;

        TestResetHarness(&Adapter);
        RtlZeroMemory(Regs, sizeof(Regs));
        Adapter.Regs = (volatile UCHAR *)Regs;
        Adapter.RegsLength = sizeof(Regs);

        ok_ntstatus(IwlRxInit(&Adapter), STATUS_SUCCESS);
        RbStatus = Adapter.RxStatus.Va;
        UsedRing = Adapter.RxUsed.Va;
        RtlZeroMemory(Adapter.RxBuffers[0].Va, IWL_RX_BUFFER_SIZE);
        Offset = PutRxPacket(Adapter.RxBuffers[0].Va, 0, IWL_LEGACY_GROUP, IWL_SCAN_COMPLETE_UMAC,
                             SEQ_RX_FRAME | 1, 16, 0x21);
        MarkRxEnd(Adapter.RxBuffers[0].Va, Offset);
        UsedRing[0] = 1;
        RbStatus->ClosedRbNumber = 1;

        TestSetCurrentIrql(DISPATCH_LEVEL);
        IwlRxProcess(&Adapter);
        ok_int((int)Adapter.RxRead, 1);
        ok_int((int)g_Test.RxNotifCount, 1);
        ok_int((int)Adapter.ErrorCauses, 0);

        UsedRing[1] = 0;
        RbStatus->ClosedRbNumber = 2;
        IwlRxProcess(&Adapter);
        ok((Adapter.ErrorCauses & CSR_INT_BIT_HW_ERR) != 0, "Invalid Vid 0 should flag HW_ERR\n");
        TestSetCurrentIrql(PASSIVE_LEVEL);
        IwlRxFreeRings(&Adapter);

        TestResetHarness(&Adapter);
        RtlZeroMemory(Regs, sizeof(Regs));
        Adapter.Regs = (volatile UCHAR *)Regs;
        Adapter.RegsLength = sizeof(Regs);
        ok_ntstatus(IwlTxInit(&Adapter), STATUS_SUCCESS);

        ok_ntstatus(Real_IwlTransSendCommand(&Adapter, IWL_LONG_GROUP, IWL_BT_CONFIG, 0,
                                             &CmdPayload, sizeof(CmdPayload), NULL, 0, NULL),
                    STATUS_INVALID_PARAMETER);

        Adapter.FirmwareStarted = TRUE;
        ok_ntstatus(Real_IwlTransSendCommand(&Adapter, IWL_LONG_GROUP, IWL_BT_CONFIG, 0,
                                             &CmdPayload, sizeof(CmdPayload), NULL, 0, NULL),
                    STATUS_IO_TIMEOUT);
        ok((Adapter.ErrorCauses & CSR_INT_BIT_SW_ERR) != 0, "Command timeout should set SW_ERR\n");
        ok(Adapter.CmdSerialize.Header.SignalState != 0, "CmdSerialize must be re-signaled on timeout\n");

        ok_ntstatus(Real_IwlTransSendCommand(&Adapter, IWL_LONG_GROUP, IWL_BT_CONFIG, 0,
                                             &CmdPayload, sizeof(CmdPayload), NULL, 0, NULL),
                    STATUS_DEVICE_HARDWARE_ERROR);
        IwlTxFreeRings(&Adapter);
    }

    {
        UCHAR SecBytes[16] = { 1, 2, 3, 4 };

        TestResetHarness(&Adapter);
        Adapter.Firmware.SectionCount = 2;
        Adapter.Firmware.Sections[0].Offset = 0x1000;
        Adapter.Firmware.Sections[0].Data = SecBytes;
        Adapter.Firmware.Sections[0].Length = 4;
        Adapter.Firmware.Sections[1].Offset = 0x2000;
        Adapter.Firmware.Sections[1].Data = SecBytes;
        Adapter.Firmware.Sections[1].Length = 4;
        ok_ntstatus(IwlContextInfoInit(&Adapter), STATUS_INVALID_IMAGE_FORMAT);
        IwlFreeFirmwareDma(&Adapter);

        Adapter.Firmware.SectionCount = 3;
        Adapter.Firmware.Sections[0].Offset = 0x1000;
        Adapter.Firmware.Sections[0].Data = SecBytes;
        Adapter.Firmware.Sections[0].Length = 0;
        Adapter.Firmware.Sections[1].Offset = IWL_CPU1_CPU2_SEPARATOR_SECTION;
        Adapter.Firmware.Sections[1].Data = SecBytes;
        Adapter.Firmware.Sections[1].Length = 4;
        Adapter.Firmware.Sections[2].Offset = 0x2000;
        Adapter.Firmware.Sections[2].Data = SecBytes;
        Adapter.Firmware.Sections[2].Length = 4;
        ok_ntstatus(IwlContextInfoInit(&Adapter), STATUS_INVALID_IMAGE_FORMAT);
        IwlFreeFirmwareDma(&Adapter);

        Adapter.Firmware.SectionCount = 5;
        Adapter.Firmware.Sections[0].Offset = 0x1000;
        Adapter.Firmware.Sections[0].Data = SecBytes;
        Adapter.Firmware.Sections[0].Length = 4;
        Adapter.Firmware.Sections[1].Offset = IWL_CPU1_CPU2_SEPARATOR_SECTION;
        Adapter.Firmware.Sections[1].Data = SecBytes;
        Adapter.Firmware.Sections[1].Length = 4;
        Adapter.Firmware.Sections[2].Offset = 0x2000;
        Adapter.Firmware.Sections[2].Data = SecBytes;
        Adapter.Firmware.Sections[2].Length = 4;
        Adapter.Firmware.Sections[3].Offset = IWL_PAGING_SEPARATOR_SECTION;
        Adapter.Firmware.Sections[3].Data = SecBytes;
        Adapter.Firmware.Sections[3].Length = 4;
        Adapter.Firmware.Sections[4].Offset = 0x3000;
        Adapter.Firmware.Sections[4].Data = SecBytes;
        Adapter.Firmware.Sections[4].Length = 4;
        ok_ntstatus(IwlContextInfoInit(&Adapter), STATUS_SUCCESS);
        ok_int((int)Adapter.SectionDmaCount, 3);
        IwlFreeFirmwareDma(&Adapter);
    }
}
