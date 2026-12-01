/*
 * PROJECT:     LiberNT Intel Wi-Fi 6 AX201 Miniport
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     HT/VHT and WMM negotiation with the access point
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "iwlax.h"

#define NDEBUG
#include <debug.h>

#define IWL_EID_HT_CAP                  45
#define IWL_EID_HT_OPERATION            61
#define IWL_EID_VHT_CAP                 191
#define IWL_EID_VHT_OPERATION           192
#define IWL_EID_VENDOR                  221

#define IWL_HT_CAP_LEN                  26
#define IWL_HT_OPERATION_LEN            22
#define IWL_VHT_CAP_LEN                 12
#define IWL_VHT_OPERATION_LEN           5
#define IWL_WMM_INFO_LEN                7

#define IWL_HT_CAP_LDPC                 0x0001
#define IWL_HT_CAP_SUP_WIDTH_20_40      0x0002
#define IWL_HT_CAP_SM_PS_DISABLED       0x000C
#define IWL_HT_CAP_SGI_20               0x0020
#define IWL_HT_CAP_SGI_40               0x0040
#define IWL_HT_CAP_TX_STBC              0x0080
#define IWL_HT_CAP_RX_STBC_MASK         0x0300
#define IWL_HT_CAP_RX_STBC_1            0x0100
#define IWL_HT_CAP_DSSSCCK40            0x1000
#define IWL_HT_AMPDU_FACTOR_MASK        0x03
#define IWL_HT_AMPDU_DENSITY_SHIFT      2
#define IWL_HT_AMPDU_DENSITY_MASK       0x1C
#define IWL_HT_AMPDU_FACTOR_64K         3
#define IWL_HT_AMPDU_DENSITY_4US        5
#define IWL_HT_MCS_TX_DEFINED           0x01
#define IWL_HT_OP_SCO_MASK              0x03
#define IWL_HT_OP_SCO_ABOVE             0x01
#define IWL_HT_OP_SCO_BELOW             0x03
#define IWL_HT_OP_ANY_WIDTH             0x04
#define IWL_HT_OP_PROTECTION_MASK       0x03

#define IWL_VHT_CAP_RXLDPC              0x00000010
#define IWL_VHT_CAP_SGI_80              0x00000020
#define IWL_VHT_CAP_TXSTBC              0x00000080
#define IWL_VHT_CAP_RXSTBC_MASK         0x00000700
#define IWL_VHT_CAP_RXSTBC_1            0x00000100
#define IWL_VHT_CAP_AMPDU_EXP_SHIFT     23
#define IWL_VHT_CAP_AMPDU_EXP_MASK      0x03800000
#define IWL_VHT_CAP_RX_ANTENNA_PATTERN  0x10000000
#define IWL_VHT_CAP_TX_ANTENNA_PATTERN  0x20000000
#define IWL_VHT_AMPDU_EXP_1024K         7
#define IWL_VHT_MCS_0_7                 0
#define IWL_VHT_MCS_0_8                 1
#define IWL_VHT_MCS_0_9                 2
#define IWL_VHT_MCS_NONE                3
#define IWL_VHT_OP_WIDTH_80             1

#define IWL_LINK_SPEED_LEGACY_BPS       54000000ULL

static const UCHAR IwlWmmOui[] = { 0x00, 0x50, 0xF2, 0x02 };

static
const UCHAR *
IwlLinkFindIe(
    _In_reads_bytes_(Length) const UCHAR *Ies,
    _In_ ULONG Length,
    _In_ UCHAR Id,
    _In_ UCHAR MinimumLength)
{
    const UCHAR *Ie = IwlFindIe(Ies, Length, Id);

    if (Ie == NULL || Ie[1] < MinimumLength)
        return NULL;
    return Ie;
}

static
BOOLEAN
IwlLinkHasWmm(
    _In_reads_bytes_(Length) const UCHAR *Ies,
    _In_ ULONG Length)
{
    ULONG Offset = 0;

    while (Offset + 2 <= Length && Offset + 2 + Ies[Offset + 1] <= Length)
    {
        const UCHAR *Ie = Ies + Offset;

        if (Ie[0] == IWL_EID_VENDOR && Ie[1] >= sizeof(IwlWmmOui) + 2 &&
            RtlEqualMemory(Ie + 2, IwlWmmOui, sizeof(IwlWmmOui)) && Ie[6] <= 1)
        {
            return TRUE;
        }
        Offset += 2 + Ie[1];
    }
    return FALSE;
}

static
UCHAR
IwlLinkAntennaCount(
    _In_ UCHAR Mask)
{
    UCHAR Count = 0;

    for (; Mask != 0; Mask &= Mask - 1)
        Count++;
    return min(Count, (UCHAR)IWL_TLC_NSS_MAX);
}

static
BOOLEAN
IwlLinkChannelAllows(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Channel,
    _In_ BOOLEAN FiveGhz,
    _In_ USHORT Required)
{
    USHORT Flags = IwlChannelFlags(Adapter, Channel, FiveGhz);

    return (Flags & (IWL_NVM_CHANNEL_VALID | Required)) == (IWL_NVM_CHANNEL_VALID | Required);
}

static
USHORT
IwlLinkVhtMcs(
    _In_ USHORT Map,
    _In_ ULONG Stream,
    _In_ UCHAR Width)
{
    switch ((Map >> (2 * Stream)) & 3)
    {
        case IWL_VHT_MCS_0_7:
            return 0x00FF;
        case IWL_VHT_MCS_0_8:
            return 0x01FF;
        case IWL_VHT_MCS_0_9:
            return Width == IWL_PHY_VHT_CHANNEL_MODE20 ? 0x01FF : 0x03FF;
        default:
            return 0;
    }
}

static
ULONGLONG
IwlLinkComputeSpeed(
    _In_ const IWL_LINK *Link)
{
    static const UCHAR BitsSixths[] = { 3, 6, 9, 12, 18, 24, 27, 30, 36, 40 };
    static const USHORT DataSubcarriers[] = { 52, 108, 234 };
    USHORT Mask;
    ULONG Mcs;
    ULONG TsymTenthsUs;
    UCHAR SgiWidth;

    if (!Link->Ht)
        return IWL_LINK_SPEED_LEGACY_BPS;

    ASSERT(Link->Streams >= 1 && Link->Streams <= IWL_TLC_NSS_MAX);
    ASSERT(Link->Width <= IWL_PHY_VHT_CHANNEL_MODE80);

    Mask = Link->McsMask[Link->Streams - 1];
    if (Mask == 0)
        return 0;
    for (Mcs = RTL_NUMBER_OF(BitsSixths) - 1; !(Mask & (1U << Mcs)); Mcs--)
        ;

    SgiWidth = Link->Width == IWL_PHY_VHT_CHANNEL_MODE80 ? IWL_TLC_MNG_CH_WIDTH_80MHZ :
               Link->Width == IWL_PHY_VHT_CHANNEL_MODE40 ? IWL_TLC_MNG_CH_WIDTH_40MHZ :
                                                           IWL_TLC_MNG_CH_WIDTH_20MHZ;
    TsymTenthsUs = (Link->SgiWidths & (1 << SgiWidth)) ? 36 : 40;

    return (ULONGLONG)DataSubcarriers[Link->Width] * Link->Streams * BitsSixths[Mcs] * 10000000ULL /
           (6ULL * TsymTenthsUs);
}

VOID
IwlLinkNegotiate(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_BSS Bss,
    _In_reads_bytes_(IeLength) const UCHAR *Ies,
    _In_ ULONG IeLength,
    _Out_ PIWL_LINK Link)
{
    const UCHAR *HtCap;
    const UCHAR *HtOp;
    const UCHAR *VhtCap;
    const UCHAR *VhtOp;
    USHORT ApHtCap;
    ULONG ApVhtCap = 0;
    USHORT ApVhtRxMcs = 0;
    UCHAR TxAntennas;
    LONG Offset;
    ULONG Secondary;
    ULONG Stream;

    RtlZeroMemory(Link, sizeof(*Link));
    Link->Width = IWL_PHY_VHT_CHANNEL_MODE20;
    Link->ControlPosition = IWL_PHY_VHT_CTRL_POS_1_BELOW;
    Link->Streams = 1;
    Link->RxChains = max(IwlLinkAntennaCount(IwlMvmValidRxAntennas(Adapter)), (UCHAR)1);
    TxAntennas = IwlLinkAntennaCount(IwlMvmValidTxAntennas(Adapter));

    Link->Wmm = IwlLinkHasWmm(Ies, IeLength);
    HtCap = IwlLinkFindIe(Ies, IeLength, IWL_EID_HT_CAP, IWL_HT_CAP_LEN);
    HtOp = IwlLinkFindIe(Ies, IeLength, IWL_EID_HT_OPERATION, IWL_HT_OPERATION_LEN);
    Link->Ht = Link->Wmm && HtCap != NULL && HtOp != NULL && HtOp[2] == Bss->Channel;
    if (!Link->Ht)
    {
        Link->Speed = IwlLinkComputeSpeed(Link);
        return;
    }

    VhtCap = IwlLinkFindIe(Ies, IeLength, IWL_EID_VHT_CAP, IWL_VHT_CAP_LEN);
    VhtOp = IwlLinkFindIe(Ies, IeLength, IWL_EID_VHT_OPERATION, IWL_VHT_OPERATION_LEN);
    Link->Vht = Bss->FiveGhz && VhtCap != NULL && VhtOp != NULL;

    ApHtCap = (USHORT)(HtCap[2] | (HtCap[3] << 8));
    if (Link->Vht)
    {
        ApVhtCap = (ULONG)VhtCap[2] | ((ULONG)VhtCap[3] << 8) | ((ULONG)VhtCap[4] << 16) | ((ULONG)VhtCap[5] << 24);
        ApVhtRxMcs = (USHORT)(VhtCap[6] | (VhtCap[7] << 8));
    }

    if ((HtOp[3] & IWL_HT_OP_SCO_MASK) != 0 && (HtOp[3] & IWL_HT_OP_ANY_WIDTH) &&
        (ApHtCap & IWL_HT_CAP_SUP_WIDTH_20_40))
    {
        Secondary = (HtOp[3] & IWL_HT_OP_SCO_MASK) == IWL_HT_OP_SCO_ABOVE ? Bss->Channel + 4 :
                    (HtOp[3] & IWL_HT_OP_SCO_MASK) == IWL_HT_OP_SCO_BELOW && Bss->Channel > 4 ? Bss->Channel - 4 : 0;
        if (Secondary != 0 &&
            IwlLinkChannelAllows(Adapter, Bss->Channel, Bss->FiveGhz, IWL_NVM_CHANNEL_40MHZ) &&
            IwlLinkChannelAllows(Adapter, Secondary, Bss->FiveGhz, 0))
        {
            Link->Width = IWL_PHY_VHT_CHANNEL_MODE40;
            Link->ControlPosition = Secondary > Bss->Channel ? IWL_PHY_VHT_CTRL_POS_1_BELOW :
                                                               IWL_PHY_VHT_CTRL_POS_1_ABOVE;
        }
    }

    if (Link->Vht && Link->Width == IWL_PHY_VHT_CHANNEL_MODE40 && VhtOp[2] == IWL_VHT_OP_WIDTH_80 &&
        IwlLinkChannelAllows(Adapter, Bss->Channel, Bss->FiveGhz, IWL_NVM_CHANNEL_80MHZ))
    {
        Offset = (LONG)Bss->Channel - (LONG)VhtOp[3];
        if (Offset == -6 || Offset == -2 || Offset == 2 || Offset == 6)
        {
            Link->Width = IWL_PHY_VHT_CHANNEL_MODE80;
            Link->ControlPosition = Offset == -6 ? IWL_PHY_VHT_CTRL_POS_2_BELOW :
                                    Offset == -2 ? IWL_PHY_VHT_CTRL_POS_1_BELOW :
                                    Offset == 2 ? IWL_PHY_VHT_CTRL_POS_1_ABOVE :
                                                  IWL_PHY_VHT_CTRL_POS_2_ABOVE;
        }
    }

    for (Stream = 0; Stream < IWL_TLC_NSS_MAX; Stream++)
    {
        if (Link->Vht)
            Link->McsMask[Stream] = IwlLinkVhtMcs(ApVhtRxMcs, Stream, Link->Width);
        else
            Link->McsMask[Stream] = HtCap[5 + Stream];
    }
    if (TxAntennas >= 2 && Link->RxChains >= 2 && Link->McsMask[IWL_TLC_NSS_2] != 0)
        Link->Streams = 2;
    else
        Link->McsMask[IWL_TLC_NSS_2] = 0;

    if (ApHtCap & IWL_HT_CAP_SGI_20)
        Link->SgiWidths |= 1 << IWL_TLC_MNG_CH_WIDTH_20MHZ;
    if ((ApHtCap & IWL_HT_CAP_SGI_40) && Link->Width >= IWL_PHY_VHT_CHANNEL_MODE40)
        Link->SgiWidths |= 1 << IWL_TLC_MNG_CH_WIDTH_40MHZ;
    if ((ApVhtCap & IWL_VHT_CAP_SGI_80) && Link->Width == IWL_PHY_VHT_CHANNEL_MODE80)
        Link->SgiWidths |= 1 << IWL_TLC_MNG_CH_WIDTH_80MHZ;

    Link->Ldpc = Link->Vht ? (ApVhtCap & IWL_VHT_CAP_RXLDPC) != 0 : (ApHtCap & IWL_HT_CAP_LDPC) != 0;
    Link->Stbc = TxAntennas >= 2 &&
                 ((ApHtCap & IWL_HT_CAP_RX_STBC_MASK) != 0 || (ApVhtCap & IWL_VHT_CAP_RXSTBC_MASK) != 0);
    Link->HtProtection = HtOp[4] & IWL_HT_OP_PROTECTION_MASK;
    Link->AmpduDensity = (HtCap[4] & IWL_HT_AMPDU_DENSITY_MASK) >> IWL_HT_AMPDU_DENSITY_SHIFT;
    Link->AmpduFactor = Link->Vht ? (UCHAR)((ApVhtCap & IWL_VHT_CAP_AMPDU_EXP_MASK) >> IWL_VHT_CAP_AMPDU_EXP_SHIFT) :
                                    (UCHAR)(HtCap[4] & IWL_HT_AMPDU_FACTOR_MASK);
    Link->Speed = IwlLinkComputeSpeed(Link);

    ASSERT(Link->Width <= IWL_PHY_VHT_CHANNEL_MODE80);
    ASSERT(Link->Width != IWL_PHY_VHT_CHANNEL_MODE80 || Link->Vht);
    ASSERT(Link->Streams == 1 || Link->McsMask[IWL_TLC_NSS_2] != 0);
    ASSERT(Link->AmpduFactor <= IWL_VHT_AMPDU_EXP_1024K);
}

ULONG
IwlLinkBuildAssocIes(
    _In_ PIWL_ADAPTER Adapter,
    _In_ const IWL_LINK *Link,
    _Out_writes_bytes_(IWL_LINK_ASSOC_IES_MAX) PUCHAR Out)
{
    UCHAR TxAntennas = IwlLinkAntennaCount(IwlMvmValidTxAntennas(Adapter));
    UCHAR RxAntennas = IwlLinkAntennaCount(IwlMvmValidRxAntennas(Adapter));
    ULONG Length = 0;
    USHORT HtCap;
    ULONG VhtCap;
    USHORT RxMcs;
    USHORT TxMcs;

    if (!Link->Wmm)
        return 0;

    if (Link->Ht)
    {
        HtCap = IWL_HT_CAP_LDPC | IWL_HT_CAP_SM_PS_DISABLED | IWL_HT_CAP_SGI_20 |
                IWL_HT_CAP_RX_STBC_1 | IWL_HT_CAP_DSSSCCK40;
        if (Link->Width >= IWL_PHY_VHT_CHANNEL_MODE40)
            HtCap |= IWL_HT_CAP_SUP_WIDTH_20_40 | IWL_HT_CAP_SGI_40;
        if (TxAntennas >= 2)
            HtCap |= IWL_HT_CAP_TX_STBC;

        RtlZeroMemory(Out + Length, 2 + IWL_HT_CAP_LEN);
        Out[Length] = IWL_EID_HT_CAP;
        Out[Length + 1] = IWL_HT_CAP_LEN;
        Out[Length + 2] = (UCHAR)HtCap;
        Out[Length + 3] = (UCHAR)(HtCap >> 8);
        Out[Length + 4] = IWL_HT_AMPDU_FACTOR_64K | (IWL_HT_AMPDU_DENSITY_4US << IWL_HT_AMPDU_DENSITY_SHIFT);
        Out[Length + 5] = 0xFF;
        Out[Length + 6] = RxAntennas >= 2 ? 0xFF : 0x00;
        Out[Length + 17] = IWL_HT_MCS_TX_DEFINED;
        Length += 2 + IWL_HT_CAP_LEN;
    }

    if (Link->Vht)
    {
        VhtCap = IWL_VHT_CAP_RXLDPC | IWL_VHT_CAP_SGI_80 | IWL_VHT_CAP_RXSTBC_1 |
                 ((ULONG)IWL_VHT_AMPDU_EXP_1024K << IWL_VHT_CAP_AMPDU_EXP_SHIFT);
        VhtCap |= TxAntennas >= 2 ? IWL_VHT_CAP_TXSTBC : IWL_VHT_CAP_TX_ANTENNA_PATTERN;
        if (RxAntennas < 2)
            VhtCap |= IWL_VHT_CAP_RX_ANTENNA_PATTERN;
        RxMcs = (USHORT)(0xFFF0 | IWL_VHT_MCS_0_9 | ((RxAntennas >= 2 ? IWL_VHT_MCS_0_9 : IWL_VHT_MCS_NONE) << 2));
        TxMcs = (USHORT)(0xFFF0 | IWL_VHT_MCS_0_9 | ((TxAntennas >= 2 ? IWL_VHT_MCS_0_9 : IWL_VHT_MCS_NONE) << 2));

        RtlZeroMemory(Out + Length, 2 + IWL_VHT_CAP_LEN);
        Out[Length] = IWL_EID_VHT_CAP;
        Out[Length + 1] = IWL_VHT_CAP_LEN;
        Out[Length + 2] = (UCHAR)VhtCap;
        Out[Length + 3] = (UCHAR)(VhtCap >> 8);
        Out[Length + 4] = (UCHAR)(VhtCap >> 16);
        Out[Length + 5] = (UCHAR)(VhtCap >> 24);
        Out[Length + 6] = (UCHAR)RxMcs;
        Out[Length + 7] = (UCHAR)(RxMcs >> 8);
        Out[Length + 10] = (UCHAR)TxMcs;
        Out[Length + 11] = (UCHAR)(TxMcs >> 8);
        Length += 2 + IWL_VHT_CAP_LEN;
    }

    Out[Length] = IWL_EID_VENDOR;
    Out[Length + 1] = IWL_WMM_INFO_LEN;
    RtlCopyMemory(Out + Length + 2, IwlWmmOui, sizeof(IwlWmmOui));
    Out[Length + 6] = 0;
    Out[Length + 7] = 1;
    Out[Length + 8] = 0;
    Length += 2 + IWL_WMM_INFO_LEN;

    ASSERT(Length <= IWL_LINK_ASSOC_IES_MAX);
    return Length;
}

ULONGLONG
IwlLinkSpeed(
    _In_ PIWL_ADAPTER Adapter)
{
    ULONGLONG Speed;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    Speed = Adapter->Link.Speed;
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
    return Speed;
}
