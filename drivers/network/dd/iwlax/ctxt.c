/*
 * PROJECT:     LiberNT Intel Wi-Fi 6 AX201 Miniport
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Firmware contexts for a station link: PHY, MAC, binding, station, queue and keys
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "iwlax.h"

#define NDEBUG
#include <debug.h>

#define IWL_SESSION_TIMEOUT_MS          1000
#define IWL_SESSION_DURATION_TU         900
#define IWL_LISTEN_INTERVAL             10
#define IWL_TLC_MAX_MPDU_LENGTH         2500
#define IWL_TLC_MAX_MPDU_LENGTH_HT      3839
#define IWL_TLC_MAX_MPDU_LENGTH_VHT     3895
#define IWL_HT_OP_PROTECTION_NONMEMBER  1
#define IWL_HT_OP_PROTECTION_20MHZ      2
#define IWL_HT_OP_PROTECTION_NONHT_MIXED 3
#define IWL_HT_AMPDU_DENSITY_2US        4
#define IWL_EID_ERP                     42
#define IWL_ERP_USE_PROTECTION          0x02
#define IWL_CAP_SHORT_PREAMBLE          0x0020
#define IWL_CAP_SHORT_SLOT              0x0400
#define IWL_RATE_CCK_COUNT              4
#define IWL_RATE_OFDM_COUNT             8

static const ULONG IwlSfFullTimeoutDefault[IWL_SF_NUM_SCENARIO][IWL_SF_NUM_TIMEOUT_TYPES] =
{
    { 400, 160 }, { 400, 160 }, { 400, 160 }, { 400, 160 }, { 400, 160 }
};

static const ULONG IwlSfFullTimeout[IWL_SF_NUM_SCENARIO][IWL_SF_NUM_TIMEOUT_TYPES] =
{
    { 2016, 320 }, { 2016, 320 }, { 10016, 2016 }, { 2016, 320 }, { 2016, 320 }
};

static
NTSTATUS
IwlCtxtSend(
    _In_ PIWL_ADAPTER Adapter,
    _In_ UCHAR Group,
    _In_ UCHAR Command,
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ USHORT Length,
    _In_z_ PCSTR Name)
{
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Status = IwlTransSendCommand(Adapter, Group, Command, 0, Data, Length, NULL, 0, NULL);
    if (!NT_SUCCESS(Status))
        DPRINT1("IWLAX: %s failed 0x%08lx\n", Name, Status);
    return Status;
}

static
NTSTATUS
IwlCtxtSendStatus(
    _In_ PIWL_ADAPTER Adapter,
    _In_ UCHAR Group,
    _In_ UCHAR Command,
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ USHORT Length,
    _In_ ULONG Mask,
    _In_ ULONG Expected,
    _In_z_ PCSTR Name)
{
    ULONG Response = 0;
    ULONG Returned = 0;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Status = IwlTransSendCommand(Adapter, Group, Command, 0, Data, Length, &Response, sizeof(Response), &Returned);
    if (NT_SUCCESS(Status) && (Returned < sizeof(Response) || (Response & Mask) != Expected))
    {
        DPRINT1("IWLAX: %s returned status 0x%08lx (%lu bytes)\n", Name, Response, Returned);
        Status = STATUS_UNSUCCESSFUL;
    }
    else if (!NT_SUCCESS(Status))
    {
        DPRINT1("IWLAX: %s failed 0x%08lx\n", Name, Status);
    }
    return Status;
}

NTSTATUS
IwlCtxtCheckFirmware(
    _In_ PIWL_ADAPTER Adapter)
{
    struct
    {
        UCHAR Group;
        UCHAR Command;
        UCHAR Minimum;
        UCHAR Maximum;
        PCSTR Name;
    } static const Required[] =
    {
        { IWL_LONG_GROUP, IWL_PHY_CONTEXT_CMD, 3, 4, "PHY_CONTEXT" },
        { IWL_LONG_GROUP, IWL_BINDING_CONTEXT_CMD, 2, 2, "BINDING_CONTEXT" },
        { IWL_LONG_GROUP, IWL_ADD_STA, 10, 12, "ADD_STA" },
        { IWL_LONG_GROUP, IWL_TX_CMD, 9, 9, "TX" },
        { IWL_LONG_GROUP, IWL_MAC_PM_POWER_TABLE, 1, 2, "MAC_PM_POWER_TABLE" },
        { IWL_DATA_PATH_GROUP, IWL_RLC_CONFIG_CMD, 2, 2, "RLC_CONFIG" },
        { IWL_DATA_PATH_GROUP, IWL_SCD_QUEUE_CONFIG_CMD, 3, 3, "SCD_QUEUE_CONFIG" },
        { IWL_DATA_PATH_GROUP, IWL_SEC_KEY_CMD, 1, 1, "SEC_KEY" },
        { IWL_DATA_PATH_GROUP, IWL_TLC_MNG_CONFIG_CMD, 4, 4, "TLC_MNG_CONFIG" },
    };
    ULONG Index;
    UCHAR Version;

    for (Index = 0; Index < RTL_NUMBER_OF(Required); Index++)
    {
        Version = IwlFirmwareCommandVersion(Adapter, Required[Index].Group, Required[Index].Command, FALSE, 0);
        if (Version < Required[Index].Minimum || Version > Required[Index].Maximum)
        {
            /* TODO: build the other versions of this command */
            DPRINT1("IWLAX: unsupported %s command version %u\n", Required[Index].Name, Version);
            return STATUS_NOT_SUPPORTED;
        }
    }

    if (!IwlFirmwareHasCapability(Adapter, IWL_UCODE_TLV_CAPA_ULTRA_HB_CHANNELS) ||
        !IwlFirmwareHasCapability(Adapter, IWL_UCODE_TLV_CAPA_SESSION_PROT_CMD))
    {
        /* TODO: support the short PHY context layout and the time event API */
        DPRINT1("IWLAX: the firmware lacks the ultra high band PHY context or session protection\n");
        return STATUS_NOT_SUPPORTED;
    }
    return STATUS_SUCCESS;
}

static
ULONG
IwlCtxtLmac(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_BSS Bss)
{
    if (!Bss->FiveGhz || !IwlFirmwareHasCapability(Adapter, IWL_UCODE_TLV_CAPA_CDB_SUPPORT))
        return IWL_LMAC_24G_INDEX;
    return IWL_LMAC_5G_INDEX;
}

static
ULONG
IwlCtxtRxChainInfo(
    _In_ PIWL_ADAPTER Adapter,
    _In_ const IWL_LINK *Link)
{
    ASSERT(Link->RxChains >= 1 && Link->RxChains <= IWL_TLC_NSS_MAX);

    return ((ULONG)IwlMvmValidRxAntennas(Adapter) << IWL_PHY_RX_CHAIN_VALID_POS) |
           ((ULONG)Link->RxChains << IWL_PHY_RX_CHAIN_CNT_POS) |
           ((ULONG)Link->RxChains << IWL_PHY_RX_CHAIN_MIMO_CNT_POS);
}

static
NTSTATUS
IwlCtxtPhy(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_BSS Bss,
    _In_ const IWL_LINK *Link,
    _In_ ULONG Action)
{
    IWL_PHY_CONTEXT_CMD_UHB Command;

    ASSERT(Link->Width <= IWL_PHY_VHT_CHANNEL_MODE80);

    RtlZeroMemory(&Command, sizeof(Command));
    Command.IdAndColor = IWL_FW_CMD_ID_AND_COLOR(IWL_PHY_ID, 0);
    Command.Action = Action;
    Command.Channel.Channel = Bss->Channel;
    Command.Channel.Band = Bss->FiveGhz ? IWL_PHY_BAND_5 : IWL_PHY_BAND_24;
    Command.Channel.Width = Link->Width;
    Command.Channel.ControlPosition = Link->ControlPosition;
    Command.LmacId = IwlCtxtLmac(Adapter, Bss);
    if (IwlFirmwareCommandVersion(Adapter, IWL_DATA_PATH_GROUP, IWL_RLC_CONFIG_CMD, FALSE, 0) != 2)
        Command.RxChainInfo = IwlCtxtRxChainInfo(Adapter, Link);
    return IwlCtxtSend(Adapter, IWL_LONG_GROUP, IWL_PHY_CONTEXT_CMD, &Command, sizeof(Command), "PHY_CONTEXT");
}

static
NTSTATUS
IwlCtxtRlc(
    _In_ PIWL_ADAPTER Adapter,
    _In_ const IWL_LINK *Link)
{
    IWL_RLC_CONFIG Command;

    if (IwlFirmwareCommandVersion(Adapter, IWL_DATA_PATH_GROUP, IWL_RLC_CONFIG_CMD, FALSE, 0) != 2)
        return STATUS_SUCCESS;

    RtlZeroMemory(&Command, sizeof(Command));
    Command.PhyId = IWL_PHY_ID;
    Command.RxChainInfo = IwlCtxtRxChainInfo(Adapter, Link);
    return IwlCtxtSend(Adapter, IWL_DATA_PATH_GROUP, IWL_RLC_CONFIG_CMD, &Command, sizeof(Command), "RLC_CONFIG");
}

static
UCHAR
IwlRateIndex(
    _In_ UCHAR Rate)
{
    static const UCHAR Rates[] = { 2, 4, 11, 22, 12, 18, 24, 36, 48, 72, 96, 108 };
    UCHAR Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Rates); Index++)
    {
        if (Rates[Index] == Rate)
            return Index;
    }
    return MAXUCHAR;
}

static
VOID
IwlCtxtBssRates(
    _In_ PIWL_BSS Bss,
    _Out_ PULONG Supported,
    _Out_ PULONG Basic)
{
    static const UCHAR Ids[] = { 1, 50 };
    const UCHAR *Ie;
    ULONG Index;
    ULONG Item;
    UCHAR Rate;

    *Supported = 0;
    *Basic = 0;
    for (Index = 0; Index < RTL_NUMBER_OF(Ids); Index++)
    {
        Ie = IwlFindIe(Bss->Ies, Bss->IeLength, Ids[Index]);
        if (Ie == NULL)
            continue;
        for (Item = 0; Item < Ie[1]; Item++)
        {
            Rate = IwlRateIndex(Ie[2 + Item] & 0x7F);
            if (Rate == MAXUCHAR)
                continue;
            *Supported |= 1UL << Rate;
            if (Ie[2 + Item] & 0x80)
                *Basic |= 1UL << Rate;
        }
    }
    if (Bss->FiveGhz)
    {
        *Supported &= ~0xFUL;
        *Basic &= ~0xFUL;
    }
}

static
ULONG
IwlCtxtMgmtRate(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_BSS Bss)
{
    ULONG Supported;
    ULONG Basic;
    ULONG Antenna = Adapter->ValidTxAntenna;
    ULONG Index;

    IwlCtxtBssRates(Bss, &Supported, &Basic);
    if (Basic == 0)
        Basic = Bss->FiveGhz ? 0x10 : 0x1;
    for (Index = 0; !(Basic & (1UL << Index)); Index++)
        ;
    if (Index < IWL_RATE_CCK_COUNT)
        return (Antenna << IWL_RATE_MCS_ANT_POS) | IWL_RATE_MCS_CCK_MSK | Index;
    return (Antenna << IWL_RATE_MCS_ANT_POS) | IWL_RATE_MCS_LEGACY_OFDM_MSK | (Index - IWL_RATE_CCK_COUNT);
}

static
VOID
IwlCtxtAckRates(
    _In_ PIWL_BSS Bss,
    _Out_ PULONG Cck,
    _Out_ PULONG Ofdm)
{
    ULONG Supported;
    ULONG Basic;
    ULONG CckBasic;
    ULONG OfdmBasic;

    IwlCtxtBssRates(Bss, &Supported, &Basic);
    CckBasic = Bss->FiveGhz ? 0 : (Basic & 0xF);
    OfdmBasic = (Basic >> IWL_RATE_CCK_COUNT) & 0xFF;

    if (!(OfdmBasic & 0x1F))
        OfdmBasic |= 0x10;
    if (!(OfdmBasic & 0x07))
        OfdmBasic |= 0x04;
    OfdmBasic |= 0x01;

    if (!Bss->FiveGhz)
    {
        if (!(CckBasic & 0xF))
            CckBasic |= 0x8;
        if (!(CckBasic & 0x7))
            CckBasic |= 0x4;
        if (!(CckBasic & 0x3))
            CckBasic |= 0x2;
        CckBasic |= 0x1;
    }

    *Cck = CckBasic;
    *Ofdm = OfdmBasic;
}

static
NTSTATUS
IwlCtxtMac(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_BSS Bss,
    _In_ const IWL_LINK *Link,
    _In_ ULONG Action,
    _In_ BOOLEAN Associated)
{
    static const struct
    {
        UCHAR Fifo;
        USHORT CwMin;
        USHORT CwMax;
        UCHAR Aifsn;
        USHORT TxopUs;
    } Edca[IWL_AC_NUM] =
    {
        { IWL_GEN2_EDCA_TX_FIFO_BK, 15, 1023, 7, 0 },
        { IWL_GEN2_EDCA_TX_FIFO_BE, 15, 1023, 3, 0 },
        { IWL_GEN2_EDCA_TX_FIFO_VI, 7, 15, 2, 3008 },
        { IWL_GEN2_EDCA_TX_FIFO_VO, 3, 7, 2, 1504 },
    };
    IWL_MAC_CONTEXT Command;
    const UCHAR *Erp;
    ULONG Index;
    ULONG DtimOffset;

    RtlZeroMemory(&Command, sizeof(Command));
    Command.IdAndColor = IWL_FW_CMD_ID_AND_COLOR(IWL_MAC_ID, 0);
    Command.Action = Action;
    if (Action == IWL_FW_CTXT_ACTION_REMOVE)
        return IwlCtxtSend(Adapter, IWL_LONG_GROUP, IWL_MAC_CONTEXT_CMD, &Command, sizeof(Command), "MAC_CONTEXT");

    Command.MacType = IWL_FW_MAC_TYPE_BSS_STA;
    Command.TsfId = IWL_TSF_ID_A;
    RtlCopyMemory(Command.NodeAddress, Adapter->PermanentAddress, IWL_ADDRESS_LENGTH);
    RtlCopyMemory(Command.Bssid, Bss->Bssid, IWL_ADDRESS_LENGTH);
    IwlCtxtAckRates(Bss, &Command.CckRates, &Command.OfdmRates);
    if (!Bss->FiveGhz && (Bss->Capability & IWL_CAP_SHORT_PREAMBLE))
        Command.CckShortPreamble = IWL_MAC_FLG_SHORT_PREAMBLE;
    if (Bss->FiveGhz || (Bss->Capability & IWL_CAP_SHORT_SLOT))
        Command.ShortSlot = IWL_MAC_FLG_SHORT_SLOT;
    Erp = IwlFindIe(Bss->Ies, Bss->IeLength, IWL_EID_ERP);
    if (Erp != NULL && Erp[1] >= 1 && (Erp[2] & IWL_ERP_USE_PROTECTION))
        Command.ProtectionFlags = IWL_MAC_PROT_FLG_TGG_PROTECT;
    if (Link->Ht &&
        (Link->HtProtection == IWL_HT_OP_PROTECTION_NONMEMBER ||
         Link->HtProtection == IWL_HT_OP_PROTECTION_NONHT_MIXED ||
         (Link->HtProtection == IWL_HT_OP_PROTECTION_20MHZ && Link->Width != IWL_PHY_VHT_CHANNEL_MODE20)))
    {
        Command.ProtectionFlags |= IWL_MAC_PROT_FLG_HT_PROT | IWL_MAC_PROT_FLG_FAT_PROT;
    }

    Command.QosFlags = IWL_MAC_QOS_FLG_UPDATE_EDCA;
    if (Link->Ht)
        Command.QosFlags |= IWL_MAC_QOS_FLG_TGN;
    /* TODO: take the EDCA parameters from the AP's WMM parameter element */
    for (Index = 0; Index < IWL_AC_NUM; Index++)
    {
        PIWL_AC_QOS Ac = &Command.Ac[Index];

        Ac->CwMin = Edca[Index].CwMin;
        Ac->CwMax = Edca[Index].CwMax;
        Ac->Aifsn = Edca[Index].Aifsn;
        Ac->FifosMask = (UCHAR)(1 << Edca[Index].Fifo);
        Ac->EdcaTxop = Edca[Index].TxopUs;
    }

    Command.FilterFlags = IWL_MAC_FILTER_ACCEPT_GRP;
    if (!Associated || Adapter->AssociationId == 0 || Bss->DtimPeriod == 0)
        Command.FilterFlags |= IWL_MAC_FILTER_IN_BEACON;

    Command.Sta.IsAssoc = Associated ? 1 : 0;
    if (Associated)
    {
        DtimOffset = (ULONG)Bss->DtimCount * Bss->BeaconPeriod * 1024;
        Command.Sta.DtimTime = Bss->BeaconGp2 + DtimOffset;
        Command.Sta.DtimTsf = Bss->BeaconTsf + DtimOffset;
        Command.Sta.AssocBeaconArriveTime = Bss->BeaconGp2;
    }
    Command.Sta.BeaconInterval = Bss->BeaconPeriod;
    Command.Sta.DtimInterval = (ULONG)Bss->BeaconPeriod * Bss->DtimPeriod;
    Command.Sta.ListenInterval = IWL_LISTEN_INTERVAL;
    Command.Sta.AssocId = Adapter->AssociationId & 0x3FFF;

    return IwlCtxtSend(Adapter, IWL_LONG_GROUP, IWL_MAC_CONTEXT_CMD, &Command, sizeof(Command), "MAC_CONTEXT");
}

static
NTSTATUS
IwlCtxtBinding(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_BSS Bss,
    _In_ ULONG Action)
{
    IWL_BINDING_CMD Command;
    ULONG Index;

    RtlZeroMemory(&Command, sizeof(Command));
    Command.IdAndColor = IWL_FW_CMD_ID_AND_COLOR(IWL_PHY_ID, 0);
    Command.Action = Action;
    Command.Macs[0] = IWL_FW_CMD_ID_AND_COLOR(IWL_MAC_ID, 0);
    for (Index = 1; Index < IWL_MAX_MACS_IN_BINDING; Index++)
        Command.Macs[Index] = IWL_FW_CTXT_INVALID;
    Command.Phy = IWL_FW_CMD_ID_AND_COLOR(IWL_PHY_ID, 0);
    Command.LmacId = IwlCtxtLmac(Adapter, Bss);
    return IwlCtxtSendStatus(Adapter, IWL_LONG_GROUP, IWL_BINDING_CONTEXT_CMD, &Command, sizeof(Command),
                             MAXULONG, 0, "BINDING_CONTEXT");
}

static
ULONG
IwlCtxtStationFlags(
    _In_ const IWL_LINK *Link)
{
    ULONG Flags = 0;

    if (!Link->Ht)
        return 0;

    if (Link->Streams >= 2)
        Flags |= IWL_STA_FLG_MIMO_EN_MIMO2;
    if (Link->Width == IWL_PHY_VHT_CHANNEL_MODE80)
        Flags |= IWL_STA_FLG_FAT_EN_80MHZ;
    else if (Link->Width == IWL_PHY_VHT_CHANNEL_MODE40)
        Flags |= IWL_STA_FLG_FAT_EN_40MHZ;
    Flags |= ((ULONG)Link->AmpduFactor << IWL_STA_FLG_MAX_AGG_SIZE_SHIFT) & IWL_STA_FLG_MAX_AGG_SIZE_MSK;
    if (Link->AmpduDensity >= IWL_HT_AMPDU_DENSITY_2US)
        Flags |= ((ULONG)Link->AmpduDensity << IWL_STA_FLG_AGG_MPDU_DENS_SHIFT) & IWL_STA_FLG_AGG_MPDU_DENS_MSK;
    return Flags;
}

static
NTSTATUS
IwlCtxtStation(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_BSS Bss,
    _In_ const IWL_LINK *Link,
    _In_ BOOLEAN Update,
    _In_ BOOLEAN Drain)
{
    IWL_ADD_STA_CMD Command;

    RtlZeroMemory(&Command, sizeof(Command));
    Command.StaId = IWL_STATION_ID;
    Command.StationType = IWL_STA_LINK;
    Command.MacIdAndColor = IWL_FW_CMD_ID_AND_COLOR(IWL_MAC_ID, 0);
    Command.AddModify = Update ? IWL_STA_MODE_MODIFY : 0;
    if (!Update)
        RtlCopyMemory(Command.Address, Bss->Bssid, IWL_ADDRESS_LENGTH);
    if (Drain)
    {
        Command.StationFlags = IWL_STA_FLG_DRAIN_FLOW;
        Command.StationFlagsMask = IWL_STA_FLG_DRAIN_FLOW;
    }
    else
    {
        Command.StationFlagsMask = IWL_STA_FLG_FAT_EN_MSK | IWL_STA_FLG_MIMO_EN_MSK;
        if (Link->Ht)
            Command.StationFlagsMask |= IWL_STA_FLG_MAX_AGG_SIZE_MSK | IWL_STA_FLG_AGG_MPDU_DENS_MSK;
        Command.StationFlags = IwlCtxtStationFlags(Link);
        ASSERT((Command.StationFlags & ~Command.StationFlagsMask) == 0);
        Command.AssocId = Adapter->AssociationId & 0x3FFF;
    }
    return IwlCtxtSendStatus(Adapter, IWL_LONG_GROUP, IWL_ADD_STA, &Command, sizeof(Command),
                             IWL_ADD_STA_STATUS_MASK, IWL_ADD_STA_SUCCESS, "ADD_STA");
}

static
NTSTATUS
IwlCtxtStationDrain(
    _In_ PIWL_ADAPTER Adapter,
    _In_ BOOLEAN Drain)
{
    IWL_ADD_STA_CMD Command;

    RtlZeroMemory(&Command, sizeof(Command));
    Command.StaId = IWL_STATION_ID;
    Command.MacIdAndColor = IWL_FW_CMD_ID_AND_COLOR(IWL_MAC_ID, 0);
    Command.AddModify = IWL_STA_MODE_MODIFY;
    Command.StationFlags = Drain ? IWL_STA_FLG_DRAIN_FLOW : 0;
    Command.StationFlagsMask = IWL_STA_FLG_DRAIN_FLOW;
    return IwlCtxtSendStatus(Adapter, IWL_LONG_GROUP, IWL_ADD_STA, &Command, sizeof(Command),
                             IWL_ADD_STA_STATUS_MASK, IWL_ADD_STA_SUCCESS, "ADD_STA drain");
}

static
NTSTATUS
IwlCtxtQueueAdd(
    _In_ PIWL_ADAPTER Adapter)
{
    IWL_SCD_QUEUE_CFG_CMD Command;
    IWL_TX_QUEUE_CFG_RSP Response;
    ULONG Returned = 0;
    NTSTATUS Status;

    RtlZeroMemory(&Command, sizeof(Command));
    Command.Operation = IWL_SCD_QUEUE_ADD;
    Command.u.Add.StaMask = 1UL << IWL_STATION_ID;
    Command.u.Add.Tid = IWL_MGMT_TID;
    Command.u.Add.CbSize = IWL_DATA_QUEUE_CB_SIZE;
    Command.u.Add.ByteCountDramAddress = (ULONGLONG)Adapter->DataByteCounts.Pa.QuadPart;
    Command.u.Add.TfdQueueDramAddress = (ULONGLONG)Adapter->DataTfds.Pa.QuadPart;

    RtlZeroMemory(&Response, sizeof(Response));
    Status = IwlTransSendCommand(Adapter, IWL_DATA_PATH_GROUP, IWL_SCD_QUEUE_CONFIG_CMD, 0, &Command, sizeof(Command),
                                 &Response, sizeof(Response), &Returned);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("IWLAX: SCD_QUEUE_CONFIG add failed 0x%08lx\n", Status);
        return Status;
    }
    if (Returned != sizeof(Response) || Response.WritePointer >= IWL_TFD_QUEUE_SIZE_MAX)
    {
        DPRINT1("IWLAX: SCD_QUEUE_CONFIG returned %lu bytes, queue %u write pointer %u\n",
                Returned, Response.QueueNumber, Response.WritePointer);
        return STATUS_INVALID_NETWORK_RESPONSE;
    }

    DPRINT1("IWLAX: data queue %u, write pointer %u\n", Response.QueueNumber, Response.WritePointer);
    return IwlTxEnableQueue(Adapter, Response.QueueNumber, Response.WritePointer);
}

static
NTSTATUS
IwlCtxtQueueRemove(
    _In_ PIWL_ADAPTER Adapter)
{
    IWL_SCD_QUEUE_CFG_CMD Command;

    RtlZeroMemory(&Command, sizeof(Command));
    Command.Operation = IWL_SCD_QUEUE_REMOVE;
    Command.u.Remove.StaMask = 1UL << IWL_STATION_ID;
    Command.u.Remove.Tid = IWL_MGMT_TID;
    return IwlCtxtSend(Adapter, IWL_DATA_PATH_GROUP, IWL_SCD_QUEUE_CONFIG_CMD, &Command, sizeof(Command),
                       "SCD_QUEUE_CONFIG remove");
}

static
NTSTATUS
IwlCtxtSession(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Action,
    _In_ ULONG DurationTu)
{
    IWL_SESSION_PROT_CMD Command;
    PIWL_SESSION_PROT_NOTIF Notification = (PIWL_SESSION_PROT_NOTIF)Adapter->SessionWait.Data;
    NTSTATUS Status;

    RtlZeroMemory(&Command, sizeof(Command));
    Command.IdAndColor = IWL_FW_CMD_ID_AND_COLOR(IWL_MAC_ID, 0);
    Command.Action = Action;
    Command.ConfId = IWL_SESSION_PROTECT_CONF_ASSOC;
    Command.DurationTu = DurationTu;

    if (Action != IWL_FW_CTXT_ACTION_ADD)
    {
        return IwlCtxtSend(Adapter, IWL_MAC_CONF_GROUP, IWL_SESSION_PROTECTION_CMD, &Command, sizeof(Command),
                           "SESSION_PROTECTION remove");
    }

    IwlArmNotification(Adapter, &Adapter->SessionWait, IWL_MAC_CONF_GROUP, IWL_SESSION_PROTECTION_NOTIF);
    Status = IwlCtxtSend(Adapter, IWL_MAC_CONF_GROUP, IWL_SESSION_PROTECTION_CMD, &Command, sizeof(Command),
                         "SESSION_PROTECTION");
    if (!NT_SUCCESS(Status))
    {
        IwlWaitNotification(Adapter, &Adapter->SessionWait, 0);
        return Status;
    }

    Status = IwlWaitNotification(Adapter, &Adapter->SessionWait, IWL_SESSION_TIMEOUT_MS);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("IWLAX: no session protection notification (0x%08lx), continuing\n", Status);
        return STATUS_SUCCESS;
    }
    if (Adapter->SessionWait.Length >= sizeof(*Notification))
    {
        DPRINT1("IWLAX: session protection %s, status %lu\n",
                Notification->Start ? "started" : "ended", Notification->Status);
    }
    return STATUS_SUCCESS;
}

NTSTATUS
IwlCtxtDisableBeaconFilter(
    _In_ PIWL_ADAPTER Adapter)
{
    IWL_BEACON_FILTER_CMD Command;

    RtlZeroMemory(&Command, sizeof(Command));
    return IwlCtxtSend(Adapter, IWL_LONG_GROUP, IWL_REPLY_BEACON_FILTERING_CMD, &Command, sizeof(Command),
                       "BEACON_FILTERING");
}

NTSTATUS
IwlCtxtSendSmartFifo(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG State)
{
    IWL_SF_CFG_CMD Command;
    ULONG Scenario;
    ULONG Type;

    ASSERT(State == IWL_SF_INIT_OFF || State == IWL_SF_FULL_ON);

    if (IwlFirmwareHasApi(Adapter, IWL_UCODE_TLV_API_SMART_FIFO_OFFLOAD))
        return STATUS_SUCCESS;

    RtlZeroMemory(&Command, sizeof(Command));
    Command.State = State;
    Command.Watermark[IWL_SF_LONG_DELAY_ON] = IWL_SF_W_MARK_SCAN;
    Command.Watermark[IWL_SF_FULL_ON] = State == IWL_SF_FULL_ON ? IWL_SF_W_MARK_LEGACY : IWL_SF_W_MARK_MIMO2;
    for (Scenario = 0; Scenario < IWL_SF_NUM_SCENARIO; Scenario++)
    {
        for (Type = 0; Type < IWL_SF_NUM_TIMEOUT_TYPES; Type++)
        {
            Command.LongDelayTimeouts[Scenario][Type] = IWL_SF_LONG_DELAY_AGING_TIMER;
            Command.FullOnTimeouts[Scenario][Type] = State == IWL_SF_FULL_ON ?
                                                     IwlSfFullTimeout[Scenario][Type] :
                                                     IwlSfFullTimeoutDefault[Scenario][Type];
        }
    }
    return IwlCtxtSend(Adapter, IWL_LONG_GROUP, IWL_REPLY_SF_CFG_CMD, &Command, sizeof(Command), "SF_CFG");
}

static
NTSTATUS
IwlCtxtMulticast(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_BSS Bss)
{
    IWL_MCAST_FILTER Command;

    RtlZeroMemory(&Command, sizeof(Command));
    Command.FilterOwn = 1;
    Command.PassAll = 1;
    RtlCopyMemory(Command.Bssid, Bss->Bssid, IWL_ADDRESS_LENGTH);
    return IwlCtxtSend(Adapter, IWL_LONG_GROUP, IWL_MCAST_FILTER_CMD, &Command, sizeof(Command), "MCAST_FILTER");
}

static
NTSTATUS
IwlCtxtPower(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_BSS Bss)
{
    IWL_MAC_POWER_CMD Command;
    ULONG DtimMs;
    ULONG KeepAlive;

    DtimMs = (ULONG)(Bss->DtimPeriod != 0 ? Bss->DtimPeriod : 1) * Bss->BeaconPeriod;
    KeepAlive = max(3 * DtimMs, 1000 * IWL_POWER_KEEP_ALIVE_PERIOD_SEC);

    RtlZeroMemory(&Command, sizeof(Command));
    Command.IdAndColor = IWL_FW_CMD_ID_AND_COLOR(IWL_MAC_ID, 0);
    Command.KeepAliveSeconds = (USHORT)((KeepAlive + 999) / 1000);
    return IwlCtxtSend(Adapter, IWL_LONG_GROUP, IWL_MAC_PM_POWER_TABLE, &Command, sizeof(Command), "MAC_PM_POWER_TABLE");
}

static
NTSTATUS
IwlCtxtRateScaling(
    _In_ PIWL_ADAPTER Adapter,
    _In_ const IWL_LINK *Link,
    _In_ ULONG NonHtRates)
{
    IWL_TLC_CONFIG_CMD_V4 Command;
    ULONG Stream;

    RtlZeroMemory(&Command, sizeof(Command));
    Command.StaId = IWL_STATION_ID;
    Command.NonHtRates = (USHORT)NonHtRates;
    Command.Chains = IWL_TLC_MNG_CHAIN_A_MSK;
    if (!Link->Ht)
    {
        Command.Mode = IWL_TLC_MNG_MODE_NON_HT;
        Command.MaxChannelWidth = IWL_TLC_MNG_CH_WIDTH_20MHZ;
        Command.MaxMpduLength = IWL_TLC_MAX_MPDU_LENGTH;
        return IwlCtxtSend(Adapter, IWL_DATA_PATH_GROUP, IWL_TLC_MNG_CONFIG_CMD, &Command, sizeof(Command),
                           "TLC_MNG_CONFIG");
    }

    Command.Mode = Link->Vht ? IWL_TLC_MNG_MODE_VHT : IWL_TLC_MNG_MODE_HT;
    Command.MaxChannelWidth = Link->Width == IWL_PHY_VHT_CHANNEL_MODE80 ? IWL_TLC_MNG_CH_WIDTH_80MHZ :
                              Link->Width == IWL_PHY_VHT_CHANNEL_MODE40 ? IWL_TLC_MNG_CH_WIDTH_40MHZ :
                                                                          IWL_TLC_MNG_CH_WIDTH_20MHZ;
    if (Link->Streams >= 2)
        Command.Chains |= IWL_TLC_MNG_CHAIN_B_MSK;
    for (Stream = 0; Stream < Link->Streams; Stream++)
        Command.HtRates[Stream][IWL_TLC_MCS_PER_BW_80] = Link->McsMask[Stream];
    Command.SgiChannelWidthSupport = Link->SgiWidths;
    if (Link->Stbc)
        Command.Flags |= IWL_TLC_MNG_CFG_FLAGS_STBC_MSK;
    if (Link->Ldpc)
        Command.Flags |= IWL_TLC_MNG_CFG_FLAGS_LDPC_MSK;
    Command.MaxMpduLength = Link->Vht ? IWL_TLC_MAX_MPDU_LENGTH_VHT : IWL_TLC_MAX_MPDU_LENGTH_HT;

    ASSERT(Command.HtRates[IWL_TLC_NSS_1][IWL_TLC_MCS_PER_BW_80] != 0);
    return IwlCtxtSend(Adapter, IWL_DATA_PATH_GROUP, IWL_TLC_MNG_CONFIG_CMD, &Command, sizeof(Command), "TLC_MNG_CONFIG");
}

static
NTSTATUS
IwlCtxtFlush(
    _In_ PIWL_ADAPTER Adapter)
{
    IWL_TX_PATH_FLUSH_CMD Command;
    NTSTATUS Status;

    Status = IwlCtxtStationDrain(Adapter, TRUE);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Command, sizeof(Command));
    Command.StaId = IWL_STATION_ID;
    Command.TidMask = 0xFFFF;
    Status = IwlCtxtSend(Adapter, IWL_LONG_GROUP, IWL_TXPATH_FLUSH, &Command, sizeof(Command), "TXPATH_FLUSH");
    if (!NT_SUCCESS(Status))
        return Status;

    return IwlCtxtStationDrain(Adapter, FALSE);
}

NTSTATUS
IwlCtxtJoin(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_BSS Bss)
{
    NTSTATUS Status;
    UCHAR Antennas;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Adapter->FwContexts == 0);
    ASSERT(!Adapter->TxEnabled);

    Antennas = IwlMvmValidTxAntennas(Adapter);
    Adapter->ValidTxAntenna = Antennas != 0 ? (UCHAR)(Antennas & (~Antennas + 1)) : 1;
    Adapter->MgmtRate = IwlCtxtMgmtRate(Adapter, Bss);

    Status = IwlCtxtPhy(Adapter, Bss, &Adapter->Link, IWL_FW_CTXT_ACTION_ADD);
    if (!NT_SUCCESS(Status))
        return Status;
    Adapter->FwContexts |= IWL_CTXT_PHY;

    Status = IwlCtxtRlc(Adapter, &Adapter->Link);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = IwlCtxtMac(Adapter, Bss, &Adapter->Link, IWL_FW_CTXT_ACTION_ADD, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;
    Adapter->FwContexts |= IWL_CTXT_MAC;

    Status = IwlCtxtBinding(Adapter, Bss, IWL_FW_CTXT_ACTION_ADD);
    if (!NT_SUCCESS(Status))
        return Status;
    Adapter->FwContexts |= IWL_CTXT_BINDING;

    Status = IwlCtxtStation(Adapter, Bss, &Adapter->Link, FALSE, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;
    Adapter->FwContexts |= IWL_CTXT_STA;

    Status = IwlCtxtQueueAdd(Adapter);
    if (!NT_SUCCESS(Status))
        return Status;
    Adapter->FwContexts |= IWL_CTXT_QUEUE;

    Status = IwlCtxtDisableBeaconFilter(Adapter);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = IwlCtxtSession(Adapter, IWL_FW_CTXT_ACTION_ADD,
                            Bss->BeaconPeriod != 0 ? (ULONG)Bss->BeaconPeriod * 9 : IWL_SESSION_DURATION_TU);
    if (NT_SUCCESS(Status))
        Adapter->FwContexts |= IWL_CTXT_SESSION;

    DPRINT1("IWLAX: firmware joined channel %u width %u position %u, management rate 0x%lx\n",
            Bss->Channel, Adapter->Link.Width, Adapter->Link.ControlPosition, Adapter->MgmtRate);
    return Status;
}

NTSTATUS
IwlCtxtRun(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_BSS Bss,
    _In_ const IWL_LINK *Link,
    _In_ ULONG NonHtRates)
{
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT((Adapter->FwContexts & (IWL_CTXT_PHY | IWL_CTXT_MAC | IWL_CTXT_STA | IWL_CTXT_QUEUE)) ==
           (IWL_CTXT_PHY | IWL_CTXT_MAC | IWL_CTXT_STA | IWL_CTXT_QUEUE));

    if (Link->Width != Adapter->Link.Width || Link->ControlPosition != Adapter->Link.ControlPosition ||
        Link->RxChains != Adapter->Link.RxChains)
    {
        Status = IwlCtxtPhy(Adapter, Bss, Link, IWL_FW_CTXT_ACTION_MODIFY);
        if (NT_SUCCESS(Status))
            Status = IwlCtxtRlc(Adapter, Link);
    }
    if (!NT_SUCCESS(Status))
        return Status;

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    Adapter->Link = *Link;
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    Status = IwlCtxtStation(Adapter, Bss, Link, TRUE, FALSE);
    if (NT_SUCCESS(Status))
        Status = IwlCtxtMac(Adapter, Bss, Link, IWL_FW_CTXT_ACTION_MODIFY, TRUE);
    if (NT_SUCCESS(Status))
        Status = IwlCtxtSendSmartFifo(Adapter, IWL_SF_FULL_ON);
    if (NT_SUCCESS(Status))
        Status = IwlCtxtMulticast(Adapter, Bss);
    if (NT_SUCCESS(Status))
        Status = IwlCtxtPower(Adapter, Bss);
    if (NT_SUCCESS(Status))
        Status = IwlCtxtRateScaling(Adapter, Link, NonHtRates);
    if (NT_SUCCESS(Status))
    {
        DPRINT1("IWLAX: association id %u, DTIM period %u, rates 0x%03lx, wmm %u ht %u vht %u width %u streams %u mcs 0x%x/0x%x sgi 0x%x, %I64u bps\n",
                Adapter->AssociationId & 0x3FFF, Bss->DtimPeriod, NonHtRates, Link->Wmm, Link->Ht, Link->Vht,
                Link->Width, Link->Streams, Link->McsMask[0], Link->McsMask[1], Link->SgiWidths, Link->Speed);
    }
    return Status;
}

static
NTSTATUS
IwlCtxtRemoveKey(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG KeyId,
    _In_ BOOLEAN Group)
{
    IWL_SEC_KEY Command;

    RtlZeroMemory(&Command, sizeof(Command));
    Command.Action = IWL_FW_CTXT_ACTION_REMOVE;
    Command.u.Remove.StaMask = 1UL << IWL_STATION_ID;
    Command.u.Remove.KeyId = KeyId;
    Command.u.Remove.KeyFlags = IWL_SEC_KEY_FLAG_CIPHER_CCMP | (Group ? IWL_SEC_KEY_FLAG_MCAST_KEY : 0);
    return IwlCtxtSend(Adapter, IWL_DATA_PATH_GROUP, IWL_SEC_KEY_CMD, &Command, sizeof(Command), "SEC_KEY remove");
}

NTSTATUS
IwlCtxtSetKey(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_KEY_REQUEST Request)
{
    IWL_SEC_KEY Command;
    KIRQL OldIrql;
    NTSTATUS Status;
    ULONG Slot;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Request->KeyIndex < IWL_GROUP_KEY_SLOTS);
    ASSERT(Request->Group || Request->KeyIndex == 0);

    if (!(Adapter->FwContexts & IWL_CTXT_STA))
        return Request->Delete ? STATUS_SUCCESS : STATUS_INVALID_DEVICE_STATE;

    if (Request->Delete)
    {
        KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
        if (Request->Group)
            Adapter->GroupKeyMask &= ~(1UL << Request->KeyIndex);
        else
            Adapter->PairwiseKeyValid = FALSE;
        KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
        return IwlCtxtRemoveKey(Adapter, Request->KeyIndex, Request->Group);
    }

    RtlZeroMemory(&Command, sizeof(Command));
    Command.Action = IWL_FW_CTXT_ACTION_ADD;
    Command.u.Add.StaMask = 1UL << IWL_STATION_ID;
    Command.u.Add.KeyId = Request->KeyIndex;
    Command.u.Add.KeyFlags = IWL_SEC_KEY_FLAG_CIPHER_CCMP | (Request->Group ? IWL_SEC_KEY_FLAG_MCAST_KEY : 0);
    RtlCopyMemory(Command.u.Add.Key, Request->Key, IWL_CCMP_KEY_LENGTH);
    Status = IwlCtxtSend(Adapter, IWL_DATA_PATH_GROUP, IWL_SEC_KEY_CMD, &Command, sizeof(Command), "SEC_KEY add");
    RtlSecureZeroMemory(&Command, sizeof(Command));
    if (!NT_SUCCESS(Status))
        return Status;

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    if (Request->Group)
    {
        Adapter->RxPnGroup[Request->KeyIndex] = 0;
        Adapter->GroupKeyMask |= 1UL << Request->KeyIndex;
    }
    else
    {
        for (Slot = 0; Slot < IWL_RX_SEQ_SLOTS; Slot++)
            Adapter->RxPnUnicast[Slot] = 0;
        Adapter->PairwiseKeyValid = TRUE;
    }
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    DPRINT1("IWLAX: %s key %lu installed\n", Request->Group ? "group" : "pairwise", Request->KeyIndex);
    return STATUS_SUCCESS;
}

VOID
IwlCtxtLeave(
    _In_ PIWL_ADAPTER Adapter)
{
    IWL_KEY_REQUEST Remove;
    KIRQL OldIrql;
    ULONG GroupMask;
    BOOLEAN Pairwise;
    ULONG Index;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    GroupMask = Adapter->GroupKeyMask;
    Pairwise = Adapter->PairwiseKeyValid;
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    RtlZeroMemory(&Remove, sizeof(Remove));
    Remove.Delete = TRUE;
    if (Pairwise)
        IwlCtxtSetKey(Adapter, &Remove);
    Remove.Group = TRUE;
    for (Index = 0; Index < IWL_GROUP_KEY_SLOTS; Index++)
    {
        if (GroupMask & (1UL << Index))
        {
            Remove.KeyIndex = Index;
            IwlCtxtSetKey(Adapter, &Remove);
        }
    }

    if (Adapter->FwContexts & IWL_CTXT_SESSION)
    {
        IwlCtxtSession(Adapter, IWL_FW_CTXT_ACTION_REMOVE, 0);
        Adapter->FwContexts &= ~IWL_CTXT_SESSION;
    }
    if (Adapter->FwContexts & IWL_CTXT_QUEUE)
    {
        IwlCtxtFlush(Adapter);
        IwlTxDisableQueue(Adapter);
        IwlCtxtQueueRemove(Adapter);
        Adapter->FwContexts &= ~IWL_CTXT_QUEUE;
    }
    if (Adapter->FwContexts & IWL_CTXT_MAC)
        IwlCtxtSendSmartFifo(Adapter, IWL_SF_INIT_OFF);
    if (Adapter->FwContexts & IWL_CTXT_STA)
    {
        IWL_REMOVE_STA_CMD Command;

        RtlZeroMemory(&Command, sizeof(Command));
        Command.StaId = IWL_STATION_ID;
        IwlCtxtSend(Adapter, IWL_LONG_GROUP, IWL_REMOVE_STA, &Command, sizeof(Command), "REMOVE_STA");
        Adapter->FwContexts &= ~IWL_CTXT_STA;
    }
    if (Adapter->FwContexts & IWL_CTXT_BINDING)
    {
        IwlCtxtBinding(Adapter, &Adapter->Target, IWL_FW_CTXT_ACTION_REMOVE);
        Adapter->FwContexts &= ~IWL_CTXT_BINDING;
    }
    if (Adapter->FwContexts & IWL_CTXT_MAC)
    {
        IwlCtxtMac(Adapter, &Adapter->Target, &Adapter->Link, IWL_FW_CTXT_ACTION_REMOVE, FALSE);
        Adapter->FwContexts &= ~IWL_CTXT_MAC;
    }
    if (Adapter->FwContexts & IWL_CTXT_PHY)
    {
        IwlCtxtPhy(Adapter, &Adapter->Target, &Adapter->Link, IWL_FW_CTXT_ACTION_REMOVE);
        Adapter->FwContexts &= ~IWL_CTXT_PHY;
    }

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    Adapter->PairwiseKeyValid = FALSE;
    Adapter->GroupKeyMask = 0;
    RtlZeroMemory(&Adapter->Link, sizeof(Adapter->Link));
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    ASSERT(Adapter->FwContexts == 0);
    ASSERT(!Adapter->TxEnabled);
}
