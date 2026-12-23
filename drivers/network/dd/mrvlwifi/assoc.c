/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell 802_11_ASSOCIATE command construction and response parsing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mrvlwifi.h"

static const UCHAR MrvlAssocCardRates[] = MRVL_SCAN_RATES_INIT;
static const USHORT MrvlAssocHtRate20[8] = { 65, 130, 195, 260, 390, 520, 585, 650 };
static const USHORT MrvlAssocHtRate40[8] = { 135, 270, 405, 540, 810, 1080, 1215, 1350 };

static
VOID
MrvlAssocPutLe16(
    _Out_ PUCHAR Destination,
    _In_ USHORT Value)
{
    Destination[0] = (UCHAR)Value;
    Destination[1] = (UCHAR)(Value >> 8);
}

static
USHORT
MrvlAssocGetLe16(
    _In_ const UCHAR *Source)
{
    return (USHORT)(Source[0] | (Source[1] << 8));
}

NTSTATUS
MrvlAssocBuildRsnIe(
    _Out_writes_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _In_ UCHAR GroupSuite,
    _In_ UCHAR PairwiseSuite,
    _In_ UCHAR AkmSuite,
    _Out_ PULONG Length)
{
    static const UCHAR Oui[3] = { 0x00, 0x0F, 0xAC };

    ASSERT(Buffer != NULL);
    ASSERT(Length != NULL);

    *Length = 0;
    if (BufferLength < MRVL_RSN_IE_LENGTH)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }
    if ((GroupSuite != MRVL_RSN_SUITE_TKIP && GroupSuite != MRVL_RSN_SUITE_CCMP) ||
        (PairwiseSuite != MRVL_RSN_SUITE_TKIP && PairwiseSuite != MRVL_RSN_SUITE_CCMP) ||
        AkmSuite != MRVL_RSN_AKM_PSK)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Buffer[0] = MRVL_IE_RSN;
    Buffer[1] = MRVL_RSN_IE_LENGTH - 2;
    MrvlAssocPutLe16(Buffer + 2, 1);
    RtlCopyMemory(Buffer + 4, Oui, sizeof(Oui));
    Buffer[7] = GroupSuite;
    MrvlAssocPutLe16(Buffer + 8, 1);
    RtlCopyMemory(Buffer + 10, Oui, sizeof(Oui));
    Buffer[13] = PairwiseSuite;
    MrvlAssocPutLe16(Buffer + 14, 1);
    RtlCopyMemory(Buffer + 16, Oui, sizeof(Oui));
    Buffer[19] = AkmSuite;
    MrvlAssocPutLe16(Buffer + 20, 0);
    *Length = MRVL_RSN_IE_LENGTH;
    return STATUS_SUCCESS;
}

static
BOOLEAN
MrvlAssocCardHasRate(
    _In_ UCHAR Rate)
{
    ULONG i;

    for (i = 0; i < sizeof(MrvlAssocCardRates); i++)
    {
        if ((MrvlAssocCardRates[i] & 0x7F) == (Rate & 0x7F))
        {
            return TRUE;
        }
    }
    return FALSE;
}

NTSTATUS
MrvlAssocBuildHtCap(
    _In_ ULONG FwCapInfo,
    _In_ ULONG Dot11nDevCap,
    _In_ UCHAR DevMcsSupport,
    _Out_writes_bytes_(MRVL_HT_CAP_LENGTH) PUCHAR HtCap)
{
    ULONG Streams = DevMcsSupport & MRVL_DEV_MCS_RX_STREAMS_MASK;
    USHORT CapInfo = MRVL_HT_CAP_SM_PS_DISABLED;

    ASSERT(HtCap != NULL);

    RtlZeroMemory(HtCap, MRVL_HT_CAP_LENGTH);
    if ((FwCapInfo & MRVL_FW_CAP_11N) == 0 || Streams == 0)
    {
        return STATUS_NOT_SUPPORTED;
    }
    if (Streams > MRVL_HT_MCS_RX_MASK_MAX)
    {
        Streams = MRVL_HT_MCS_RX_MASK_MAX;
    }

    if (Dot11nDevCap & MRVL_DEV_CAP_RX_LDPC)
    {
        CapInfo |= MRVL_HT_CAP_LDPC;
    }
    if (Dot11nDevCap & MRVL_DEV_CAP_GREENFIELD)
    {
        CapInfo |= MRVL_HT_CAP_GREENFIELD;
    }
    if (Dot11nDevCap & MRVL_DEV_CAP_SHORT_GI_20)
    {
        CapInfo |= MRVL_HT_CAP_SGI_20;
    }
    if (Dot11nDevCap & MRVL_DEV_CAP_TX_STBC)
    {
        CapInfo |= MRVL_HT_CAP_TX_STBC;
    }
    if (Dot11nDevCap & MRVL_DEV_CAP_RX_STBC)
    {
        CapInfo |= MRVL_HT_CAP_RX_STBC_1;
    }
    if (Dot11nDevCap & MRVL_DEV_CAP_WIDTH_40)
    {
        CapInfo |= MRVL_HT_CAP_WIDTH_40;
        if (Dot11nDevCap & MRVL_DEV_CAP_SHORT_GI_40)
        {
            CapInfo |= MRVL_HT_CAP_SGI_40;
        }
    }

    ASSERT((CapInfo & MRVL_HT_CAP_SGI_40) == 0 || (CapInfo & MRVL_HT_CAP_WIDTH_40) != 0);
    MrvlAssocPutLe16(HtCap, CapInfo);
    HtCap[2] = MRVL_HT_AMPDU_64K;
    RtlFillMemory(HtCap + MRVL_HT_MCS_OFFSET, Streams, 0xFF);
    if (CapInfo & MRVL_HT_CAP_WIDTH_40)
    {
        HtCap[MRVL_HT_MCS32_OFFSET] |= MRVL_HT_MCS32;
    }
    HtCap[MRVL_HT_MCS_TX_PARAMS_OFFSET] = MRVL_HT_MCS_TX_DEFINED;
    return STATUS_SUCCESS;
}

USHORT
MrvlAssocHtTxConfig(
    _In_ ULONG FwCapInfo,
    _In_ ULONG Dot11nDevCap)
{
    USHORT Config = 0;

    if ((FwCapInfo & MRVL_FW_CAP_11N) == 0)
    {
        return 0;
    }
    if (Dot11nDevCap & MRVL_DEV_CAP_WIDTH_40)
    {
        Config |= MRVL_HT_TX_CFG_WIDTH_40;
        if (Dot11nDevCap & MRVL_DEV_CAP_SHORT_GI_40)
        {
            Config |= MRVL_HT_TX_CFG_SGI_40;
        }
    }
    if (Dot11nDevCap & MRVL_DEV_CAP_GREENFIELD)
    {
        Config |= MRVL_HT_TX_CFG_GREENFIELD;
    }
    if (Dot11nDevCap & MRVL_DEV_CAP_SHORT_GI_20)
    {
        Config |= MRVL_HT_TX_CFG_SGI_20;
    }
    return Config;
}

static
BOOLEAN
MrvlAssocBssHasIe(
    _In_ const MRVL_BSS_ENTRY *Bss,
    _In_ UCHAR Id,
    _In_ BOOLEAN Wmm)
{
    static const UCHAR WmmOui[4] = { 0x00, 0x50, 0xF2, MRVL_WMM_OUI_TYPE };
    ULONG Offset = 0;

    while (Bss->IeLength - Offset >= 2)
    {
        UCHAR ElementId = Bss->Ie[Offset];
        ULONG ElementLength = Bss->Ie[Offset + 1];
        const UCHAR *Body = Bss->Ie + Offset + 2;

        if (ElementLength > Bss->IeLength - Offset - 2)
        {
            break;
        }
        if (ElementId == Id)
        {
            if (!Wmm)
            {
                return TRUE;
            }
            if (ElementLength >= sizeof(WmmOui) + 2 &&
                RtlEqualMemory(Body, WmmOui, sizeof(WmmOui)) &&
                (Body[4] == MRVL_WMM_INFO_SUBTYPE || Body[4] == MRVL_WMM_PARAM_SUBTYPE) &&
                Body[5] == MRVL_WMM_VERSION)
            {
                return TRUE;
            }
        }
        Offset += 2 + ElementLength;
    }
    return FALSE;
}

static
const UCHAR *
MrvlAssocBssIe(
    _In_ const MRVL_BSS_ENTRY *Bss,
    _In_ UCHAR Id,
    _In_ ULONG MinLength)
{
    ULONG Offset = 0;

    while (Bss->IeLength - Offset >= 2)
    {
        ULONG ElementLength = Bss->Ie[Offset + 1];

        if (ElementLength > Bss->IeLength - Offset - 2)
        {
            break;
        }
        if (Bss->Ie[Offset] == Id)
        {
            return ElementLength >= MinLength ? Bss->Ie + Offset + 2 : NULL;
        }
        Offset += 2 + ElementLength;
    }
    return NULL;
}

static
BOOLEAN
MrvlAssocUseHt(
    _In_ const MRVL_BSS_ENTRY *Bss,
    _In_reads_bytes_opt_(RsnLength) const UCHAR *RsnIe,
    _In_ ULONG RsnLength,
    _In_reads_bytes_opt_(MRVL_HT_CAP_LENGTH) const UCHAR *HtCap)
{
    return HtCap != NULL &&
           MrvlAssocBssHasIe(Bss, MRVL_IE_VENDOR, TRUE) &&
           MrvlAssocBssHasIe(Bss, MRVL_IE_HT_CAPABILITIES, FALSE) &&
           (RsnLength == 0 || (RsnLength > MRVL_RSN_PAIRWISE_SUITE_OFFSET &&
                               RsnIe[MRVL_RSN_PAIRWISE_SUITE_OFFSET] == MRVL_RSN_SUITE_CCMP));
}

static
BOOLEAN
MrvlAssocHasChannel(
    _In_ UCHAR Band,
    _In_ ULONG Number)
{
    ULONG i;

    for (i = 0; i < MRVL_SCAN_CHANNEL_COUNT; i++)
    {
        if (MrvlScanChannels[i].Band == Band && MrvlScanChannels[i].Number == Number)
        {
            return TRUE;
        }
    }
    return FALSE;
}

static
UCHAR
MrvlAssocSecondaryChannel(
    _In_ const MRVL_BSS_ENTRY *Bss,
    _In_reads_bytes_(MRVL_HT_CAP_LENGTH) const UCHAR *HtCap)
{
    const UCHAR *Operation;
    UCHAR Secondary;
    ULONG Number;

    ASSERT(Bss != NULL);
    ASSERT(HtCap != NULL);

    if ((MrvlAssocGetLe16(HtCap) & MRVL_HT_CAP_WIDTH_40) == 0 || Bss->Channel <= MRVL_ASSOC_BAND_2GHZ_LAST_CH)
    {
        return 0;
    }
    Operation = MrvlAssocBssIe(Bss, MRVL_IE_HT_OPERATION, MRVL_HT_OPER_LENGTH);
    if (Operation == NULL || Operation[0] != Bss->Channel || (Operation[1] & MRVL_HT_OPER_WIDTH_ANY) == 0)
    {
        return 0;
    }
    Secondary = Operation[1] & MRVL_HT_OPER_SECONDARY_MASK;
    if (Secondary == MRVL_HT_OPER_SECONDARY_ABOVE)
    {
        Number = (ULONG)Bss->Channel + MRVL_HT_40_SECONDARY_DISTANCE;
    }
    else if (Secondary == MRVL_HT_OPER_SECONDARY_BELOW)
    {
        Number = (ULONG)Bss->Channel - MRVL_HT_40_SECONDARY_DISTANCE;
    }
    else
    {
        return 0;
    }
    return MrvlAssocHasChannel(MRVL_SCAN_BAND_5GHZ, Number) ? Secondary : 0;
}

static
ULONG
MrvlAssocCommonRates(
    _In_ const MRVL_BSS_ENTRY *Bss,
    _Out_writes_(MRVL_ASSOC_MAX_RATES) PUCHAR Rates)
{
    ULONG Offset = 0;
    ULONG Count = 0;

    while (Bss->IeLength - Offset >= 2)
    {
        UCHAR Id = Bss->Ie[Offset];
        ULONG ElementLength = Bss->Ie[Offset + 1];
        ULONG i;

        if (ElementLength > Bss->IeLength - Offset - 2)
        {
            break;
        }
        if (Id == MRVL_IE_SUPPORTED_RATES || Id == MRVL_IE_EXTENDED_RATES)
        {
            for (i = 0; i < ElementLength && Count < MRVL_ASSOC_MAX_RATES; i++)
            {
                UCHAR Rate = Bss->Ie[Offset + 2 + i];

                if (MrvlAssocCardHasRate(Rate))
                {
                    Rates[Count++] = Rate;
                }
            }
        }
        Offset += 2 + ElementLength;
    }
    return Count;
}

BOOLEAN
MrvlAssocSpectrumManagement(
    _In_ const MRVL_BSS_ENTRY *Bss)
{
    ASSERT(Bss != NULL);

    return (Bss->Capability & MRVL_ASSOC_CAP_SPECTRUM_MGMT) != 0;
}

static
ULONG
MrvlAssocSubbands(
    _In_ UCHAR Band,
    _Out_writes_opt_(MRVL_SCAN_CHANNEL_COUNT * 2) PUCHAR Subbands)
{
    UCHAR Step = Band == MRVL_SCAN_BAND_5GHZ ? 4 : 1;
    ULONG Count = 0;
    ULONG i;

    for (i = 0; i < MRVL_SCAN_CHANNEL_COUNT; i++)
    {
        const MRVL_SCAN_CHANNEL *Channel = &MrvlScanChannels[i];

        if (Channel->Band != Band)
        {
            continue;
        }
        if (Count != 0 &&
            Channel->Number == (UCHAR)(MrvlScanChannels[i - 1].Number + Step) &&
            MrvlScanChannels[i - 1].Band == Band)
        {
            if (Subbands != NULL)
            {
                Subbands[2 * (Count - 1) + 1]++;
            }
            continue;
        }
        if (Subbands != NULL)
        {
            Subbands[2 * Count] = Channel->Number;
            Subbands[2 * Count + 1] = 1;
        }
        Count++;
    }
    ASSERT(Count <= MRVL_SCAN_CHANNEL_COUNT);
    return Count * 2;
}

NTSTATUS
MrvlAssocBuild(
    _Out_writes_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _In_ const MRVL_BSS_ENTRY *Bss,
    _In_reads_bytes_opt_(RsnLength) const UCHAR *RsnIe,
    _In_ ULONG RsnLength,
    _In_reads_bytes_opt_(MRVL_HT_CAP_LENGTH) const UCHAR *HtCap,
    _Out_ PULONG Length)
{
    static const UCHAR WmmInfo[MRVL_WMM_INFO_LENGTH] =
        { 0x00, 0x50, 0xF2, MRVL_WMM_OUI_TYPE, MRVL_WMM_INFO_SUBTYPE, MRVL_WMM_VERSION, 0x00 };
    UCHAR Rates[MRVL_ASSOC_MAX_RATES];
    ULONG RateCount;
    ULONG Needed;
    ULONG Offset;
    ULONG SubbandLength = 0;
    UCHAR Band;
    UCHAR Secondary = 0;
    const UCHAR *Constraint;
    BOOLEAN Spectrum;
    BOOLEAN Wmm;
    BOOLEAN Ht;

    ASSERT(Buffer != NULL);
    ASSERT(Bss != NULL);
    ASSERT(Length != NULL);

    *Length = 0;
    if (Bss->SsidLength > MRVL_SCAN_MAX_SSID_LENGTH ||
        Bss->Channel == 0 ||
        Bss->IeLength > MRVL_BSS_MAX_IE_LENGTH ||
        (RsnLength != 0 && (RsnIe == NULL || RsnLength < 2 || RsnIe[0] != MRVL_IE_RSN ||
                            RsnLength != (ULONG)RsnIe[1] + 2)))
    {
        return STATUS_INVALID_PARAMETER;
    }

    RateCount = MrvlAssocCommonRates(Bss, Rates);
    if (RateCount == 0)
    {
        return STATUS_NOT_SUPPORTED;
    }

    Needed = MRVL_ASSOC_FIXED_LEN +
             MRVL_TLV_HDR_LEN + Bss->SsidLength +
             MRVL_TLV_HDR_LEN + 1 +
             MRVL_TLV_HDR_LEN + 6 +
             MRVL_TLV_HDR_LEN + RateCount +
             MRVL_TLV_HDR_LEN + 2 +
             MRVL_TLV_HDR_LEN + MRVL_SCAN_CHAN_ENTRY_LEN;
    if (RsnLength != 0)
    {
        Needed += MRVL_TLV_HDR_LEN + RsnLength - 2;
    }
    Wmm = MrvlAssocBssHasIe(Bss, MRVL_IE_VENDOR, TRUE);
    Ht = MrvlAssocUseHt(Bss, RsnIe, RsnLength, HtCap);
    ASSERT(!Ht || Wmm);
    if (Ht)
    {
        Needed += MRVL_TLV_HDR_LEN + MRVL_HT_CAP_LENGTH;
        Secondary = MrvlAssocSecondaryChannel(Bss, HtCap);
    }
    ASSERT(Secondary == 0 || Secondary == MRVL_HT_OPER_SECONDARY_ABOVE || Secondary == MRVL_HT_OPER_SECONDARY_BELOW);
    if (Wmm)
    {
        Needed += MRVL_TLV_HDR_LEN + MRVL_WMM_INFO_LENGTH;
    }
    Band = Bss->Channel > MRVL_ASSOC_BAND_2GHZ_LAST_CH ? MRVL_SCAN_BAND_5GHZ : MRVL_SCAN_BAND_2GHZ;
    ASSERT(Secondary == 0 || Band == MRVL_SCAN_BAND_5GHZ);
    Spectrum = MrvlAssocSpectrumManagement(Bss);
    if (Spectrum)
    {
        SubbandLength = MrvlAssocSubbands(Band, NULL);
        ASSERT(SubbandLength != 0);
        ASSERT(SubbandLength <= MAXUCHAR);
        Needed += MRVL_ASSOC_11H_TLVS_LEN + SubbandLength;
    }
    if (Needed > MRVL_CMD_MAX_BODY)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (BufferLength < Needed)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    RtlZeroMemory(Buffer, Needed);
    RtlCopyMemory(Buffer, Bss->Bssid, MRVL_ADDRESS_LENGTH);
    MrvlAssocPutLe16(Buffer + 6, (USHORT)(Bss->Capability & MRVL_ASSOC_CAP_MASK));
    MrvlAssocPutLe16(Buffer + 8, MRVL_ASSOC_LISTEN_INTERVAL);
    MrvlAssocPutLe16(Buffer + 10, Bss->BeaconPeriod);
    Offset = MRVL_ASSOC_FIXED_LEN;

    MrvlAssocPutLe16(Buffer + Offset, MRVL_TLV_SSID);
    MrvlAssocPutLe16(Buffer + Offset + 2, Bss->SsidLength);
    RtlCopyMemory(Buffer + Offset + MRVL_TLV_HDR_LEN, Bss->Ssid, Bss->SsidLength);
    Offset += MRVL_TLV_HDR_LEN + Bss->SsidLength;

    MrvlAssocPutLe16(Buffer + Offset, MRVL_TLV_PHY_DS);
    MrvlAssocPutLe16(Buffer + Offset + 2, 1);
    Buffer[Offset + MRVL_TLV_HDR_LEN] = Bss->Channel;
    Offset += MRVL_TLV_HDR_LEN + 1;

    MrvlAssocPutLe16(Buffer + Offset, MRVL_TLV_CF);
    MrvlAssocPutLe16(Buffer + Offset + 2, 6);
    Offset += MRVL_TLV_HDR_LEN + 6;

    MrvlAssocPutLe16(Buffer + Offset, MRVL_TLV_SUPPORTED_RATES);
    MrvlAssocPutLe16(Buffer + Offset + 2, (USHORT)RateCount);
    RtlCopyMemory(Buffer + Offset + MRVL_TLV_HDR_LEN, Rates, RateCount);
    Offset += MRVL_TLV_HDR_LEN + RateCount;

    MrvlAssocPutLe16(Buffer + Offset, MRVL_TLV_AUTH_TYPE);
    MrvlAssocPutLe16(Buffer + Offset + 2, 2);
    MrvlAssocPutLe16(Buffer + Offset + MRVL_TLV_HDR_LEN, MRVL_ASSOC_AUTH_OPEN);
    Offset += MRVL_TLV_HDR_LEN + 2;

    MrvlAssocPutLe16(Buffer + Offset, MRVL_TLV_CHANLIST);
    MrvlAssocPutLe16(Buffer + Offset + 2, MRVL_SCAN_CHAN_ENTRY_LEN);
    Buffer[Offset + MRVL_TLV_HDR_LEN] = (UCHAR)(Band | (Secondary << MRVL_ASSOC_RADIO_SECONDARY_SHIFT));
    Buffer[Offset + MRVL_TLV_HDR_LEN + 1] = Bss->Channel;
    Offset += MRVL_TLV_HDR_LEN + MRVL_SCAN_CHAN_ENTRY_LEN;

    if (RsnLength != 0)
    {
        MrvlAssocPutLe16(Buffer + Offset, MRVL_IE_RSN);
        MrvlAssocPutLe16(Buffer + Offset + 2, (USHORT)(RsnLength - 2));
        RtlCopyMemory(Buffer + Offset + MRVL_TLV_HDR_LEN, RsnIe + 2, RsnLength - 2);
        Offset += MRVL_TLV_HDR_LEN + RsnLength - 2;
    }

    if (Ht)
    {
        MrvlAssocPutLe16(Buffer + Offset, MRVL_IE_HT_CAPABILITIES);
        MrvlAssocPutLe16(Buffer + Offset + 2, MRVL_HT_CAP_LENGTH);
        RtlCopyMemory(Buffer + Offset + MRVL_TLV_HDR_LEN, HtCap, MRVL_HT_CAP_LENGTH);
        if (Secondary == 0)
        {
            Buffer[Offset + MRVL_TLV_HDR_LEN] &= (UCHAR)~(MRVL_HT_CAP_WIDTH_40 | MRVL_HT_CAP_SGI_40);
            Buffer[Offset + MRVL_TLV_HDR_LEN + MRVL_HT_MCS32_OFFSET] &= (UCHAR)~MRVL_HT_MCS32;
        }
        Offset += MRVL_TLV_HDR_LEN + MRVL_HT_CAP_LENGTH;
    }

    if (Wmm)
    {
        MrvlAssocPutLe16(Buffer + Offset, MRVL_IE_VENDOR);
        MrvlAssocPutLe16(Buffer + Offset + 2, MRVL_WMM_INFO_LENGTH);
        RtlCopyMemory(Buffer + Offset + MRVL_TLV_HDR_LEN, WmmInfo, sizeof(WmmInfo));
        Offset += MRVL_TLV_HDR_LEN + MRVL_WMM_INFO_LENGTH;
    }

    if (Spectrum)
    {
        MrvlAssocPutLe16(Buffer + Offset, MRVL_IE_POWER_CAPABILITY);
        MrvlAssocPutLe16(Buffer + Offset + 2, 2);
        Offset += MRVL_TLV_HDR_LEN + 2;

        Constraint = MrvlAssocBssIe(Bss, MRVL_IE_POWER_CONSTRAINT, 1);
        MrvlAssocPutLe16(Buffer + Offset, MRVL_IE_POWER_CONSTRAINT);
        MrvlAssocPutLe16(Buffer + Offset + 2, 2);
        Buffer[Offset + MRVL_TLV_HDR_LEN] = Bss->Channel;
        Buffer[Offset + MRVL_TLV_HDR_LEN + 1] = Constraint != NULL ? Constraint[0] : 0;
        Offset += MRVL_TLV_HDR_LEN + 2;

        MrvlAssocPutLe16(Buffer + Offset, MRVL_TLV_PASSTHROUGH);
        MrvlAssocPutLe16(Buffer + Offset + 2, (USHORT)(2 + SubbandLength));
        Buffer[Offset + MRVL_TLV_HDR_LEN] = MRVL_IE_SUPPORTED_CHANNELS;
        Buffer[Offset + MRVL_TLV_HDR_LEN + 1] = (UCHAR)SubbandLength;
        (VOID)MrvlAssocSubbands(Band, Buffer + Offset + MRVL_TLV_HDR_LEN + 2);
        Offset += MRVL_TLV_HDR_LEN + 2 + SubbandLength;
    }

    ASSERT(Offset == Needed);
    *Length = Offset;
    return STATUS_SUCCESS;
}

ULONG64
MrvlAssocLinkSpeed(
    _In_ const MRVL_BSS_ENTRY *Bss,
    _In_reads_bytes_opt_(RsnLength) const UCHAR *RsnIe,
    _In_ ULONG RsnLength,
    _In_reads_bytes_opt_(MRVL_HT_CAP_LENGTH) const UCHAR *HtCap)
{
    UCHAR Rates[MRVL_ASSOC_MAX_RATES];
    const UCHAR *ApHtCap;
    const USHORT *HtRates;
    ULONG64 Best = 0;
    ULONG Count;
    ULONG i;

    ASSERT(Bss != NULL);
    ASSERT(Bss->IeLength <= MRVL_BSS_MAX_IE_LENGTH);
    ASSERT(RsnLength == 0 || RsnIe != NULL);

    ApHtCap = MrvlAssocUseHt(Bss, RsnIe, RsnLength, HtCap) ?
              MrvlAssocBssIe(Bss, MRVL_IE_HT_CAPABILITIES, MRVL_HT_CAP_LENGTH) : NULL;
    if (ApHtCap != NULL)
    {
        HtRates = MrvlAssocSecondaryChannel(Bss, HtCap) != 0 ? MrvlAssocHtRate40 : MrvlAssocHtRate20;
        for (i = 0; i < MRVL_HT_MCS_RX_MASK_MAX * 8; i++)
        {
            UCHAR Bit = (UCHAR)(1 << (i % 8));

            if ((HtCap[MRVL_HT_MCS_OFFSET + i / 8] & ApHtCap[MRVL_HT_MCS_OFFSET + i / 8] & Bit) != 0)
            {
                Best = max(Best, (ULONG64)HtRates[i % 8] * (i / 8 + 1) * 100000);
            }
        }
        if (Best != 0)
        {
            return Best;
        }
    }

    Count = MrvlAssocCommonRates(Bss, Rates);
    ASSERT(Count <= MRVL_ASSOC_MAX_RATES);
    for (i = 0; i < Count; i++)
    {
        Best = max(Best, (ULONG64)(Rates[i] & 0x7F) * 500000);
    }
    return Best;
}

NTSTATUS
MrvlAssocParse(
    _In_reads_bytes_(Length) const UCHAR *Body,
    _In_ ULONG Length,
    _Out_ PUSHORT Capability,
    _Out_ PUSHORT StatusCode,
    _Out_ PUSHORT Aid,
    _Outptr_result_bytebuffer_(*IeLength) const UCHAR **Ie,
    _Out_ PULONG IeLength)
{
    ASSERT(Body != NULL);
    ASSERT(Capability != NULL);
    ASSERT(StatusCode != NULL);
    ASSERT(Aid != NULL);
    ASSERT(Ie != NULL);
    ASSERT(IeLength != NULL);

    *Capability = 0;
    *StatusCode = 0;
    *Aid = 0;
    *Ie = NULL;
    *IeLength = 0;

    if (Length < MRVL_ASSOC_RSP_FIXED_LEN)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    *Capability = MrvlAssocGetLe16(Body);
    *StatusCode = MrvlAssocGetLe16(Body + 2);
    *Aid = (USHORT)(MrvlAssocGetLe16(Body + 4) & MRVL_ASSOC_AID_MASK);
    *Ie = Body + MRVL_ASSOC_RSP_FIXED_LEN;
    *IeLength = Length - MRVL_ASSOC_RSP_FIXED_LEN;
    return STATUS_SUCCESS;
}
