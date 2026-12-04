/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Unit tests for iwlax gen2 TX descriptors, byte-count table and completion
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "IwlaxTest.h"
#include "../../../../drivers/network/dd/iwlax/tx.c"

START_TEST(Tx)
{
    static IWL_ADAPTER Adapter;
    UCHAR MgmtFrame[30];
    UCHAR QosFrame[40];
    UCHAR TxRespBuf[sizeof(IWL_TX_RESP) + sizeof(ULONG)];
    PIWL_TX_RESP TxResp = (PIWL_TX_RESP)TxRespBuf;
    ULONG Slot;
    PIWL_TFH_TFD Tfd;
    PUSHORT BcTable;
    USHORT BcEntry;
    PMDL Mdl;
    PNET_BUFFER_LIST Nbl;
    DOT11_EXTSTA_SEND_CONTEXT SendCtx;
    ULONG SsnOffset;

    TestResetHarness(&Adapter);
    ok_ntstatus(IwlAllocateDma(&Adapter, IWL_DATA_QUEUE_SIZE * sizeof(IWL_TFH_TFD), &Adapter.DataTfds), STATUS_SUCCESS);
    ok_ntstatus(IwlAllocateDma(&Adapter, IWL_TFD_QUEUE_BC_SIZE * sizeof(USHORT), &Adapter.DataByteCounts), STATUS_SUCCESS);
    ok_ntstatus(IwlAllocateDma(&Adapter, IWL_DATA_QUEUE_SIZE * IWL_FIRST_TB_STRIDE, &Adapter.DataFirstTbs), STATUS_SUCCESS);
    for (Slot = 0; Slot < IWL_DATA_QUEUE_SIZE; Slot++)
        ok_ntstatus(IwlAllocateDma(&Adapter, IWL_TX_SLOT_SIZE, &Adapter.DataBuffers[Slot]), STATUS_SUCCESS);

    ok_ntstatus(IwlTxEnableQueue(&Adapter, 0, 0), STATUS_INVALID_PARAMETER);
    ok_ntstatus(IwlTxEnableQueue(&Adapter, 1, 0), STATUS_SUCCESS);
    ok(Adapter.TxEnabled == TRUE, "TxEnabled not set\n");

    RtlZeroMemory(MgmtFrame, sizeof(MgmtFrame));
    MgmtFrame[0] = 0xB0;
    RtlFillMemory(MgmtFrame + 4, 6, 0x11);
    RtlCopyMemory(MgmtFrame + 10, Adapter.PermanentAddress, 6);
    RtlFillMemory(MgmtFrame + 16, 6, 0x11);
    ok_ntstatus(IwlTxSendManagement(&Adapter, MgmtFrame, sizeof(MgmtFrame)), STATUS_SUCCESS);

    Tfd = (PIWL_TFH_TFD)Adapter.DataTfds.Va;
    BcTable = (PUSHORT)Adapter.DataByteCounts.Va;
    ok_int(Tfd[0].NumberOfTbs, 3);
    ok_int(Tfd[0].Tbs[0].Length, IWL_FIRST_TB_SIZE);
    ok_int(Tfd[0].Tbs[1].Length, (int)(IWL_TX_HEADROOM + 24 - IWL_FIRST_TB_SIZE));
    ok_int(Tfd[0].Tbs[2].Length, 6);
    BcEntry = BcTable[0];
    ok_int((int)(BcEntry & 0x0FFF), ALIGN_UP_BY((int)(sizeof(MgmtFrame) + IWL_DOT11_FCS_LENGTH), 4) / 4);
    ok_int((int)Adapter.TxWrite, 1);
    ok_int((int)Adapter.TxInFlight, 1);
    ok_int((int)g_Test.LastRegOffset, HBUS_TARG_WRPTR);
    ok_int((int)g_Test.LastRegValue, (1 << 16) | 1);

    Adapter.LinkState = IwlLinkAssociated;
    Adapter.AuthAlgorithm = DOT11_AUTH_ALGO_RSNA_PSK;
    Adapter.PairwiseKeyValid = TRUE;

    RtlZeroMemory(QosFrame, sizeof(QosFrame));
    QosFrame[0] = IWL_DOT11_FC0_TYPE_DATA | IWL_DOT11_FC0_QOS_SUBTYPE;
    QosFrame[1] = IWL_DOT11_FC1_TODS;
    RtlFillMemory(QosFrame + 4, 6, 0x22);
    RtlCopyMemory(QosFrame + 10, Adapter.PermanentAddress, 6);
    RtlFillMemory(QosFrame + 16, 6, 0x22);
    RtlFillMemory(QosFrame + 26, sizeof(QosFrame) - 26, 0xAB);

    RtlZeroMemory(&SendCtx, sizeof(SendCtx));
    Mdl = TestNdisAllocateMdl(Adapter.MiniportAdapterHandle, QosFrame, sizeof(QosFrame));
    Nbl = TestNdisAllocateNetBufferAndNetBufferList(Adapter.RxNblPool, 0, 0, Mdl, 0, sizeof(QosFrame));
    NET_BUFFER_LIST_INFO(Nbl, MediaSpecificInformation) = &SendCtx;

    IwlTxSendNetBufferLists(&Adapter, Nbl, FALSE);
    ok_int((int)g_Test.CompletedTxCount, 1);
    ok_int((int)Adapter.TxWrite, 2);
    ok_int((int)Adapter.TxInFlight, 2);
    ok_int(Tfd[1].NumberOfTbs, 3);
    ok_int(Tfd[1].Tbs[1].Length, (int)(IWL_TX_HEADROOM + 26 + 2 - IWL_FIRST_TB_SIZE));
    ok_int(Tfd[1].Tbs[2].Length, (int)(sizeof(QosFrame) - 26));
    BcEntry = BcTable[1];
    ok_int((int)(BcEntry & 0x0FFF),
           ALIGN_UP_BY((int)(sizeof(QosFrame) + IWL_DOT11_FCS_LENGTH + IWL_DOT11_CCMP_OVERHEAD), 4) / 4);
    ok((((PUCHAR)Adapter.DataBuffers[1].Va)[IWL_TX_HEADROOM + 1] & IWL_DOT11_FC1_PROTECTED) != 0,
       "Expected hardware CCMP TX to set Protected bit in 802.11 header\n");

    TestNdisFreeNetBufferList(g_Test.CompletedTxHead);
    TestNdisFreeMdl(Mdl);
    g_Test.CompletedTxHead = NULL;

    RtlZeroMemory(TxRespBuf, sizeof(TxRespBuf));
    TxResp->FrameCount = 1;
    TxResp->Status = IWL_TX_STATUS_SUCCESS;
    SsnOffset = FIELD_OFFSET(IWL_TX_RESP, Status) + sizeof(ULONG);
    *(PULONG)(TxRespBuf + SsnOffset) = 2;

    TestSetCurrentIrql(DISPATCH_LEVEL);
    IwlTxComplete(&Adapter, TxRespBuf, SsnOffset + sizeof(ULONG), QUEUE_TO_SEQ(1) | INDEX_TO_SEQ(1));
    TestSetCurrentIrql(PASSIVE_LEVEL);
    ok_int((int)Adapter.TxTail, 2);
    ok_int((int)Adapter.TxInFlight, 0);

    IwlTxDisableQueue(&Adapter);
    ok_ntstatus(IwlTxEnableQueue(&Adapter, 1, 255), STATUS_SUCCESS);
    ok_ntstatus(IwlTxSendManagement(&Adapter, MgmtFrame, sizeof(MgmtFrame)), STATUS_SUCCESS);
    ok_ntstatus(IwlTxSendManagement(&Adapter, MgmtFrame, sizeof(MgmtFrame)), STATUS_SUCCESS);
    ok_ntstatus(IwlTxSendManagement(&Adapter, MgmtFrame, sizeof(MgmtFrame)), STATUS_SUCCESS);
    ok_int((int)Adapter.TxWrite, 2);
    ok_int((int)Adapter.TxInFlight, 3);

    *(PULONG)(TxRespBuf + SsnOffset) = 0x0102;
    TestSetCurrentIrql(DISPATCH_LEVEL);
    IwlTxComplete(&Adapter, TxRespBuf, SsnOffset + sizeof(ULONG), QUEUE_TO_SEQ(1) | INDEX_TO_SEQ(1));
    TestSetCurrentIrql(PASSIVE_LEVEL);
    ok_int((int)Adapter.TxTail, 2);
    ok_int((int)Adapter.TxInFlight, 0);

    ok_ntstatus(IwlTxSendManagement(&Adapter, MgmtFrame, sizeof(MgmtFrame)), STATUS_SUCCESS);
    ok_ntstatus(IwlTxSendManagement(&Adapter, MgmtFrame, sizeof(MgmtFrame)), STATUS_SUCCESS);
    ok_int((int)Adapter.TxInFlight, 2);

    *(PULONG)(TxRespBuf + SsnOffset) = 0x0101;
    TestSetCurrentIrql(DISPATCH_LEVEL);
    IwlTxComplete(&Adapter, TxRespBuf, SsnOffset + sizeof(ULONG), QUEUE_TO_SEQ(1) | INDEX_TO_SEQ(3));
    ok_int((int)Adapter.TxTail, 2);
    ok_int((int)Adapter.TxInFlight, 2);

    *(PULONG)(TxRespBuf + SsnOffset) = 0x1104;
    IwlTxComplete(&Adapter, TxRespBuf, SsnOffset + sizeof(ULONG), QUEUE_TO_SEQ(1) | INDEX_TO_SEQ(3));
    TestSetCurrentIrql(PASSIVE_LEVEL);
    ok_int((int)Adapter.TxTail, 4);
    ok_int((int)Adapter.TxInFlight, 0);

    for (Slot = 0; Slot < IWL_DATA_QUEUE_MAX_INFLIGHT; Slot++)
        ok_ntstatus(IwlTxSendManagement(&Adapter, MgmtFrame, sizeof(MgmtFrame)), STATUS_SUCCESS);
    ok_ntstatus(IwlTxSendManagement(&Adapter, MgmtFrame, sizeof(MgmtFrame)), STATUS_DEVICE_BUSY);

    g_Test.CompletedTxCount = 0;
    g_Test.CompletedTxHead = NULL;
    Mdl = TestNdisAllocateMdl(Adapter.MiniportAdapterHandle, QosFrame, sizeof(QosFrame));
    Nbl = TestNdisAllocateNetBufferAndNetBufferList(Adapter.RxNblPool, 0, 0, Mdl, 0, sizeof(QosFrame));
    NET_BUFFER_LIST_INFO(Nbl, MediaSpecificInformation) = &SendCtx;
    IwlTxSendNetBufferLists(&Adapter, Nbl, FALSE);
    ok_int((int)Adapter.TxPendingCount, 1);
    ok_int((int)g_Test.CompletedTxCount, 0);

    *(PULONG)(TxRespBuf + SsnOffset) = (4 + 1) & 0xFF;
    TestSetCurrentIrql(DISPATCH_LEVEL);
    IwlTxComplete(&Adapter, TxRespBuf, SsnOffset + sizeof(ULONG), QUEUE_TO_SEQ(1) | INDEX_TO_SEQ(4));
    TestSetCurrentIrql(PASSIVE_LEVEL);
    ok_int((int)Adapter.TxPendingCount, 0);
    ok_int((int)g_Test.CompletedTxCount, 1);
    ok_int((int)Adapter.TxInFlight, IWL_DATA_QUEUE_MAX_INFLIGHT);
    TestNdisFreeNetBufferList(g_Test.CompletedTxHead);
    TestNdisFreeMdl(Mdl);
    g_Test.CompletedTxHead = NULL;

    IwlTxDisableQueue(&Adapter);
    for (Slot = 0; Slot < IWL_DATA_QUEUE_SIZE; Slot++)
        IwlFreeDma(&Adapter, &Adapter.DataBuffers[Slot]);
    IwlFreeDma(&Adapter, &Adapter.DataFirstTbs);
    IwlFreeDma(&Adapter, &Adapter.DataByteCounts);
    IwlFreeDma(&Adapter, &Adapter.DataTfds);
}
