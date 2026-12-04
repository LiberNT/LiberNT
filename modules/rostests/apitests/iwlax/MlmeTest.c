/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Unit tests for iwlax association IE builders, BSS selection and RX MPDU security
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "IwlaxTest.h"
#include "../../../../drivers/network/dd/iwlax/mlme.c"

static
ULONG
BuildRxDataNotification(
    _Out_writes_bytes_(256) PUCHAR Out,
    _In_reads_bytes_(6) const UCHAR *Receiver,
    _In_reads_bytes_(6) const UCHAR *Bssid,
    _In_ BOOLEAN Qos,
    _In_ UCHAR Tid,
    _In_ BOOLEAN Amsdu,
    _In_ UCHAR SubframeIdx,
    _In_ BOOLEAN Pad2B,
    _In_ BOOLEAN Protected,
    _In_ UCHAR KeyId,
    _In_ ULONGLONG Pn,
    _In_ ULONG SecStatus,
    _In_ USHORT SeqNum,
    _In_ BOOLEAN Retry,
    _In_reads_bytes_(PayloadLen) const UCHAR *Payload,
    _In_ ULONG PayloadLen)
{
    PIWL_RX_MPDU_DESC_V1 Desc = (PIWL_RX_MPDU_DESC_V1)Out;
    PUCHAR Frame = Out + sizeof(*Desc);
    ULONG Pos = 0;
    USHORT SeqCtrl = (USHORT)((SeqNum << 4) & 0xFFF0);

    RtlZeroMemory(Out, 256);
    Frame[0] = IWL_DOT11_FC0_TYPE_DATA | (Qos ? IWL_DOT11_FC0_QOS_SUBTYPE : 0);
    Frame[1] = IWL_DOT11_FC1_FROMDS |
               (Protected ? IWL_DOT11_FC1_PROTECTED : 0) |
               (Retry ? IWL_DOT11_FC1_RETRY : 0);
    RtlCopyMemory(Frame + 4, Receiver, 6);
    RtlCopyMemory(Frame + 10, Bssid, 6);
    RtlCopyMemory(Frame + 16, Bssid, 6);
    Frame[22] = (UCHAR)(SeqCtrl & 0xFF);
    Frame[23] = (UCHAR)(SeqCtrl >> 8);
    Pos = 24;

    if (Qos)
    {
        Frame[Pos++] = (Tid & 0x0F) | (Amsdu ? IWL_DOT11_QOS_AMSDU : 0);
        Frame[Pos++] = 0;
    }

    if (Amsdu)
    {
        Desc->MacFlags2 |= IWL_RX_MPDU_MFLG2_AMSDU;
        Desc->AmsduInfo = SubframeIdx & IWL_RX_MPDU_AMSDU_SUBFRAME_IDX_MASK;
    }

    if (Protected)
    {
        Frame[Pos++] = (UCHAR)(Pn & 0xFF);
        Frame[Pos++] = (UCHAR)((Pn >> 8) & 0xFF);
        Frame[Pos++] = 0;
        Frame[Pos++] = (UCHAR)(0x20 | ((KeyId & 0x03) << 6));
        Frame[Pos++] = (UCHAR)((Pn >> 16) & 0xFF);
        Frame[Pos++] = (UCHAR)((Pn >> 24) & 0xFF);
        Frame[Pos++] = (UCHAR)((Pn >> 32) & 0xFF);
        Frame[Pos++] = (UCHAR)((Pn >> 40) & 0xFF);
    }

    if (Pad2B)
    {
        Desc->MacFlags2 |= IWL_RX_MPDU_MFLG2_PAD;
        Frame[Pos++] = 0xDE;
        Frame[Pos++] = 0xAD;
    }

    RtlCopyMemory(Frame + Pos, Payload, PayloadLen);
    Pos += PayloadLen;

    Desc->MpduLength = (USHORT)Pos;
    Desc->EnergyA = 55;
    Desc->Status = IWL_RX_MPDU_RES_STATUS_CRC_OK | IWL_RX_MPDU_RES_STATUS_OVERRUN_OK | SecStatus;
    return sizeof(*Desc) + Pos;
}

static
VOID
DrainIndicatedRx(
    _In_ PIWL_ADAPTER Adapter)
{
    if (g_Test.IndicatedRxHead != NULL)
    {
        PNET_BUFFER_LIST List = g_Test.IndicatedRxHead;

        g_Test.IndicatedRxHead = NULL;
        g_Test.IndicatedRxCount = 0;
        IwlRxReturnNetBufferLists(Adapter, List);
    }
}

START_TEST(Mlme)
{
    static IWL_ADAPTER Adapter;
    static const UCHAR ApBssid[6] = { 0xF0, 0xED, 0xB8, 0x4E, 0xB6, 0x39 };
    static const UCHAR McastAddr[6] = { 0x01, 0x00, 0x5E, 0x00, 0x00, 0xFB };
    static const UCHAR ApRateIes[] =
    {
        1, 8, 0x82, 0x84, 0x8B, 0x96, 0x8C, 0x12, 0x98, 0x24,
        50, 5, 0xB0, 0x48, 0x60, 0x6C, 0xFF
    };
    static const UCHAR SampleSnapData[12] =
    {
        0xAA, 0xAA, 0x03, 0x00, 0x00, 0x00, 0x08, 0x00, 0x45, 0x00, 0x00, 0x28
    };
    static const UCHAR SampleEapol[12] =
    {
        0xAA, 0xAA, 0x03, 0x00, 0x00, 0x00, 0x88, 0x8E, 0x02, 0x03, 0x00, 0x5F
    };
    IWL_BSS Bss;
    IWL_BSS Selected;
    UCHAR IeOut[64];
    UCHAR RxBuf[256];
    BOOLEAN RequiresHt = FALSE;
    ULONG Len;
    ULONG SecOk = IWL_RX_MPDU_RES_STATUS_SEC_CCM_ENC |
                  IWL_RX_MPDU_RES_STATUS_DEC_DONE |
                  IWL_RX_MPDU_RES_STATUS_MIC_OK |
                  IWL_RX_MPDU_RES_STATUS_OVERRUN_OK;
    PIWL_RX_PACKET_CTX PktCtx;

    RtlZeroMemory(&Bss, sizeof(Bss));
    Bss.FiveGhz = FALSE;
    Bss.IeLength = sizeof(ApRateIes);
    RtlCopyMemory(Bss.Ies, ApRateIes, sizeof(ApRateIes));

    Len = IwlAppendAssocRates(&Bss, IeOut, &RequiresHt);
    ok(RequiresHt == TRUE, "Expected HT BSS membership selector 0x7F to set ApRequiresHt\n");
    ok_int((int)Len, 2 + 8 + 2 + 5);
    ok_int(IeOut[0], IWL_DOT11_IE_RATES);
    ok_int(IeOut[1], 8);
    ok_int(IeOut[2], 0x82);
    ok_int(IeOut[10], IWL_DOT11_IE_EXT_RATES);
    ok_int(IeOut[11], 5);
    ok_int(IeOut[16], 0xFF);
    ok_int((int)IwlNonHtRateMask(&Bss), 0xFFF);

    TestResetHarness(&Adapter);
    Adapter.AuthAlgorithm = DOT11_AUTH_ALGO_RSNA_PSK;
    Adapter.MulticastCipher = DOT11_CIPHER_ALGO_CCMP;
    Len = IwlBuildRsnIe(&Adapter, IeOut);
    ok_int((int)Len, 22);
    ok_int(IeOut[0], IWL_DOT11_IE_RSN);
    ok_int(IeOut[7], 4);
    ok_int(IeOut[19], 2);

    Adapter.DesiredSsid.uSSIDLength = 4;
    RtlCopyMemory(Adapter.DesiredSsid.ucSSID, "Home", 4);
    Adapter.UnicastCipher = DOT11_CIPHER_ALGO_CCMP;
    Adapter.BssCount = 2;

    RtlCopyMemory(Adapter.Bss[0].Bssid, ApBssid, 6);
    Adapter.Bss[0].Capability = IWL_CAP_ESS;
    Adapter.Bss[0].Rssi = -40;
    Adapter.Bss[0].LastSeen = g_Test.InterruptTime;
    Adapter.Bss[0].Ies[0] = 0;
    Adapter.Bss[0].Ies[1] = 4;
    RtlCopyMemory(&Adapter.Bss[0].Ies[2], "Home", 4);
    Adapter.Bss[0].IeLength = 6;

    Adapter.Bss[1] = Adapter.Bss[0];
    Adapter.Bss[1].Bssid[5] = 0xAA;
    Adapter.Bss[1].Capability = IWL_CAP_ESS | IWL_CAP_PRIVACY;
    Adapter.Bss[1].Rssi = -55;
    RtlCopyMemory(&Adapter.Bss[1].Ies[6], IeOut, 22);
    Adapter.Bss[1].IeLength = 28;

    ok(IwlSelectBss(&Adapter, &Selected) == TRUE, "Expected WPA2 BSS to match\n");
    ok_int(Selected.Bssid[5], 0xAA);

    TestResetHarness(&Adapter);
    Adapter.AuthAlgorithm = DOT11_AUTH_ALGO_RSNA_PSK;
    Adapter.UnicastCipher = DOT11_CIPHER_ALGO_CCMP;
    Adapter.LinkState = IwlLinkAssociating;
    RtlCopyMemory(Adapter.Target.Bssid, ApBssid, 6);
    Adapter.Target.Channel = 9;

    TestSetCurrentIrql(DISPATCH_LEVEL);
    Len = BuildRxDataNotification(RxBuf, Adapter.PermanentAddress, ApBssid, TRUE, 0,
                                  FALSE, 0, TRUE, FALSE, 0, 0, 0, 1, FALSE,
                                  SampleEapol, sizeof(SampleEapol));
    IwlRxMpdu(&Adapter, RxBuf, Len);
    TestSetCurrentIrql(PASSIVE_LEVEL);

    ok_int((int)Adapter.HeldRxCount, 1);
    ok_int((int)g_Test.IndicatedRxCount, 0);
    IwlReleaseHeldRx(&Adapter, TRUE, TRUE);
    ok_int((int)Adapter.HeldRxCount, 0);
    ok_int((int)g_Test.IndicatedRxCount, 1);
    DrainIndicatedRx(&Adapter);

    Adapter.PairwiseKeyValid = TRUE;
    Adapter.GroupKeyMask = (1UL << 1);

    TestSetCurrentIrql(DISPATCH_LEVEL);
    Len = BuildRxDataNotification(RxBuf, Adapter.PermanentAddress, ApBssid, TRUE, 3,
                                  FALSE, 0, TRUE, TRUE, 0, 10, SecOk, 2, FALSE,
                                  SampleSnapData, sizeof(SampleSnapData));
    IwlRxMpdu(&Adapter, RxBuf, Len);
    TestSetCurrentIrql(PASSIVE_LEVEL);

    ok_int((int)g_Test.IndicatedRxCount, 1);
    ok(Adapter.RxPnUnicast[3] == 10, "Expected unicast PN 10 on TID 3\n");
    PktCtx = g_Test.IndicatedRxHead->MiniportReserved[0];
    ok_int((int)PktCtx->Length, 26 + (int)sizeof(SampleSnapData));
    ok((PktCtx->Data[1] & IWL_DOT11_FC1_PROTECTED) == 0, "Protected bit not stripped\n");
    ok(RtlEqualMemory(PktCtx->Data + 26, SampleSnapData, sizeof(SampleSnapData)),
       "2B pad + 8B CCMP IV were not stripped cleanly\n");
    DrainIndicatedRx(&Adapter);
    ok_int((int)Adapter.RxOutstanding, 0);

    TestSetCurrentIrql(DISPATCH_LEVEL);
    Len = BuildRxDataNotification(RxBuf, Adapter.PermanentAddress, ApBssid, TRUE, 3,
                                  FALSE, 0, TRUE, TRUE, 0, 10, SecOk, 3, FALSE,
                                  SampleSnapData, sizeof(SampleSnapData));
    IwlRxMpdu(&Adapter, RxBuf, Len);
    ok_int((int)g_Test.IndicatedRxCount, 0);

    Len = BuildRxDataNotification(RxBuf, Adapter.PermanentAddress, ApBssid, TRUE, 3,
                                  FALSE, 0, TRUE, TRUE, 0, 11, SecOk, 2, TRUE,
                                  SampleSnapData, sizeof(SampleSnapData));
    IwlRxMpdu(&Adapter, RxBuf, Len);
    ok_int((int)g_Test.IndicatedRxCount, 0);
    ok(Adapter.RxPnUnicast[3] == 10, "Duplicate retry should not advance RxPnUnicast\n");

    Len = BuildRxDataNotification(RxBuf, Adapter.PermanentAddress, ApBssid, TRUE, 3,
                                  FALSE, 0, TRUE, TRUE, 0, 11, SecOk, 4, FALSE,
                                  SampleSnapData, sizeof(SampleSnapData));
    IwlRxMpdu(&Adapter, RxBuf, Len);
    ok_int((int)g_Test.IndicatedRxCount, 1);
    ok(Adapter.RxPnUnicast[3] == 11, "Fresh frame with PN 11 should succeed after dropped retry\n");
    TestSetCurrentIrql(PASSIVE_LEVEL);
    DrainIndicatedRx(&Adapter);

    TestSetCurrentIrql(DISPATCH_LEVEL);
    {
        PIWL_RX_MPDU_DESC_V1 Desc = (PIWL_RX_MPDU_DESC_V1)RxBuf;

        Len = BuildRxDataNotification(RxBuf, Adapter.PermanentAddress, ApBssid, TRUE, 3,
                                      FALSE, 0, TRUE, TRUE, 0, 12, SecOk, 5, FALSE,
                                      SampleSnapData, sizeof(SampleSnapData));
        RtlFillMemory(RxBuf + Len, 8, 0xCC);
        Desc->MpduLength += 8;
        Desc->MacFlags1 = 0x40;
        IwlRxMpdu(&Adapter, RxBuf, Len + 8);
    }
    TestSetCurrentIrql(PASSIVE_LEVEL);
    ok_int((int)g_Test.IndicatedRxCount, 1);
    PktCtx = g_Test.IndicatedRxHead->MiniportReserved[0];
    ok_int((int)PktCtx->Length, 26 + (int)sizeof(SampleSnapData));
    DrainIndicatedRx(&Adapter);

    TestSetCurrentIrql(DISPATCH_LEVEL);

    Len = BuildRxDataNotification(RxBuf, McastAddr, ApBssid, TRUE, 0,
                                  TRUE, 0, TRUE, TRUE, 1, 5, SecOk, 10, FALSE,
                                  SampleSnapData, sizeof(SampleSnapData));
    IwlRxMpdu(&Adapter, RxBuf, Len);
    Len = BuildRxDataNotification(RxBuf, McastAddr, ApBssid, TRUE, 0,
                                  TRUE, 1, TRUE, TRUE, 1, 5, SecOk, 10, FALSE,
                                  SampleSnapData, sizeof(SampleSnapData));
    IwlRxMpdu(&Adapter, RxBuf, Len);
    TestSetCurrentIrql(PASSIVE_LEVEL);

    ok_int((int)g_Test.IndicatedRxCount, 2);
    Adapter.PausePending = TRUE;
    DrainIndicatedRx(&Adapter);
    ok_int((int)g_Test.PauseCompleteCount, 1);

    TestSetCurrentIrql(DISPATCH_LEVEL);
    {
        PIWL_RX_MPDU_DESC_V1 Desc = (PIWL_RX_MPDU_DESC_V1)RxBuf;
        PUCHAR Deauth = RxBuf + sizeof(*Desc);

        RtlZeroMemory(RxBuf, sizeof(RxBuf));
        Deauth[0] = IWL_DOT11_SUBTYPE_DEAUTH;
        RtlCopyMemory(Deauth + 4, Adapter.PermanentAddress, 6);
        RtlCopyMemory(Deauth + 10, ApBssid, 6);
        RtlCopyMemory(Deauth + 16, ApBssid, 6);
        Deauth[24] = 7;
        Desc->MpduLength = 26;
        Desc->Status = IWL_RX_MPDU_RES_STATUS_CRC_OK | IWL_RX_MPDU_RES_STATUS_OVERRUN_OK;
        IwlRxMpdu(&Adapter, RxBuf, sizeof(*Desc) + 26);
    }
    TestSetCurrentIrql(PASSIVE_LEVEL);
    ok(Adapter.LinkLost == TRUE, "Expected AP deauth to mark LinkLost\n");

    Adapter.LinkLost = FALSE;
    Adapter.MlmeExpect = IWL_DOT11_SUBTYPE_ASSOC_RESP;
    Adapter.MlmeAnswered = FALSE;
    TestSetCurrentIrql(DISPATCH_LEVEL);
    {
        PIWL_RX_MPDU_DESC_V1 Desc = (PIWL_RX_MPDU_DESC_V1)RxBuf;
        PUCHAR AssocResp = RxBuf + sizeof(*Desc);

        RtlZeroMemory(RxBuf, sizeof(RxBuf));
        AssocResp[0] = IWL_DOT11_SUBTYPE_ASSOC_RESP;
        RtlCopyMemory(AssocResp + 4, Adapter.PermanentAddress, 6);
        RtlCopyMemory(AssocResp + 10, ApBssid, 6);
        RtlCopyMemory(AssocResp + 16, ApBssid, 6);
        AssocResp[24] = 0x11;
        AssocResp[25] = 0x04;
        AssocResp[26] = 0x00;
        AssocResp[27] = 0x00;
        AssocResp[28] = 0x07;
        AssocResp[29] = 0xC0;
        AssocResp[30] = 1;
        AssocResp[31] = 2;
        AssocResp[32] = 0x82;
        AssocResp[33] = 0x84;
        RtlFillMemory(AssocResp + 34, 4, 0xEE);
        Desc->MpduLength = 38;
        Desc->MacFlags1 = 0x20;
        Desc->Status = IWL_RX_MPDU_RES_STATUS_CRC_OK | IWL_RX_MPDU_RES_STATUS_OVERRUN_OK;
        IwlRxMpdu(&Adapter, RxBuf, sizeof(*Desc) + 38);
    }
    TestSetCurrentIrql(PASSIVE_LEVEL);
    ok(Adapter.MlmeAnswered == TRUE, "Expected AssocResp to complete MlmeExpect\n");
    ok_int(Adapter.MlmeAid, 7);
    ok_int((int)Adapter.AssocResponseIeLength, 10);

    Adapter.LinkState = IwlLinkAssociated;
    Adapter.LastBeaconTime = g_Test.InterruptTime;
    g_Test.InterruptTime += IWL_BEACON_LOSS_MIN_100NS + 100;
    g_Test.StatusCount = 0;
    g_Test.ConnectedState = TRUE;
    IwlMlmeCheckLink(&Adapter);
    ok_int(Adapter.LinkState, IwlLinkIdle);
    ok_int((int)g_Test.LastStatusCode, (int)NDIS_STATUS_DOT11_DISASSOCIATION);
    ok(g_Test.ConnectedState == FALSE, "Expected beacon loss to indicate link down\n");

    {
        PIWL_RX_MPDU_DESC_V1 Desc = (PIWL_RX_MPDU_DESC_V1)RxBuf;
        PUCHAR Action = RxBuf + sizeof(*Desc);
        const UCHAR *Sent;
        ULONG Slot;

        TestResetHarness(&Adapter);
        ok_ntstatus(IwlAllocateDma(&Adapter, IWL_DATA_QUEUE_SIZE * sizeof(IWL_TFH_TFD), &Adapter.DataTfds), STATUS_SUCCESS);
        ok_ntstatus(IwlAllocateDma(&Adapter, IWL_TFD_QUEUE_BC_SIZE * sizeof(USHORT), &Adapter.DataByteCounts), STATUS_SUCCESS);
        ok_ntstatus(IwlAllocateDma(&Adapter, IWL_DATA_QUEUE_SIZE * IWL_FIRST_TB_STRIDE, &Adapter.DataFirstTbs), STATUS_SUCCESS);
        for (Slot = 0; Slot < IWL_DATA_QUEUE_SIZE; Slot++)
            ok_ntstatus(IwlAllocateDma(&Adapter, IWL_TX_SLOT_SIZE, &Adapter.DataBuffers[Slot]), STATUS_SUCCESS);
        ok_ntstatus(IwlTxEnableQueue(&Adapter, 1, 0), STATUS_SUCCESS);
        RtlCopyMemory(Adapter.Target.Bssid, ApBssid, 6);

        RtlZeroMemory(RxBuf, sizeof(RxBuf));
        Action[0] = IWL_DOT11_SUBTYPE_ACTION;
        RtlCopyMemory(Action + 4, Adapter.PermanentAddress, 6);
        RtlCopyMemory(Action + 10, ApBssid, 6);
        RtlCopyMemory(Action + 16, ApBssid, 6);
        Action[24] = IWL_ACTION_CATEGORY_BLOCK_ACK;
        Action[25] = IWL_ACTION_ADDBA_REQUEST;
        Action[26] = 0x5A;
        Action[27] = 0x17;
        Action[28] = 0x10;
        Action[29] = 0x00;
        Action[30] = 0x00;
        Action[31] = 0x10;
        Action[32] = 0x00;
        Desc->MpduLength = 33;
        Desc->Status = IWL_RX_MPDU_RES_STATUS_CRC_OK | IWL_RX_MPDU_RES_STATUS_OVERRUN_OK;

        Adapter.LinkState = IwlLinkAssociating;
        TestSetCurrentIrql(DISPATCH_LEVEL);
        IwlRxMpdu(&Adapter, RxBuf, sizeof(*Desc) + 33);
        TestSetCurrentIrql(PASSIVE_LEVEL);
        ok_int((int)Adapter.TxInFlight, 0);

        Adapter.LinkState = IwlLinkAssociated;
        Action[25] = 2;
        TestSetCurrentIrql(DISPATCH_LEVEL);
        IwlRxMpdu(&Adapter, RxBuf, sizeof(*Desc) + 33);
        TestSetCurrentIrql(PASSIVE_LEVEL);
        ok_int((int)Adapter.TxInFlight, 0);

        Action[25] = IWL_ACTION_ADDBA_REQUEST;
        Action[4] ^= 0x02;
        TestSetCurrentIrql(DISPATCH_LEVEL);
        IwlRxMpdu(&Adapter, RxBuf, sizeof(*Desc) + 33);
        TestSetCurrentIrql(PASSIVE_LEVEL);
        ok_int((int)Adapter.TxInFlight, 0);

        Action[4] ^= 0x02;
        Adapter.WorkerEvent.Header.SignalState = 0;
        TestSetCurrentIrql(DISPATCH_LEVEL);
        IwlRxMpdu(&Adapter, RxBuf, sizeof(*Desc) + 33);
        TestSetCurrentIrql(PASSIVE_LEVEL);
        ok_int((int)Adapter.TxInFlight, 0);
        ok_int((int)Adapter.AddbaStartMask, 1 << 5);
        ok_int((int)Adapter.AddbaStopMask, 0);
        ok_int(Adapter.AddbaRequest[5].Dialog, 0x5A);
        ok_int(Adapter.AddbaRequest[5].Parameters, 0x1017);
        ok_int(Adapter.AddbaRequest[5].Timeout, 0);
        ok_int(Adapter.AddbaRequest[5].Ssn, 1);
        ok_int((int)Adapter.WorkerEvent.Header.SignalState, 1);

        Action[26] = 0x00;
        Action[27] = 0x58;
        Action[25] = 2;
        TestSetCurrentIrql(DISPATCH_LEVEL);
        IwlRxMpdu(&Adapter, RxBuf, sizeof(*Desc) + 33);
        TestSetCurrentIrql(PASSIVE_LEVEL);
        ok_int((int)Adapter.AddbaStartMask, 0);
        ok_int((int)Adapter.AddbaStopMask, 1 << 5);
        ok_int((int)Adapter.TxInFlight, 0);

        Action[25] = IWL_ACTION_ADDBA_REQUEST;
        Action[26] = 0x5A;
        Action[27] = 0x15;
        TestSetCurrentIrql(DISPATCH_LEVEL);
        IwlRxMpdu(&Adapter, RxBuf, sizeof(*Desc) + 33);
        TestSetCurrentIrql(PASSIVE_LEVEL);
        ok_int((int)Adapter.TxInFlight, 1);
        ok_int((int)Adapter.AddbaStartMask, 0);

        Sent = (const UCHAR *)Adapter.DataBuffers[0].Va + IWL_TX_HEADROOM;
        ok_int(Sent[0], IWL_DOT11_FC0_TYPE_MGMT | IWL_DOT11_SUBTYPE_ACTION);
        ok(RtlEqualMemory(Sent + 4, ApBssid, 6), "ADDBA response not addressed to the AP\n");
        ok(RtlEqualMemory(Sent + 10, Adapter.PermanentAddress, 6), "ADDBA response has the wrong source\n");
        ok(RtlEqualMemory(Sent + 16, ApBssid, 6), "ADDBA response has the wrong BSSID\n");
        ok_int(Sent[24], IWL_ACTION_CATEGORY_BLOCK_ACK);
        ok_int(Sent[25], IWL_ACTION_ADDBA_RESPONSE);
        ok_int(Sent[26], 0x5A);
        ok_int(Sent[27], IWL_STATUS_REQUEST_DECLINED);
        ok_int(Sent[28], 0);
        ok_int(Sent[29], 0x15);
        ok_int(Sent[30], 0x10);
        ok_int(Sent[31], 0);
        ok_int(Sent[32], 0);
        ok_int(((const IWL_TX_CMD_GEN2 *)((const UCHAR *)Adapter.DataBuffers[0].Va + sizeof(IWL_CMD_HEADER)))->Length, 33);

        for (Slot = 0; Slot < IWL_DATA_QUEUE_SIZE; Slot++)
            IwlFreeDma(&Adapter, &Adapter.DataBuffers[Slot]);
        IwlFreeDma(&Adapter, &Adapter.DataFirstTbs);
        IwlFreeDma(&Adapter, &Adapter.DataByteCounts);
        IwlFreeDma(&Adapter, &Adapter.DataTfds);
    }
}
