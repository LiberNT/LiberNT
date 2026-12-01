/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Unit tests for iwlax MVM bring-up, MAC reading, UHB MCC and notifications
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "IwlaxTest.h"

#define IwlMvmValidTxAntennas   Real_IwlMvmValidTxAntennas
#define IwlMvmValidRxAntennas   Real_IwlMvmValidRxAntennas
#define IwlMvmRxNotification    Real_IwlMvmRxNotification
#define IwlWaitNotification     MvmTestWaitNotification

static ULONG g_MvmStrap0;
static ULONG g_MvmStrap1;
static ULONG g_MvmOtp0;
static ULONG g_MvmOtp1;
static ULONG g_MvmMccChannels;
static USHORT g_MvmAliveStatus;

static
NTSTATUS
MvmTestWaitNotification(
    _In_ PIWL_ADAPTER Adapter,
    _Inout_ PIWL_NOTIFICATION_WAIT Wait,
    _In_ ULONG TimeoutMs)
{
    UNREFERENCED_PARAMETER(TimeoutMs);
    Wait->Armed = FALSE;
    if (Wait == &Adapter->AliveWait)
    {
        PIWL_ALIVE_NTF_V7 Alive = (PIWL_ALIVE_NTF_V7)Wait->Data;

        RtlZeroMemory(Alive, sizeof(*Alive));
        Alive->Status = g_MvmAliveStatus;
        Alive->Lmac[0].UcodeMajor = 77;
        Alive->Umac.UmacMajor = 77;
        Wait->Length = sizeof(*Alive);
        Wait->Received = TRUE;
        return STATUS_SUCCESS;
    }
    Wait->Received = TRUE;
    return STATUS_SUCCESS;
}

#include "../../../../drivers/network/dd/iwlax/mvm.c"

static
ULONG
MvmRegRead(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Offset)
{
    UNREFERENCED_PARAMETER(Adapter);
    switch (Offset)
    {
        case CSR_MAC_ADDR0_STRAP:
            return g_MvmStrap0;
        case CSR_MAC_ADDR1_STRAP:
            return g_MvmStrap1;
        case CSR_MAC_ADDR0_OTP:
            return g_MvmOtp0;
        case CSR_MAC_ADDR1_OTP:
            return g_MvmOtp1;
        default:
            return 0;
    }
}

static
NTSTATUS
MvmCmdHandler(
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

    if (Group == IWL_REGULATORY_AND_NVM_GROUP && Command == IWL_NVM_GET_INFO)
    {
        PIWL_NVM_GET_INFO_RSP_HEAD Info = Response;

        if (Info != NULL && ResponseLength >= sizeof(*Info))
        {
            RtlZeroMemory(Info, sizeof(*Info));
            Info->TxChains = 0x02;
            Info->RxChains = 0x03;
            Info->LarEnabled = 1;
            Info->ChannelCount = g_MvmMccChannels;
            if (ReturnedLength != NULL)
                *ReturnedLength = sizeof(*Info);
        }
        return STATUS_SUCCESS;
    }

    if (Group == IWL_LONG_GROUP && Command == IWL_MCC_UPDATE_CMD)
    {
        PIWL_MCC_UPDATE_RESP_V4 Resp = Response;
        ULONG Total = FIELD_OFFSET(IWL_MCC_UPDATE_RESP_V4, Channels) + g_MvmMccChannels * sizeof(ULONG);
        ULONG Index;

        if (Resp != NULL && ResponseLength >= Total)
        {
            RtlZeroMemory(Resp, Total);
            Resp->Status = 1;
            Resp->Mcc = ('U' << 8) | 'S';
            Resp->ChannelCount = g_MvmMccChannels;
            for (Index = 0; Index < g_MvmMccChannels; Index++)
                Resp->Channels[Index] = IWL_NVM_CHANNEL_VALID | IWL_NVM_CHANNEL_ACTIVE;
            if (ReturnedLength != NULL)
                *ReturnedLength = Total;
        }
        return STATUS_SUCCESS;
    }

    return STATUS_SUCCESS;
}

START_TEST(Mvm)
{
    static IWL_ADAPTER Adapter;
    UCHAR PktBuf[sizeof(IWL_RX_PACKET) + sizeof(IWL_UMAC_SCAN_COMPLETE)];
    PIWL_RX_PACKET Pkt = (PIWL_RX_PACKET)PktBuf;
    PIWL_UMAC_SCAN_COMPLETE ScanDone = (PIWL_UMAC_SCAN_COMPLETE)Pkt->Data;

    TestResetHarness(&Adapter);
    TestPopulateQuFirmwareVersions(&Adapter.Firmware);
    g_Test.RegReadHandler = MvmRegRead;
    g_Test.CmdHandler = MvmCmdHandler;

    g_MvmAliveStatus = IWL_ALIVE_STATUS_OK;
    g_MvmStrap0 = 0x01020304;
    g_MvmStrap1 = 0x00000506;
    g_MvmOtp0 = 0x782B46D4;
    g_MvmOtp1 = 0x0000D140;
    g_MvmMccChannels = IWL_NVM_NUM_CHANNELS_UHB;

    ok_ntstatus(IwlMvmStart(&Adapter), STATUS_SUCCESS);
    ok(Adapter.RegulatoryValid == TRUE, "Expected UHB 110-channel MCC response to succeed\n");
    ok_int(Adapter.CurrentMcc, ('U' << 8) | 'S');
    ok_int(Adapter.PermanentAddress[0], 0x78);
    ok_int(Adapter.PermanentAddress[5], 0x40);
    ok_int(Real_IwlMvmValidTxAntennas(&Adapter), 0x02);
    ok_int(Real_IwlMvmValidRxAntennas(&Adapter), 0x03);
    ok((Adapter.ChannelFlags[0] & IWL_NVM_CHANNEL_VALID) != 0, "Channel 0 flag missing\n");
    ok((Adapter.ChannelFlags[IWL_NVM_NUM_CHANNELS_EXT - 1] & IWL_NVM_CHANNEL_VALID) != 0, "Channel 50 flag missing\n");

    g_MvmMccChannels = 0;
    ok_ntstatus(IwlUpdateMcc(&Adapter), STATUS_INVALID_NETWORK_RESPONSE);

    g_MvmMccChannels = IWL_NVM_NUM_CHANNELS_UHB + 1;
    ok_ntstatus(IwlUpdateMcc(&Adapter), STATUS_INVALID_NETWORK_RESPONSE);

    g_MvmOtp0 = 0;
    g_MvmOtp1 = 0;
    ok_ntstatus(IwlReadAddress(&Adapter), STATUS_INVALID_ADDRESS);

    g_MvmAliveStatus = 0xDEAD;
    TestResetHarness(&Adapter);
    TestPopulateQuFirmwareVersions(&Adapter.Firmware);
    ok_ntstatus(IwlMvmStart(&Adapter), STATUS_DEVICE_HARDWARE_ERROR);

    TestResetHarness(&Adapter);
    Adapter.ScanInProgress = TRUE;
    Adapter.ScanUid = 0;
    RtlZeroMemory(PktBuf, sizeof(PktBuf));
    Pkt->Header.Group = IWL_LONG_GROUP;
    Pkt->Header.Command = IWL_SCAN_COMPLETE_UMAC;
    ScanDone->Uid = 0;
    ScanDone->Status = 1;
    TestSetCurrentIrql(DISPATCH_LEVEL);
    Real_IwlMvmRxNotification(&Adapter, Pkt, sizeof(*ScanDone));
    TestSetCurrentIrql(PASSIVE_LEVEL);
    ok(Adapter.ScanInProgress == FALSE, "Expected IwlMvmRxNotification to dispatch IWL_SCAN_COMPLETE_UMAC\n");
    ok_int(Adapter.ScanCompleteStatus, 1);

    {
        PIWL_BAR_FRAME_RELEASE_NOTIF Bar = (PIWL_BAR_FRAME_RELEASE_NOTIF)Pkt->Data;

        TestResetHarness(&Adapter);
        Adapter.RxBa[3].Active = TRUE;
        Adapter.RxBa[3].Baid = 9;
        Adapter.RxBa[3].HeadSn = 10;
        Adapter.RxBa[3].WinSize = IWL_RX_BA_WINDOW;
        RtlZeroMemory(PktBuf, sizeof(PktBuf));
        Pkt->Header.Group = IWL_LEGACY_GROUP;
        Pkt->Header.Command = IWL_BAR_FRAME_RELEASE;
        Bar->StaTid = 3;
        Bar->BaInfo = 20 | (9UL << IWL_BAR_FRAME_RELEASE_BAID_SHIFT);
        TestSetCurrentIrql(DISPATCH_LEVEL);
        Real_IwlMvmRxNotification(&Adapter, Pkt, sizeof(*Bar));
        TestSetCurrentIrql(PASSIVE_LEVEL);
        ok_int(Adapter.RxBa[3].HeadSn, 20);
    }
}
