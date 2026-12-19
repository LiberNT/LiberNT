/*
 * PROJECT:     LiberNT Intel Wi-Fi 6 AX201 Miniport
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Firmware bring-up: ALIVE, NVM access and device information
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "iwlax.h"

#define NDEBUG
#include <debug.h>

#define IWL_ALIVE_TIMEOUT_MS            2000
#define IWL_INIT_COMPLETE_TIMEOUT_MS    2000

static
VOID
IwlFlipAddress(
    _In_ ULONG Address0,
    _In_ ULONG Address1,
    _Out_writes_(IWL_ADDRESS_LENGTH) PUCHAR Address)
{
    Address[0] = (UCHAR)(Address0 >> 24);
    Address[1] = (UCHAR)(Address0 >> 16);
    Address[2] = (UCHAR)(Address0 >> 8);
    Address[3] = (UCHAR)Address0;
    Address[4] = (UCHAR)(Address1 >> 8);
    Address[5] = (UCHAR)Address1;
}

static
BOOLEAN
IwlIsValidAddress(
    _In_reads_(IWL_ADDRESS_LENGTH) const UCHAR *Address)
{
    static const UCHAR Zero[IWL_ADDRESS_LENGTH] = { 0 };

    return !(Address[0] & 1) && RtlCompareMemory(Address, Zero, IWL_ADDRESS_LENGTH) != IWL_ADDRESS_LENGTH;
}

static
NTSTATUS
IwlReadAddress(
    _In_ PIWL_ADAPTER Adapter)
{
    UCHAR *Address = Adapter->PermanentAddress;

    IwlFlipAddress(IwlRead32(Adapter, CSR_MAC_ADDR0_STRAP), IwlRead32(Adapter, CSR_MAC_ADDR1_STRAP), Address);
    if (!IwlIsValidAddress(Address))
        IwlFlipAddress(IwlRead32(Adapter, CSR_MAC_ADDR0_OTP), IwlRead32(Adapter, CSR_MAC_ADDR1_OTP), Address);

    DPRINT1("IWLAX: MAC address %02x:%02x:%02x:%02x:%02x:%02x\n",
            Address[0], Address[1], Address[2], Address[3], Address[4], Address[5]);
    return IwlIsValidAddress(Address) ? STATUS_SUCCESS : STATUS_INVALID_ADDRESS;
}

static
NTSTATUS
IwlCheckAlive(
    _In_ PIWL_ADAPTER Adapter)
{
    PIWL_ALIVE_NTF_V7 Alive = (PIWL_ALIVE_NTF_V7)Adapter->AliveWait.Data;
    UCHAR Version;

    Version = IwlFirmwareCommandVersion(Adapter, IWL_LEGACY_GROUP, IWL_UCODE_ALIVE_NTFY, TRUE, 0);
    if (Version != 6 || Adapter->AliveWait.Length < sizeof(*Alive))
    {
        DPRINT1("IWLAX: unsupported ALIVE notification version %u, %lu bytes\n", Version, Adapter->AliveWait.Length);
        return STATUS_NOT_SUPPORTED;
    }

    DPRINT1("IWLAX: ALIVE status 0x%04x flags 0x%04x, LMAC %lu.%lu, UMAC %lu.%lu, SKU %08lx %08lx %08lx\n",
            Alive->Status, Alive->Flags,
            Alive->Lmac[0].UcodeMajor, Alive->Lmac[0].UcodeMinor,
            Alive->Umac.UmacMajor, Alive->Umac.UmacMinor,
            Alive->SkuId[0], Alive->SkuId[1], Alive->SkuId[2]);
    DPRINT1("IWLAX: error tables: LMAC 0x%08lx, UMAC 0x%08lx\n",
            Alive->Lmac[0].ErrorEventTable, Alive->Umac.ErrorInfoAddress);

    return Alive->Status == IWL_ALIVE_STATUS_OK ? STATUS_SUCCESS : STATUS_DEVICE_HARDWARE_ERROR;
}

static
NTSTATUS
IwlReadNvmInfo(
    _In_ PIWL_ADAPTER Adapter)
{
    IWL_NVM_GET_INFO_RSP_HEAD Info;
    ULONG Request = 0;
    ULONG Returned = 0;
    UCHAR Version;
    NTSTATUS Status;

    Version = IwlFirmwareCommandVersion(Adapter, IWL_REGULATORY_AND_NVM_GROUP, IWL_NVM_GET_INFO, TRUE, 0);
    RtlZeroMemory(&Info, sizeof(Info));
    Status = IwlTransSendCommand(Adapter, IWL_REGULATORY_AND_NVM_GROUP, IWL_NVM_GET_INFO, 0,
                                 &Request, sizeof(Request), &Info, sizeof(Info), &Returned);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Returned < sizeof(Info))
    {
        DPRINT1("IWLAX: NVM_GET_INFO returned %lu bytes, response version %u\n", Returned, Version);
        return STATUS_INVALID_NETWORK_RESPONSE;
    }

    DPRINT1("IWLAX: NVM v%u (%lu bytes): flags 0x%08lx version 0x%04x board %u, %u addresses, SKU 0x%08lx, "
            "TX chains 0x%lx RX chains 0x%lx, LAR %lu, %lu channels\n",
            Version, Returned, Info.GeneralFlags, Info.NvmVersion, Info.BoardType, Info.HwAddressCount,
            Info.MacSkuFlags, Info.TxChains, Info.RxChains, Info.LarEnabled, Info.ChannelCount);

    Adapter->NvmTxChains = Info.TxChains;
    Adapter->NvmRxChains = Info.RxChains;
    Adapter->LarEnabled = Info.LarEnabled != 0;
    return STATUS_SUCCESS;
}

UCHAR
IwlMvmValidTxAntennas(
    _In_ PIWL_ADAPTER Adapter)
{
    UCHAR Antennas = (UCHAR)IWL_FW_PHY_CFG_TX_CHAIN(Adapter->Firmware.PhySku);

    if ((UCHAR)Adapter->NvmTxChains != 0)
        Antennas &= (UCHAR)Adapter->NvmTxChains;
    return Antennas;
}

UCHAR
IwlMvmValidRxAntennas(
    _In_ PIWL_ADAPTER Adapter)
{
    UCHAR Antennas = (UCHAR)IWL_FW_PHY_CFG_RX_CHAIN(Adapter->Firmware.PhySku);

    if ((UCHAR)Adapter->NvmRxChains != 0)
        Antennas &= (UCHAR)Adapter->NvmRxChains;
    return Antennas;
}

static
NTSTATUS
IwlSendSimpleCommand(
    _In_ PIWL_ADAPTER Adapter,
    _In_ UCHAR Group,
    _In_ UCHAR Command,
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ USHORT Length,
    _In_z_ PCSTR Name)
{
    NTSTATUS Status;

    Status = IwlTransSendCommand(Adapter, Group, Command, 0, Data, Length, NULL, 0, NULL);
    if (!NT_SUCCESS(Status))
        DPRINT1("IWLAX: %s failed 0x%08lx\n", Name, Status);
    return Status;
}

static
NTSTATUS
IwlUpdateMcc(
    _In_ PIWL_ADAPTER Adapter)
{
    IWL_MCC_UPDATE_REQUEST Request;
    PIWL_MCC_UPDATE_RESP_V4 Response;
    ULONG ResponseLength = FIELD_OFFSET(IWL_MCC_UPDATE_RESP_V4, Channels) + IWL_NVM_NUM_CHANNELS_UHB * sizeof(ULONG);
    ULONG Returned = 0;
    ULONG ChannelLimit;
    ULONG Index;
    ULONG Valid = 0;
    NTSTATUS Status;

    C_ASSERT(FIELD_OFFSET(IWL_MCC_UPDATE_RESP_V4, Channels) + IWL_NVM_NUM_CHANNELS_UHB * sizeof(ULONG) <=
             sizeof(((PIWL_ADAPTER)0)->CmdResponse));

    if (!IwlFirmwareHasCapability(Adapter, IWL_UCODE_TLV_CAPA_MCC_UPDATE_11AX_SUPPORT))
    {
        /* TODO: parse the version 3 MCC response for firmware without 11ax MCC support */
        DPRINT1("IWLAX: the firmware lacks the version 4 MCC response\n");
        return STATUS_NOT_SUPPORTED;
    }

    Response = IwlAllocate(ResponseLength);
    if (Response == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Mcc = ('Z' << 8) | 'Z';
    Request.SourceId = IwlFirmwareHasApi(Adapter, IWL_UCODE_TLV_API_WIFI_MCC_UPDATE) ?
                       IWL_MCC_SOURCE_GET_CURRENT : IWL_MCC_SOURCE_OLD_FW;

    Status = IwlTransSendCommand(Adapter, IWL_LONG_GROUP, IWL_MCC_UPDATE_CMD, 0, &Request, sizeof(Request),
                                 Response, ResponseLength, &Returned);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("IWLAX: MCC_UPDATE failed 0x%08lx\n", Status);
        IwlFree(Response);
        return Status;
    }

    if (Returned < FIELD_OFFSET(IWL_MCC_UPDATE_RESP_V4, Channels) ||
        Response->ChannelCount == 0 ||
        Response->ChannelCount > IWL_NVM_NUM_CHANNELS_UHB ||
        Returned != FIELD_OFFSET(IWL_MCC_UPDATE_RESP_V4, Channels) + Response->ChannelCount * sizeof(ULONG))
    {
        DPRINT1("IWLAX: malformed MCC response, %lu bytes, %lu channels\n",
                Returned, Returned >= FIELD_OFFSET(IWL_MCC_UPDATE_RESP_V4, Channels) ? Response->ChannelCount : 0);
        IwlFree(Response);
        return STATUS_INVALID_NETWORK_RESPONSE;
    }

    ChannelLimit = min(Response->ChannelCount, (ULONG)IWL_NVM_NUM_CHANNELS_EXT);
    RtlZeroMemory(Adapter->ChannelFlags, sizeof(Adapter->ChannelFlags));
    for (Index = 0; Index < ChannelLimit; Index++)
    {
        Adapter->ChannelFlags[Index] = (USHORT)Response->Channels[Index];
        if (Adapter->ChannelFlags[Index] & IWL_NVM_CHANNEL_VALID)
            Valid++;
    }
    Adapter->CurrentMcc = Response->Mcc;
    Adapter->RegulatoryValid = Valid != 0;

    DPRINT1("IWLAX: regulatory domain %c%c status 0x%lx source %u cap 0x%04x, %lu of %lu channels usable\n",
            (CHAR)(Response->Mcc >> 8), (CHAR)Response->Mcc, Response->Status, Response->SourceId,
            Response->Cap, Valid, Response->ChannelCount);
    IwlFree(Response);
    return Adapter->RegulatoryValid ? STATUS_SUCCESS : STATUS_NOT_FOUND;
}

static
NTSTATUS
IwlMvmConfigure(
    _In_ PIWL_ADAPTER Adapter)
{
    ULONG TxAntennas = IwlMvmValidTxAntennas(Adapter);
    IWL_BT_COEX_CMD BtCoex;
    IWL_SOC_CONFIGURATION Soc;
    IWL_TEMP_REPORT_THS_CMD Thermal;
    IWL_DEVICE_POWER_CMD Power;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Adapter->FirmwareStarted);

    DPRINT1("IWLAX: valid antennas TX 0x%lx RX 0x%x, capabilities %08lx %08lx %08lx, API %08lx %08lx\n",
            TxAntennas, IwlMvmValidRxAntennas(Adapter),
            Adapter->Firmware.Capabilities[0], Adapter->Firmware.Capabilities[1], Adapter->Firmware.Capabilities[2],
            Adapter->Firmware.Api[0], Adapter->Firmware.Api[1]);

    Status = IwlSendSimpleCommand(Adapter, IWL_LONG_GROUP, IWL_TX_ANT_CONFIGURATION_CMD,
                                  &TxAntennas, sizeof(TxAntennas), "TX_ANT_CONFIGURATION");
    if (!NT_SUCCESS(Status))
        return Status;

    BtCoex.Mode = IWL_BT_COEX_WIFI;
    BtCoex.EnabledModules = 0;
    Status = IwlSendSimpleCommand(Adapter, IWL_LONG_GROUP, IWL_BT_CONFIG, &BtCoex, sizeof(BtCoex), "BT_CONFIG");
    if (!NT_SUCCESS(Status))
        return Status;

    if (IwlFirmwareHasCapability(Adapter, IWL_UCODE_TLV_CAPA_SOC_LATENCY_SUPPORT))
    {
        Soc.Flags = IWL_SOC_FLAGS_LTR_APPLY_DELAY_1820 << IWL_SOC_FLAGS_LTR_APPLY_DELAY_SHIFT;
        Soc.Latency = IWL_QU_XTAL_LATENCY_MEDIUM;
        Status = IwlSendSimpleCommand(Adapter, IWL_SYSTEM_GROUP, IWL_SOC_CONFIGURATION_CMD,
                                      &Soc, sizeof(Soc), "SOC_CONFIGURATION");
        if (!NT_SUCCESS(Status))
            return Status;
    }

    if (IwlFirmwareHasCapability(Adapter, IWL_UCODE_TLV_CAPA_CT_KILL_BY_FW))
    {
        RtlZeroMemory(&Thermal, sizeof(Thermal));
        Status = IwlSendSimpleCommand(Adapter, IWL_PHY_OPS_GROUP, IWL_TEMP_REPORTING_THRESHOLDS_CMD,
                                      &Thermal, sizeof(Thermal), "TEMP_REPORTING_THRESHOLDS");
        if (!NT_SUCCESS(Status))
            return Status;
    }

    RtlZeroMemory(&Power, sizeof(Power));
    Power.Flags = IWL_DEVICE_POWER_FLAGS_POWER_SAVE_ENA;
    Status = IwlSendSimpleCommand(Adapter, IWL_LONG_GROUP, IWL_POWER_TABLE_CMD, &Power, sizeof(Power), "POWER_TABLE");
    if (!NT_SUCCESS(Status))
        return Status;

    if (!Adapter->LarEnabled || !IwlFirmwareHasCapability(Adapter, IWL_UCODE_TLV_CAPA_LAR_SUPPORT))
    {
        /* TODO: build the channel list from the NVM channel profile when LAR is off */
        DPRINT1("IWLAX: LAR is off (NVM %u), no regulatory channel list\n", Adapter->LarEnabled);
        return STATUS_NOT_SUPPORTED;
    }

    Status = IwlUpdateMcc(Adapter);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = IwlScanConfigure(Adapter);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = IwlCtxtCheckFirmware(Adapter);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = IwlCtxtSendSmartFifo(Adapter, IWL_SF_INIT_OFF);
    if (!NT_SUCCESS(Status))
        return Status;

    return IwlCtxtDisableBeaconFilter(Adapter);
}

NTSTATUS
IwlMvmStart(
    _In_ PIWL_ADAPTER Adapter)
{
    ULONG InitFlags = IWL_INIT_NVM;
    ULONG NvmComplete = 0;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Status = IwlTransStartHardware(Adapter);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("IWLAX: starting the hardware failed 0x%08lx\n", Status);
        return Status;
    }

    IwlArmNotification(Adapter, &Adapter->AliveWait, IWL_LEGACY_GROUP, IWL_UCODE_ALIVE_NTFY);
    IwlArmNotification(Adapter, &Adapter->InitCompleteWait, IWL_LEGACY_GROUP, IWL_INIT_COMPLETE_NOTIF);

    Status = IwlTransStartFirmware(Adapter);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("IWLAX: starting the firmware failed 0x%08lx\n", Status);
        return Status;
    }

    Status = IwlWaitNotification(Adapter, &Adapter->AliveWait, IWL_ALIVE_TIMEOUT_MS);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("IWLAX: no ALIVE notification (0x%08lx), CSR_INT 0x%08lx GP_CNTRL 0x%08lx causes 0x%08lx\n",
                Status, IwlRead32(Adapter, CSR_INT), IwlRead32(Adapter, CSR_GP_CNTRL), Adapter->PendingCauses);
        return Status;
    }
    Status = IwlCheckAlive(Adapter);
    if (!NT_SUCCESS(Status))
        return Status;
    IwlTransFirmwareAlive(Adapter);

    Status = IwlTransSendCommand(Adapter, IWL_SYSTEM_GROUP, IWL_INIT_EXTENDED_CFG_CMD, 0,
                                 &InitFlags, sizeof(InitFlags), NULL, 0, NULL);
    if (NT_SUCCESS(Status))
    {
        Status = IwlTransSendCommand(Adapter, IWL_REGULATORY_AND_NVM_GROUP, IWL_NVM_ACCESS_COMPLETE, 0,
                                     &NvmComplete, sizeof(NvmComplete), NULL, 0, NULL);
    }
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("IWLAX: initial configuration failed 0x%08lx\n", Status);
        return Status;
    }

    Status = IwlWaitNotification(Adapter, &Adapter->InitCompleteWait, IWL_INIT_COMPLETE_TIMEOUT_MS);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("IWLAX: no INIT_COMPLETE notification (0x%08lx)\n", Status);
        return Status;
    }
    DPRINT1("IWLAX: firmware initialization complete\n");

    Status = IwlReadNvmInfo(Adapter);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("IWLAX: reading the NVM information failed 0x%08lx\n", Status);
        return Status;
    }

    Status = IwlReadAddress(Adapter);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = IwlMvmConfigure(Adapter);
    if (NT_SUCCESS(Status))
        DPRINT1("IWLAX: firmware configured\n");
    return Status;
}

VOID
IwlMvmRxNotification(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_RX_PACKET Packet,
    _In_ ULONG PayloadLength)
{
    UCHAR Group = Packet->Header.Group;
    UCHAR Command = Packet->Header.Command;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (Group != IWL_LEGACY_GROUP && Group != IWL_LONG_GROUP)
        return;

    switch (Command)
    {
        case IWL_REPLY_RX_MPDU_CMD:
            IwlRxMpdu(Adapter, Packet->Data, PayloadLength);
            break;

        case IWL_TX_CMD:
            IwlTxComplete(Adapter, Packet->Data, PayloadLength, Packet->Header.Sequence);
            break;

        case IWL_BAR_FRAME_RELEASE:
            IwlRxBaBarRelease(Adapter, Packet->Data, PayloadLength);
            break;

        case IWL_SCAN_COMPLETE_UMAC:
            IwlScanComplete(Adapter, Packet->Data, PayloadLength);
            break;

        default:
            break;
    }
}
