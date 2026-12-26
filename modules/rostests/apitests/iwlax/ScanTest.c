/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Unit tests for iwlax IE lookup, channel mapping and beacon BSS tracking
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "IwlaxTest.h"
#include "../../../../drivers/network/dd/iwlax/scan.c"

static
ULONG
BuildBeaconMpdu(
    _Out_writes_bytes_(256) PUCHAR Out,
    _In_reads_bytes_(6) const UCHAR *Bssid,
    _In_z_ PCSTR Ssid,
    _In_ UCHAR Channel,
    _In_ UCHAR DtimCount,
    _In_ UCHAR DtimPeriod,
    _In_ UCHAR EnergyA,
    _In_ ULONG Gp2,
    _In_ ULONGLONG Tsf)
{
    PIWL_RX_MPDU_DESC_V1 Desc = (PIWL_RX_MPDU_DESC_V1)Out;
    PUCHAR Frame = Out + sizeof(*Desc);
    ULONG SsidLen = (ULONG)strlen(Ssid);
    ULONG Pos = 0;

    RtlZeroMemory(Out, 256);
    Desc->Status = IWL_RX_MPDU_RES_STATUS_CRC_OK | IWL_RX_MPDU_RES_STATUS_OVERRUN_OK;
    Desc->Gp2OnAirRise = Gp2;
    Desc->EnergyA = EnergyA;
    Desc->Channel = Channel;
    Desc->TsfOnAirRise = Tsf;

    Frame[0] = IWL_DOT11_SUBTYPE_BEACON;
    Frame[1] = 0;
    RtlFillMemory(Frame + 4, 6, 0xFF);
    RtlCopyMemory(Frame + 10, Bssid, 6);
    RtlCopyMemory(Frame + 16, Bssid, 6);
    Pos = 24;

    *(PULONGLONG)(Frame + Pos) = 0x1122334455667788ULL;
    Pos += 8;
    *(PUSHORT)(Frame + Pos) = 100;
    Pos += 2;
    *(PUSHORT)(Frame + Pos) = 0x0411;
    Pos += 2;

    Frame[Pos++] = IWL_DOT11_IE_SSID;
    Frame[Pos++] = (UCHAR)SsidLen;
    RtlCopyMemory(Frame + Pos, Ssid, SsidLen);
    Pos += SsidLen;

    Frame[Pos++] = IWL_DOT11_IE_DS_PARAMS;
    Frame[Pos++] = 1;
    Frame[Pos++] = Channel;

    Frame[Pos++] = IWL_DOT11_IE_TIM;
    Frame[Pos++] = 4;
    Frame[Pos++] = DtimCount;
    Frame[Pos++] = DtimPeriod;
    Frame[Pos++] = 0;
    Frame[Pos++] = 0;

    Desc->MpduLength = (USHORT)Pos;
    return sizeof(*Desc) + Pos;
}

START_TEST(Scan)
{
    static IWL_ADAPTER Adapter;
    static const UCHAR SampleIes[] = { 0, 4, 'T', 'e', 's', 't', 3, 1, 9, 45, 5, 1, 2 };
    static const UCHAR Bssid1[6] = { 0xF0, 0xED, 0xB8, 0x4E, 0xB6, 0x39 };
    static const UCHAR Bssid2[6] = { 0x10, 0x22, 0x33, 0x44, 0x55, 0x66 };
    UCHAR Mpdu[256];
    UCHAR ListBuf[1024];
    const UCHAR *Found;
    ULONG MpduLen;
    ULONG Needed = 0;
    ULONG Written;

    Found = IwlFindIe(SampleIes, sizeof(SampleIes), 0);
    ok(Found != NULL && Found[1] == 4 && RtlEqualMemory(Found + 2, "Test", 4), "SSID IE not found\n");
    Found = IwlFindIe(SampleIes, sizeof(SampleIes), 3);
    ok(Found != NULL && Found[1] == 1 && Found[2] == 9, "DS IE not found\n");
    Found = IwlFindIe(SampleIes, sizeof(SampleIes), 45);
    ok(Found == NULL, "Truncated IE 45 should be rejected\n");

    ok_int((int)IwlChannelToFrequency(1, FALSE), 2412);
    ok_int((int)IwlChannelToFrequency(9, FALSE), 2452);
    ok_int((int)IwlChannelToFrequency(14, FALSE), 2484);
    ok_int((int)IwlChannelToFrequency(36, TRUE), 5180);
    ok_int((int)IwlChannelToFrequency(157, TRUE), 5785);
    ok_int((int)IwlChannelToFrequency(0, FALSE), 0);

    TestResetHarness(&Adapter);
    Adapter.ChannelFlags[8] = IWL_NVM_CHANNEL_VALID;
    Adapter.ChannelFlags[5] = IWL_NVM_CHANNEL_VALID;

    TestSetCurrentIrql(DISPATCH_LEVEL);
    MpduLen = BuildBeaconMpdu(Mpdu, Bssid1, "LiberNT-Lab", 9, 1, 2, 54, 0x12345678, 0xAABBCCDDEEFFULL);
    IwlScanRxMpdu(&Adapter, Mpdu, MpduLen);
    ok_int((int)Adapter.BssCount, 1);
    ok_int(Adapter.Bss[0].Channel, 9);
    ok_int((int)Adapter.Bss[0].Rssi, -54);
    ok_int(Adapter.Bss[0].DtimCount, 1);
    ok_int(Adapter.Bss[0].DtimPeriod, 2);
    ok(Adapter.Bss[0].BeaconGp2 == 0x12345678, "Unexpected BeaconGp2 0x%lx\n", Adapter.Bss[0].BeaconGp2);
    ok(Adapter.Bss[0].BeaconTsf == 0xAABBCCDDEEFFULL, "Unexpected BeaconTsf\n");

    MpduLen = BuildBeaconMpdu(Mpdu, Bssid1, "LiberNT-Lab", 9, 0, 3, 48, 0x87654321, 0x1122ULL);
    IwlScanRxMpdu(&Adapter, Mpdu, MpduLen);
    ok_int((int)Adapter.BssCount, 1);
    ok_int((int)Adapter.Bss[0].Rssi, -48);
    ok_int(Adapter.Bss[0].DtimPeriod, 3);

    MpduLen = BuildBeaconMpdu(Mpdu, Bssid2, "StaleNet", 6, 0, 1, 70, 1, 2);
    IwlScanRxMpdu(&Adapter, Mpdu, MpduLen);
    ok_int((int)Adapter.BssCount, 2);
    TestSetCurrentIrql(PASSIVE_LEVEL);

    g_Test.InterruptTime += IWL_BSS_EXPIRY_100NS + 10;
    Adapter.Bss[0].LastSeen = g_Test.InterruptTime;

    Written = IwlBuildBssList(&Adapter, ListBuf, sizeof(ListBuf), &Needed);
    ok(Written > 0 && Written == Needed, "Expected serialized BSS list (%lu/%lu)\n", Written, Needed);
    ok_int((int)Adapter.BssCount, 1);
    ok(RtlEqualMemory(Adapter.Bss[0].Bssid, Bssid1, 6), "Wrong BSS survived expiry\n");

    ok_int((int)IwlChannelToFrequency(15, FALSE), 0);
    ok_int((int)IwlChannelToFrequency(0, TRUE), 0);

    {
        static const UCHAR Bssid3[6] = { 0x22, 0x33, 0x44, 0x55, 0x66, 0x77 };
        PIWL_RX_MPDU_DESC_V1 Desc = (PIWL_RX_MPDU_DESC_V1)Mpdu;
        ULONG ExpectedIeLen;

        TestSetCurrentIrql(DISPATCH_LEVEL);
        MpduLen = BuildBeaconMpdu(Mpdu, Bssid3, "WrongChan", 6, 0, 1, 60, 1, 2);
        Desc->Channel = 11;
        IwlScanRxMpdu(&Adapter, Mpdu, MpduLen);
        ok_int((int)Adapter.BssCount, 1);

        MpduLen = BuildBeaconMpdu(Mpdu, Bssid3, "FcsTrim", 6, 0, 1, 60, 1, 2);
        ExpectedIeLen = Desc->MpduLength - 24 - 12;
        Mpdu[sizeof(*Desc) + Desc->MpduLength + 0] = 0xDE;
        Mpdu[sizeof(*Desc) + Desc->MpduLength + 1] = 0xAD;
        Mpdu[sizeof(*Desc) + Desc->MpduLength + 2] = 0xBE;
        Mpdu[sizeof(*Desc) + Desc->MpduLength + 3] = 0xEF;
        Desc->MpduLength += 4;
        Desc->MacFlags1 = 0x20;
        IwlScanRxMpdu(&Adapter, Mpdu, MpduLen + 4);
        TestSetCurrentIrql(PASSIVE_LEVEL);
        ok_int((int)Adapter.BssCount, 2);
        ok_int((int)Adapter.Bss[1].IeLength, (int)ExpectedIeLen);

        TestPopulateQuFirmwareVersions(&Adapter.Firmware);
        g_Test.CmdCount = 0;
        ok_ntstatus(IwlScanConfigure(&Adapter), STATUS_SUCCESS);
        ok_int((int)g_Test.CmdCount, 1);
        ok_int(g_Test.Cmds[0].Command, IWL_SCAN_CFG_CMD);
        ok_int((int)g_Test.Cmds[0].Length, (int)sizeof(IWL_SCAN_CONFIG));
    }
}
