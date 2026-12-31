/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell 802_11_ASSOCIATE command construction and response parsing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define MRVL_TLV_PHY_DS                 3
#define MRVL_TLV_CF                     4
#define MRVL_TLV_SUPPORTED_RATES        1
#define MRVL_TLV_AUTH_TYPE              0x011F
#define MRVL_TLV_PASSTHROUGH            0x010A

#define MRVL_IE_SUPPORTED_RATES         1
#define MRVL_IE_EXTENDED_RATES          50
#define MRVL_IE_RSN                     48
#define MRVL_IE_HT_CAPABILITIES         45
#define MRVL_IE_HT_OPERATION            61
#define MRVL_IE_POWER_CONSTRAINT        32
#define MRVL_IE_POWER_CAPABILITY        33
#define MRVL_IE_SUPPORTED_CHANNELS      36
#define MRVL_IE_VENDOR                  221

#define MRVL_HT_CAP_LENGTH              26
#define MRVL_HT_CAP_SM_PS_DISABLED      0x000C
#define MRVL_HT_CAP_WIDTH_40            0x0002
#define MRVL_HT_CAP_SGI_40              0x0040
#define MRVL_HT_CAP_LDPC                0x0001
#define MRVL_HT_CAP_GREENFIELD          0x0010
#define MRVL_HT_CAP_SGI_20              0x0020
#define MRVL_HT_CAP_TX_STBC             0x0080
#define MRVL_HT_CAP_RX_STBC_1           0x0100
#define MRVL_HT_AMPDU_64K               0x03
#define MRVL_HT_MCS_OFFSET              3
#define MRVL_HT_MCS_RX_MASK_MAX         4
#define MRVL_HT_MCS_TX_PARAMS_OFFSET    15
#define MRVL_HT_MCS_TX_DEFINED          0x01
#define MRVL_HT_MCS32_OFFSET            (MRVL_HT_MCS_OFFSET + 4)
#define MRVL_HT_MCS32                   0x01
#define MRVL_HT_OPER_LENGTH             22
#define MRVL_HT_OPER_SECONDARY_MASK     0x03
#define MRVL_HT_OPER_SECONDARY_ABOVE    1
#define MRVL_HT_OPER_SECONDARY_BELOW    3
#define MRVL_HT_OPER_WIDTH_ANY          0x04
#define MRVL_HT_40_SECONDARY_DISTANCE   4

#define MRVL_FW_CAP_11N                 (1UL << 11)
#define MRVL_DEV_CAP_WIDTH_40           (1UL << 17)
#define MRVL_DEV_CAP_RX_LDPC            (1UL << 22)
#define MRVL_DEV_CAP_SHORT_GI_20        (1UL << 23)
#define MRVL_DEV_CAP_SHORT_GI_40        (1UL << 24)
#define MRVL_DEV_CAP_TX_STBC            (1UL << 25)
#define MRVL_DEV_CAP_RX_STBC            (1UL << 26)
#define MRVL_DEV_CAP_GREENFIELD         (1UL << 29)
#define MRVL_DEV_MCS_RX_STREAMS_MASK    0x0F

#define MRVL_HT_TX_CFG_WIDTH_40         0x0002
#define MRVL_HT_TX_CFG_GREENFIELD       0x0010
#define MRVL_HT_TX_CFG_SGI_20           0x0020
#define MRVL_HT_TX_CFG_SGI_40           0x0040
#define MRVL_HT_TX_CFG_BODY_LENGTH      8

#define MRVL_WMM_INFO_LENGTH            7
#define MRVL_WMM_OUI_TYPE               2
#define MRVL_WMM_INFO_SUBTYPE           0
#define MRVL_WMM_PARAM_SUBTYPE          1
#define MRVL_WMM_VERSION                1

#define MRVL_ASSOC_FIXED_LEN            13
#define MRVL_ASSOC_LISTEN_INTERVAL      10
#define MRVL_ASSOC_RSP_FIXED_LEN        6
#define MRVL_ASSOC_CAP_MASK             0x25FF
#define MRVL_ASSOC_MAX_RATES            12
#define MRVL_ASSOC_AUTH_OPEN            0
#define MRVL_ASSOC_AID_MASK             0x3FFF
#define MRVL_ASSOC_BAND_2GHZ_LAST_CH    14
#define MRVL_ASSOC_CAP_SPECTRUM_MGMT    0x0100
#define MRVL_ASSOC_RADIO_SECONDARY_SHIFT 4
#define MRVL_ASSOC_11H_TLVS_LEN         (MRVL_TLV_HDR_LEN + 2 + MRVL_TLV_HDR_LEN + 2 + MRVL_TLV_HDR_LEN + 2)

#define MRVL_RSN_IE_LENGTH              22
#define MRVL_RSN_SUITE_TKIP             2
#define MRVL_RSN_SUITE_CCMP             4
#define MRVL_RSN_PAIRWISE_SUITE_OFFSET  13
#define MRVL_RSN_AKM_PSK                2

NTSTATUS
MrvlAssocBuildRsnIe(
    _Out_writes_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _In_ UCHAR GroupSuite,
    _In_ UCHAR PairwiseSuite,
    _In_ UCHAR AkmSuite,
    _Out_ PULONG Length);

NTSTATUS
MrvlAssocBuildHtCap(
    _In_ ULONG FwCapInfo,
    _In_ ULONG Dot11nDevCap,
    _In_ UCHAR DevMcsSupport,
    _Out_writes_bytes_(MRVL_HT_CAP_LENGTH) PUCHAR HtCap);

USHORT
MrvlAssocHtTxConfig(
    _In_ ULONG FwCapInfo,
    _In_ ULONG Dot11nDevCap);

BOOLEAN
MrvlAssocSpectrumManagement(
    _In_ const MRVL_BSS_ENTRY *Bss);

NTSTATUS
MrvlAssocBuild(
    _Out_writes_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _In_ const MRVL_BSS_ENTRY *Bss,
    _In_reads_bytes_opt_(RsnLength) const UCHAR *RsnIe,
    _In_ ULONG RsnLength,
    _In_reads_bytes_opt_(MRVL_HT_CAP_LENGTH) const UCHAR *HtCap,
    _Out_ PULONG Length);

BOOLEAN
MrvlAssocUseHt(
    _In_ const MRVL_BSS_ENTRY *Bss,
    _In_reads_bytes_opt_(RsnLength) const UCHAR *RsnIe,
    _In_ ULONG RsnLength,
    _In_reads_bytes_opt_(MRVL_HT_CAP_LENGTH) const UCHAR *HtCap);

ULONG64
MrvlAssocLinkSpeed(
    _In_ const MRVL_BSS_ENTRY *Bss,
    _In_reads_bytes_opt_(RsnLength) const UCHAR *RsnIe,
    _In_ ULONG RsnLength,
    _In_reads_bytes_opt_(MRVL_HT_CAP_LENGTH) const UCHAR *HtCap);

NTSTATUS
MrvlAssocParse(
    _In_reads_bytes_(Length) const UCHAR *Body,
    _In_ ULONG Length,
    _Out_ PUSHORT Capability,
    _Out_ PUSHORT StatusCode,
    _Out_ PUSHORT Aid,
    _Outptr_result_bytebuffer_(*IeLength) const UCHAR **Ie,
    _Out_ PULONG IeLength);
