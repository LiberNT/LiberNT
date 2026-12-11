/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Unit tests for iwlax HT/VHT and WMM negotiation
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "IwlaxTest.h"
#include "../../../../drivers/network/dd/iwlax/ht.c"

#define TEST_CH36_INDEX     14
#define TEST_CH40_INDEX     15
#define TEST_CH2_INDEX      1
#define TEST_CH6_INDEX      5

static const UCHAR TestWmmParam[] =
{
    0xDD, 0x18, 0x00, 0x50, 0xF2, 0x02, 0x01, 0x01, 0x00, 0x00,
    0x03, 0xA4, 0x00, 0x00, 0x27, 0xA4, 0x00, 0x00, 0x42, 0x43, 0x5E, 0x00, 0x62, 0x32, 0x2F, 0x00
};

static
ULONG
TestAppendHt(
    _Out_writes_bytes_(52) PUCHAR Out,
    _In_ UCHAR Primary,
    _In_ UCHAR OperationInfo)
{
    RtlZeroMemory(Out, 52);
    Out[0] = 45;
    Out[1] = 26;
    Out[2] = 0xEF;
    Out[3] = 0x01;
    Out[4] = 0x17;
    Out[5] = 0xFF;
    Out[6] = 0xFF;
    Out[28] = 61;
    Out[29] = 22;
    Out[30] = Primary;
    Out[31] = OperationInfo;
    return 52;
}

static
ULONG
TestAppendVht(
    _Out_writes_bytes_(21) PUCHAR Out,
    _In_ UCHAR Center)
{
    static const UCHAR Vht[] =
    {
        191, 12, 0x30, 0x01, 0x80, 0x03, 0xFA, 0xFF, 0x00, 0x00, 0xFA, 0xFF, 0x00, 0x00,
        192, 5, 1, 0, 0, 0xFC, 0xFF
    };

    RtlCopyMemory(Out, Vht, sizeof(Vht));
    Out[17] = Center;
    return sizeof(Vht);
}

static
VOID
TestSetBss(
    _Out_ PIWL_BSS Bss,
    _In_ UCHAR Channel,
    _In_ BOOLEAN FiveGhz,
    _In_ BOOLEAN Wmm,
    _In_ BOOLEAN Ht,
    _In_ UCHAR OperationInfo,
    _In_ UCHAR VhtCenter)
{
    RtlZeroMemory(Bss, sizeof(*Bss));
    Bss->Channel = Channel;
    Bss->FiveGhz = FiveGhz;
    if (Wmm)
    {
        RtlCopyMemory(Bss->Ies + Bss->IeLength, TestWmmParam, sizeof(TestWmmParam));
        Bss->IeLength += sizeof(TestWmmParam);
    }
    if (Ht)
        Bss->IeLength += TestAppendHt(Bss->Ies + Bss->IeLength, Channel, OperationInfo);
    if (VhtCenter != 0)
        Bss->IeLength += TestAppendVht(Bss->Ies + Bss->IeLength, VhtCenter);
}

START_TEST(Ht)
{
    static IWL_ADAPTER Adapter;
    IWL_BSS Bss;
    IWL_LINK Link;
    UCHAR Ies[IWL_LINK_ASSOC_IES_MAX];
    ULONG Length;

    TestResetHarness(&Adapter);
    Adapter.ChannelFlags[TEST_CH36_INDEX] = IWL_NVM_CHANNEL_VALID | IWL_NVM_CHANNEL_40MHZ | IWL_NVM_CHANNEL_80MHZ;
    Adapter.ChannelFlags[TEST_CH40_INDEX] = IWL_NVM_CHANNEL_VALID | IWL_NVM_CHANNEL_40MHZ | IWL_NVM_CHANNEL_80MHZ;
    Adapter.ChannelFlags[TEST_CH2_INDEX] = IWL_NVM_CHANNEL_VALID;
    Adapter.ChannelFlags[TEST_CH6_INDEX] = IWL_NVM_CHANNEL_VALID | IWL_NVM_CHANNEL_40MHZ;

    ok_int(IwlChannelFlags(&Adapter, 36, TRUE), IWL_NVM_CHANNEL_VALID | IWL_NVM_CHANNEL_40MHZ | IWL_NVM_CHANNEL_80MHZ);
    ok_int(IwlChannelFlags(&Adapter, 6, FALSE), IWL_NVM_CHANNEL_VALID | IWL_NVM_CHANNEL_40MHZ);
    ok_int(IwlChannelFlags(&Adapter, 36, FALSE), 0);
    ok_int(IwlChannelFlags(&Adapter, 7, TRUE), 0);

    TestSetBss(&Bss, 36, TRUE, TRUE, TRUE, 0x05, 42);
    IwlLinkNegotiate(&Adapter, &Bss, Bss.Ies, Bss.IeLength, &Link);
    ok(Link.Wmm && Link.Ht && Link.Vht, "Expected a WMM VHT link, got %u/%u/%u\n", Link.Wmm, Link.Ht, Link.Vht);
    ok_int(Link.Width, IWL_PHY_VHT_CHANNEL_MODE80);
    ok_int(Link.ControlPosition, IWL_PHY_VHT_CTRL_POS_2_BELOW);
    ok_int(Link.Streams, 2);
    ok_int(Link.RxChains, 2);
    ok_int(Link.McsMask[0], 0x3FF);
    ok_int(Link.McsMask[1], 0x3FF);
    ok_int(Link.SgiWidths, 0x7);
    ok(Link.Ldpc == TRUE, "Expected LDPC\n");
    ok(Link.Stbc == TRUE, "Expected STBC\n");
    ok_int(Link.HtProtection, 0);
    ok_int(Link.AmpduDensity, 5);
    ok_int(Link.AmpduFactor, 7);
    ok(Link.Speed == 866666666ULL, "Speed %I64u\n", Link.Speed);

    Length = IwlLinkBuildAssocIes(&Adapter, &Link, Ies);
    ok_int((int)Length, 28 + 14 + 9);
    ok_int(Ies[0], 45);
    ok_int(Ies[1], 26);
    ok_int(Ies[2], 0xEF);
    ok_int(Ies[3], 0x11);
    ok_int(Ies[4], 0x17);
    ok_int(Ies[5], 0xFF);
    ok_int(Ies[6], 0xFF);
    ok_int(Ies[7], 0x00);
    ok_int(Ies[17], 0x01);
    ok_int(Ies[28], 191);
    ok_int(Ies[29], 12);
    ok_int(Ies[30], 0xB0);
    ok_int(Ies[31], 0x01);
    ok_int(Ies[32], 0x80);
    ok_int(Ies[33], 0x03);
    ok_int(Ies[34], 0xFA);
    ok_int(Ies[35], 0xFF);
    ok_int(Ies[38], 0xFA);
    ok_int(Ies[39], 0xFF);
    ok_int(Ies[42], 0xDD);
    ok_int(Ies[43], 7);
    ok_int(Ies[44], 0x00);
    ok_int(Ies[45], 0x50);
    ok_int(Ies[46], 0xF2);
    ok_int(Ies[47], 0x02);
    ok_int(Ies[48], 0x00);
    ok_int(Ies[49], 0x01);
    ok_int(Ies[50], 0x00);

    TestSetBss(&Bss, 36, TRUE, TRUE, TRUE, 0x05, 50);
    IwlLinkNegotiate(&Adapter, &Bss, Bss.Ies, Bss.IeLength, &Link);
    ok_int(Link.Width, IWL_PHY_VHT_CHANNEL_MODE40);
    ok_int(Link.ControlPosition, IWL_PHY_VHT_CTRL_POS_1_BELOW);
    ok_int(Link.SgiWidths, 0x3);

    Adapter.NvmTxChains = 1;
    TestSetBss(&Bss, 36, TRUE, TRUE, TRUE, 0x05, 42);
    IwlLinkNegotiate(&Adapter, &Bss, Bss.Ies, Bss.IeLength, &Link);
    ok_int(Link.Streams, 1);
    ok_int(Link.McsMask[1], 0);
    ok(Link.Stbc == FALSE, "Expected no STBC with one transmit antenna\n");
    ok(Link.Speed == 433333333ULL, "Speed %I64u\n", Link.Speed);
    Length = IwlLinkBuildAssocIes(&Adapter, &Link, Ies);
    ok_int(Ies[2], 0x6F);
    ok_int(Ies[6], 0xFF);
    ok_int(Ies[30], 0x30);
    ok_int(Ies[33], 0x23);
    ok_int(Ies[38], 0xFE);
    Adapter.NvmTxChains = 3;

    TestSetBss(&Bss, 6, FALSE, TRUE, TRUE, 0x07, 0);
    IwlLinkNegotiate(&Adapter, &Bss, Bss.Ies, Bss.IeLength, &Link);
    ok(Link.Ht && !Link.Vht, "Expected an HT link, got %u/%u\n", Link.Ht, Link.Vht);
    ok_int(Link.Width, IWL_PHY_VHT_CHANNEL_MODE40);
    ok_int(Link.ControlPosition, IWL_PHY_VHT_CTRL_POS_1_ABOVE);
    ok_int(Link.McsMask[0], 0xFF);
    ok_int(Link.McsMask[1], 0xFF);
    ok_int(Link.SgiWidths, 0x3);
    ok_int(Link.AmpduFactor, 3);
    ok(Link.Speed == 300000000ULL, "Speed %I64u\n", Link.Speed);
    Length = IwlLinkBuildAssocIes(&Adapter, &Link, Ies);
    ok_int((int)Length, 28 + 9);
    ok_int(Ies[2], 0xEF);
    ok_int(Ies[28], 0xDD);

    Adapter.ChannelFlags[TEST_CH6_INDEX] = IWL_NVM_CHANNEL_VALID;
    IwlLinkNegotiate(&Adapter, &Bss, Bss.Ies, Bss.IeLength, &Link);
    ok_int(Link.Width, IWL_PHY_VHT_CHANNEL_MODE20);
    ok_int(Link.ControlPosition, IWL_PHY_VHT_CTRL_POS_1_BELOW);
    ok_int(Link.SgiWidths, 0x1);
    ok(Link.Speed == 144444444ULL, "Speed %I64u\n", Link.Speed);
    Length = IwlLinkBuildAssocIes(&Adapter, &Link, Ies);
    ok_int(Ies[2], 0xAD);

    TestSetBss(&Bss, 6, FALSE, TRUE, TRUE, 0x03, 0);
    Adapter.ChannelFlags[TEST_CH6_INDEX] = IWL_NVM_CHANNEL_VALID | IWL_NVM_CHANNEL_40MHZ;
    IwlLinkNegotiate(&Adapter, &Bss, Bss.Ies, Bss.IeLength, &Link);
    ok_int(Link.Width, IWL_PHY_VHT_CHANNEL_MODE20);

    TestSetBss(&Bss, 6, FALSE, FALSE, TRUE, 0x07, 0);
    IwlLinkNegotiate(&Adapter, &Bss, Bss.Ies, Bss.IeLength, &Link);
    ok(!Link.Wmm && !Link.Ht, "Expected a legacy link without WMM\n");
    ok(Link.Speed == 54000000ULL, "Speed %I64u\n", Link.Speed);
    ok_int((int)IwlLinkBuildAssocIes(&Adapter, &Link, Ies), 0);

    TestSetBss(&Bss, 6, FALSE, TRUE, TRUE, 0x07, 0);
    Bss.Ies[sizeof(TestWmmParam) + 30] = 11;
    IwlLinkNegotiate(&Adapter, &Bss, Bss.Ies, Bss.IeLength, &Link);
    ok(Link.Wmm && !Link.Ht, "Expected HT off when the operation element names another channel\n");
    Length = IwlLinkBuildAssocIes(&Adapter, &Link, Ies);
    ok_int((int)Length, 9);
    ok_int(Ies[0], 0xDD);

    Adapter.Link.Speed = 300000000ULL;
    ok(IwlLinkSpeed(&Adapter) == 300000000ULL, "IwlLinkSpeed did not return the link speed\n");
}
