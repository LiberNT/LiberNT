/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell association command construction and response parsing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/dd/mrvlwifi/scan.c"
#include "drivers/network/dd/mrvlwifi/assoc.c"
#include "drivers/network/dd/mrvlwifi/conn.c"
#include <hostrt.h>

static USHORT Le16(const UCHAR *P) { return (USHORT)(P[0] | (P[1] << 8)); }

static const UCHAR BaseIes[] = { 0, 3, 'a', 'b', 'c', 1, 8, 0x82, 0x84, 0x8B, 0x96, 0x24, 0x30, 0x48, 0x6C, 3, 1, 6 };
static const UCHAR HtIe[] = { 45, 26, 0xEF, 0x09, 0x1B, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
static const UCHAR WmmParamIe[] = { 221, 24, 0x00, 0x50, 0xF2, 2, 1, 1, 0x80, 0, 3, 0xA4, 0, 0, 0x27, 0xA4, 0, 0, 0x42, 0x43, 0x5E, 0, 0x62, 0x32, 0x2F, 0 };
static const UCHAR WpaIe[] = { 221, 6, 0x00, 0x50, 0xF2, 1, 1, 0 };
static const UCHAR WmmWrongVersionIe[] = { 221, 7, 0x00, 0x50, 0xF2, 2, 0, 2, 0 };
static const UCHAR WmmInfoTlv[] = { 221, 0, 7, 0, 0x00, 0x50, 0xF2, 2, 0, 1, 0 };

/* The HT capability a 20 MHz association carries: the card's, without 20/40 MHz, the 40 MHz short GI and MCS 32. */
static void Ht20(const UCHAR *Ht, UCHAR *Out)
{
    memcpy(Out, Ht, MRVL_HT_CAP_LENGTH);
    Out[0] &= (UCHAR)~(0x02 | 0x40);
    Out[3 + 4] &= (UCHAR)~0x01;
}

static void SetIes(MRVL_BSS_ENTRY *Bss, const UCHAR *A, ULONG ALen, const UCHAR *B, ULONG BLen, const UCHAR *C, ULONG CLen)
{
    memcpy(Bss->Ie, BaseIes, sizeof(BaseIes));
    Bss->IeLength = sizeof(BaseIes);
    if (A) { memcpy(Bss->Ie + Bss->IeLength, A, ALen); Bss->IeLength += ALen; }
    if (B) { memcpy(Bss->Ie + Bss->IeLength, B, BLen); Bss->IeLength += BLen; }
    if (C) { memcpy(Bss->Ie + Bss->IeLength, C, CLen); Bss->IeLength += CLen; }
}

/* Length of the fixed part plus the SSID, DS, CF, rates, auth and channel TLVs for BaseIes and SSID "abc". */
#define BASE_LEN (13 + 7 + 5 + 10 + 12 + 6 + 11)

static void TestHtCap(void)
{
    UCHAR Ht[MRVL_HT_CAP_LENGTH];
    ULONG i;

    /* Surface RT 88W8797 GET_HW_SPEC: fw_cap_info 0x0FA3, dot11n_dev_cap 0x25830033, dev_mcs_support 0x22 (2x2). */
    memset(Ht, 0xCC, sizeof(Ht));
    HOST_CHECK(MrvlAssocBuildHtCap(0x00000FA3, 0x25830033, 0x22, Ht) == STATUS_SUCCESS);
    HOST_CHECK(Le16(Ht) == 0x017E);
    HOST_CHECK(Ht[2] == 0x03);
    HOST_CHECK(Ht[3] == 0xFF && Ht[4] == 0xFF);
    HOST_CHECK(Ht[5] == 0 && Ht[6] == 0 && Ht[7] == 0x01);
    for (i = 8; i < 15; i++) HOST_CHECK(Ht[i] == 0);
    HOST_CHECK(Ht[15] == 0x01);
    for (i = 16; i < MRVL_HT_CAP_LENGTH; i++) HOST_CHECK(Ht[i] == 0);

    /* Each device capability bit maps to its HT capability bit, and nothing else. */
    HOST_CHECK(MrvlAssocBuildHtCap(1 << 11, 1UL << 22, 0x11, Ht) == STATUS_SUCCESS && Le16(Ht) == (0x000C | 0x0001));
    HOST_CHECK(Ht[3] == 0xFF && Ht[4] == 0);
    HOST_CHECK(MrvlAssocBuildHtCap(1 << 11, 1UL << 25, 0x11, Ht) == STATUS_SUCCESS && Le16(Ht) == (0x000C | 0x0080));
    HOST_CHECK(MrvlAssocBuildHtCap(1 << 11, 1UL << 30, 0x11, Ht) == STATUS_SUCCESS && Le16(Ht) == 0x000C && Ht[7] == 0);

    /* 40 MHz (dev cap bit 17) adds 20/40 MHz and MCS 32; the 40 MHz short GI (bit 24) only comes with it. */
    HOST_CHECK(MrvlAssocBuildHtCap(1 << 11, 1UL << 17, 0x11, Ht) == STATUS_SUCCESS && Le16(Ht) == (0x000C | 0x0002) && Ht[7] == 0x01);
    HOST_CHECK(MrvlAssocBuildHtCap(1 << 11, (1UL << 17) | (1UL << 24), 0x11, Ht) == STATUS_SUCCESS && Le16(Ht) == (0x000C | 0x0002 | 0x0040));
    HOST_CHECK(MrvlAssocBuildHtCap(1 << 11, 1UL << 24, 0x11, Ht) == STATUS_SUCCESS && Le16(Ht) == 0x000C && Ht[7] == 0);
    HOST_CHECK(MrvlAssocBuildHtCap(1 << 11, 0, 0x0F, Ht) == STATUS_SUCCESS && Ht[3] == 0xFF && Ht[6] == 0xFF && Ht[7] == 0);

    /* No 11n firmware, or no receive stream: no HT capability, and an all-zero element. */
    memset(Ht, 0xCC, sizeof(Ht));
    HOST_CHECK(MrvlAssocBuildHtCap(0x00000FA3 & ~(1UL << 11), 0x25830033, 0x22, Ht) == STATUS_NOT_SUPPORTED);
    for (i = 0; i < MRVL_HT_CAP_LENGTH; i++) HOST_CHECK(Ht[i] == 0);
    HOST_CHECK(MrvlAssocBuildHtCap(0x00000FA3, 0x25830033, 0x20, Ht) == STATUS_NOT_SUPPORTED);
}

/* The firmware's HT transmit configuration (11N_CFG ht_tx_cap: bit 1 20/40 MHz, bit 4 greenfield, bit 5 short GI
 * at 20 MHz, bit 6 short GI at 40 MHz; mwifiex fw.h, facts only) enables what the association advertises. */
static void TestHtTxConfig(void)
{
    HOST_CHECK(MrvlAssocHtTxConfig(0x00000FA3, 0x25830033) == 0x0072);
    HOST_CHECK(MrvlAssocHtTxConfig(1 << 11, 1UL << 17) == 0x0002);
    HOST_CHECK(MrvlAssocHtTxConfig(1 << 11, 1UL << 29) == 0x0010);
    HOST_CHECK(MrvlAssocHtTxConfig(1 << 11, 1UL << 23) == 0x0020);
    HOST_CHECK(MrvlAssocHtTxConfig(1 << 11, (1UL << 17) | (1UL << 24)) == 0x0042);
    HOST_CHECK(MrvlAssocHtTxConfig(1 << 11, 1UL << 24) == 0);
    HOST_CHECK(MrvlAssocHtTxConfig(1 << 11, (1UL << 22) | (1UL << 25) | (1UL << 26) | (1UL << 30)) == 0);
    HOST_CHECK(MrvlAssocHtTxConfig(0x00000FA3 & ~(1UL << 11), 0x25830033) == 0);
}

static void TestConnectWiring(void)
{
    static MRVL_BSS_ENTRY Bss;
    static MRVL_ADAPTER Adapter;
    UCHAR Buf[MRVL_CMD_MAX_BODY], Ht[MRVL_HT_CAP_LENGTH], Ht20Cap[MRVL_HT_CAP_LENGTH];
    ULONG Len;
    ULONG64 Speed;
    BOOLEAN UseHt;

    memset(&Bss, 0, sizeof(Bss));
    Bss.Channel = 6;
    Bss.SsidLength = 3;
    memcpy(Bss.Ssid, "abc", 3);
    SetIes(&Bss, HtIe, sizeof(HtIe), WmmParamIe, sizeof(WmmParamIe), NULL, 0);
    HOST_CHECK(MrvlAssocBuildHtCap(0x00000FA3, 0x25830033, 0x22, Ht) == STATUS_SUCCESS);

    /* The association carries the HT capability built from the card's own GET_HW_SPEC caps, and says it is HT. */
    Adapter.FwCapInfo = 0x00000FA3;
    Adapter.Dot11nDevCap = 0x25830033;
    Adapter.DevMcsSupport = 0x22;
    Len = 0;
    Speed = 0;
    UseHt = FALSE;
    HOST_CHECK(MrvlConnectBuildAssoc(&Adapter, &Bss, NULL, 0, Buf, &Len, &Speed, &UseHt) == STATUS_SUCCESS);
    HOST_CHECK(Len == BASE_LEN + 41 && UseHt);
    HOST_CHECK(Speed == 130000000ULL);
    Ht20(Ht, Ht20Cap);
    HOST_CHECK(Le16(Buf + BASE_LEN) == 45 && memcmp(Buf + BASE_LEN + 4, Ht20Cap, sizeof(Ht20Cap)) == 0);

    /* Firmware without 11n: WMM only. */
    Adapter.FwCapInfo = 0x00000FA3 & ~(1UL << 11);
    UseHt = TRUE;
    HOST_CHECK(MrvlConnectBuildAssoc(&Adapter, &Bss, NULL, 0, Buf, &Len, &Speed, &UseHt) == STATUS_SUCCESS);
    HOST_CHECK(Len == BASE_LEN + 11 && Le16(Buf + BASE_LEN) == 221 && !UseHt);
    HOST_CHECK(Speed == 54000000ULL);
}

/* Highest rate both sides support: HT MCS at 20 MHz with the 800 ns guard interval (IEEE 802.11-2012 tables 20-30
 * to 20-33), else the highest common legacy rate in 500 kbit/s units. */
static void TestLinkSpeed(void)
{
    static MRVL_BSS_ENTRY Bss;
    static const UCHAR Rates11b[] = { 1, 4, 0x82, 0x84, 0x8B, 0x96 };
    UCHAR Ht2[MRVL_HT_CAP_LENGTH], Ht1[MRVL_HT_CAP_LENGTH], Rsn[64], ApHt[sizeof(HtIe)];
    ULONG RsnLen;

    memset(&Bss, 0, sizeof(Bss));
    Bss.Channel = 6;
    Bss.SsidLength = 3;
    memcpy(Bss.Ssid, "abc", 3);
    HOST_CHECK(MrvlAssocBuildHtCap(0x00000FA3, 0x25830033, 0x22, Ht2) == STATUS_SUCCESS);
    HOST_CHECK(MrvlAssocBuildHtCap(0x00000FA3, 0x25830033, 0x11, Ht1) == STATUS_SUCCESS);

    /* 2x2 card and a 2-stream HT AP: MCS 15, 130 Mbit/s, what Windows RT reports on the same AP. */
    SetIes(&Bss, HtIe, sizeof(HtIe), WmmParamIe, sizeof(WmmParamIe), NULL, 0);
    HOST_CHECK(MrvlAssocLinkSpeed(&Bss, NULL, 0, Ht2) == 130000000ULL);
    HOST_CHECK(MrvlAssocLinkSpeed(&Bss, NULL, 0, Ht1) == 65000000ULL);

    /* A 1-stream AP caps the 2x2 card at MCS 7; a 3-stream AP does not raise it past MCS 15. */
    memcpy(ApHt, HtIe, sizeof(HtIe));
    ApHt[2 + 4] = 0;
    SetIes(&Bss, ApHt, sizeof(ApHt), WmmParamIe, sizeof(WmmParamIe), NULL, 0);
    HOST_CHECK(MrvlAssocLinkSpeed(&Bss, NULL, 0, Ht2) == 65000000ULL);
    ApHt[2 + 4] = 0x01;
    SetIes(&Bss, ApHt, sizeof(ApHt), WmmParamIe, sizeof(WmmParamIe), NULL, 0);
    HOST_CHECK(MrvlAssocLinkSpeed(&Bss, NULL, 0, Ht2) == 65000000ULL);
    ApHt[2 + 4] = 0xFF;
    ApHt[2 + 5] = 0xFF;
    SetIes(&Bss, ApHt, sizeof(ApHt), WmmParamIe, sizeof(WmmParamIe), NULL, 0);
    HOST_CHECK(MrvlAssocLinkSpeed(&Bss, NULL, 0, Ht2) == 130000000ULL);

    /* No HT association (no WMM, no card HT, a TKIP pairwise cipher or a truncated HT element): 54 Mbit/s. */
    SetIes(&Bss, HtIe, sizeof(HtIe), NULL, 0, NULL, 0);
    HOST_CHECK(MrvlAssocLinkSpeed(&Bss, NULL, 0, Ht2) == 54000000ULL);
    SetIes(&Bss, HtIe, sizeof(HtIe), WmmParamIe, sizeof(WmmParamIe), NULL, 0);
    HOST_CHECK(MrvlAssocLinkSpeed(&Bss, NULL, 0, NULL) == 54000000ULL);
    HOST_CHECK(MrvlAssocBuildRsnIe(Rsn, sizeof(Rsn), 2, 2, 2, &RsnLen) == STATUS_SUCCESS);
    HOST_CHECK(MrvlAssocLinkSpeed(&Bss, Rsn, RsnLen, Ht2) == 54000000ULL);
    HOST_CHECK(MrvlAssocBuildRsnIe(Rsn, sizeof(Rsn), 4, 4, 2, &RsnLen) == STATUS_SUCCESS);
    HOST_CHECK(MrvlAssocLinkSpeed(&Bss, Rsn, RsnLen, Ht2) == 130000000ULL);
    memcpy(ApHt, HtIe, sizeof(HtIe));
    ApHt[1] = 4;
    SetIes(&Bss, WmmParamIe, sizeof(WmmParamIe), ApHt, 6, NULL, 0);
    HOST_CHECK(MrvlAssocLinkSpeed(&Bss, NULL, 0, Ht2) == 54000000ULL);

    /* An 11b AP: 11 Mbit/s. */
    memcpy(Bss.Ie, Rates11b, sizeof(Rates11b));
    Bss.IeLength = sizeof(Rates11b);
    HOST_CHECK(MrvlAssocLinkSpeed(&Bss, NULL, 0, Ht2) == 11000000ULL);

    /* No common rate at all. */
    Bss.IeLength = 0;
    HOST_CHECK(MrvlAssocLinkSpeed(&Bss, NULL, 0, Ht2) == 0);
}

static void TestHtWmm(void)
{
    static MRVL_BSS_ENTRY Bss;
    UCHAR Buf[512], Ht[MRVL_HT_CAP_LENGTH], Ht20Cap[MRVL_HT_CAP_LENGTH], Rsn[64];
    ULONG Len, RsnLen;
    NTSTATUS S;

    memset(&Bss, 0, sizeof(Bss));
    memcpy(Bss.Bssid, "\x24\x79\xef\x42\x77\x02", 6);
    Bss.BeaconPeriod = 100;
    Bss.Channel = 6;
    Bss.SsidLength = 3;
    memcpy(Bss.Ssid, "abc", 3);
    HOST_CHECK(MrvlAssocBuildHtCap(0x00000FA3, 0x25830033, 0x22, Ht) == STATUS_SUCCESS);

    /* Legacy BSS: no HT and no WMM TLV, even with a card HT capability. */
    SetIes(&Bss, NULL, 0, NULL, 0, NULL, 0);
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, Ht, &Len);
    HOST_CHECK(S == STATUS_SUCCESS && Len == BASE_LEN);

    /* HT + WMM BSS: HT capabilities TLV 45 then the WMM information TLV 221, both after the channel TLV. */
    SetIes(&Bss, HtIe, sizeof(HtIe), WmmParamIe, sizeof(WmmParamIe), NULL, 0);
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, Ht, &Len);
    HOST_CHECK(S == STATUS_SUCCESS && Len == BASE_LEN + 4 + 26 + 11);
    HOST_CHECK(Le16(Buf + BASE_LEN) == 45 && Le16(Buf + BASE_LEN + 2) == 26);
    Ht20(Ht, Ht20Cap);
    HOST_CHECK(memcmp(Buf + BASE_LEN + 4, Ht20Cap, 26) == 0);
    HOST_CHECK(memcmp(Buf + BASE_LEN + 30, WmmInfoTlv, sizeof(WmmInfoTlv)) == 0);

    /* The exact length fits; one byte less does not, and nothing is reported. */
    HOST_CHECK(MrvlAssocBuild(Buf, BASE_LEN + 41, &Bss, NULL, 0, Ht, &Len) == STATUS_SUCCESS && Len == BASE_LEN + 41);
    HOST_CHECK(MrvlAssocBuild(Buf, BASE_LEN + 40, &Bss, NULL, 0, Ht, &Len) == STATUS_BUFFER_TOO_SMALL && Len == 0);

    /* No card HT capability: WMM only. */
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, NULL, &Len);
    HOST_CHECK(S == STATUS_SUCCESS && Len == BASE_LEN + 11);
    HOST_CHECK(memcmp(Buf + BASE_LEN, WmmInfoTlv, sizeof(WmmInfoTlv)) == 0);

    /* HT needs QoS: an HT BSS without WMM gets neither TLV. */
    SetIes(&Bss, HtIe, sizeof(HtIe), NULL, 0, NULL, 0);
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, Ht, &Len);
    HOST_CHECK(S == STATUS_SUCCESS && Len == BASE_LEN);

    /* A WPA vendor element or a WMM element of another version is not WMM. */
    SetIes(&Bss, HtIe, sizeof(HtIe), WpaIe, sizeof(WpaIe), WmmWrongVersionIe, sizeof(WmmWrongVersionIe));
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, Ht, &Len);
    HOST_CHECK(S == STATUS_SUCCESS && Len == BASE_LEN);

    /* WMM after a WPA element is still found. */
    SetIes(&Bss, WpaIe, sizeof(WpaIe), WmmParamIe, sizeof(WmmParamIe), HtIe, sizeof(HtIe));
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, Ht, &Len);
    HOST_CHECK(S == STATUS_SUCCESS && Len == BASE_LEN + 41);

    /* A truncated HT element is not an HT capability. */
    SetIes(&Bss, WmmParamIe, sizeof(WmmParamIe), HtIe, 10, NULL, 0);
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, Ht, &Len);
    HOST_CHECK(S == STATUS_SUCCESS && Len == BASE_LEN + 11);

    /* CCMP pairwise: RSN, then HT, then WMM. */
    SetIes(&Bss, HtIe, sizeof(HtIe), WmmParamIe, sizeof(WmmParamIe), NULL, 0);
    HOST_CHECK(MrvlAssocBuildRsnIe(Rsn, sizeof(Rsn), MRVL_RSN_SUITE_CCMP, MRVL_RSN_SUITE_CCMP, MRVL_RSN_AKM_PSK, &RsnLen) == STATUS_SUCCESS);
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, Rsn, RsnLen, Ht, &Len);
    HOST_CHECK(S == STATUS_SUCCESS && Len == BASE_LEN + 24 + 30 + 11);
    HOST_CHECK(Le16(Buf + BASE_LEN) == 48 && Le16(Buf + BASE_LEN + 24) == 45);
    HOST_CHECK(Le16(Buf + BASE_LEN + 54) == 221);

    /* TKIP pairwise: HT STAs may not use TKIP between them, so no HT TLV; WMM stays. */
    HOST_CHECK(MrvlAssocBuildRsnIe(Rsn, sizeof(Rsn), MRVL_RSN_SUITE_TKIP, MRVL_RSN_SUITE_TKIP, MRVL_RSN_AKM_PSK, &RsnLen) == STATUS_SUCCESS);
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, Rsn, RsnLen, Ht, &Len);
    HOST_CHECK(S == STATUS_SUCCESS && Len == BASE_LEN + 24 + 11);
    HOST_CHECK(Le16(Buf + BASE_LEN + 24) == 221);

    /* TKIP group with CCMP pairwise keeps HT. */
    HOST_CHECK(MrvlAssocBuildRsnIe(Rsn, sizeof(Rsn), MRVL_RSN_SUITE_TKIP, MRVL_RSN_SUITE_CCMP, MRVL_RSN_AKM_PSK, &RsnLen) == STATUS_SUCCESS);
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, Rsn, RsnLen, Ht, &Len);
    HOST_CHECK(S == STATUS_SUCCESS && Len == BASE_LEN + 24 + 41);
}

/* A BSS that requires spectrum management (capability bit 8, as the home AP's 5 GHz BSS on channel 56 sets it) is
 * joined as an 802.11h station: the capability bit stays set and the request carries Power Capability (element 33),
 * the firmware's local power constraint TLV (32: channel, the AP's constraint) and Supported Channels (element 36,
 * passed through in TLV 0x010A) listing the driver's subbands of that band (IEEE 802.11 elements 33 and 36;
 * mwifiex 11h.c, facts only). They come after every other TLV. A BSS without the bit gets none of them, even when it
 * sends a power constraint element, as the 2.4 GHz BSS of the same AP does. */
static void TestSpectrum(void)
{
    static MRVL_BSS_ENTRY Bss;
    static const UCHAR PowerConstraint[] = { 32, 1, 3 };
    static const UCHAR Tlvs5[] = { 33, 0, 2, 0, 0, 0, 32, 0, 2, 0, 56, 3, 0x0A, 0x01, 8, 0, 36, 6, 36, 8, 100, 11, 149, 5 };
    static const UCHAR Tlvs24[] = { 33, 0, 2, 0, 0, 0, 32, 0, 2, 0, 6, 0, 0x0A, 0x01, 4, 0, 36, 2, 1, 11 };
    UCHAR Buf[512], Ht[MRVL_HT_CAP_LENGTH], Rsn[64];
    ULONG Len, RsnLen;

    memset(&Bss, 0, sizeof(Bss));
    memcpy(Bss.Bssid, "\x24\x79\xef\x42\x77\x03", 6);
    Bss.BeaconPeriod = 100;
    Bss.Capability = 0x1931;
    Bss.Channel = 56;
    Bss.SsidLength = 3;
    memcpy(Bss.Ssid, "abc", 3);
    SetIes(&Bss, PowerConstraint, sizeof(PowerConstraint), NULL, 0, NULL, 0);

    HOST_CHECK(MrvlAssocSpectrumManagement(&Bss));
    HOST_CHECK(MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, NULL, &Len) == STATUS_SUCCESS);
    HOST_CHECK(Len == BASE_LEN + sizeof(Tlvs5));
    HOST_CHECK(Le16(Buf + 6) == 0x0131);
    HOST_CHECK(Buf[BASE_LEN - 7] == MRVL_SCAN_BAND_5GHZ && Buf[BASE_LEN - 6] == 56);
    HOST_CHECK(memcmp(Buf + BASE_LEN, Tlvs5, sizeof(Tlvs5)) == 0);

    /* The exact length fits; one byte less does not, and nothing is reported. */
    HOST_CHECK(MrvlAssocBuild(Buf, BASE_LEN + sizeof(Tlvs5), &Bss, NULL, 0, NULL, &Len) == STATUS_SUCCESS);
    HOST_CHECK(MrvlAssocBuild(Buf, BASE_LEN + sizeof(Tlvs5) - 1, &Bss, NULL, 0, NULL, &Len) == STATUS_BUFFER_TOO_SMALL && Len == 0);

    /* No power constraint element: constraint 0. */
    SetIes(&Bss, NULL, 0, NULL, 0, NULL, 0);
    HOST_CHECK(MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, NULL, &Len) == STATUS_SUCCESS);
    HOST_CHECK(Len == BASE_LEN + sizeof(Tlvs5) && Buf[BASE_LEN + 11] == 0);

    /* RSN, HT and WMM come first, the 802.11h TLVs last. */
    SetIes(&Bss, HtIe, sizeof(HtIe), WmmParamIe, sizeof(WmmParamIe), PowerConstraint, sizeof(PowerConstraint));
    HOST_CHECK(MrvlAssocBuildHtCap(0x00000FA3, 0x25830033, 0x22, Ht) == STATUS_SUCCESS);
    HOST_CHECK(MrvlAssocBuildRsnIe(Rsn, sizeof(Rsn), MRVL_RSN_SUITE_CCMP, MRVL_RSN_SUITE_CCMP, MRVL_RSN_AKM_PSK, &RsnLen) == STATUS_SUCCESS);
    HOST_CHECK(MrvlAssocBuild(Buf, sizeof(Buf), &Bss, Rsn, RsnLen, Ht, &Len) == STATUS_SUCCESS);
    HOST_CHECK(Len == BASE_LEN + 24 + 30 + 11 + sizeof(Tlvs5));
    HOST_CHECK(Le16(Buf + BASE_LEN) == 48 && Le16(Buf + BASE_LEN + 24) == 45 && Le16(Buf + BASE_LEN + 54) == 221);
    HOST_CHECK(memcmp(Buf + BASE_LEN + 65, Tlvs5, sizeof(Tlvs5)) == 0);

    /* A 2.4 GHz BSS with the bit lists the 2.4 GHz subband. */
    Bss.Channel = 6;
    SetIes(&Bss, NULL, 0, NULL, 0, NULL, 0);
    HOST_CHECK(MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, NULL, &Len) == STATUS_SUCCESS);
    HOST_CHECK(Len == BASE_LEN + sizeof(Tlvs24));
    HOST_CHECK(memcmp(Buf + BASE_LEN, Tlvs24, sizeof(Tlvs24)) == 0);

    /* No spectrum management bit: no 802.11h TLV and the bit stays clear, power constraint element or not. */
    Bss.Capability = 0x1C31;
    Bss.Channel = 5;
    SetIes(&Bss, PowerConstraint, sizeof(PowerConstraint), NULL, 0, NULL, 0);
    HOST_CHECK(!MrvlAssocSpectrumManagement(&Bss));
    HOST_CHECK(MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, NULL, &Len) == STATUS_SUCCESS);
    HOST_CHECK(Len == BASE_LEN);
    HOST_CHECK(Le16(Buf + 6) == (0x1C31 & 0x25FF));
    Bss.Capability = 0x0031;
    Bss.Channel = 36;
    HOST_CHECK(!MrvlAssocSpectrumManagement(&Bss));
    HOST_CHECK(MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, NULL, &Len) == STATUS_SUCCESS && Len == BASE_LEN);
}

/* 40 MHz, 5 GHz only, as the Windows RT driver of the same card runs (2.4GhzAutoUse40MHz 0, 5GhzAutoUse40MHz 1). The
 * association keeps the card's 20/40 MHz capability, 40 MHz short GI and MCS 32 only for a 5 GHz BSS whose HT
 * Operation element (61, 22 bytes) names the BSS channel as primary, allows any STA channel width (HT parameters bit
 * 2) and puts the secondary channel (bits 0-1: 1 above, 3 below) on a channel of the driver's list; it then sets
 * that offset in bits 4-5 of the channel TLV's radio type (IEEE 802.11-2012 8.4.2.59; mwifiex 11n.c and fw.h
 * SET_SECONDARYCHAN, facts only). Anything else joins at 20 MHz with those three bits cleared. The link speed is the
 * highest common MCS at 40 MHz with the 800 ns guard interval (IEEE 802.11-2012 tables 20-30 to 20-33): MCS 15,
 * 270 Mbit/s, for the 2x2 card. The home AP's 5 GHz BSS is on channel 56 with its secondary below. */
static void TestHt40(void)
{
    static MRVL_BSS_ENTRY Bss;
    static const UCHAR PowerConstraint[] = { 32, 1, 0 };
    UCHAR Buf[512], Ht[MRVL_HT_CAP_LENGTH], Ht20Cap[MRVL_HT_CAP_LENGTH], Ht1[MRVL_HT_CAP_LENGTH], Rsn[64];
    UCHAR Oper[2 + 22];
    ULONG Len, RsnLen;

    memset(&Bss, 0, sizeof(Bss));
    memcpy(Bss.Bssid, "\x24\x79\xef\x42\x77\x03", 6);
    Bss.BeaconPeriod = 100;
    Bss.Capability = 0x0031;
    Bss.SsidLength = 3;
    memcpy(Bss.Ssid, "abc", 3);
    HOST_CHECK(MrvlAssocBuildHtCap(0x00000FA3, 0x25830033, 0x22, Ht) == STATUS_SUCCESS);
    HOST_CHECK(MrvlAssocBuildHtCap(0x00000FA3, 0x25830033, 0x11, Ht1) == STATUS_SUCCESS);
    Ht20(Ht, Ht20Cap);
    memset(Oper, 0, sizeof(Oper));
    Oper[0] = 61;
    Oper[1] = 22;

#define OPER(Primary, Param) (Oper[2] = (Primary), Oper[3] = (Param), \
                              SetIes(&Bss, HtIe, sizeof(HtIe), WmmParamIe, sizeof(WmmParamIe), Oper, sizeof(Oper)))
#define JOINS(Radio, Cap, Speed) \
    (MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, Ht, &Len) == STATUS_SUCCESS && Len == BASE_LEN + 41 && \
     Buf[BASE_LEN - 7] == (Radio) && Buf[BASE_LEN - 6] == Bss.Channel && \
     Le16(Buf + BASE_LEN) == 45 && memcmp(Buf + BASE_LEN + 4, (Cap), MRVL_HT_CAP_LENGTH) == 0 && \
     MrvlAssocLinkSpeed(&Bss, NULL, 0, Ht) == (Speed))

    /* Channel 56, secondary below; channel 36, secondary above. */
    Bss.Channel = 56;
    OPER(56, 0x07);
    HOST_CHECK(JOINS(0x31, Ht, 270000000ULL));
    HOST_CHECK(MrvlAssocLinkSpeed(&Bss, NULL, 0, Ht1) == 135000000ULL);
    Bss.Channel = 36;
    OPER(36, 0x05);
    HOST_CHECK(JOINS(0x11, Ht, 270000000ULL));
    Bss.Channel = 153;
    OPER(153, 0x07);
    HOST_CHECK(JOINS(0x31, Ht, 270000000ULL));

    /* CCMP keeps it, with the RSN TLV first; the 802.11h TLVs of a DFS BSS follow it. */
    Bss.Channel = 56;
    OPER(56, 0x07);
    HOST_CHECK(MrvlAssocBuildRsnIe(Rsn, sizeof(Rsn), MRVL_RSN_SUITE_CCMP, MRVL_RSN_SUITE_CCMP, MRVL_RSN_AKM_PSK, &RsnLen) == STATUS_SUCCESS);
    HOST_CHECK(MrvlAssocBuild(Buf, sizeof(Buf), &Bss, Rsn, RsnLen, Ht, &Len) == STATUS_SUCCESS && Len == BASE_LEN + 24 + 41);
    HOST_CHECK(Buf[BASE_LEN - 7] == 0x31 && memcmp(Buf + BASE_LEN + 28, Ht, MRVL_HT_CAP_LENGTH) == 0);
    HOST_CHECK(MrvlAssocLinkSpeed(&Bss, Rsn, RsnLen, Ht) == 270000000ULL);
    Bss.Capability = 0x0131;
    SetIes(&Bss, HtIe, sizeof(HtIe), WmmParamIe, sizeof(WmmParamIe), Oper, sizeof(Oper));
    memcpy(Bss.Ie + Bss.IeLength, PowerConstraint, sizeof(PowerConstraint));
    Bss.IeLength += sizeof(PowerConstraint);
    HOST_CHECK(MrvlAssocBuild(Buf, sizeof(Buf), &Bss, Rsn, RsnLen, Ht, &Len) == STATUS_SUCCESS);
    HOST_CHECK(Buf[BASE_LEN - 7] == 0x31 && memcmp(Buf + BASE_LEN + 28, Ht, MRVL_HT_CAP_LENGTH) == 0);
    HOST_CHECK(Le16(Buf + BASE_LEN + 65) == 33);
    Bss.Capability = 0x0031;

    /* 20 MHz: the AP allows only 20 MHz, names no secondary, or names one the driver does not list (32, 144, 169). */
    OPER(56, 0x03);
    HOST_CHECK(JOINS(0x01, Ht20Cap, 130000000ULL));
    OPER(56, 0x04);
    HOST_CHECK(JOINS(0x01, Ht20Cap, 130000000ULL));
    OPER(56, 0x06);
    HOST_CHECK(JOINS(0x01, Ht20Cap, 130000000ULL));
    Bss.Channel = 36;
    OPER(36, 0x07);
    HOST_CHECK(JOINS(0x01, Ht20Cap, 130000000ULL));
    Bss.Channel = 140;
    OPER(140, 0x05);
    HOST_CHECK(JOINS(0x01, Ht20Cap, 130000000ULL));
    Bss.Channel = 165;
    OPER(165, 0x05);
    HOST_CHECK(JOINS(0x01, Ht20Cap, 130000000ULL));

    /* 20 MHz: the element names another primary channel, is truncated, or is missing. */
    Bss.Channel = 56;
    OPER(60, 0x07);
    HOST_CHECK(JOINS(0x01, Ht20Cap, 130000000ULL));
    Oper[2] = 56;
    Oper[1] = 21;
    SetIes(&Bss, HtIe, sizeof(HtIe), WmmParamIe, sizeof(WmmParamIe), Oper, sizeof(Oper) - 1);
    HOST_CHECK(JOINS(0x01, Ht20Cap, 130000000ULL));
    Oper[1] = 22;
    SetIes(&Bss, HtIe, sizeof(HtIe), WmmParamIe, sizeof(WmmParamIe), NULL, 0);
    HOST_CHECK(JOINS(0x01, Ht20Cap, 130000000ULL));

    /* 2.4 GHz stays at 20 MHz, as on the home AP's channel 5 BSS, which allows 40 MHz below. */
    Bss.Channel = 5;
    OPER(5, 0x07);
    HOST_CHECK(JOINS(0x00, Ht20Cap, 130000000ULL));

    /* A card without 40 MHz joins channel 56 at 20 MHz with its own capability unchanged. */
    Bss.Channel = 56;
    OPER(56, 0x07);
    HOST_CHECK(MrvlAssocBuildHtCap(0x00000FA3, 0x25830033 & ~(1UL << 17), 0x22, Ht) == STATUS_SUCCESS);
    HOST_CHECK(JOINS(0x01, Ht, 130000000ULL));

    /* No HT association (TKIP pairwise): no HT TLV, no offset, legacy speed. */
    HOST_CHECK(MrvlAssocBuildHtCap(0x00000FA3, 0x25830033, 0x22, Ht) == STATUS_SUCCESS);
    HOST_CHECK(MrvlAssocBuildRsnIe(Rsn, sizeof(Rsn), MRVL_RSN_SUITE_TKIP, MRVL_RSN_SUITE_TKIP, MRVL_RSN_AKM_PSK, &RsnLen) == STATUS_SUCCESS);
    HOST_CHECK(MrvlAssocBuild(Buf, sizeof(Buf), &Bss, Rsn, RsnLen, Ht, &Len) == STATUS_SUCCESS && Len == BASE_LEN + 24 + 11);
    HOST_CHECK(Buf[BASE_LEN - 7] == 0x01);
    HOST_CHECK(MrvlAssocLinkSpeed(&Bss, Rsn, RsnLen, Ht) == 54000000ULL);
#undef OPER
#undef JOINS
}

int main(void)
{
    static MRVL_BSS_ENTRY Bss;
    UCHAR Buf[512], Rsn[64];
    UCHAR Ies[] = { 0, 3, 'a', 'b', 'c', 1, 8, 0x82, 0x84, 0x8B, 0x96, 0x24, 0x30, 0x48, 0x6C, 3, 1, 6, 50, 4, 0x0C, 0x12, 0x18, 0x60 };
    const UCHAR *Ie;
    ULONG Len, RsnLen, IeLen, Off;
    USHORT Cap, St, Aid;
    NTSTATUS S;

    memset(&Bss, 0, sizeof(Bss));
    memcpy(Bss.Bssid, "\x24\x79\xef\x42\x77\x02", 6);
    Bss.Capability = 0xFEFF;
    Bss.BeaconPeriod = 100;
    Bss.Channel = 6;
    Bss.SsidLength = 3;
    memcpy(Bss.Ssid, "abc", 3);
    memcpy(Bss.Ie, Ies, sizeof(Ies));
    Bss.IeLength = sizeof(Ies);

    S = MrvlAssocBuildRsnIe(Rsn, sizeof(Rsn), MRVL_RSN_SUITE_CCMP, MRVL_RSN_SUITE_CCMP, MRVL_RSN_AKM_PSK, &RsnLen);
    HOST_CHECK(S == STATUS_SUCCESS && RsnLen == 22);
    HOST_CHECK(Rsn[0] == 48 && Rsn[1] == 20 && Le16(Rsn + 2) == 1);
    HOST_CHECK(memcmp(Rsn + 4, "\x00\x0f\xac\x04", 4) == 0 && Le16(Rsn + 8) == 1);
    HOST_CHECK(memcmp(Rsn + 10, "\x00\x0f\xac\x04", 4) == 0 && Le16(Rsn + 14) == 1);
    HOST_CHECK(memcmp(Rsn + 16, "\x00\x0f\xac\x02", 4) == 0 && Le16(Rsn + 20) == 0);
    S = MrvlAssocBuildRsnIe(Rsn, sizeof(Rsn), MRVL_RSN_SUITE_TKIP, MRVL_RSN_SUITE_CCMP, MRVL_RSN_AKM_PSK, &RsnLen);
    HOST_CHECK(S == STATUS_SUCCESS && Rsn[7] == 2 && Rsn[13] == 4);
    S = MrvlAssocBuildRsnIe(Rsn, sizeof(Rsn), 9, MRVL_RSN_SUITE_CCMP, MRVL_RSN_AKM_PSK, &RsnLen);
    HOST_CHECK(S == STATUS_INVALID_PARAMETER && RsnLen == 0);
    S = MrvlAssocBuildRsnIe(Rsn, sizeof(Rsn), 4, 4, 1, &RsnLen);
    HOST_CHECK(S == STATUS_INVALID_PARAMETER);
    S = MrvlAssocBuildRsnIe(Rsn, 21, 4, 4, 2, &RsnLen);
    HOST_CHECK(S == STATUS_BUFFER_TOO_SMALL && RsnLen == 0);

    S = MrvlAssocBuildRsnIe(Rsn, sizeof(Rsn), MRVL_RSN_SUITE_CCMP, MRVL_RSN_SUITE_CCMP, MRVL_RSN_AKM_PSK, &RsnLen);
    HOST_CHECK(S == STATUS_SUCCESS && RsnLen == 22);

    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, NULL, &Len);
    HOST_CHECK(S == STATUS_SUCCESS);
    HOST_CHECK(memcmp(Buf, Bss.Bssid, 6) == 0);
    HOST_CHECK(Le16(Buf + 6) == (0xFEFF & 0x25FF));
    HOST_CHECK(Le16(Buf + 8) == 10 && Le16(Buf + 10) == 100 && Buf[12] == 0);
    Off = 13;
    HOST_CHECK(Le16(Buf + Off) == 0 && Le16(Buf + Off + 2) == 3 && memcmp(Buf + Off + 4, "abc", 3) == 0);
    Off += 4 + 3;
    HOST_CHECK(Le16(Buf + Off) == 3 && Le16(Buf + Off + 2) == 1 && Buf[Off + 4] == 6);
    Off += 5;
    HOST_CHECK(Le16(Buf + Off) == 4 && Le16(Buf + Off + 2) == 6);
    for (IeLen = 0; IeLen < 6; IeLen++) HOST_CHECK(Buf[Off + 4 + IeLen] == 0);
    Off += 10;
    HOST_CHECK(Le16(Buf + Off) == 1 && Le16(Buf + Off + 2) == 12);
    HOST_CHECK(memcmp(Buf + Off + 4, "\x82\x84\x8B\x96\x24\x30\x48\x6C\x0C\x12\x18\x60", 12) == 0);
    Off += 4 + 12;
    HOST_CHECK(Le16(Buf + Off) == 0x011F && Le16(Buf + Off + 2) == 2 && Le16(Buf + Off + 4) == 0);
    Off += 6;
    HOST_CHECK(Le16(Buf + Off) == 0x0101 && Le16(Buf + Off + 2) == 7);
    HOST_CHECK(Buf[Off + 4] == 0 && Buf[Off + 5] == 6);
    Off += 4 + 7;
    HOST_CHECK(Off == Len);

    Bss.Channel = 149;
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, Rsn, RsnLen, NULL, &Len);
    HOST_CHECK(S == STATUS_SUCCESS);
    HOST_CHECK(Buf[Len - 24 - 7] == 1 && Buf[Len - 24 - 6] == 149);
    HOST_CHECK(Le16(Buf + Len - 24) == 48 && Le16(Buf + Len - 22) == 20 && memcmp(Buf + Len - 20, Rsn + 2, 20) == 0);

    S = MrvlAssocBuild(Buf, 20, &Bss, NULL, 0, NULL, &Len);
    HOST_CHECK(S == STATUS_BUFFER_TOO_SMALL && Len == 0);
    Bss.Channel = 0;
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, NULL, &Len);
    HOST_CHECK(S == STATUS_INVALID_PARAMETER);
    Bss.Channel = 6;
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, Rsn, 5, NULL, &Len);
    HOST_CHECK(S == STATUS_INVALID_PARAMETER);
    Rsn[0] = 0xDD;
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, Rsn, RsnLen, NULL, &Len);
    HOST_CHECK(S == STATUS_INVALID_PARAMETER);

    Bss.Ie[0] = 99;
    Bss.IeLength = 2;
    Bss.Ie[1] = 0;
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, NULL, &Len);
    HOST_CHECK(S == STATUS_NOT_SUPPORTED && Len == 0);
    Bss.Ie[0] = 1;
    Bss.Ie[1] = 3;
    Bss.IeLength = 3;
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, NULL, &Len);
    HOST_CHECK(S == STATUS_NOT_SUPPORTED);
    Bss.Ie[0] = 1; Bss.Ie[1] = 2; Bss.Ie[2] = 0x02; Bss.Ie[3] = 0x03; Bss.IeLength = 4;
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, NULL, &Len);
    HOST_CHECK(S == STATUS_SUCCESS);

    {
        UCHAR Rsp[] = { 0x31, 0x04, 0x00, 0x00, 0x01, 0xC0, 1, 2, 3 };

        S = MrvlAssocParse(Rsp, sizeof(Rsp), &Cap, &St, &Aid, &Ie, &IeLen);
        HOST_CHECK(S == STATUS_SUCCESS && Cap == 0x0431 && St == 0 && Aid == 1 && IeLen == 3 && Ie == Rsp + 6);
        Rsp[2] = 0x11; Rsp[3] = 0x00;
        S = MrvlAssocParse(Rsp, 6, &Cap, &St, &Aid, &Ie, &IeLen);
        HOST_CHECK(S == STATUS_SUCCESS && St == 0x11 && IeLen == 0);
        S = MrvlAssocParse(Rsp, 5, &Cap, &St, &Aid, &Ie, &IeLen);
        HOST_CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR && Ie == NULL && IeLen == 0 && St == 0);
    }

    TestHtCap();
    TestHtTxConfig();
    TestHtWmm();
    TestConnectWiring();
    TestLinkSpeed();
    TestSpectrum();
    TestHt40();

    return HOST_CHECK_DONE();
}
