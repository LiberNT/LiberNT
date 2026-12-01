/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Unit tests for iwlax firmware context commands and CCMP key installation
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "IwlaxTest.h"
#include "../../../../drivers/network/dd/iwlax/ctxt.c"

static
NTSTATUS
CtxtCmdHandler(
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
    UNREFERENCED_PARAMETER(Version);
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(Length);

    if (Response != NULL && ResponseLength >= sizeof(ULONG))
    {
        *(PULONG)Response = (Group == IWL_LONG_GROUP && Command == IWL_BINDING_CONTEXT_CMD) ?
                            0 : IWL_ADD_STA_SUCCESS;
        if (ReturnedLength != NULL)
            *ReturnedLength = sizeof(ULONG);
    }
    if (Group == IWL_DATA_PATH_GROUP && Command == IWL_SCD_QUEUE_CONFIG_CMD &&
        Response != NULL && ResponseLength == sizeof(IWL_TX_QUEUE_CFG_RSP))
    {
        PIWL_TX_QUEUE_CFG_RSP QueueRsp = Response;

        RtlZeroMemory(QueueRsp, sizeof(*QueueRsp));
        QueueRsp->QueueNumber = 1;
        QueueRsp->WritePointer = 0;
        if (ReturnedLength != NULL)
            *ReturnedLength = sizeof(*QueueRsp);
    }
    return STATUS_SUCCESS;
}

START_TEST(Ctxt)
{
    static IWL_ADAPTER Adapter;
    IWL_BSS Bss;
    IWL_KEY_REQUEST KeyReq;
    ULONG Index;
    BOOLEAN SawPower40 = FALSE;
    BOOLEAN SawTlc28 = FALSE;

    TestResetHarness(&Adapter);
    TestPopulateQuFirmwareVersions(&Adapter.Firmware);
    ok_ntstatus(IwlCtxtCheckFirmware(&Adapter), STATUS_SUCCESS);

    for (Index = 0; Index < Adapter.Firmware.CmdVersionCount; Index++)
    {
        if (Adapter.Firmware.CmdVersions[Index].Command == IWL_MAC_PM_POWER_TABLE)
            Adapter.Firmware.CmdVersions[Index].CommandVersion = 3;
    }
    ok_ntstatus(IwlCtxtCheckFirmware(&Adapter), STATUS_NOT_SUPPORTED);

    TestResetHarness(&Adapter);
    TestPopulateQuFirmwareVersions(&Adapter.Firmware);
    g_Test.CmdHandler = CtxtCmdHandler;

    RtlZeroMemory(&Bss, sizeof(Bss));
    Bss.Bssid[0] = 0xF0;
    Bss.Bssid[5] = 0x39;
    Bss.Channel = 9;
    Bss.BeaconPeriod = 100;
    Bss.DtimPeriod = 2;
    Bss.Capability = 0x0411;

    Adapter.AssociationId = 1;
    Adapter.FwContexts = IWL_CTXT_MAC | IWL_CTXT_STA | IWL_CTXT_QUEUE;
    ok_ntstatus(IwlCtxtRun(&Adapter, &Bss, 0xFFF), STATUS_SUCCESS);

    for (Index = 0; Index < g_Test.CmdCount; Index++)
    {
        if (g_Test.Cmds[Index].Group == IWL_LONG_GROUP &&
            g_Test.Cmds[Index].Command == IWL_MAC_PM_POWER_TABLE)
        {
            ok_int((int)g_Test.Cmds[Index].Length, 40);
            SawPower40 = TRUE;
        }
        else if (g_Test.Cmds[Index].Group == IWL_DATA_PATH_GROUP &&
                 g_Test.Cmds[Index].Command == IWL_TLC_MNG_CONFIG_CMD)
        {
            ok_int((int)g_Test.Cmds[Index].Length, 28);
            SawTlc28 = TRUE;
        }
    }
    ok(SawPower40 == TRUE, "MAC_PM_POWER_TABLE was not sent\n");
    ok(SawTlc28 == TRUE, "TLC_MNG_CONFIG_CMD was not sent\n");

    g_Test.CmdCount = 0;
    RtlZeroMemory(&KeyReq, sizeof(KeyReq));
    KeyReq.KeyIndex = 0;
    KeyReq.Group = FALSE;
    RtlFillMemory(KeyReq.Key, IWL_CCMP_KEY_LENGTH, 0x5A);
    Adapter.RxPnUnicast[0] = 99;
    ok_ntstatus(IwlCtxtSetKey(&Adapter, &KeyReq), STATUS_SUCCESS);
    ok(Adapter.PairwiseKeyValid == TRUE, "PairwiseKeyValid not set\n");
    ok(Adapter.RxPnUnicast[0] == 0, "Unicast PN counter not reset\n");
    ok_int((int)g_Test.CmdCount, 1);
    ok_int((int)g_Test.Cmds[0].Length, 80);

    KeyReq.KeyIndex = 1;
    KeyReq.Group = TRUE;
    ok_ntstatus(IwlCtxtSetKey(&Adapter, &KeyReq), STATUS_SUCCESS);
    ok((Adapter.GroupKeyMask & (1UL << 1)) != 0, "GroupKeyMask bit 1 not set\n");

    KeyReq.Delete = TRUE;
    ok_ntstatus(IwlCtxtSetKey(&Adapter, &KeyReq), STATUS_SUCCESS);
    ok((Adapter.GroupKeyMask & (1UL << 1)) == 0, "GroupKeyMask bit 1 not cleared\n");

    {
        BOOLEAN SawMac5g = FALSE;
        ULONG Slot;

        TestResetHarness(&Adapter);
        TestPopulateQuFirmwareVersions(&Adapter.Firmware);
        g_Test.CmdHandler = CtxtCmdHandler;

        ok_ntstatus(IwlAllocateDma(&Adapter, IWL_DATA_QUEUE_SIZE * sizeof(IWL_TFH_TFD), &Adapter.DataTfds), STATUS_SUCCESS);
        ok_ntstatus(IwlAllocateDma(&Adapter, IWL_TFD_QUEUE_BC_SIZE * sizeof(USHORT), &Adapter.DataByteCounts), STATUS_SUCCESS);
        ok_ntstatus(IwlAllocateDma(&Adapter, IWL_DATA_QUEUE_SIZE * IWL_FIRST_TB_STRIDE, &Adapter.DataFirstTbs), STATUS_SUCCESS);
        for (Slot = 0; Slot < IWL_DATA_QUEUE_SIZE; Slot++)
            ok_ntstatus(IwlAllocateDma(&Adapter, IWL_TX_SLOT_SIZE, &Adapter.DataBuffers[Slot]), STATUS_SUCCESS);

        RtlZeroMemory(&Bss, sizeof(Bss));
        Bss.Bssid[0] = 0xAA;
        Bss.Bssid[5] = 0x55;
        Bss.Channel = 36;
        Bss.FiveGhz = TRUE;
        Bss.BeaconPeriod = 100;
        Bss.DtimPeriod = 1;
        Bss.Capability = 0x0011;
        Adapter.Target = Bss;

        ok_ntstatus(IwlCtxtJoin(&Adapter, &Bss), STATUS_SUCCESS);
        ok_int((int)Adapter.FwContexts,
               IWL_CTXT_PHY | IWL_CTXT_MAC | IWL_CTXT_BINDING | IWL_CTXT_STA | IWL_CTXT_QUEUE | IWL_CTXT_SESSION);
        ok(Adapter.TxEnabled == TRUE, "Expected IwlCtxtJoin to enable data TX queue\n");

        for (Index = 0; Index < g_Test.CmdCount; Index++)
        {
            if (g_Test.Cmds[Index].Group == IWL_LONG_GROUP &&
                g_Test.Cmds[Index].Command == IWL_MAC_CONTEXT_CMD)
            {
                const IWL_MAC_CONTEXT *Mac = (const IWL_MAC_CONTEXT *)g_Test.Cmds[Index].Data;

                SawMac5g = TRUE;
                ok_int((int)Mac->CckRates, 0);
                ok(Mac->OfdmRates != 0, "Expected non-zero 5 GHz OFDM basic ACK rates\n");
                ok_int((int)Mac->ShortSlot, IWL_MAC_FLG_SHORT_SLOT);
                ok_int((int)Mac->QosFlags, IWL_MAC_QOS_FLG_UPDATE_EDCA);
                ok_int(Mac->Ac[0].Aifsn, 7);
                ok_int(Mac->Ac[0].FifosMask, 1 << IWL_GEN2_EDCA_TX_FIFO_BK);
                ok_int(Mac->Ac[1].Aifsn, 3);
                ok_int(Mac->Ac[1].FifosMask, 1 << IWL_GEN2_EDCA_TX_FIFO_BE);
                ok_int(Mac->Ac[2].EdcaTxop, 3008);
                ok_int(Mac->Ac[2].FifosMask, 1 << IWL_GEN2_EDCA_TX_FIFO_VI);
                ok_int(Mac->Ac[3].EdcaTxop, 1504);
                ok_int(Mac->Ac[3].FifosMask, 1 << IWL_GEN2_EDCA_TX_FIFO_VO);
                ok_int(Mac->Ac[4].FifosMask, 0);
            }
        }
        ok(SawMac5g == TRUE, "Expected MAC_CONTEXT_CMD during 5 GHz join\n");

        IwlCtxtLeave(&Adapter);
        ok_int((int)Adapter.FwContexts, 0);
        ok(Adapter.TxEnabled == FALSE, "Expected IwlCtxtLeave to disable TX queue\n");

        for (Slot = 0; Slot < IWL_DATA_QUEUE_SIZE; Slot++)
            IwlFreeDma(&Adapter, &Adapter.DataBuffers[Slot]);
        IwlFreeDma(&Adapter, &Adapter.DataFirstTbs);
        IwlFreeDma(&Adapter, &Adapter.DataByteCounts);
        IwlFreeDma(&Adapter, &Adapter.DataTfds);
    }
}
