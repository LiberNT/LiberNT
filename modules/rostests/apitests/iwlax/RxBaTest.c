/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Unit tests for iwlax receive BlockAck sessions and A-MPDU reordering
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "IwlaxTest.h"
#include "../../../../drivers/network/dd/iwlax/rxba.c"

#define TEST_BUF_SIZE       256
#define TEST_PAYLOAD_SIZE   16
#define TEST_BAID           3

static const UCHAR TestBssid[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };

static
ULONG
TestBuildQosData(
    _Out_writes_bytes_(TEST_BUF_SIZE) PUCHAR Out,
    _In_ const IWL_ADAPTER *Adapter,
    _In_ UCHAR Tid,
    _In_ USHORT Sn,
    _In_ USHORT Nssn,
    _In_ ULONG Baid,
    _In_ ULONG ReorderFlags,
    _In_ ULONG StatusFlags,
    _In_ UCHAR AmsduInfo,
    _In_ BOOLEAN Amsdu)
{
    PIWL_RX_MPDU_DESC_V1 Desc = (PIWL_RX_MPDU_DESC_V1)Out;
    PUCHAR Frame = Out + sizeof(*Desc);
    ULONG Length = 26 + TEST_PAYLOAD_SIZE;

    RtlZeroMemory(Out, TEST_BUF_SIZE);
    Frame[0] = 0x88;
    Frame[1] = 0x02;
    RtlCopyMemory(Frame + 4, Adapter->PermanentAddress, 6);
    RtlCopyMemory(Frame + 10, TestBssid, 6);
    RtlCopyMemory(Frame + 16, TestBssid, 6);
    Frame[22] = (UCHAR)(Sn << 4);
    Frame[23] = (UCHAR)(Sn >> 4);
    Frame[24] = Tid;
    Frame[26] = 0xAA;
    Frame[27] = 0xAA;
    Frame[28] = 0x03;
    Frame[32] = 0x08;
    Frame[33] = 0x00;
    Frame[26 + TEST_PAYLOAD_SIZE - 2] = (UCHAR)Sn;
    Frame[26 + TEST_PAYLOAD_SIZE - 1] = AmsduInfo;

    Desc->MpduLength = (USHORT)Length;
    Desc->Status = IWL_RX_MPDU_RES_STATUS_CRC_OK | IWL_RX_MPDU_RES_STATUS_OVERRUN_OK | StatusFlags;
    Desc->ReorderData = (Nssn & 0xFFF) | ((ULONG)(Sn & 0xFFF) << 12) | (Baid << 24) | ReorderFlags;
    if (Amsdu)
    {
        Desc->MacFlags2 = IWL_RX_MPDU_MFLG2_AMSDU;
        Desc->AmsduInfo = AmsduInfo;
    }
    return sizeof(*Desc) + Length;
}

static
VOID
TestRx(
    _Inout_ PIWL_ADAPTER Adapter,
    _In_ UCHAR Tid,
    _In_ USHORT Sn,
    _In_ USHORT Nssn,
    _In_ ULONG Baid,
    _In_ ULONG ReorderFlags,
    _In_ ULONG StatusFlags)
{
    UCHAR Buffer[TEST_BUF_SIZE];
    ULONG Length = TestBuildQosData(Buffer, Adapter, Tid, Sn, Nssn, Baid, ReorderFlags, StatusFlags, 0, FALSE);

    TestSetCurrentIrql(DISPATCH_LEVEL);
    IwlRxMpdu(Adapter, Buffer, Length);
    TestSetCurrentIrql(PASSIVE_LEVEL);
}

static
ULONG
TestTakeIndicated(
    _Inout_ PIWL_ADAPTER Adapter,
    _Out_writes_(Max) PUSHORT Sns,
    _In_ ULONG Max)
{
    PNET_BUFFER_LIST List = g_Test.IndicatedRxHead;
    PNET_BUFFER_LIST Nbl;
    ULONG Count = 0;

    for (Nbl = List; Nbl != NULL; Nbl = NET_BUFFER_LIST_NEXT_NBL(Nbl))
    {
        PNET_BUFFER Nb = NET_BUFFER_LIST_FIRST_NB(Nbl);
        PUCHAR Data = MmGetSystemAddressForMdlSafe(NET_BUFFER_CURRENT_MDL(Nb), LowPagePriority);

        if (Count < Max)
            Sns[Count] = Data[NET_BUFFER_DATA_LENGTH(Nb) - 2];
        Count++;
    }
    ok_int((int)g_Test.IndicatedRxCount, (int)Count);
    g_Test.IndicatedRxHead = NULL;
    g_Test.IndicatedRxCount = 0;
    if (List != NULL)
        IwlRxReturnNetBufferLists(Adapter, List);
    return Count;
}

static
VOID
TestSetupAssociated(
    _Out_ PIWL_ADAPTER Adapter)
{
    TestResetHarness(Adapter);
    IwlRxBaInitialize(Adapter);
    Adapter->LinkState = IwlLinkAssociated;
    Adapter->AuthAlgorithm = DOT11_AUTH_ALGO_80211_OPEN;
    RtlCopyMemory(Adapter->Target.Bssid, TestBssid, 6);
}

static
VOID
TestStartSession(
    _Inout_ PIWL_ADAPTER Adapter,
    _In_ ULONG Tid,
    _In_ UCHAR Baid,
    _In_ USHORT Ssn)
{
    PIWL_RX_BA Ba = &Adapter->RxBa[Tid];

    RtlZeroMemory(Ba, sizeof(*Ba));
    Ba->Active = TRUE;
    Ba->Baid = Baid;
    Ba->HeadSn = Ssn;
    Ba->WinSize = IWL_RX_BA_WINDOW;
}

static
VOID
TestReorder(VOID)
{
    static IWL_ADAPTER Adapter;
    USHORT Sns[8];
    UCHAR Buffer[TEST_BUF_SIZE];
    IWL_BAR_FRAME_RELEASE_NOTIF Bar;
    ULONG Length;

    TestSetupAssociated(&Adapter);
    TestStartSession(&Adapter, 0, TEST_BAID, 100);

    TestRx(&Adapter, 0, 100, 101, TEST_BAID, 0, 0);
    ok_int((int)TestTakeIndicated(&Adapter, Sns, 8), 1);
    ok_int(Sns[0], 100);
    ok_int(Adapter.RxBa[0].HeadSn, 101);
    ok(Adapter.RxBa[0].Valid == TRUE, "Expected the session to be valid after its first frame\n");

    Adapter.WorkerEvent.Header.SignalState = 0;
    TestRx(&Adapter, 0, 102, 101, TEST_BAID, 0, 0);
    TestRx(&Adapter, 0, 103, 101, TEST_BAID, 0, 0);
    ok_int((int)TestTakeIndicated(&Adapter, Sns, 8), 0);
    ok_int((int)Adapter.RxBa[0].Stored, 2);
    ok_int((int)Adapter.RxBaStored, 2);
    ok_int((int)Adapter.WorkerEvent.Header.SignalState, 1);
    ok_int((int)IwlRxBaPollMs(&Adapter), IWL_RX_BA_POLL_MS);

    TestRx(&Adapter, 0, 101, 104, TEST_BAID, 0, 0);
    ok_int((int)TestTakeIndicated(&Adapter, Sns, 8), 3);
    ok_int(Sns[0], 101);
    ok_int(Sns[1], 102);
    ok_int(Sns[2], 103);
    ok_int(Adapter.RxBa[0].HeadSn, 104);
    ok_int((int)Adapter.RxBa[0].Stored, 0);
    ok_int((int)Adapter.RxBaStored, 0);
    ok_int((int)IwlRxBaPollMs(&Adapter), IWL_WORKER_PERIOD_MS);

    TestRx(&Adapter, 0, 104, 105, TEST_BAID, 0, IWL_RX_MPDU_RES_STATUS_DUPLICATE);
    TestRx(&Adapter, 0, 90, 104, TEST_BAID, IWL_RX_MPDU_REORDER_BA_OLD_SN, 0);
    ok_int((int)TestTakeIndicated(&Adapter, Sns, 8), 0);
    ok_int(Adapter.RxBa[0].HeadSn, 104);

    TestRx(&Adapter, 0, 50, 51, 5, 0, 0);
    TestRx(&Adapter, 1, 50, 51, TEST_BAID, 0, 0);
    TestRx(&Adapter, 0, 51, 52, IWL_RX_REORDER_DATA_INVALID_BAID, 0, 0);
    ok_int((int)TestTakeIndicated(&Adapter, Sns, 8), 3);
    ok_int(Adapter.RxBa[0].HeadSn, 104);

    TestRx(&Adapter, 0, 106, 104, TEST_BAID, 0, 0);
    ok_int((int)Adapter.RxBa[0].Stored, 1);
    Bar.StaTid = 0 | (IWL_STATION_ID << IWL_BAR_FRAME_RELEASE_STA_SHIFT);
    Bar.BaInfo = 107 | ((ULONG)5 << IWL_BAR_FRAME_RELEASE_BAID_SHIFT);
    TestSetCurrentIrql(DISPATCH_LEVEL);
    IwlRxBaBarRelease(&Adapter, (const UCHAR *)&Bar, sizeof(Bar));
    TestSetCurrentIrql(PASSIVE_LEVEL);
    ok_int((int)TestTakeIndicated(&Adapter, Sns, 8), 0);
    Bar.BaInfo = 107 | ((ULONG)TEST_BAID << IWL_BAR_FRAME_RELEASE_BAID_SHIFT);
    TestSetCurrentIrql(DISPATCH_LEVEL);
    IwlRxBaBarRelease(&Adapter, (const UCHAR *)&Bar, sizeof(Bar) - 1);
    TestSetCurrentIrql(PASSIVE_LEVEL);
    ok_int((int)TestTakeIndicated(&Adapter, Sns, 8), 0);
    TestSetCurrentIrql(DISPATCH_LEVEL);
    IwlRxBaBarRelease(&Adapter, (const UCHAR *)&Bar, sizeof(Bar));
    TestSetCurrentIrql(PASSIVE_LEVEL);
    ok_int((int)TestTakeIndicated(&Adapter, Sns, 8), 1);
    ok_int(Sns[0], 106);
    ok_int(Adapter.RxBa[0].HeadSn, 107);
    ok_int((int)Adapter.RxBa[0].Stored, 0);

    TestSetCurrentIrql(DISPATCH_LEVEL);
    IwlRxBaBarRelease(&Adapter, (const UCHAR *)&Bar, sizeof(Bar));
    Bar.BaInfo = 100 | ((ULONG)TEST_BAID << IWL_BAR_FRAME_RELEASE_BAID_SHIFT);
    IwlRxBaBarRelease(&Adapter, (const UCHAR *)&Bar, sizeof(Bar));
    TestSetCurrentIrql(PASSIVE_LEVEL);
    ok_int(Adapter.RxBa[0].HeadSn, 107);

    TestRx(&Adapter, 0, 109, 107, TEST_BAID, 0, 0);
    TestRx(&Adapter, 0, 111, 107, TEST_BAID, 0, 0);
    ok_int((int)Adapter.RxBa[0].Stored, 2);
    g_Test.InterruptTime += (IWL_RX_BA_FLUSH_MS - 1) * 10000ULL;
    IwlRxBaWork(&Adapter);
    ok_int((int)TestTakeIndicated(&Adapter, Sns, 8), 0);
    g_Test.InterruptTime += 10000ULL;
    IwlRxBaWork(&Adapter);
    ok_int((int)TestTakeIndicated(&Adapter, Sns, 8), 2);
    ok_int(Sns[0], 109);
    ok_int(Sns[1], 111);
    ok_int(Adapter.RxBa[0].HeadSn, 112);
    ok_int((int)Adapter.RxBaStored, 0);
    TestRx(&Adapter, 0, 108, 112, TEST_BAID, IWL_RX_MPDU_REORDER_BA_OLD_SN, 0);
    ok_int((int)TestTakeIndicated(&Adapter, Sns, 8), 0);

    TestRx(&Adapter, 0, 114, 112, TEST_BAID, 0, 0);
    TestRx(&Adapter, 0, 114, 112, TEST_BAID, 0, 0);
    TestRx(&Adapter, 0, 114 + IWL_RX_BA_WINDOW, 112, TEST_BAID, 0, 0);
    ok_int((int)Adapter.RxBa[0].Stored, 1);

    Length = TestBuildQosData(Buffer, &Adapter, 0, 113, 112, TEST_BAID, 0, 0, 0, TRUE);
    TestSetCurrentIrql(DISPATCH_LEVEL);
    IwlRxMpdu(&Adapter, Buffer, Length);
    TestSetCurrentIrql(PASSIVE_LEVEL);
    ok_int((int)Adapter.RxBa[0].Stored, 2);
    ok_int((int)TestTakeIndicated(&Adapter, Sns, 8), 0);
    Length = TestBuildQosData(Buffer, &Adapter, 0, 113, 115, TEST_BAID, 0, 0, 1 | IWL_RX_MPDU_AMSDU_LAST_SUBFRAME, TRUE);
    TestSetCurrentIrql(DISPATCH_LEVEL);
    IwlRxMpdu(&Adapter, Buffer, Length);
    TestSetCurrentIrql(PASSIVE_LEVEL);
    ok_int((int)Adapter.RxBa[0].Stored, 0);
    ok_int(Adapter.RxBa[0].HeadSn, 115);
    ok_int((int)TestTakeIndicated(&Adapter, Sns, 8), 3);
    ok_int(Sns[0], 113);
    ok_int(Sns[1], 113);
    ok_int(Sns[2], 114);

    TestRx(&Adapter, 0, 117, 115, TEST_BAID, 0, 0);
    TestRx(&Adapter, 0, 118, 115, TEST_BAID, 0, 0);
    ok_int((int)Adapter.RxBaStored, 2);
    IwlRxBaStopAll(&Adapter, FALSE);
    ok_int((int)Adapter.RxBaStored, 0);
    ok(Adapter.RxBa[0].Active == FALSE, "Expected the session to stop\n");
    ok_int((int)g_Test.CmdCount, 0);
    TestRx(&Adapter, 0, 119, 115, TEST_BAID, 0, 0);
    ok_int((int)TestTakeIndicated(&Adapter, Sns, 8), 1);

    TestStartSession(&Adapter, 2, 7, 10);
    TestRx(&Adapter, 2, 5, 6, 7, IWL_RX_MPDU_REORDER_BA_OLD_SN, 0);
    ok_int((int)TestTakeIndicated(&Adapter, Sns, 8), 1);
    ok(Adapter.RxBa[2].Valid == FALSE, "Expected an old frame not to validate the session\n");
    IwlRxBaStopAll(&Adapter, FALSE);
}

static ULONG TestBaidResponse;
static ULONG TestBaidReturned;

static
NTSTATUS
TestBaidHandler(
    _In_ PIWL_ADAPTER Adapter,
    _In_ UCHAR Group,
    _In_ UCHAR Command,
    _In_ UCHAR Version,
    _In_reads_bytes_opt_(Length) const VOID *Data,
    _In_ USHORT Length,
    _Out_writes_bytes_opt_(ResponseLength) PVOID Response,
    _In_ ULONG ResponseLength,
    _Out_opt_ PULONG ReturnedLength)
{
    UNREFERENCED_PARAMETER(Adapter);
    UNREFERENCED_PARAMETER(Group);
    UNREFERENCED_PARAMETER(Command);
    UNREFERENCED_PARAMETER(Version);
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(Length);

    if (Response != NULL && ResponseLength >= sizeof(ULONG))
        *(PULONG)Response = TestBaidResponse;
    if (ReturnedLength != NULL)
        *ReturnedLength = TestBaidReturned;
    return STATUS_SUCCESS;
}

static
VOID
TestAllocateTx(
    _Inout_ PIWL_ADAPTER Adapter)
{
    ULONG Slot;

    ok_ntstatus(IwlAllocateDma(Adapter, IWL_DATA_QUEUE_SIZE * sizeof(IWL_TFH_TFD), &Adapter->DataTfds), STATUS_SUCCESS);
    ok_ntstatus(IwlAllocateDma(Adapter, IWL_TFD_QUEUE_BC_SIZE * sizeof(USHORT), &Adapter->DataByteCounts), STATUS_SUCCESS);
    ok_ntstatus(IwlAllocateDma(Adapter, IWL_DATA_QUEUE_SIZE * IWL_FIRST_TB_STRIDE, &Adapter->DataFirstTbs), STATUS_SUCCESS);
    for (Slot = 0; Slot < IWL_DATA_QUEUE_SIZE; Slot++)
        ok_ntstatus(IwlAllocateDma(Adapter, IWL_TX_SLOT_SIZE, &Adapter->DataBuffers[Slot]), STATUS_SUCCESS);
    ok_ntstatus(IwlTxEnableQueue(Adapter, 1, 0), STATUS_SUCCESS);
    g_Test.CmdCount = 0;
}

static
VOID
TestFreeTx(
    _Inout_ PIWL_ADAPTER Adapter)
{
    ULONG Slot;

    for (Slot = 0; Slot < IWL_DATA_QUEUE_SIZE; Slot++)
        IwlFreeDma(Adapter, &Adapter->DataBuffers[Slot]);
    IwlFreeDma(Adapter, &Adapter->DataFirstTbs);
    IwlFreeDma(Adapter, &Adapter->DataByteCounts);
    IwlFreeDma(Adapter, &Adapter->DataTfds);
}

static
const UCHAR *
TestSentFrame(
    _In_ const IWL_ADAPTER *Adapter,
    _In_ ULONG Index)
{
    return (const UCHAR *)Adapter->DataBuffers[Index].Va + IWL_TX_HEADROOM;
}

static
VOID
TestCheckResponse(
    _In_ const IWL_ADAPTER *Adapter,
    _In_ ULONG Index,
    _In_ UCHAR Dialog,
    _In_ USHORT Status,
    _In_ USHORT Parameters,
    _In_ USHORT Timeout)
{
    const UCHAR *Sent = TestSentFrame(Adapter, Index);

    ok_int(Sent[0], 0xD0);
    ok(RtlEqualMemory(Sent + 4, TestBssid, 6), "ADDBA response not addressed to the AP\n");
    ok(RtlEqualMemory(Sent + 10, Adapter->PermanentAddress, 6), "ADDBA response has the wrong source\n");
    ok_int(Sent[24], 3);
    ok_int(Sent[25], 1);
    ok_int(Sent[26], Dialog);
    ok_int(Sent[27] | (Sent[28] << 8), Status);
    ok_int(Sent[29] | (Sent[30] << 8), Parameters);
    ok_int(Sent[31] | (Sent[32] << 8), Timeout);
}

static
VOID
TestSessions(VOID)
{
    static IWL_ADAPTER Adapter;
    const IWL_RX_BAID_CFG_CMD *Baid;
    const IWL_ADD_STA_CMD *Sta;

    TestSetupAssociated(&Adapter);
    TestAllocateTx(&Adapter);
    Adapter.Firmware.Capabilities[IWL_UCODE_TLV_CAPA_BAID_ML_SUPPORT / 32] |= 1UL << (IWL_UCODE_TLV_CAPA_BAID_ML_SUPPORT % 32);
    Adapter.Firmware.CmdVersions[0].Command = IWL_RX_BAID_ALLOCATION_CONFIG_CMD;
    Adapter.Firmware.CmdVersions[0].Group = IWL_DATA_PATH_GROUP;
    Adapter.Firmware.CmdVersions[0].CommandVersion = 2;
    Adapter.Firmware.CmdVersionCount = 1;
    g_Test.CmdHandler = TestBaidHandler;
    TestBaidResponse = TEST_BAID;
    TestBaidReturned = sizeof(ULONG);

    Adapter.AddbaRequest[5].Dialog = 0x5A;
    Adapter.AddbaRequest[5].Parameters = 0x1017;
    Adapter.AddbaRequest[5].Timeout = 0x1234;
    Adapter.AddbaRequest[5].Ssn = 0x123;
    Adapter.AddbaStartMask = 1UL << 5;
    IwlRxBaWork(&Adapter);
    ok_int((int)Adapter.AddbaStartMask, 0);
    ok_int((int)g_Test.CmdCount, 1);
    ok_int(g_Test.Cmds[0].Group, IWL_DATA_PATH_GROUP);
    ok_int(g_Test.Cmds[0].Command, IWL_RX_BAID_ALLOCATION_CONFIG_CMD);
    ok_int(g_Test.Cmds[0].Length, 16);
    Baid = (const IWL_RX_BAID_CFG_CMD *)g_Test.Cmds[0].Data;
    ok_int((int)Baid->Action, IWL_RX_BAID_ACTION_ADD);
    ok_int((int)Baid->u.Alloc.StaIdMask, 1);
    ok_int(Baid->u.Alloc.Tid, 5);
    ok_int(Baid->u.Alloc.Ssn, 0x123);
    ok_int(Baid->u.Alloc.WinSize, 64);
    ok(Adapter.RxBa[5].Active == TRUE, "Expected TID 5 to be active\n");
    ok_int(Adapter.RxBa[5].Baid, TEST_BAID);
    ok_int(Adapter.RxBa[5].HeadSn, 0x123);
    ok_int(Adapter.RxBa[5].WinSize, 64);
    ok_int((int)Adapter.TxInFlight, 1);
    TestCheckResponse(&Adapter, 0, 0x5A, 0, 0x1016, 0x1234);

    Adapter.AddbaStopMask = 1UL << 5;
    IwlRxBaWork(&Adapter);
    ok_int((int)g_Test.CmdCount, 2);
    Baid = (const IWL_RX_BAID_CFG_CMD *)g_Test.Cmds[1].Data;
    ok_int((int)Baid->Action, IWL_RX_BAID_ACTION_REMOVE);
    ok_int((int)Baid->u.Remove.StaIdMask, 1);
    ok_int((int)Baid->u.Remove.Tid, 5);
    ok(Adapter.RxBa[5].Active == FALSE, "Expected TID 5 to stop\n");
    ok_int((int)Adapter.TxInFlight, 1);

    Adapter.Firmware.CmdVersions[0].CommandVersion = 1;
    Adapter.AddbaRequest[2].Dialog = 0x11;
    Adapter.AddbaRequest[2].Parameters = 0x080A;
    Adapter.AddbaRequest[2].Ssn = 7;
    Adapter.AddbaStartMask = 1UL << 2;
    IwlRxBaWork(&Adapter);
    ok_int(((const IWL_RX_BAID_CFG_CMD *)g_Test.Cmds[2].Data)->u.Alloc.WinSize, 32);
    ok_int(Adapter.RxBa[2].WinSize, 32);
    TestCheckResponse(&Adapter, 1, 0x11, 0, 0x080A, 0);
    IwlRxBaStopAll(&Adapter, TRUE);
    ok_int((int)g_Test.CmdCount, 4);
    ok_int((int)((const IWL_RX_BAID_CFG_CMD *)g_Test.Cmds[3].Data)->Action, IWL_RX_BAID_ACTION_REMOVE);
    ok_int((int)((const IWL_RX_BAID_CFG_CMD *)g_Test.Cmds[3].Data)->u.RemoveV1.Baid, TEST_BAID);

    Adapter.AddbaRequest[2].Parameters = 0x000A;
    Adapter.AddbaStartMask = 1UL << 2;
    TestBaidResponse = IWL_RX_BA_MAX_BAID;
    IwlRxBaWork(&Adapter);
    ok(Adapter.RxBa[2].Active == FALSE, "Expected an out-of-range BAID to be refused\n");
    TestCheckResponse(&Adapter, 2, 0x11, 37, 0x000A, 0);
    TestBaidResponse = TEST_BAID;
    TestBaidReturned = 0;
    Adapter.AddbaStartMask = 1UL << 2;
    IwlRxBaWork(&Adapter);
    ok(Adapter.RxBa[2].Active == FALSE, "Expected a short response to be refused\n");
    TestCheckResponse(&Adapter, 3, 0x11, 37, 0x000A, 0);
    TestBaidReturned = sizeof(ULONG);

    TestStartSession(&Adapter, 1, TEST_BAID, 0);
    g_Test.CmdCount = 0;
    Adapter.AddbaStartMask = 1UL << 2;
    IwlRxBaWork(&Adapter);
    ok(Adapter.RxBa[2].Active == FALSE, "Expected a BAID held by TID 1 to be refused\n");
    ok_int((int)g_Test.CmdCount, 2);
    ok_int((int)((const IWL_RX_BAID_CFG_CMD *)g_Test.Cmds[1].Data)->Action, IWL_RX_BAID_ACTION_REMOVE);
    TestCheckResponse(&Adapter, 4, 0x11, 37, 0x000A, 0);
    IwlRxBaStopAll(&Adapter, FALSE);

    Adapter.Firmware.Capabilities[IWL_UCODE_TLV_CAPA_BAID_ML_SUPPORT / 32] = 0;
    TestBaidResponse = IWL_ADD_STA_BAID_VALID_MASK | (4 << IWL_ADD_STA_BAID_SHIFT) | IWL_ADD_STA_SUCCESS;
    g_Test.CmdCount = 0;
    Adapter.AddbaRequest[6].Dialog = 0x22;
    Adapter.AddbaRequest[6].Parameters = 0x101A;
    Adapter.AddbaRequest[6].Ssn = 0xFFF;
    Adapter.AddbaStartMask = 1UL << 6;
    IwlRxBaWork(&Adapter);
    ok_int((int)g_Test.CmdCount, 1);
    ok_int(g_Test.Cmds[0].Group, IWL_LONG_GROUP);
    ok_int(g_Test.Cmds[0].Command, IWL_ADD_STA);
    Sta = (const IWL_ADD_STA_CMD *)g_Test.Cmds[0].Data;
    ok_int(Sta->AddModify, IWL_STA_MODE_MODIFY);
    ok_int(Sta->StaId, IWL_STATION_ID);
    ok_int(Sta->ModifyMask, IWL_STA_MODIFY_ADD_BA_TID);
    ok_int(Sta->AddImmediateBaTid, 6);
    ok_int(Sta->AddImmediateBaSsn, 0xFFF);
    ok_int(Sta->RxBaWindow, 64);
    ok_int(Adapter.RxBa[6].Baid, 4);
    TestCheckResponse(&Adapter, 5, 0x22, 0, 0x101A, 0);
    Adapter.AddbaStopMask = 1UL << 6;
    IwlRxBaWork(&Adapter);
    Sta = (const IWL_ADD_STA_CMD *)g_Test.Cmds[1].Data;
    ok_int(Sta->ModifyMask, IWL_STA_MODIFY_REMOVE_BA_TID);
    ok_int(Sta->RemoveImmediateBaTid, 6);

    TestBaidResponse = 4 << IWL_ADD_STA_BAID_SHIFT | IWL_ADD_STA_SUCCESS;
    Adapter.AddbaStartMask = 1UL << 6;
    IwlRxBaWork(&Adapter);
    ok(Adapter.RxBa[6].Active == FALSE, "Expected a station reply without a BAID to be refused\n");
    TestCheckResponse(&Adapter, 6, 0x22, 37, 0x101A, 0);

    g_Test.CmdCount = 0;
    Adapter.LinkState = IwlLinkAssociating;
    Adapter.AddbaStartMask = 1UL << 6;
    IwlRxBaWork(&Adapter);
    ok_int((int)g_Test.CmdCount, 0);
    ok_int((int)Adapter.TxInFlight, 7);
    ok_int((int)Adapter.AddbaStartMask, 0);

    g_Test.CmdHandler = NULL;
    TestFreeTx(&Adapter);
}

START_TEST(RxBa)
{
    ok_int((int)IwlRxBaSnLess(10, 11), TRUE);
    ok_int((int)IwlRxBaSnLess(11, 10), FALSE);
    ok_int((int)IwlRxBaSnLess(10, 10), FALSE);
    ok_int((int)IwlRxBaSnLess(0xFFF, 0), TRUE);
    ok_int((int)IwlRxBaSnLess(0, 0xFFF), FALSE);

    TestReorder();
    TestSessions();
}
