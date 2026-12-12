/*
 * PROJECT:     LiberNT Virtual Native 802.11 (dot11) Miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Simulated scan/connect engine and dot11 status indications
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 *
 * OID requests schedule a deferred transition through a one-shot NDIS timer
 * (DPC), which queues an NDIS I/O work item; the work item runs at
 * PASSIVE_LEVEL and produces the NDIS_STATUS_DOT11_* indications.
 */

#include "vwifi.h"
#include <debug.h>

/* IEEE 802.11 information-element ids. */
#define VWIFI_IE_SSID               0
#define VWIFI_IE_SUPPORTED_RATES    1
#define VWIFI_IE_DS_PARAMETER_SET   3

/* 802.11 capability bits. */
#define VWIFI_CAP_ESS               0x0001
#define VWIFI_CAP_PRIVACY           0x0010
#define VWIFI_CAP_SHORT_PREAMBLE    0x0020

const UCHAR VWifiRsnPskCcmp[VWIFI_RSN_IE_BODY_LENGTH] = { 0x01, 0x00, 0x00, 0x0F, 0xAC, 0x04, 0x01, 0x00, 0x00, 0x0F,
                                                         0xAC, 0x04, 0x01, 0x00, 0x00, 0x0F, 0xAC, 0x02, 0x00, 0x00 };

/* 2.4 GHz channel number to centre frequency in MHz. */
static
ULONG
VWifiChannelToFrequency(
    IN ULONG Channel)
{
    if (Channel == 0)
        return 0;
    if (Channel == 14)
        return 2484;
    return 2407 + (Channel * 5);
}

VOID
VWifiInitFakeBssList(
    IN PVWIFI_ADAPTER Adapter)
{
    PVWIFI_FAKE_BSS Bss;

    Adapter->BssCount = 0;

    /* "ReactOS-Open": an open infrastructure AP on channel 1. */
    Bss = &Adapter->Bss[Adapter->BssCount++];
    Bss->Bssid[0] = 0x02; Bss->Bssid[1] = 0x11; Bss->Bssid[2] = 0x22;
    Bss->Bssid[3] = 0x33; Bss->Bssid[4] = 0x44; Bss->Bssid[5] = 0x55;
    Bss->BssType = dot11_BSS_type_infrastructure;
    RtlCopyMemory(Bss->Ssid, "ReactOS-Open", sizeof("ReactOS-Open") - 1);
    Bss->SsidLength = sizeof("ReactOS-Open") - 1;
    Bss->ChannelNumber = 1;
    Bss->ChCenterFrequency = VWifiChannelToFrequency(1);    /* 2412 MHz */
    Bss->Rssi = -40;
    Bss->LinkQuality = 90;
    Bss->CapabilityInformation = VWIFI_CAP_ESS | VWIFI_CAP_SHORT_PREAMBLE;
    Bss->AuthAlgorithm = DOT11_AUTH_ALGO_80211_OPEN;

    /* "ReactOS-WPA2": a secured AP shown in scans; the connect engine
     * rejects association to it (no WPA2 support). */
    Bss = &Adapter->Bss[Adapter->BssCount++];
    Bss->Bssid[0] = 0x02; Bss->Bssid[1] = 0x11; Bss->Bssid[2] = 0x22;
    Bss->Bssid[3] = 0x33; Bss->Bssid[4] = 0x44; Bss->Bssid[5] = 0x66;
    Bss->BssType = dot11_BSS_type_infrastructure;
    RtlCopyMemory(Bss->Ssid, "ReactOS-WPA2", sizeof("ReactOS-WPA2") - 1);
    Bss->SsidLength = sizeof("ReactOS-WPA2") - 1;
    Bss->ChannelNumber = 6;
    Bss->ChCenterFrequency = VWifiChannelToFrequency(6);    /* 2437 MHz */
    Bss->Rssi = -55;
    Bss->LinkQuality = 70;
    Bss->CapabilityInformation = VWIFI_CAP_ESS | VWIFI_CAP_PRIVACY |
                                 VWIFI_CAP_SHORT_PREAMBLE;
    Bss->AuthAlgorithm = DOT11_AUTH_ALGO_RSNA_PSK;

    /* "ReactOS-Roam": drops the station after connect; the roam's first association attempt fails. */
    Bss = &Adapter->Bss[Adapter->BssCount++];
    Bss->Bssid[0] = 0x02; Bss->Bssid[1] = 0x11; Bss->Bssid[2] = 0x22;
    Bss->Bssid[3] = 0x33; Bss->Bssid[4] = 0x44; Bss->Bssid[5] = 0x77;
    Bss->BssType = dot11_BSS_type_infrastructure;
    RtlCopyMemory(Bss->Ssid, "ReactOS-Roam", sizeof("ReactOS-Roam") - 1);
    Bss->SsidLength = sizeof("ReactOS-Roam") - 1;
    Bss->ChannelNumber = 11;
    Bss->ChCenterFrequency = VWifiChannelToFrequency(11);   /* 2462 MHz */
    Bss->Rssi = -50;
    Bss->LinkQuality = 80;
    Bss->CapabilityInformation = VWIFI_CAP_ESS | VWIFI_CAP_SHORT_PREAMBLE;
    Bss->AuthAlgorithm = DOT11_AUTH_ALGO_80211_OPEN;
    Bss->RoamAfterConnect = TRUE;

    /* "ReactOS-Rejoin": associates again on its own once the OS has disconnected it. */
    Bss = &Adapter->Bss[Adapter->BssCount++];
    Bss->Bssid[0] = 0x02; Bss->Bssid[1] = 0x11; Bss->Bssid[2] = 0x22;
    Bss->Bssid[3] = 0x33; Bss->Bssid[4] = 0x44; Bss->Bssid[5] = 0x88;
    Bss->BssType = dot11_BSS_type_infrastructure;
    RtlCopyMemory(Bss->Ssid, "ReactOS-Rejoin", sizeof("ReactOS-Rejoin") - 1);
    Bss->SsidLength = sizeof("ReactOS-Rejoin") - 1;
    Bss->ChannelNumber = 1;
    Bss->ChCenterFrequency = VWifiChannelToFrequency(1);    /* 2412 MHz */
    Bss->Rssi = -45;
    Bss->LinkQuality = 85;
    Bss->CapabilityInformation = VWIFI_CAP_ESS | VWIFI_CAP_SHORT_PREAMBLE;
    Bss->AuthAlgorithm = DOT11_AUTH_ALGO_80211_OPEN;
    Bss->RejoinAfterDisconnect = TRUE;

    Bss = &Adapter->Bss[Adapter->BssCount++];
    Bss->Bssid[0] = 0x02; Bss->Bssid[1] = 0x11; Bss->Bssid[2] = 0x22;
    Bss->Bssid[3] = 0x33; Bss->Bssid[4] = 0x44; Bss->Bssid[5] = 0x99;
    Bss->BssType = dot11_BSS_type_infrastructure;
    RtlCopyMemory(Bss->Ssid, "ReactOS-PSK", sizeof("ReactOS-PSK") - 1);
    Bss->SsidLength = sizeof("ReactOS-PSK") - 1;
    Bss->ChannelNumber = 11;
    Bss->ChCenterFrequency = VWifiChannelToFrequency(11);
    Bss->Rssi = -48;
    Bss->LinkQuality = 82;
    Bss->CapabilityInformation = VWIFI_CAP_ESS | VWIFI_CAP_PRIVACY | VWIFI_CAP_SHORT_PREAMBLE;
    Bss->AuthAlgorithm = DOT11_AUTH_ALGO_RSNA_PSK;
    Bss->Passphrase = "    cccccccc    ";
    VWifiAuthInitBss(Bss);

    Bss = &Adapter->Bss[Adapter->BssCount++];
    Bss->Bssid[0] = 0x02; Bss->Bssid[1] = 0x11; Bss->Bssid[2] = 0x22;
    Bss->Bssid[3] = 0x33; Bss->Bssid[4] = 0x44; Bss->Bssid[5] = 0xaa;
    Bss->BssType = dot11_BSS_type_infrastructure;
    RtlCopyMemory(Bss->Ssid, "ReactOS-Lost", sizeof("ReactOS-Lost") - 1);
    Bss->SsidLength = sizeof("ReactOS-Lost") - 1;
    Bss->ChannelNumber = 6;
    Bss->ChCenterFrequency = VWifiChannelToFrequency(6);
    Bss->Rssi = -60;
    Bss->LinkQuality = 60;
    Bss->CapabilityInformation = VWIFI_CAP_ESS | VWIFI_CAP_SHORT_PREAMBLE;
    Bss->AuthAlgorithm = DOT11_AUTH_ALGO_80211_OPEN;
    Bss->RoamAfterConnect = TRUE;
    Bss->RoamFails = TRUE;

    /* "ReactOS-Kick": the AP disassociates the station during the roam with
     * reason 2, every association attempt fails, and connects are answered
     * with candidate list exhausted until a reset. */
    Bss = &Adapter->Bss[Adapter->BssCount++];
    Bss->Bssid[0] = 0x02; Bss->Bssid[1] = 0x11; Bss->Bssid[2] = 0x22;
    Bss->Bssid[3] = 0x33; Bss->Bssid[4] = 0x44; Bss->Bssid[5] = 0xcc;
    Bss->BssType = dot11_BSS_type_infrastructure;
    RtlCopyMemory(Bss->Ssid, "ReactOS-Kick", sizeof("ReactOS-Kick") - 1);
    Bss->SsidLength = sizeof("ReactOS-Kick") - 1;
    Bss->ChannelNumber = 1;
    Bss->ChCenterFrequency = VWifiChannelToFrequency(1);
    Bss->Rssi = -40;
    Bss->LinkQuality = 90;
    Bss->CapabilityInformation = VWIFI_CAP_ESS | VWIFI_CAP_SHORT_PREAMBLE;
    Bss->AuthAlgorithm = DOT11_AUTH_ALGO_80211_OPEN;
    Bss->RoamAfterConnect = TRUE;
    Bss->RoamFails = TRUE;
    Bss->RoamPeerKick = TRUE;

    /* "ReactOS-Drop": the AP kicks the station during the roam and the roam
     * never completes; connects exhaust until a reset. */
    Bss = &Adapter->Bss[Adapter->BssCount++];
    Bss->Bssid[0] = 0x02; Bss->Bssid[1] = 0x11; Bss->Bssid[2] = 0x22;
    Bss->Bssid[3] = 0x33; Bss->Bssid[4] = 0x44; Bss->Bssid[5] = 0xdd;
    Bss->BssType = dot11_BSS_type_infrastructure;
    RtlCopyMemory(Bss->Ssid, "ReactOS-Drop", sizeof("ReactOS-Drop") - 1);
    Bss->SsidLength = sizeof("ReactOS-Drop") - 1;
    Bss->ChannelNumber = 1;
    Bss->ChCenterFrequency = VWifiChannelToFrequency(1);
    Bss->Rssi = -40;
    Bss->LinkQuality = 90;
    Bss->CapabilityInformation = VWIFI_CAP_ESS | VWIFI_CAP_SHORT_PREAMBLE;
    Bss->AuthAlgorithm = DOT11_AUTH_ALGO_80211_OPEN;
    Bss->RoamAfterConnect = TRUE;
    Bss->RoamFails = TRUE;
    Bss->RoamIncomplete = TRUE;

    ASSERT(Adapter->BssCount <= VWIFI_MAX_BSS);
}

/* Build the minimal beacon-IE blob (SSID, supported rates, DS parameters) for
 * a fake BSS.  nwifi parses the SSID IE out of this blob, so it must be a
 * well-formed sequence of {id,len,value} elements. */
static
ULONG
VWifiBuildBeaconIes(
    IN PVWIFI_FAKE_BSS Bss,
    OUT PUCHAR Buffer,
    IN ULONG BufferLength)
{
    /* 802.11b/g supported rates, in 500 kbit/s units; high bit = basic rate.
     * 1, 2, 5.5, 11 (basic) + 6, 9, 12, 18 Mbit/s. */
    static const UCHAR Rates[] = { 0x82, 0x84, 0x8B, 0x96, 0x0C, 0x12, 0x18, 0x24 };
    ULONG Offset = 0;

    if (Offset + 2 + Bss->SsidLength > BufferLength)
        return Offset;
    Buffer[Offset++] = VWIFI_IE_SSID;
    Buffer[Offset++] = (UCHAR)Bss->SsidLength;
    RtlCopyMemory(&Buffer[Offset], Bss->Ssid, Bss->SsidLength);
    Offset += Bss->SsidLength;

    if (Offset + 2 + sizeof(Rates) > BufferLength)
        return Offset;
    Buffer[Offset++] = VWIFI_IE_SUPPORTED_RATES;
    Buffer[Offset++] = (UCHAR)sizeof(Rates);
    RtlCopyMemory(&Buffer[Offset], Rates, sizeof(Rates));
    Offset += sizeof(Rates);

    if (Offset + 3 > BufferLength)
        return Offset;
    Buffer[Offset++] = VWIFI_IE_DS_PARAMETER_SET;
    Buffer[Offset++] = 1;
    Buffer[Offset++] = (UCHAR)Bss->ChannelNumber;

    if (Bss->AuthAlgorithm != DOT11_AUTH_ALGO_RSNA_PSK || Offset + 2 + sizeof(VWifiRsnPskCcmp) > BufferLength)
        return Offset;
    Buffer[Offset++] = VWIFI_IE_RSN;
    Buffer[Offset++] = (UCHAR)sizeof(VWifiRsnPskCcmp);
    RtlCopyMemory(&Buffer[Offset], VWifiRsnPskCcmp, sizeof(VWifiRsnPskCcmp));
    Offset += sizeof(VWifiRsnPskCcmp);

    return Offset;
}

/* Serialize the fake BSS database into the DOT11_BYTE_ARRAY of packed
 * variable-length DOT11_BSS_ENTRY records returned by OID_DOT11_ENUM_BSS_LIST.
 * Returns the bytes written; *BytesNeeded carries the full size required. */
ULONG
VWifiBuildBssList(
    IN PVWIFI_ADAPTER Adapter,
    OUT PUCHAR Buffer,
    IN ULONG BufferLength,
    OUT PULONG BytesNeeded)
{
    UCHAR IeScratch[VWIFI_MAX_BSS_IE];
    ULONG IeLengths[VWIFI_MAX_BSS];
    ULONG i;
    ULONG PayloadSize = 0;
    ULONG TotalSize;
    PDOT11_BYTE_ARRAY ByteArray;
    PUCHAR Cursor;
    ULONG64 Now;

    /* First pass: size the packed payload. */
    for (i = 0; i < Adapter->BssCount; i++)
    {
        IeLengths[i] = VWifiBuildBeaconIes(&Adapter->Bss[i], IeScratch,
                                           sizeof(IeScratch));
        PayloadSize += FIELD_OFFSET(DOT11_BSS_ENTRY, ucBuffer) + IeLengths[i];
    }

    TotalSize = FIELD_OFFSET(DOT11_BYTE_ARRAY, ucBuffer) + PayloadSize;
    *BytesNeeded = TotalSize;

    if (Buffer == NULL || BufferLength < TotalSize)
    {
        return 0;
    }

    ByteArray = (PDOT11_BYTE_ARRAY)Buffer;
    ByteArray->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    ByteArray->Header.Revision = DOT11_BSS_ENTRY_BYTE_ARRAY_REVISION_1;
    ByteArray->Header.Size = sizeof(DOT11_BYTE_ARRAY);
    ByteArray->uNumOfBytes = PayloadSize;
    ByteArray->uTotalNumOfBytes = PayloadSize;

    Now = (ULONG64)KeQueryInterruptTime();
    Cursor = ByteArray->ucBuffer;

    for (i = 0; i < Adapter->BssCount; i++)
    {
        PVWIFI_FAKE_BSS Src = &Adapter->Bss[i];
        PDOT11_BSS_ENTRY Entry = (PDOT11_BSS_ENTRY)Cursor;
        ULONG IeLen = IeLengths[i];

        RtlZeroMemory(Entry, FIELD_OFFSET(DOT11_BSS_ENTRY, ucBuffer));
        Entry->uPhyId = 0;
        Entry->PhySpecificInfo.uChCenterFrequency = Src->ChCenterFrequency;
        RtlCopyMemory(Entry->dot11BSSID, Src->Bssid, VWIFI_ADDRESS_LENGTH);
        Entry->dot11BSSType = Src->BssType;
        Entry->lRSSI = Src->Rssi;
        Entry->uLinkQuality = Src->LinkQuality;
        Entry->bInRegDomain = TRUE;
        Entry->usBeaconPeriod = (USHORT)Adapter->Dot11.BeaconPeriod;
        Entry->ullTimestamp = Now;
        Entry->ullHostTimestamp = Now;
        Entry->usCapabilityInformation = Src->CapabilityInformation;
        Entry->uBufferLength = IeLen;

        (VOID)VWifiBuildBeaconIes(Src, Entry->ucBuffer, IeLen);

        Cursor += FIELD_OFFSET(DOT11_BSS_ENTRY, ucBuffer) + IeLen;
    }

    return TotalSize;
}

/* Resolve the desired SSID/BSSID stored from the connect prologue to an index
 * into the fake BSS list, or -1 if no BSS matches. */
LONG
VWifiFindDesiredBss(
    IN PVWIFI_ADAPTER Adapter)
{
    ULONG i;
    BOOLEAN WantSsid = Adapter->Dot11.HaveDesiredSsid &&
                       Adapter->Dot11.DesiredSsid.uSSIDLength != 0;
    BOOLEAN WantBssid = Adapter->Dot11.HaveDesiredBssid;
    static const UCHAR Broadcast[VWIFI_ADDRESS_LENGTH] =
        { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

    for (i = 0; i < Adapter->BssCount; i++)
    {
        PVWIFI_FAKE_BSS Bss = &Adapter->Bss[i];

        if (WantSsid)
        {
            if (Adapter->Dot11.DesiredSsid.uSSIDLength != Bss->SsidLength ||
                RtlCompareMemory(Adapter->Dot11.DesiredSsid.ucSSID, Bss->Ssid,
                                 Bss->SsidLength) != Bss->SsidLength)
            {
                continue;
            }
        }

        if (WantBssid &&
            RtlCompareMemory(Adapter->Dot11.DesiredBssid, Broadcast,
                             VWIFI_ADDRESS_LENGTH) != VWIFI_ADDRESS_LENGTH)
        {
            if (RtlCompareMemory(Adapter->Dot11.DesiredBssid, Bss->Bssid,
                                 VWIFI_ADDRESS_LENGTH) != VWIFI_ADDRESS_LENGTH)
            {
                continue;
            }
        }

        /* No SSID and no specific BSSID requested matches the first BSS. */
        return (LONG)i;
    }

    return -1;
}

static
VOID
VWifiIndicateDot11Status(
    IN PVWIFI_ADAPTER Adapter,
    IN NDIS_STATUS StatusCode,
    IN PVOID Payload,
    IN ULONG PayloadSize)
{
    NDIS_STATUS_INDICATION Indication;

    RtlZeroMemory(&Indication, sizeof(Indication));
    Indication.Header.Type = NDIS_OBJECT_TYPE_STATUS_INDICATION;
    Indication.Header.Revision = NDIS_STATUS_INDICATION_REVISION_1;
    Indication.Header.Size = sizeof(NDIS_STATUS_INDICATION);
    Indication.SourceHandle = Adapter->MiniportAdapterHandle;
    Indication.StatusCode = StatusCode;
    Indication.StatusBuffer = Payload;
    Indication.StatusBufferSize = PayloadSize;

    NdisMIndicateStatusEx(Adapter->MiniportAdapterHandle, &Indication);
}

VOID
VWifiIndicateScanConfirm(
    IN PVWIFI_ADAPTER Adapter,
    IN NDIS_STATUS ScanStatus)
{
    DOT11_STATUS_INDICATION Confirm;

    RtlZeroMemory(&Confirm, sizeof(Confirm));
    Confirm.uStatusType = DOT11_STATUS_SCAN_CONFIRM;
    Confirm.ndisStatus = ScanStatus;

    VWifiIndicateDot11Status(Adapter, NDIS_STATUS_DOT11_SCAN_CONFIRM,
                             &Confirm, sizeof(Confirm));
}

VOID
VWifiIndicateAssocStart(
    IN PVWIFI_ADAPTER Adapter,
    IN PVWIFI_FAKE_BSS Bss)
{
    DOT11_ASSOCIATION_START_PARAMETERS Params;

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Params.Header.Revision = DOT11_ASSOCIATION_START_PARAMETERS_REVISION_1;
    Params.Header.Size = sizeof(DOT11_ASSOCIATION_START_PARAMETERS);
    RtlCopyMemory(Params.MacAddr, Bss->Bssid, VWIFI_ADDRESS_LENGTH);
    Params.SSID.uSSIDLength = Bss->SsidLength;
    RtlCopyMemory(Params.SSID.ucSSID, Bss->Ssid, Bss->SsidLength);
    Params.uIHVDataOffset = 0;
    Params.uIHVDataSize = 0;

    VWifiIndicateDot11Status(Adapter, NDIS_STATUS_DOT11_ASSOCIATION_START,
                             &Params, sizeof(Params));
}

VOID
VWifiIndicateAssocComplete(
    IN PVWIFI_ADAPTER Adapter,
    IN PVWIFI_FAKE_BSS Bss,
    IN DOT11_ASSOC_STATUS Status)
{
    DOT11_ASSOCIATION_COMPLETION_PARAMETERS Params;

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Params.Header.Revision = DOT11_ASSOCIATION_COMPLETION_PARAMETERS_REVISION_1;
    Params.Header.Size = sizeof(DOT11_ASSOCIATION_COMPLETION_PARAMETERS);
    RtlCopyMemory(Params.MacAddr, Bss->Bssid, VWIFI_ADDRESS_LENGTH);
    Params.uStatus = Status;

    if (Status == DOT11_ASSOC_STATUS_SUCCESS)
    {
        Params.bReAssocReq = FALSE;
        Params.bReAssocResp = FALSE;
        Params.AuthAlgo = Adapter->Dot11.AuthAlgorithm;
        Params.UnicastCipher = Adapter->Dot11.UnicastCipher;
        Params.MulticastCipher = Adapter->Dot11.MulticastCipher;
        Params.bFourAddressSupported = FALSE;
        /* Open networks have an authorized port the moment they associate;
         * for a secured link nwifi keeps the port unauthorized until the
         * supplicant completes the handshake. */
        Params.bPortAuthorized =
            (Adapter->Dot11.AuthAlgorithm == DOT11_AUTH_ALGO_80211_OPEN);
        Params.ucActiveQoSProtocol = 0;
        Params.DSInfo = DOT11_DS_UNKNOWN;
    }

    VWifiIndicateDot11Status(Adapter, NDIS_STATUS_DOT11_ASSOCIATION_COMPLETION,
                             &Params, sizeof(Params));
}

VOID
VWifiIndicateConnectComplete(
    IN PVWIFI_ADAPTER Adapter,
    IN DOT11_ASSOC_STATUS Status)
{
    DOT11_CONNECTION_COMPLETION_PARAMETERS Params;

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Params.Header.Revision = DOT11_CONNECTION_COMPLETION_PARAMETERS_REVISION_1;
    Params.Header.Size = sizeof(DOT11_CONNECTION_COMPLETION_PARAMETERS);
    Params.uStatus = Status;

    VWifiIndicateDot11Status(Adapter, NDIS_STATUS_DOT11_CONNECTION_COMPLETION,
                             &Params, sizeof(Params));
}

VOID
VWifiIndicateDisassociation(
    IN PVWIFI_ADAPTER Adapter,
    IN DOT11_ASSOC_STATUS Reason)
{
    DOT11_DISASSOCIATION_PARAMETERS Params;
    UCHAR Bssid[VWIFI_ADDRESS_LENGTH] = { 0 };

    if (Adapter->ConnState == VWifiConnected &&
        Adapter->ConnectedBssIndex < Adapter->BssCount)
    {
        RtlCopyMemory(Bssid, Adapter->Bss[Adapter->ConnectedBssIndex].Bssid,
                      VWIFI_ADDRESS_LENGTH);
    }

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Params.Header.Revision = DOT11_DISASSOCIATION_PARAMETERS_REVISION_1;
    Params.Header.Size = sizeof(DOT11_DISASSOCIATION_PARAMETERS);
    RtlCopyMemory(Params.MacAddr, Bssid, VWIFI_ADDRESS_LENGTH);
    Params.uReason = Reason;

    VWifiIndicateDot11Status(Adapter, NDIS_STATUS_DOT11_DISASSOCIATION,
                             &Params, sizeof(Params));
}

static
VOID
VWifiIndicateRoamingStart(
    IN PVWIFI_ADAPTER Adapter,
    IN DOT11_ASSOC_STATUS Reason)
{
    DOT11_ROAMING_START_PARAMETERS Params;

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Params.Header.Revision = DOT11_ROAMING_START_PARAMETERS_REVISION_1;
    Params.Header.Size = sizeof(DOT11_ROAMING_START_PARAMETERS);
    Params.uRoamingReason = Reason;

    VWifiIndicateDot11Status(Adapter, NDIS_STATUS_DOT11_ROAMING_START,
                             &Params, sizeof(Params));
}

static
VOID
VWifiIndicateRoamingComplete(
    IN PVWIFI_ADAPTER Adapter,
    IN DOT11_ASSOC_STATUS Status)
{
    DOT11_ROAMING_COMPLETION_PARAMETERS Params;

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Params.Header.Revision = DOT11_ROAMING_COMPLETION_PARAMETERS_REVISION_1;
    Params.Header.Size = sizeof(DOT11_ROAMING_COMPLETION_PARAMETERS);
    Params.uStatus = Status;

    VWifiIndicateDot11Status(Adapter, NDIS_STATUS_DOT11_ROAMING_COMPLETION,
                             &Params, sizeof(Params));
}

/* A Native 802.11 miniport still reports MediaConnectState; nwifi uses it to
 * raise its own virtual-802.3 link. */
VOID
VWifiIndicateLinkState(
    IN PVWIFI_ADAPTER Adapter,
    IN BOOLEAN Connected)
{
    NDIS_LINK_STATE LinkState;
    NDIS_STATUS_INDICATION Indication;

    RtlZeroMemory(&LinkState, sizeof(LinkState));
    LinkState.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    LinkState.Header.Revision = NDIS_LINK_STATE_REVISION_1;
    LinkState.Header.Size = sizeof(NDIS_LINK_STATE);
    LinkState.MediaConnectState =
        Connected ? MediaConnectStateConnected : MediaConnectStateDisconnected;
    LinkState.MediaDuplexState = MediaDuplexStateFull;
    if (Connected)
    {
        LinkState.XmitLinkSpeed = VWIFI_LINK_SPEED_BPS;
        LinkState.RcvLinkSpeed = VWIFI_LINK_SPEED_BPS;
    }
    else
    {
        LinkState.XmitLinkSpeed = NDIS_LINK_SPEED_UNKNOWN;
        LinkState.RcvLinkSpeed = NDIS_LINK_SPEED_UNKNOWN;
    }
    LinkState.PauseFunctions = NdisPauseFunctionsUnsupported;

    RtlZeroMemory(&Indication, sizeof(Indication));
    Indication.Header.Type = NDIS_OBJECT_TYPE_STATUS_INDICATION;
    Indication.Header.Revision = NDIS_STATUS_INDICATION_REVISION_1;
    Indication.Header.Size = sizeof(NDIS_STATUS_INDICATION);
    Indication.SourceHandle = Adapter->MiniportAdapterHandle;
    Indication.StatusCode = NDIS_STATUS_LINK_STATE;
    Indication.StatusBuffer = &LinkState;
    Indication.StatusBufferSize = sizeof(LinkState);

    NdisMIndicateStatusEx(Adapter->MiniportAdapterHandle, &Indication);
}

/* Schedule a deferred job: a one-shot timer fires after DelayMs and queues the
 * work item.  Returns FALSE if the queue is full. */
BOOLEAN
VWifiScheduleJob(
    IN PVWIFI_ADAPTER Adapter,
    IN VWIFI_JOB Job,
    IN ULONG DelayMs)
{
    LARGE_INTEGER Due;
    ULONGLONG DueTime = KeQueryInterruptTime() + (ULONGLONG)DelayMs * 10000ull;
    BOOLEAN Queued = FALSE;
    BOOLEAN Arm = FALSE;

    NdisAcquireSpinLock(&Adapter->Lock);
    if (Adapter->JobCount < VWIFI_MAX_JOBS)
    {
        Adapter->JobQueue[(Adapter->JobHead + Adapter->JobCount) % VWIFI_MAX_JOBS] = Job;
        Adapter->JobCount++;
        Queued = TRUE;
        if (Adapter->JobDueTime == 0 || DueTime < Adapter->JobDueTime)
        {
            Adapter->JobDueTime = DueTime;
            Arm = TRUE;
        }
    }
    NdisReleaseSpinLock(&Adapter->Lock);

    if (!Queued)
    {
        DPRINT1("VWIFI: job queue full, dropping job %d\n", Job);
    }

    if (Arm && Adapter->EngineTimer != NULL)
    {
        Due.QuadPart = Int32x32To64((LONG)DelayMs, -10000);
        NdisSetTimerObject(Adapter->EngineTimer, Due, 0, NULL);
    }

    return Queued;
}

VOID
VWifiCompletePendingScan(
    IN PVWIFI_ADAPTER Adapter,
    IN NDIS_STATUS Status)
{
    PNDIS_OID_REQUEST ScanOid;

    NdisAcquireSpinLock(&Adapter->Lock);
    ScanOid = Adapter->PendingScanOid;
    Adapter->PendingScanOid = NULL;
    NdisReleaseSpinLock(&Adapter->Lock);

    if (ScanOid != NULL && Adapter->MiniportAdapterHandle != NULL)
    {
        NdisMOidRequestComplete(Adapter->MiniportAdapterHandle, ScanOid, Status);
    }
}

VOID
VWifiCompletePendingDisconnect(
    IN PVWIFI_ADAPTER Adapter,
    IN NDIS_STATUS Status)
{
    PNDIS_OID_REQUEST DisconnectOid;

    NdisAcquireSpinLock(&Adapter->Lock);
    DisconnectOid = Adapter->PendingDisconnectOid;
    Adapter->PendingDisconnectOid = NULL;
    NdisReleaseSpinLock(&Adapter->Lock);

    if (DisconnectOid != NULL && Adapter->MiniportAdapterHandle != NULL)
    {
        NdisMOidRequestComplete(Adapter->MiniportAdapterHandle, DisconnectOid, Status);
    }
}

VOID
NTAPI
VWifiEngineTimerDpc(
    IN PVOID SystemSpecific1,
    IN PVOID FunctionContext,
    IN PVOID SystemSpecific2,
    IN PVOID SystemSpecific3)
{
    PVWIFI_ADAPTER Adapter = (PVWIFI_ADAPTER)FunctionContext;

    UNREFERENCED_PARAMETER(SystemSpecific1);
    UNREFERENCED_PARAMETER(SystemSpecific2);
    UNREFERENCED_PARAMETER(SystemSpecific3);

    if (Adapter->Halting)
    {
        return;
    }

    NdisAcquireSpinLock(&Adapter->Lock);
    Adapter->JobDueTime = 0;
    NdisReleaseSpinLock(&Adapter->Lock);

    /* Hand off to PASSIVE_LEVEL: indications are produced from the work item. */
    if (InterlockedCompareExchange(&Adapter->WorkPending, 1, 0) == 0)
    {
        NdisQueueIoWorkItem(Adapter->EngineWorkItem, VWifiEngineWorker, Adapter);
    }
}

VOID
NTAPI
VWifiEngineWorker(
    IN PVOID WorkItemContext,
    IN NDIS_HANDLE NdisIoWorkItemHandle)
{
    PVWIFI_ADAPTER Adapter = (PVWIFI_ADAPTER)WorkItemContext;
    VWIFI_JOB Job = VWifiJobNone;
    BOOLEAN Requeue;

    UNREFERENCED_PARAMETER(NdisIoWorkItemHandle);

    NdisAcquireSpinLock(&Adapter->Lock);
    if (Adapter->JobCount != 0)
    {
        Job = Adapter->JobQueue[Adapter->JobHead];
        Adapter->JobHead = (Adapter->JobHead + 1) % VWIFI_MAX_JOBS;
        Adapter->JobCount--;
    }
    NdisReleaseSpinLock(&Adapter->Lock);

    if (Adapter->Halting)
    {
        InterlockedExchange(&Adapter->WorkPending, 0);
        return;
    }

    switch (Job)
    {
        case VWifiJobScan:
        {
            NdisAcquireSpinLock(&Adapter->Lock);
            if (Adapter->ConnState == VWifiScanning)
                Adapter->ConnState = VWifiDisconnected;
            NdisReleaseSpinLock(&Adapter->Lock);

            DPRINT1("VWIFI: scan complete -> SCAN_CONFIRM\n");
            VWifiIndicateScanConfirm(Adapter, NDIS_STATUS_SUCCESS);

            /* Complete the SCAN_REQUEST that returned NDIS_STATUS_PENDING. */
            VWifiCompletePendingScan(Adapter, NDIS_STATUS_SUCCESS);
            break;
        }

        case VWifiJobConnect:
        {
            LONG BssIndex;

            {
                BOOLEAN Exhausts;

                NdisAcquireSpinLock(&Adapter->Lock);
                Exhausts = Adapter->ExhaustConnects;
                if (Exhausts)
                    Adapter->ConnState = VWifiDisconnected;
                NdisReleaseSpinLock(&Adapter->Lock);

                if (Exhausts)
                {
                    DPRINT1("VWIFI: connect exhausted, a reset is needed first\n");
                    VWifiIndicateConnectComplete(Adapter,
                                                 DOT11_ASSOC_STATUS_CANDIDATE_LIST_EXHAUSTED);
                    break;
                }
            }

            BssIndex = VWifiFindDesiredBss(Adapter);

            if (BssIndex < 0)
            {
                DPRINT1("VWIFI: connect: no matching BSS -> failure "
                        "(ssid len=%u '%.*s' wantBssid=%d)\n",
                        Adapter->Dot11.DesiredSsid.uSSIDLength,
                        Adapter->Dot11.DesiredSsid.uSSIDLength <= 32 ?
                            (int)Adapter->Dot11.DesiredSsid.uSSIDLength : 32,
                        Adapter->Dot11.DesiredSsid.ucSSID,
                        Adapter->Dot11.HaveDesiredBssid);
                NdisAcquireSpinLock(&Adapter->Lock);
                Adapter->ConnState = VWifiDisconnected;
                NdisReleaseSpinLock(&Adapter->Lock);
                VWifiIndicateConnectComplete(Adapter,
                                             DOT11_ASSOC_STATUS_CANDIDATE_LIST_EXHAUSTED);
                break;
            }

            {
                PVWIFI_FAKE_BSS Bss = &Adapter->Bss[BssIndex];

                /* Association completes only for open networks; WPA2 is not
                 * implemented, so a secured BSS reports failure. */
                if (Bss->AuthAlgorithm != DOT11_AUTH_ALGO_80211_OPEN &&
                    Adapter->Dot11.AuthAlgorithm == DOT11_AUTH_ALGO_80211_OPEN)
                {
                    DPRINT1("VWIFI: connect: BSS requires security (stubbed)\n");
                    NdisAcquireSpinLock(&Adapter->Lock);
                    Adapter->ConnState = VWifiDisconnected;
                    NdisReleaseSpinLock(&Adapter->Lock);
                    VWifiIndicateAssocComplete(Adapter, Bss,
                                               DOT11_ASSOC_STATUS_FAILURE);
                    VWifiIndicateConnectComplete(Adapter,
                                                 DOT11_ASSOC_STATUS_FAILURE);
                    break;
                }

                DPRINT1("VWIFI: connect -> assoc-start/complete/connect-complete\n");

                NdisAcquireSpinLock(&Adapter->Lock);
                Adapter->ConnState = VWifiAssociating;
                NdisReleaseSpinLock(&Adapter->Lock);
                VWifiIndicateAssocStart(Adapter, Bss);

                VWifiIndicateAssocComplete(Adapter, Bss,
                                           DOT11_ASSOC_STATUS_SUCCESS);

                VWifiIndicateConnectComplete(Adapter,
                                             DOT11_CONNECTION_STATUS_SUCCESS);

                NdisAcquireSpinLock(&Adapter->Lock);
                Adapter->ConnState = VWifiConnected;
                Adapter->ConnectedBssIndex = (ULONG)BssIndex;
                Adapter->Rejoined = FALSE;
                Adapter->Operating = TRUE;
                Adapter->Dot11.CurrentChannel = Bss->ChannelNumber;
                NdisReleaseSpinLock(&Adapter->Lock);

                VWifiIndicateLinkState(Adapter, TRUE);
                VWifiAuthStart(Adapter);

                if (Bss->RoamAfterConnect)
                    VWifiScheduleJob(Adapter, VWifiJobRoam, 1000);
            }
            break;
        }

        case VWifiJobRoam:
        {
            PVWIFI_FAKE_BSS Bss = NULL;

            NdisAcquireSpinLock(&Adapter->Lock);
            if (Adapter->ConnState == VWifiConnected &&
                Adapter->ConnectedBssIndex < Adapter->BssCount)
            {
                Bss = &Adapter->Bss[Adapter->ConnectedBssIndex];
            }
            NdisReleaseSpinLock(&Adapter->Lock);

            if (Bss == NULL)
                break;

            if (Bss->RoamFails)
            {
                VWifiAuthStop(Adapter);
                VWifiIndicateRoamingStart(Adapter, DOT11_ASSOC_STATUS_ROAMING_ASSOCIATION_LOST);

                if (Bss->RoamPeerKick)
                {
                    DPRINT1("VWIFI: AP kicked the station during the roam -> connects exhaust until a reset\n");
                    VWifiIndicateDisassociation(Adapter, DOT11_ASSOC_STATUS_PEER_DISASSOCIATED | 0x0002);
                    VWifiIndicateDisassociation(Adapter, DOT11_ASSOC_STATUS_PEER_DISASSOCIATED | 0x0002);

                    NdisAcquireSpinLock(&Adapter->Lock);
                    Adapter->ConnState = VWifiAssociating;
                    NdisReleaseSpinLock(&Adapter->Lock);

                    VWifiIndicateAssocStart(Adapter, Bss);
                    VWifiIndicateAssocComplete(Adapter, Bss, DOT11_ASSOC_STATUS_FAILURE);
                    VWifiIndicateAssocStart(Adapter, Bss);
                    VWifiIndicateAssocComplete(Adapter, Bss, DOT11_ASSOC_STATUS_FAILURE);

                    NdisAcquireSpinLock(&Adapter->Lock);
                    Adapter->ConnState = VWifiDisconnected;
                    Adapter->ExhaustConnects = TRUE;
                    ASSERT(Adapter->Operating);
                    NdisReleaseSpinLock(&Adapter->Lock);

                    VWifiIndicateLinkState(Adapter, FALSE);
                    VWifiIndicateRoamingComplete(Adapter, DOT11_ASSOC_STATUS_ROAMING_ASSOCIATION_LOST);
                    break;
                }

                if (Bss->RoamIncomplete)
                {
                    DPRINT1("VWIFI: AP kicked the station, the roam never completes\n");
                    VWifiIndicateDisassociation(Adapter, DOT11_ASSOC_STATUS_PEER_DISASSOCIATED | 0x0002);

                    NdisAcquireSpinLock(&Adapter->Lock);
                    Adapter->ConnState = VWifiAssociating;
                    Adapter->ExhaustConnects = TRUE;
                    NdisReleaseSpinLock(&Adapter->Lock);

                    VWifiIndicateAssocStart(Adapter, Bss);
                    VWifiIndicateAssocComplete(Adapter, Bss, DOT11_ASSOC_STATUS_FAILURE);
                    /* Announce the still-unresolved roam again; it also marks the kick sequence complete */
                    VWifiIndicateRoamingStart(Adapter, DOT11_ASSOC_STATUS_ROAMING_ASSOCIATION_LOST);
                    break;
                }

                DPRINT1("VWIFI: AP dropped the station -> roam, every attempt fails\n");
                VWifiIndicateDisassociation(Adapter, DOT11_ASSOC_STATUS_PEER_DISASSOCIATED_START);

                NdisAcquireSpinLock(&Adapter->Lock);
                Adapter->ConnState = VWifiAssociating;
                NdisReleaseSpinLock(&Adapter->Lock);

                VWifiIndicateAssocStart(Adapter, Bss);
                VWifiIndicateAssocComplete(Adapter, Bss, DOT11_ASSOC_STATUS_FAILURE);

                NdisAcquireSpinLock(&Adapter->Lock);
                Adapter->ConnState = VWifiDisconnected;
                ASSERT(Adapter->Operating);
                NdisReleaseSpinLock(&Adapter->Lock);

                VWifiIndicateLinkState(Adapter, FALSE);
                VWifiIndicateRoamingComplete(Adapter, DOT11_ASSOC_STATUS_ROAMING_ASSOCIATION_LOST);
                break;
            }

            DPRINT1("VWIFI: AP dropped the station -> roam, first attempt fails\n");
            VWifiIndicateRoamingStart(Adapter, DOT11_ASSOC_STATUS_ROAMING_ASSOCIATION_LOST);
            VWifiIndicateDisassociation(Adapter, DOT11_ASSOC_STATUS_PEER_DISASSOCIATED_START);

            NdisAcquireSpinLock(&Adapter->Lock);
            Adapter->ConnState = VWifiAssociating;
            NdisReleaseSpinLock(&Adapter->Lock);

            VWifiIndicateAssocStart(Adapter, Bss);
            VWifiIndicateAssocComplete(Adapter, Bss, DOT11_ASSOC_STATUS_FAILURE);
            VWifiIndicateAssocStart(Adapter, Bss);
            VWifiIndicateAssocComplete(Adapter, Bss, DOT11_ASSOC_STATUS_SUCCESS);

            NdisAcquireSpinLock(&Adapter->Lock);
            Adapter->ConnState = VWifiConnected;
            NdisReleaseSpinLock(&Adapter->Lock);

            VWifiIndicateRoamingComplete(Adapter, DOT11_ASSOC_STATUS_SUCCESS);
            break;
        }

        case VWifiJobDisconnect:
        {
            BOOLEAN Rejoin = FALSE;
            BOOLEAN Associated;

            VWifiAuthStop(Adapter);
            NdisAcquireSpinLock(&Adapter->Lock);
            Associated = (Adapter->ConnState != VWifiDisconnected);
            NdisReleaseSpinLock(&Adapter->Lock);
            if (Associated)
            {
                DPRINT1("VWIFI: disconnect -> DISASSOCIATION + link down\n");
                VWifiIndicateDisassociation(Adapter,
                                            DOT11_DISASSOC_REASON_OS);
            }

            NdisAcquireSpinLock(&Adapter->Lock);
            if (Adapter->ConnState != VWifiDisconnected &&
                Adapter->ConnectedBssIndex < Adapter->BssCount &&
                Adapter->Bss[Adapter->ConnectedBssIndex].RejoinAfterDisconnect &&
                !Adapter->Rejoined)
            {
                Adapter->Rejoined = TRUE;
                Rejoin = TRUE;
            }
            Adapter->ConnState = VWifiDisconnected;
            Adapter->Operating = FALSE;
            NdisReleaseSpinLock(&Adapter->Lock);

            VWifiIndicateLinkState(Adapter, FALSE);
            VWifiCompletePendingDisconnect(Adapter, NDIS_STATUS_SUCCESS);
            if (Rejoin)
                VWifiScheduleJob(Adapter, VWifiJobRejoin, 300);
            break;
        }

        case VWifiJobRejoin:
        {
            PVWIFI_FAKE_BSS Bss = NULL;

            NdisAcquireSpinLock(&Adapter->Lock);
            if (Adapter->ConnState == VWifiDisconnected &&
                Adapter->ConnectedBssIndex < Adapter->BssCount)
            {
                Bss = &Adapter->Bss[Adapter->ConnectedBssIndex];
                Adapter->ConnState = VWifiConnected;
                Adapter->Operating = TRUE;
            }
            NdisReleaseSpinLock(&Adapter->Lock);

            if (Bss == NULL)
                break;

            DPRINT1("VWIFI: associating again without a connect request\n");
            VWifiIndicateAssocStart(Adapter, Bss);
            VWifiIndicateAssocComplete(Adapter, Bss, DOT11_ASSOC_STATUS_SUCCESS);
            break;
        }

        case VWifiJobAuthM1:
            VWifiAuthSendM1(Adapter);
            break;

        case VWifiJobAuthRx:
            VWifiAuthProcessEapol(Adapter);
            break;

        case VWifiJobNone:
        default:
            break;
    }

    InterlockedExchange(&Adapter->WorkPending, 0);

    NdisAcquireSpinLock(&Adapter->Lock);
    Requeue = (Adapter->JobCount != 0);
    NdisReleaseSpinLock(&Adapter->Lock);

    if (Requeue && !Adapter->Halting &&
        InterlockedCompareExchange(&Adapter->WorkPending, 1, 0) == 0)
    {
        NdisQueueIoWorkItem(Adapter->EngineWorkItem, VWifiEngineWorker, Adapter);
    }
}
