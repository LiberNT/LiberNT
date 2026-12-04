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
    IWL_LINK Link;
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
    Adapter.FwContexts = IWL_CTXT_PHY | IWL_CTXT_MAC | IWL_CTXT_STA | IWL_CTXT_QUEUE;
    IwlLinkNegotiate(&Adapter, &Bss, Bss.Ies, Bss.IeLength, &Link);
    Adapter.Link = Link;
    ok_ntstatus(IwlCtxtRun(&Adapter, &Bss, &Link, 0xFFF), STATUS_SUCCESS);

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
            const IWL_TLC_CONFIG_CMD_V4 *Tlc = (const IWL_TLC_CONFIG_CMD_V4 *)g_Test.Cmds[Index].Data;

            ok_int((int)g_Test.Cmds[Index].Length, 28);
            ok_int(Tlc->Mode, IWL_TLC_MNG_MODE_NON_HT);
            ok_int(Tlc->MaxChannelWidth, IWL_TLC_MNG_CH_WIDTH_20MHZ);
            ok_int(Tlc->Chains, IWL_TLC_MNG_CHAIN_A_MSK);
            ok_int(Tlc->NonHtRates, 0xFFF);
            ok_int(Tlc->HtRates[0][0], 0);
            SawTlc28 = TRUE;
        }
        ok(!(g_Test.Cmds[Index].Group == IWL_LONG_GROUP && g_Test.Cmds[Index].Command == IWL_PHY_CONTEXT_CMD),
           "Unexpected PHY_CONTEXT update for an unchanged link\n");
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
        IwlLinkNegotiate(&Adapter, &Bss, Bss.Ies, Bss.IeLength, &Adapter.Link);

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

        {
            static const UCHAR VhtIes[] =
            {
                0xDD, 0x07, 0x00, 0x50, 0xF2, 0x02, 0x01, 0x01, 0x00,
                45, 26, 0xEF, 0x01, 0x17, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                61, 22, 36, 0x05, 0x03, 0x00, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                191, 12, 0x30, 0x01, 0x80, 0x03, 0xFA, 0xFF, 0x00, 0x00, 0xFA, 0xFF, 0x00, 0x00,
                192, 5, 1, 42, 0, 0xFC, 0xFF
            };
            BOOLEAN SawPhy = FALSE;
            BOOLEAN SawRlc = FALSE;
            BOOLEAN SawSta = FALSE;
            BOOLEAN SawMac = FALSE;
            BOOLEAN SawTlc = FALSE;

            Adapter.ChannelFlags[14] = IWL_NVM_CHANNEL_VALID | IWL_NVM_CHANNEL_40MHZ | IWL_NVM_CHANNEL_80MHZ;
            Adapter.ChannelFlags[15] = IWL_NVM_CHANNEL_VALID | IWL_NVM_CHANNEL_40MHZ | IWL_NVM_CHANNEL_80MHZ;
            IwlLinkNegotiate(&Adapter, &Bss, VhtIes, sizeof(VhtIes), &Link);
            ok(Link.Vht == TRUE, "Expected a VHT link\n");

            Adapter.AssociationId = 1;
            g_Test.CmdCount = 0;
            ok_ntstatus(IwlCtxtRun(&Adapter, &Bss, &Link, 0xFF0), STATUS_SUCCESS);
            ok(RtlEqualMemory(&Adapter.Link, &Link, sizeof(Link)), "Run did not record the negotiated link\n");

            for (Index = 0; Index < g_Test.CmdCount; Index++)
            {
                const TEST_CMD_RECORD *Cmd = &g_Test.Cmds[Index];

                if (Cmd->Group == IWL_LONG_GROUP && Cmd->Command == IWL_PHY_CONTEXT_CMD)
                {
                    const IWL_PHY_CONTEXT_CMD_UHB *Phy = (const IWL_PHY_CONTEXT_CMD_UHB *)Cmd->Data;

                    SawPhy = TRUE;
                    ok_int((int)Phy->Action, IWL_FW_CTXT_ACTION_MODIFY);
                    ok_int((int)Phy->Channel.Channel, 36);
                    ok_int(Phy->Channel.Width, IWL_PHY_VHT_CHANNEL_MODE80);
                    ok_int(Phy->Channel.ControlPosition, IWL_PHY_VHT_CTRL_POS_2_BELOW);
                    ok_int((int)Phy->RxChainInfo, 0);
                }
                else if (Cmd->Group == IWL_DATA_PATH_GROUP && Cmd->Command == IWL_RLC_CONFIG_CMD)
                {
                    const IWL_RLC_CONFIG *Rlc = (const IWL_RLC_CONFIG *)Cmd->Data;

                    SawRlc = TRUE;
                    ok_int((int)Rlc->RxChainInfo,
                           (3 << IWL_PHY_RX_CHAIN_VALID_POS) | (2 << IWL_PHY_RX_CHAIN_CNT_POS) |
                           (2 << IWL_PHY_RX_CHAIN_MIMO_CNT_POS));
                }
                else if (Cmd->Group == IWL_LONG_GROUP && Cmd->Command == IWL_ADD_STA)
                {
                    const IWL_ADD_STA_CMD *Sta = (const IWL_ADD_STA_CMD *)Cmd->Data;

                    SawSta = TRUE;
                    ok_int((int)Sta->StationFlags,
                           (int)(IWL_STA_FLG_MIMO_EN_MIMO2 | IWL_STA_FLG_FAT_EN_80MHZ |
                                 (7UL << IWL_STA_FLG_MAX_AGG_SIZE_SHIFT) | (5UL << IWL_STA_FLG_AGG_MPDU_DENS_SHIFT)));
                    ok_int((int)Sta->StationFlagsMask,
                           (int)(IWL_STA_FLG_FAT_EN_MSK | IWL_STA_FLG_MIMO_EN_MSK |
                                 IWL_STA_FLG_MAX_AGG_SIZE_MSK | IWL_STA_FLG_AGG_MPDU_DENS_MSK));
                }
                else if (Cmd->Group == IWL_LONG_GROUP && Cmd->Command == IWL_MAC_CONTEXT_CMD)
                {
                    const IWL_MAC_CONTEXT *Mac = (const IWL_MAC_CONTEXT *)Cmd->Data;

                    SawMac = TRUE;
                    ok_int((int)Mac->QosFlags, IWL_MAC_QOS_FLG_UPDATE_EDCA | IWL_MAC_QOS_FLG_TGN);
                    ok_int((int)Mac->ProtectionFlags, IWL_MAC_PROT_FLG_HT_PROT | IWL_MAC_PROT_FLG_FAT_PROT);
                }
                else if (Cmd->Group == IWL_DATA_PATH_GROUP && Cmd->Command == IWL_TLC_MNG_CONFIG_CMD)
                {
                    const IWL_TLC_CONFIG_CMD_V4 *Tlc = (const IWL_TLC_CONFIG_CMD_V4 *)Cmd->Data;

                    SawTlc = TRUE;
                    ok_int(Tlc->StaId, IWL_STATION_ID);
                    ok_int(Tlc->Mode, IWL_TLC_MNG_MODE_VHT);
                    ok_int(Tlc->MaxChannelWidth, IWL_TLC_MNG_CH_WIDTH_80MHZ);
                    ok_int(Tlc->Chains, IWL_TLC_MNG_CHAIN_A_MSK | IWL_TLC_MNG_CHAIN_B_MSK);
                    ok_int(Tlc->SgiChannelWidthSupport, 0x7);
                    ok_int(Tlc->Flags, IWL_TLC_MNG_CFG_FLAGS_STBC_MSK | IWL_TLC_MNG_CFG_FLAGS_LDPC_MSK);
                    ok_int(Tlc->NonHtRates, 0xFF0);
                    ok_int(Tlc->HtRates[IWL_TLC_NSS_1][IWL_TLC_MCS_PER_BW_80], 0x3FF);
                    ok_int(Tlc->HtRates[IWL_TLC_NSS_2][IWL_TLC_MCS_PER_BW_80], 0x3FF);
                    ok_int(Tlc->HtRates[IWL_TLC_NSS_1][1], 0);
                    ok_int(Tlc->MaxMpduLength, 3895);
                }
            }
            ok(SawPhy && SawRlc && SawSta && SawMac && SawTlc, "Missing commands: %u %u %u %u %u\n",
               SawPhy, SawRlc, SawSta, SawMac, SawTlc);

        }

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
