/*
 * PROJECT:     LiberNT Intel Wi-Fi 6 AX201 Miniport
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     UMAC scanning and the BSS list
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "iwlax.h"

#define NDEBUG
#include <debug.h>

#define IWL_SCAN_UID                    0
#define IWL_SCAN_ABORT_TIMEOUT_MS       1000
#define IWL_DOT11_FIXED_FIELDS_LENGTH   12
#define IWL_DOT11_FC0_TYPE_MASK         0x0C
#define IWL_DOT11_FC0_SUBTYPE_MASK      0xF0
#define IWL_DOT11_SUBTYPE_PROBE_REQ     0x40
#define IWL_DOT11_SUBTYPE_PROBE_RESP    0x50
#define IWL_DOT11_SUBTYPE_BEACON        0x80
#define IWL_DOT11_FC1_ORDER             0x80
#define IWL_DOT11_IE_SSID               0
#define IWL_DOT11_IE_RATES              1
#define IWL_DOT11_IE_DS_PARAMS          3
#define IWL_DOT11_IE_TIM                5
#define IWL_DOT11_IE_EXT_RATES          50

static const UCHAR IwlNvmChannels[IWL_NVM_NUM_CHANNELS_EXT] =
{
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14,
    36, 40, 44, 48, 52, 56, 60, 64, 68, 72, 76, 80, 84, 88, 92,
    96, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144,
    149, 153, 157, 161, 165, 169, 173, 177, 181
};

#define IWL_NVM_NUM_CHANNELS_24GHZ      14

static const UCHAR IwlRates24[] = { 0x02, 0x04, 0x0B, 0x16, 0x0C, 0x12, 0x18, 0x24 };
static const UCHAR IwlExtRates24[] = { 0x30, 0x48, 0x60, 0x6C };
static const UCHAR IwlRates5[] = { 0x0C, 0x12, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6C };

C_ASSERT(IWL_NVM_NUM_CHANNELS_EXT <= IWL_SCAN_MAX_NUM_CHANS_V3);

NTSTATUS
IwlScanConfigure(
    _In_ PIWL_ADAPTER Adapter)
{
    IWL_SCAN_CONFIG Config;
    UCHAR Version;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (!IwlFirmwareHasCapability(Adapter, IWL_UCODE_TLV_CAPA_UMAC_SCAN) ||
        !IwlFirmwareHasApi(Adapter, IWL_UCODE_TLV_API_REDUCED_SCAN_CONFIG) ||
        !IwlFirmwareHasApi(Adapter, IWL_UCODE_TLV_API_SCAN_EXT_CHAN_VER))
    {
        /* TODO: support firmware without UMAC scan, the reduced scan configuration or extended channels */
        DPRINT1("IWLAX: the firmware lacks UMAC scan with the reduced configuration\n");
        return STATUS_NOT_SUPPORTED;
    }

    Version = IwlFirmwareCommandVersion(Adapter, IWL_LONG_GROUP, IWL_SCAN_REQ_UMAC, FALSE, 0);
    if (Version < 14 || Version > 16)
    {
        /* TODO: build the other SCAN_REQ_UMAC versions */
        DPRINT1("IWLAX: unsupported SCAN_REQ_UMAC version %u\n", Version);
        return STATUS_NOT_SUPPORTED;
    }

    RtlZeroMemory(&Config, sizeof(Config));
    if (IwlFirmwareCommandVersion(Adapter, IWL_LONG_GROUP, IWL_SCAN_CFG_CMD, FALSE, 0) < 5)
        Config.BroadcastStaId = 0xFF;
    Config.TxChains = IwlMvmValidTxAntennas(Adapter);
    Config.RxChains = IwlMvmValidRxAntennas(Adapter);

    Status = IwlTransSendCommand(Adapter, IWL_LONG_GROUP, IWL_SCAN_CFG_CMD, 0, &Config, sizeof(Config),
                                 NULL, 0, NULL);
    if (!NT_SUCCESS(Status))
        DPRINT1("IWLAX: SCAN_CFG failed 0x%08lx\n", Status);
    return Status;
}

static
ULONG
IwlAppendIe(
    _Inout_updates_bytes_(Capacity) PUCHAR Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Capacity,
    _In_ UCHAR Id,
    _In_reads_bytes_opt_(Length) const UCHAR *Data,
    _In_ UCHAR Length)
{
    ASSERT(Offset + 2 + Length <= Capacity);
    ASSERT(Data != NULL || Length == 0);

    Buffer[Offset] = Id;
    Buffer[Offset + 1] = Length;
    if (Length != 0)
        RtlCopyMemory(Buffer + Offset + 2, Data, Length);
    return Offset + 2 + Length;
}

static
VOID
IwlBuildProbeRequest(
    _In_ PIWL_ADAPTER Adapter,
    _Out_ PIWL_SCAN_PROBE_REQ Probe)
{
    static const UCHAR DsPlaceholder[1] = { 0 };
    PUCHAR Frame = Probe->Buffer;
    ULONG Capacity = sizeof(Probe->Buffer);
    ULONG Offset;
    ULONG Start;

    RtlZeroMemory(Probe, sizeof(*Probe));

    Frame[0] = IWL_DOT11_SUBTYPE_PROBE_REQ;
    RtlFillMemory(Frame + 4, IWL_ADDRESS_LENGTH, 0xFF);
    RtlCopyMemory(Frame + 10, Adapter->PermanentAddress, IWL_ADDRESS_LENGTH);
    RtlFillMemory(Frame + 16, IWL_ADDRESS_LENGTH, 0xFF);
    Offset = IwlAppendIe(Frame, IWL_DOT11_HEADER_LENGTH, Capacity, IWL_DOT11_IE_SSID, NULL, 0);
    Probe->MacHeader.Offset = 0;
    Probe->MacHeader.Length = (USHORT)Offset;

    Start = Offset;
    Offset = IwlAppendIe(Frame, Offset, Capacity, IWL_DOT11_IE_RATES, IwlRates24, sizeof(IwlRates24));
    Offset = IwlAppendIe(Frame, Offset, Capacity, IWL_DOT11_IE_EXT_RATES, IwlExtRates24, sizeof(IwlExtRates24));
    if (IwlFirmwareHasCapability(Adapter, IWL_UCODE_TLV_CAPA_DS_PARAM_SET_IE_SUPPORT))
        Offset = IwlAppendIe(Frame, Offset, Capacity, IWL_DOT11_IE_DS_PARAMS, DsPlaceholder, sizeof(DsPlaceholder));
    Probe->BandData[0].Offset = (USHORT)Start;
    Probe->BandData[0].Length = (USHORT)(Offset - Start);

    Start = Offset;
    Offset = IwlAppendIe(Frame, Offset, Capacity, IWL_DOT11_IE_RATES, IwlRates5, sizeof(IwlRates5));
    Probe->BandData[1].Offset = (USHORT)Start;
    Probe->BandData[1].Length = (USHORT)(Offset - Start);

    Probe->BandData[2].Offset = (USHORT)Offset;
    Probe->BandData[2].Length = 0;
    Probe->CommonData.Offset = (USHORT)Offset;
    Probe->CommonData.Length = 0;
}

static
UCHAR
IwlFillScanChannels(
    _In_ PIWL_ADAPTER Adapter,
    _Out_writes_(IWL_SCAN_MAX_NUM_CHANS_V3) PIWL_SCAN_CHANNEL_CFG_UMAC Channels,
    _In_ ULONG SsidBitmap)
{
    ULONG Index;
    UCHAR Count = 0;

    for (Index = 0; Index < IWL_NVM_NUM_CHANNELS_EXT; Index++)
    {
        if (!(Adapter->ChannelFlags[Index] & IWL_NVM_CHANNEL_VALID))
            continue;

        ASSERT(Count < IWL_SCAN_MAX_NUM_CHANS_V3);
        Channels[Count].Flags = SsidBitmap;
        Channels[Count].ChannelNumber = IwlNvmChannels[Index];
        Channels[Count].Band = Index < IWL_NVM_NUM_CHANNELS_24GHZ ? IWL_PHY_BAND_24 : IWL_PHY_BAND_5;
        Channels[Count].IterCount = 1;
        Channels[Count].IterInterval = 0;
        Count++;
    }
    return Count;
}

static
VOID
IwlBuildScanRequest(
    _In_ PIWL_ADAPTER Adapter,
    _Out_ PIWL_SCAN_REQ_UMAC_V17 Request,
    _In_opt_ PDOT11_SSID Ssid,
    _In_ BOOLEAN ForcePassive)
{
    PIWL_SCAN_GENERAL_PARAMS_V11 General = &Request->GeneralParams;
    PIWL_SCAN_PROBE_PARAMS_V4 Probe = &Request->ProbeParams;
    BOOLEAN Directed = Ssid != NULL && Ssid->uSSIDLength != 0;
    USHORT Flags = IWL_UMAC_SCAN_GEN_FLAGS_V2_PASS_ALL | IWL_UMAC_SCAN_GEN_FLAGS_V2_ADAPTIVE_DWELL;
    ULONG SsidBitmap = 0;

    ASSERT(!Directed || Ssid->uSSIDLength <= DOT11_SSID_MAX_LENGTH);

    RtlZeroMemory(Request, sizeof(*Request));
    Request->Uid = IWL_SCAN_UID;
    Request->OocPriority = IWL_SCAN_PRIORITY_EXT_6;

    if (ForcePassive)
    {
        Flags |= IWL_UMAC_SCAN_GEN_FLAGS_V2_FORCE_PASSIVE;
    }
    else
    {
        Probe->DirectScan[0].Id = IWL_DOT11_IE_SSID;
        Probe->DirectScan[0].Length = 0;
        SsidBitmap |= 1 << 0;
        if (Directed)
        {
            Probe->DirectScan[1].Id = IWL_DOT11_IE_SSID;
            Probe->DirectScan[1].Length = (UCHAR)Ssid->uSSIDLength;
            RtlCopyMemory(Probe->DirectScan[1].Ssid, Ssid->ucSSID, Ssid->uSSIDLength);
            SsidBitmap |= 1 << 1;
        }
    }

    General->Flags = Flags;
    General->ScanStartMacId = 0;
    General->ActiveDwell[IWL_SCAN_LB_LMAC_IDX] = IWL_SCAN_DWELL_ACTIVE;
    General->ActiveDwell[IWL_SCAN_HB_LMAC_IDX] = IWL_SCAN_DWELL_ACTIVE;
    General->PassiveDwell[IWL_SCAN_LB_LMAC_IDX] = IWL_SCAN_DWELL_PASSIVE;
    General->PassiveDwell[IWL_SCAN_HB_LMAC_IDX] = IWL_SCAN_DWELL_PASSIVE;
    General->AdwellDefault2g = IWL_SCAN_ADWELL_DEFAULT_LB_N_APS;
    General->AdwellDefault5g = IWL_SCAN_ADWELL_DEFAULT_HB_N_APS;
    General->AdwellDefaultSocialChannel = IWL_SCAN_ADWELL_DEFAULT_N_APS_SOCIAL;
    General->AdwellMaxBudget = Directed ? IWL_SCAN_ADWELL_MAX_BUDGET_DIRECTED_SCAN : IWL_SCAN_ADWELL_MAX_BUDGET_FULL_SCAN;
    General->ScanPriority = IWL_SCAN_PRIORITY_EXT_6;

    Request->PeriodicParams.Schedule[0].Interval = 0;
    Request->PeriodicParams.Schedule[0].IterCount = 1;
    Request->PeriodicParams.Delay = 0;

    IwlBuildProbeRequest(Adapter, &Probe->ProbeRequest);

    Request->ChannelParams.Flags = IWL_SCAN_CHANNEL_FLAG_ENABLE_CHAN_ORDER;
    Request->ChannelParams.ApsOverride[0] = IWL_SCAN_ADWELL_N_APS_GO_FRIENDLY;
    Request->ChannelParams.ApsOverride[1] = IWL_SCAN_ADWELL_N_APS_SOCIAL_CHS;
    Request->ChannelParams.Count = IwlFillScanChannels(Adapter, Request->ChannelParams.Channels, SsidBitmap);
}

static
VOID
IwlScanFinish(
    _In_ PIWL_ADAPTER Adapter)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    Adapter->ScanInProgress = FALSE;
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
}

static
VOID
IwlScanAbort(
    _In_ PIWL_ADAPTER Adapter)
{
    IWL_UMAC_SCAN_ABORT Abort;
    LARGE_INTEGER Timeout;
    NTSTATUS Status;

    Abort.Uid = IWL_SCAN_UID;
    Abort.Flags = 0;
    Status = IwlTransSendCommand(Adapter, IWL_LONG_GROUP, IWL_SCAN_ABORT_UMAC, 0, &Abort, sizeof(Abort),
                                 NULL, 0, NULL);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("IWLAX: SCAN_ABORT failed 0x%08lx\n", Status);
        return;
    }

    Timeout.QuadPart = -(LONGLONG)IWL_SCAN_ABORT_TIMEOUT_MS * 10000;
    KeWaitForSingleObject(&Adapter->ScanCompleteEvent, Executive, KernelMode, FALSE, &Timeout);
}

NTSTATUS
IwlScanRun(
    _In_ PIWL_ADAPTER Adapter,
    _In_opt_ PDOT11_SSID Ssid,
    _In_ BOOLEAN ForcePassive)
{
    PIWL_SCAN_REQ_UMAC_V17 Request;
    LARGE_INTEGER Timeout;
    KIRQL OldIrql;
    NTSTATUS Status;
    UCHAR CompleteStatus;
    BOOLEAN Completed;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (!Adapter->RegulatoryValid)
        return STATUS_DEVICE_NOT_READY;

    Request = IwlAllocate(sizeof(*Request));
    if (Request == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    IwlBuildScanRequest(Adapter, Request, Ssid, ForcePassive);

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    ASSERT(!Adapter->ScanInProgress);
    if (Adapter->WorkerStop)
    {
        KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
        IwlFree(Request);
        return STATUS_CANCELLED;
    }
    Adapter->ScanInProgress = TRUE;
    Adapter->ScanUid = IWL_SCAN_UID;
    Adapter->ScanCompleteStatus = 0;
    KeClearEvent(&Adapter->ScanCompleteEvent);
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    DPRINT1("IWLAX: scanning %u channels, %s, SSID length %lu\n",
            Request->ChannelParams.Count, ForcePassive ? "passive" : "active",
            Ssid != NULL ? Ssid->uSSIDLength : 0);

    Status = IwlTransSendCommand(Adapter, IWL_LONG_GROUP, IWL_SCAN_REQ_UMAC, 0, Request, sizeof(*Request),
                                 NULL, 0, NULL);
    IwlFree(Request);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("IWLAX: SCAN_REQ_UMAC failed 0x%08lx\n", Status);
        IwlScanFinish(Adapter);
        return Status;
    }

    Timeout.QuadPart = -(LONGLONG)IWL_SCAN_TIMEOUT_MS * 10000;
    KeWaitForSingleObject(&Adapter->ScanCompleteEvent, Executive, KernelMode, FALSE, &Timeout);

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    Completed = !Adapter->ScanInProgress;
    CompleteStatus = Adapter->ScanCompleteStatus;
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    if (!Completed)
    {
        DPRINT1("IWLAX: scan timed out, aborting\n");
        IwlScanAbort(Adapter);
        IwlScanFinish(Adapter);
        return STATUS_IO_TIMEOUT;
    }

    DPRINT1("IWLAX: scan complete, status %u, %lu networks\n", CompleteStatus, Adapter->BssCount);
    return STATUS_SUCCESS;
}

VOID
IwlScanComplete(
    _In_ PIWL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ ULONG Length)
{
    const IWL_UMAC_SCAN_COMPLETE UNALIGNED *Notification = Data;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (Length < sizeof(*Notification))
    {
        DPRINT1("IWLAX: short scan completion, %lu bytes\n", Length);
        return;
    }

    DPRINT1("IWLAX: scan %lu completed: status %u EBS %u, last iteration %u\n",
            Notification->Uid, Notification->Status, Notification->EbsStatus, Notification->LastIteration);

    KeAcquireSpinLockAtDpcLevel(&Adapter->StateLock);
    if (Adapter->ScanInProgress && Notification->Uid == Adapter->ScanUid)
    {
        Adapter->ScanCompleteStatus = Notification->Status;
        Adapter->ScanInProgress = FALSE;
        KeSetEvent(&Adapter->ScanCompleteEvent, IO_NETWORK_INCREMENT, FALSE);
    }
    KeReleaseSpinLockFromDpcLevel(&Adapter->StateLock);
}

const UCHAR *
IwlFindIe(
    _In_reads_bytes_(Length) const UCHAR *Ies,
    _In_ ULONG Length,
    _In_ UCHAR Id)
{
    ULONG Offset = 0;

    while (Offset + 2 <= Length && Offset + 2 + Ies[Offset + 1] <= Length)
    {
        if (Ies[Offset] == Id)
            return Ies + Offset;
        Offset += 2 + Ies[Offset + 1];
    }
    return NULL;
}

static
ULONG
IwlWholeIeLength(
    _In_reads_bytes_(Length) const UCHAR *Ies,
    _In_ ULONG Length,
    _In_ ULONG Limit)
{
    ULONG Offset = 0;

    while (Offset + 2 <= Length && Offset + 2 + Ies[Offset + 1] <= min(Length, Limit))
        Offset += 2 + Ies[Offset + 1];
    return Offset;
}

static
LONG
IwlEnergyToRssi(
    _In_ UCHAR EnergyA,
    _In_ UCHAR EnergyB)
{
    LONG A = EnergyA != 0 ? -(LONG)EnergyA : -128;
    LONG B = EnergyB != 0 ? -(LONG)EnergyB : -128;

    return max(A, B);
}

VOID
IwlScanRxMpdu(
    _In_ PIWL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length)
{
    const IWL_RX_MPDU_DESC_V1 UNALIGNED *Descriptor = (const IWL_RX_MPDU_DESC_V1 UNALIGNED *)Data;
    const UCHAR *Frame;
    const UCHAR *Body;
    const UCHAR *Ies;
    const UCHAR *Ds;
    const UCHAR *Tim;
    ULONG FrameLength;
    ULONG HeaderLength;
    ULONG PadLength;
    ULONG TrailerLength;
    ULONG IeLength;
    ULONG Index;
    ULONG Slot = MAXULONG;
    ULONG Oldest = 0;
    ULONGLONG OldestTime = MAXULONGLONG;
    ULONGLONG Now;
    UCHAR Channel;
    UCHAR Subtype;
    BOOLEAN NewBss;
    PIWL_BSS Bss;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (Length < sizeof(*Descriptor))
        return;
    if ((Descriptor->Status & (IWL_RX_MPDU_RES_STATUS_CRC_OK | IWL_RX_MPDU_RES_STATUS_OVERRUN_OK)) !=
        (IWL_RX_MPDU_RES_STATUS_CRC_OK | IWL_RX_MPDU_RES_STATUS_OVERRUN_OK))
    {
        return;
    }

    FrameLength = Descriptor->MpduLength;
    if (FrameLength > Length - sizeof(*Descriptor) || FrameLength < IWL_DOT11_HEADER_LENGTH)
        return;

    Frame = Data + sizeof(*Descriptor);
    if ((Frame[0] & IWL_DOT11_FC0_TYPE_MASK) != 0)
        return;
    Subtype = Frame[0] & IWL_DOT11_FC0_SUBTYPE_MASK;
    if (Subtype != IWL_DOT11_SUBTYPE_BEACON && Subtype != IWL_DOT11_SUBTYPE_PROBE_RESP)
        return;

    HeaderLength = IWL_DOT11_HEADER_LENGTH + ((Frame[1] & IWL_DOT11_FC1_ORDER) ? 4 : 0);
    PadLength = (Descriptor->MacFlags2 & IWL_RX_MPDU_MFLG2_PAD) ? 2 : 0;
    TrailerLength = IWL_RX_MPDU_MFLG1_MIC_CRC_LEN(Descriptor->MacFlags1);
    if (FrameLength < HeaderLength + PadLength + IWL_DOT11_FIXED_FIELDS_LENGTH + TrailerLength)
        return;

    Body = Frame + HeaderLength + PadLength;
    Ies = Body + IWL_DOT11_FIXED_FIELDS_LENGTH;
    IeLength = FrameLength - HeaderLength - PadLength - IWL_DOT11_FIXED_FIELDS_LENGTH - TrailerLength;

    Channel = Descriptor->Channel;
    Ds = IwlFindIe(Ies, IeLength, IWL_DOT11_IE_DS_PARAMS);
    if (Ds != NULL && Ds[1] >= 1 && Channel <= 14)
    {
        if (Ds[2] != Channel)
            return;
    }

    Now = KeQueryInterruptTime();

    KeAcquireSpinLockAtDpcLevel(&Adapter->BssLock);
    for (Index = 0; Index < Adapter->BssCount; Index++)
    {
        if (RtlEqualMemory(Adapter->Bss[Index].Bssid, Frame + 16, IWL_ADDRESS_LENGTH))
        {
            Slot = Index;
            break;
        }
        if (Adapter->Bss[Index].LastSeen < OldestTime)
        {
            OldestTime = Adapter->Bss[Index].LastSeen;
            Oldest = Index;
        }
    }
    NewBss = Slot == MAXULONG;
    if (NewBss)
        Slot = Adapter->BssCount < IWL_MAX_BSS ? Adapter->BssCount++ : Oldest;
    ASSERT(Slot < Adapter->BssCount);

    Bss = &Adapter->Bss[Slot];
    if (NewBss)
        RtlZeroMemory(Bss, sizeof(*Bss));
    RtlCopyMemory(Bss->Bssid, Frame + 16, IWL_ADDRESS_LENGTH);
    Bss->Channel = Channel;
    Bss->FiveGhz = Channel > 14;
    Bss->Rssi = IwlEnergyToRssi(Descriptor->EnergyA, Descriptor->EnergyB);
    RtlCopyMemory(&Bss->Timestamp, Body, sizeof(Bss->Timestamp));
    Bss->BeaconPeriod = Body[8] | (Body[9] << 8);
    Bss->Capability = Body[10] | (Body[11] << 8);
    if (Subtype == IWL_DOT11_SUBTYPE_BEACON)
    {
        Bss->BeaconGp2 = Descriptor->Gp2OnAirRise;
        Bss->BeaconTsf = Descriptor->TsfOnAirRise;
        Tim = IwlFindIe(Ies, IeLength, IWL_DOT11_IE_TIM);
        if (Tim != NULL && Tim[1] >= 4)
        {
            Bss->DtimCount = Tim[2];
            Bss->DtimPeriod = Tim[3];
        }
    }
    Bss->IeLength = IwlWholeIeLength(Ies, IeLength, IWL_MAX_IE_BYTES);
    RtlCopyMemory(Bss->Ies, Ies, Bss->IeLength);
    Bss->LastSeen = Now;
    KeReleaseSpinLockFromDpcLevel(&Adapter->BssLock);
}

ULONG
IwlChannelToFrequency(
    _In_ ULONG Channel,
    _In_ BOOLEAN FiveGhz)
{
    if (Channel == 0)
        return 0;
    if (FiveGhz)
        return 5000 + Channel * 5;
    if (Channel == 14)
        return 2484;
    if (Channel > 14)
        return 0;
    return 2407 + Channel * 5;
}

USHORT
IwlChannelFlags(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Channel,
    _In_ BOOLEAN FiveGhz)
{
    ULONG Index = FiveGhz ? IWL_NVM_NUM_CHANNELS_24GHZ : 0;
    ULONG Limit = FiveGhz ? IWL_NVM_NUM_CHANNELS_EXT : IWL_NVM_NUM_CHANNELS_24GHZ;

    for (; Index < Limit; Index++)
    {
        if (IwlNvmChannels[Index] == Channel)
            return Adapter->ChannelFlags[Index];
    }
    return 0;
}

ULONG
IwlBuildBssList(
    _In_ PIWL_ADAPTER Adapter,
    _Out_writes_bytes_opt_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _Out_ PULONG BytesNeeded)
{
    ULONGLONG Now = KeQueryInterruptTime();
    PDOT11_BYTE_ARRAY Array;
    PDOT11_BSS_ENTRY Entry;
    ULONG Payload = 0;
    ULONG Total;
    ULONG LiveCount = 0;
    ULONG Index;
    PUCHAR Cursor;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->BssLock, &OldIrql);
    for (Index = 0; Index < Adapter->BssCount; Index++)
    {
        if (Now > Adapter->Bss[Index].LastSeen && Now - Adapter->Bss[Index].LastSeen > IWL_BSS_EXPIRY_100NS)
            continue;
        if (LiveCount != Index)
            Adapter->Bss[LiveCount] = Adapter->Bss[Index];
        Payload += FIELD_OFFSET(DOT11_BSS_ENTRY, ucBuffer) + Adapter->Bss[LiveCount].IeLength;
        LiveCount++;
    }
    Adapter->BssCount = LiveCount;

    Total = FIELD_OFFSET(DOT11_BYTE_ARRAY, ucBuffer) + Payload;
    *BytesNeeded = Total;
    if (Buffer == NULL || BufferLength < Total)
    {
        KeReleaseSpinLock(&Adapter->BssLock, OldIrql);
        return 0;
    }

    Array = (PDOT11_BYTE_ARRAY)Buffer;
    Array->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Array->Header.Revision = DOT11_BSS_ENTRY_BYTE_ARRAY_REVISION_1;
    Array->Header.Size = sizeof(DOT11_BYTE_ARRAY);
    Array->uNumOfBytes = Payload;
    Array->uTotalNumOfBytes = Payload;

    Cursor = Array->ucBuffer;
    for (Index = 0; Index < Adapter->BssCount; Index++)
    {
        PIWL_BSS Bss = &Adapter->Bss[Index];

        Entry = (PDOT11_BSS_ENTRY)Cursor;
        RtlZeroMemory(Entry, FIELD_OFFSET(DOT11_BSS_ENTRY, ucBuffer));
        Entry->uPhyId = Bss->FiveGhz ? 1 : 0;
        Entry->PhySpecificInfo.uChCenterFrequency = IwlChannelToFrequency(Bss->Channel, Bss->FiveGhz);
        RtlCopyMemory(Entry->dot11BSSID, Bss->Bssid, IWL_ADDRESS_LENGTH);
        Entry->dot11BSSType = (Bss->Capability & 0x0002) ? dot11_BSS_type_independent : dot11_BSS_type_infrastructure;
        Entry->lRSSI = Bss->Rssi;
        Entry->uLinkQuality = Bss->Rssi >= -50 ? 100 : Bss->Rssi <= -100 ? 0 : (ULONG)(2 * (Bss->Rssi + 100));
        Entry->bInRegDomain = TRUE;
        Entry->usBeaconPeriod = Bss->BeaconPeriod;
        Entry->ullTimestamp = Bss->Timestamp;
        Entry->ullHostTimestamp = Bss->LastSeen;
        Entry->usCapabilityInformation = Bss->Capability;
        Entry->uBufferLength = Bss->IeLength;
        RtlCopyMemory(Entry->ucBuffer, Bss->Ies, Bss->IeLength);
        Cursor += FIELD_OFFSET(DOT11_BSS_ENTRY, ucBuffer) + Bss->IeLength;
    }
    ASSERT(Cursor == Buffer + Total);
    KeReleaseSpinLock(&Adapter->BssLock, OldIrql);

    return Total;
}

VOID
IwlFlushBssList(
    _In_ PIWL_ADAPTER Adapter)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->BssLock, &OldIrql);
    Adapter->BssCount = 0;
    KeReleaseSpinLock(&Adapter->BssLock, OldIrql);
}
