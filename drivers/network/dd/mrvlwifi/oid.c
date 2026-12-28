/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NDIS OID query and set handling
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mrvlwifi.h"
#include <windot11.h>

#define MRVL_VENDOR_ID          0x00000200
#define MRVL_VENDOR_DESCRIPTION "Marvell Avastar 88W8797 SDIO WiFi Adapter"
#define MRVL_DRIVER_VERSION     0x00010000

static const DOT11_DATA_RATE_MAPPING_ENTRY MrvlDataRateMappings[] =
{
    { 0x02, 0, 0x02 }, { 0x04, 0, 0x04 }, { 0x0B, 0, 0x0B }, { 0x0C, 0, 0x0C },
    { 0x12, 0, 0x12 }, { 0x16, 0, 0x16 }, { 0x18, 0, 0x18 }, { 0x24, 0, 0x24 },
    { 0x30, 0, 0x30 }, { 0x48, 0, 0x48 }, { 0x60, 0, 0x60 }, { 0x6C, 0, 0x6C },
};

C_ASSERT(RTL_NUMBER_OF(MrvlDataRateMappings) <= DOT11_RATE_SET_MAX_LENGTH);

static const DOT11_AUTH_CIPHER_PAIR MrvlAuthCipherPairs[] =
{
    { DOT11_AUTH_ALGO_80211_OPEN, DOT11_CIPHER_ALGO_NONE },
    { DOT11_AUTH_ALGO_RSNA_PSK, DOT11_CIPHER_ALGO_CCMP },
    { DOT11_AUTH_ALGO_RSNA_PSK, DOT11_CIPHER_ALGO_TKIP },
};

NDIS_OID MrvlSupportedOids[] =
{
    OID_GEN_SUPPORTED_LIST,
    OID_GEN_HARDWARE_STATUS,
    OID_GEN_MEDIA_SUPPORTED,
    OID_GEN_MEDIA_IN_USE,
    OID_GEN_PHYSICAL_MEDIUM,
    OID_GEN_MAXIMUM_FRAME_SIZE,
    OID_GEN_MAXIMUM_TOTAL_SIZE,
    OID_GEN_TRANSMIT_BLOCK_SIZE,
    OID_GEN_RECEIVE_BLOCK_SIZE,
    OID_GEN_VENDOR_ID,
    OID_GEN_VENDOR_DESCRIPTION,
    OID_GEN_VENDOR_DRIVER_VERSION,
    OID_GEN_DRIVER_VERSION,
    OID_GEN_CURRENT_PACKET_FILTER,
    OID_GEN_CURRENT_LOOKAHEAD,
    OID_GEN_MAXIMUM_LOOKAHEAD,
    OID_GEN_LINK_SPEED,
    OID_GEN_MEDIA_CONNECT_STATUS,
    OID_GEN_MAXIMUM_SEND_PACKETS,
    OID_GEN_MAC_OPTIONS,
    OID_GEN_XMIT_OK,
    OID_GEN_RCV_OK,
    OID_GEN_STATISTICS,
    OID_DOT11_DATA_RATE_MAPPING_TABLE,
    OID_DOT11_CURRENT_CHANNEL_NUMBER,
    OID_DOT11_MPDU_MAX_LENGTH,
    OID_DOT11_CURRENT_OPERATION_MODE,
    OID_DOT11_CURRENT_PHY_TYPE,
    OID_DOT11_OPERATION_MODE_CAPABILITY,
    OID_DOT11_SUPPORTED_PHY_TYPES,
    OID_DOT11_CURRENT_PACKET_FILTER,
    OID_DOT11_NIC_POWER_STATE,
    OID_DOT11_HARDWARE_PHY_STATE,
    OID_DOT11_AUTO_CONFIG_ENABLED,
    OID_DOT11_PERMANENT_ADDRESS,
    OID_DOT11_CURRENT_ADDRESS,
    OID_DOT11_MAC_ADDRESS,
    OID_DOT11_SCAN_REQUEST,
    OID_DOT11_ENUM_BSS_LIST,
    OID_DOT11_FLUSH_BSS_LIST,
    OID_DOT11_DESIRED_SSID_LIST,
    OID_DOT11_DESIRED_BSSID_LIST,
    OID_DOT11_DESIRED_BSS_TYPE,
    OID_DOT11_ENABLED_AUTHENTICATION_ALGORITHM,
    OID_DOT11_ENABLED_UNICAST_CIPHER_ALGORITHM,
    OID_DOT11_ENABLED_MULTICAST_CIPHER_ALGORITHM,
    OID_DOT11_SUPPORTED_UNICAST_ALGORITHM_PAIR,
    OID_DOT11_SUPPORTED_MULTICAST_ALGORITHM_PAIR,
    OID_DOT11_EXTSTA_CAPABILITY,
    OID_DOT11_CIPHER_KEY_MAPPING_KEY,
    OID_DOT11_CIPHER_DEFAULT_KEY,
    OID_DOT11_CIPHER_DEFAULT_KEY_ID,
    OID_DOT11_CONNECT_REQUEST,
    OID_DOT11_DISCONNECT_REQUEST,
    OID_DOT11_PRIVACY_EXEMPTION_LIST,
    OID_DOT11_RESET_REQUEST,
    OID_DOT11_POWER_MGMT_REQUEST,
};

ULONG MrvlSupportedOidCount = sizeof(MrvlSupportedOids) / sizeof(MrvlSupportedOids[0]);

static
NDIS_STATUS
MrvlOidQueryBuffer(
    _In_ PNDIS_OID_REQUEST Request,
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ ULONG Length)
{
    if (Request->DATA.QUERY_INFORMATION.InformationBufferLength < Length)
    {
        Request->DATA.QUERY_INFORMATION.BytesNeeded = Length;
        return NDIS_STATUS_BUFFER_TOO_SHORT;
    }
    RtlCopyMemory(Request->DATA.QUERY_INFORMATION.InformationBuffer, Data, Length);
    Request->DATA.QUERY_INFORMATION.BytesWritten = Length;
    return NDIS_STATUS_SUCCESS;
}

static
NDIS_STATUS
MrvlOidQueryUlong(
    _In_ PNDIS_OID_REQUEST Request,
    _In_ ULONG Value)
{
    return MrvlOidQueryBuffer(Request, &Value, sizeof(Value));
}

static
NDIS_STATUS
MrvlOidQueryList(
    _In_ PNDIS_OID_REQUEST Request,
    _In_ ULONG HeaderSize,
    _In_reads_bytes_(Count * ElementSize) const VOID *Elements,
    _In_ ULONG Count,
    _In_ ULONG ElementSize,
    _In_ UCHAR Revision,
    _In_ ULONG FirstElementOffset)
{
    ULONG Total = FirstElementOffset + Count * ElementSize;
    PUCHAR Buffer = Request->DATA.QUERY_INFORMATION.InformationBuffer;
    PNDIS_OBJECT_HEADER Header;

    if (Request->DATA.QUERY_INFORMATION.InformationBufferLength < Total)
    {
        Request->DATA.QUERY_INFORMATION.BytesNeeded = Total;
        return NDIS_STATUS_BUFFER_TOO_SHORT;
    }
    RtlZeroMemory(Buffer, Total);
    Header = (PNDIS_OBJECT_HEADER)Buffer;
    Header->Type = NDIS_OBJECT_TYPE_DEFAULT;
    Header->Revision = Revision;
    Header->Size = (USHORT)HeaderSize;
    ((PULONG)(Buffer + sizeof(NDIS_OBJECT_HEADER)))[0] = Count;
    ((PULONG)(Buffer + sizeof(NDIS_OBJECT_HEADER)))[1] = Count;
    RtlCopyMemory(Buffer + FirstElementOffset, Elements, Count * ElementSize);
    Request->DATA.QUERY_INFORMATION.BytesWritten = Total;
    return NDIS_STATUS_SUCCESS;
}

static
ULONG
MrvlLinkSpeed100Bps(
    _In_ PMRVL_ADAPTER Adapter)
{
    ULONG64 LinkSpeed;

    NdisAcquireSpinLock(&Adapter->Lock);
    LinkSpeed = Adapter->Associated ? Adapter->LinkSpeed : 0;
    NdisReleaseSpinLock(&Adapter->Lock);
    return (ULONG)(LinkSpeed / 100);
}

static
NDIS_STATUS
MrvlOidQuery(
    _In_ PMRVL_ADAPTER Adapter,
    _In_ PNDIS_OID_REQUEST Request)
{
    NDIS_OID Oid = Request->DATA.QUERY_INFORMATION.Oid;

    Request->DATA.QUERY_INFORMATION.BytesWritten = 0;
    Request->DATA.QUERY_INFORMATION.BytesNeeded = 0;
    if (Request->DATA.QUERY_INFORMATION.InformationBufferLength != 0 &&
        Request->DATA.QUERY_INFORMATION.InformationBuffer == NULL)
    {
        return NDIS_STATUS_INVALID_DATA;
    }

    switch (Oid)
    {
        case OID_GEN_SUPPORTED_LIST:
            return MrvlOidQueryBuffer(Request, MrvlSupportedOids, MrvlSupportedOidCount * sizeof(NDIS_OID));
        case OID_GEN_HARDWARE_STATUS:
            return MrvlOidQueryUlong(Request, NdisHardwareStatusReady);
        case OID_GEN_MEDIA_SUPPORTED:
        case OID_GEN_MEDIA_IN_USE:
            return MrvlOidQueryUlong(Request, NdisMediumNative802_11);
        case OID_GEN_PHYSICAL_MEDIUM:
            return MrvlOidQueryUlong(Request, NdisPhysicalMediumNative802_11);
        case OID_GEN_MAXIMUM_FRAME_SIZE:
            return MrvlOidQueryUlong(Request, MRVL_MTU_SIZE);
        case OID_GEN_MAXIMUM_TOTAL_SIZE:
        case OID_GEN_TRANSMIT_BLOCK_SIZE:
        case OID_GEN_RECEIVE_BLOCK_SIZE:
            return MrvlOidQueryUlong(Request, DOT11_MAX_PDU_SIZE);
        case OID_GEN_VENDOR_ID:
            return MrvlOidQueryUlong(Request, MRVL_VENDOR_ID);
        case OID_GEN_VENDOR_DESCRIPTION:
            return MrvlOidQueryBuffer(Request, MRVL_VENDOR_DESCRIPTION, sizeof(MRVL_VENDOR_DESCRIPTION));
        case OID_GEN_VENDOR_DRIVER_VERSION:
            return MrvlOidQueryUlong(Request, MRVL_DRIVER_VERSION);
        case OID_GEN_DRIVER_VERSION:
        {
            USHORT Version = (6 << 8) | 30;
            return MrvlOidQueryBuffer(Request, &Version, sizeof(Version));
        }
        case OID_GEN_CURRENT_PACKET_FILTER:
            return MrvlOidQueryUlong(Request, Adapter->PacketFilter);
        case OID_GEN_CURRENT_LOOKAHEAD:
            return MrvlOidQueryUlong(Request, Adapter->LookaheadSize);
        case OID_GEN_MAXIMUM_LOOKAHEAD:
            return MrvlOidQueryUlong(Request, DOT11_MAX_PDU_SIZE);
        case OID_GEN_LINK_SPEED:
            return MrvlOidQueryUlong(Request, MrvlLinkSpeed100Bps(Adapter));
        case OID_GEN_MEDIA_CONNECT_STATUS:
            return MrvlOidQueryUlong(Request, MrvlIsAssociated(Adapter) ? MediaConnectStateConnected : MediaConnectStateDisconnected);
        case OID_GEN_MAXIMUM_SEND_PACKETS:
            return MrvlOidQueryUlong(Request, 16);
        case OID_GEN_MAC_OPTIONS:
            return MrvlOidQueryUlong(Request,
                                     NDIS_MAC_OPTION_COPY_LOOKAHEAD_DATA |
                                     NDIS_MAC_OPTION_TRANSFERS_NOT_PEND |
                                     NDIS_MAC_OPTION_NO_LOOPBACK);
        case OID_GEN_XMIT_OK:
        {
            ULONG64 Count = (ULONG64)InterlockedCompareExchange64(&Adapter->TxOkCount, 0, 0);
            return MrvlOidQueryBuffer(Request, &Count, sizeof(Count));
        }
        case OID_GEN_RCV_OK:
        {
            ULONG64 Count = (ULONG64)InterlockedCompareExchange64(&Adapter->RxOkCount, 0, 0);
            return MrvlOidQueryBuffer(Request, &Count, sizeof(Count));
        }
        case OID_GEN_STATISTICS:
        {
            NDIS_STATISTICS_INFO Stats;

            RtlZeroMemory(&Stats, sizeof(Stats));
            Stats.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            Stats.Header.Revision = NDIS_STATISTICS_INFO_REVISION_1;
            Stats.Header.Size = NDIS_SIZEOF_STATISTICS_INFO_REVISION_1;
            Stats.SupportedStatistics = NDIS_STATISTICS_FLAGS_VALID_DIRECTED_FRAMES_RCV |
                                        NDIS_STATISTICS_FLAGS_VALID_DIRECTED_FRAMES_XMIT |
                                        NDIS_STATISTICS_FLAGS_VALID_XMIT_ERROR;
            Stats.ifHCInUcastPkts = (ULONG64)InterlockedCompareExchange64(&Adapter->RxOkCount, 0, 0);
            Stats.ifHCOutUcastPkts = (ULONG64)InterlockedCompareExchange64(&Adapter->TxOkCount, 0, 0);
            Stats.ifOutErrors = (ULONG64)InterlockedCompareExchange64(&Adapter->TxErrCount, 0, 0);
            return MrvlOidQueryBuffer(Request, &Stats, sizeof(Stats));
        }
        case OID_DOT11_DATA_RATE_MAPPING_TABLE:
        {
            DOT11_DATA_RATE_MAPPING_TABLE Table;

            RtlZeroMemory(&Table, sizeof(Table));
            Table.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            Table.Header.Revision = DOT11_DATA_RATE_MAPPING_TABLE_REVISION_1;
            Table.Header.Size = sizeof(Table);
            Table.uDataRateMappingLength = RTL_NUMBER_OF(MrvlDataRateMappings);
            RtlCopyMemory(Table.DataRateMappingEntries, MrvlDataRateMappings, sizeof(MrvlDataRateMappings));
            return MrvlOidQueryBuffer(Request, &Table, sizeof(Table));
        }
        case OID_DOT11_CURRENT_CHANNEL_NUMBER:
        {
            ULONG Channel;

            NdisAcquireSpinLock(&Adapter->Lock);
            Channel = Adapter->Associated ? Adapter->ConnectedChannel : 0;
            NdisReleaseSpinLock(&Adapter->Lock);
            return Channel != 0 ? MrvlOidQueryUlong(Request, Channel) : NDIS_STATUS_INVALID_STATE;
        }
        case OID_DOT11_MPDU_MAX_LENGTH:
            return MrvlOidQueryUlong(Request, DOT11_MAX_PDU_SIZE);
        case OID_DOT11_CURRENT_OPERATION_MODE:
        {
            DOT11_CURRENT_OPERATION_MODE Mode = { 0, DOT11_OPERATION_MODE_EXTENSIBLE_STATION };
            return MrvlOidQueryBuffer(Request, &Mode, sizeof(Mode));
        }
        case OID_DOT11_CURRENT_PHY_TYPE:
            return MrvlOidQueryUlong(Request, dot11_phy_type_erp);
        case OID_DOT11_OPERATION_MODE_CAPABILITY:
        {
            DOT11_OPERATION_MODE_CAPABILITY Cap;

            RtlZeroMemory(&Cap, sizeof(Cap));
            Cap.uMajorVersion = 2;
            Cap.uNumOfTXBuffers = 4;
            Cap.uNumOfRXBuffers = 4;
            Cap.uOpModeCapability = DOT11_OPERATION_MODE_EXTENSIBLE_STATION;
            return MrvlOidQueryBuffer(Request, &Cap, sizeof(Cap));
        }
        case OID_DOT11_SUPPORTED_PHY_TYPES:
        {
            static const DOT11_PHY_TYPE Types[] = { dot11_phy_type_hrdsss, dot11_phy_type_ofdm, dot11_phy_type_erp };

            return MrvlOidQueryList(Request, sizeof(DOT11_PHY_TYPE_LIST), Types, RTL_NUMBER_OF(Types), sizeof(Types[0]),
                                    DOT11_PHY_TYPE_LIST_REVISION_1, FIELD_OFFSET(DOT11_PHY_TYPE_LIST, dot11PhyType));
        }
        case OID_DOT11_CURRENT_PACKET_FILTER:
            return MrvlOidQueryUlong(Request, Adapter->Dot11PacketFilter);
        case OID_DOT11_NIC_POWER_STATE:
        case OID_DOT11_HARDWARE_PHY_STATE:
            return MrvlOidQueryBuffer(Request, &Adapter->RadioOn, sizeof(Adapter->RadioOn));
        case OID_DOT11_AUTO_CONFIG_ENABLED:
            return MrvlOidQueryUlong(Request, Adapter->AutoConfigEnabled);
        case OID_DOT11_POWER_MGMT_REQUEST:
            return MrvlOidQueryUlong(Request, Adapter->PowerSavingLevel);
        case OID_DOT11_PERMANENT_ADDRESS:
            return MrvlOidQueryBuffer(Request, Adapter->PermanentAddress, MRVL_ADDRESS_LENGTH);
        case OID_DOT11_CURRENT_ADDRESS:
        case OID_DOT11_MAC_ADDRESS:
            return MrvlOidQueryBuffer(Request, Adapter->CurrentAddress, MRVL_ADDRESS_LENGTH);
        case OID_DOT11_DESIRED_SSID_LIST:
        {
            DOT11_SSID_LIST List;

            RtlZeroMemory(&List, sizeof(List));
            List.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            List.Header.Revision = DOT11_SSID_LIST_REVISION_1;
            List.Header.Size = sizeof(List);
            List.uNumOfEntries = 1;
            List.uTotalNumOfEntries = 1;
            NdisAcquireSpinLock(&Adapter->Lock);
            List.SSIDs[0].uSSIDLength = Adapter->DesiredSsidLength;
            RtlCopyMemory(List.SSIDs[0].ucSSID, Adapter->DesiredSsid, Adapter->DesiredSsidLength);
            NdisReleaseSpinLock(&Adapter->Lock);
            return MrvlOidQueryBuffer(Request, &List, sizeof(List));
        }
        case OID_DOT11_DESIRED_BSSID_LIST:
        {
            DOT11_BSSID_LIST List;

            RtlZeroMemory(&List, sizeof(List));
            List.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            List.Header.Revision = DOT11_BSSID_LIST_REVISION_1;
            List.Header.Size = sizeof(List);
            List.uNumOfEntries = 1;
            List.uTotalNumOfEntries = 1;
            NdisAcquireSpinLock(&Adapter->Lock);
            if (Adapter->HasDesiredBssid)
            {
                RtlCopyMemory(List.BSSIDs[0], Adapter->DesiredBssid, MRVL_ADDRESS_LENGTH);
            }
            else
            {
                RtlFillMemory(List.BSSIDs[0], MRVL_ADDRESS_LENGTH, 0xFF);
            }
            NdisReleaseSpinLock(&Adapter->Lock);
            return MrvlOidQueryBuffer(Request, &List, sizeof(List));
        }
        case OID_DOT11_DESIRED_BSS_TYPE:
            return MrvlOidQueryUlong(Request, dot11_BSS_type_infrastructure);
        case OID_DOT11_ENABLED_AUTHENTICATION_ALGORITHM:
        case OID_DOT11_ENABLED_UNICAST_CIPHER_ALGORITHM:
        case OID_DOT11_ENABLED_MULTICAST_CIPHER_ALGORITHM:
        {
            DOT11_AUTH_ALGORITHM_LIST List;

            RtlZeroMemory(&List, sizeof(List));
            List.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            List.Header.Revision = DOT11_AUTH_ALGORITHM_LIST_REVISION_1;
            List.Header.Size = sizeof(List);
            List.uNumOfEntries = 1;
            List.uTotalNumOfEntries = 1;
            NdisAcquireSpinLock(&Adapter->Lock);
            List.AlgorithmIds[0] = Oid == OID_DOT11_ENABLED_AUTHENTICATION_ALGORITHM ? Adapter->AuthAlgorithm :
                                   Oid == OID_DOT11_ENABLED_UNICAST_CIPHER_ALGORITHM ? Adapter->UnicastCipher :
                                   Adapter->MulticastCipher;
            NdisReleaseSpinLock(&Adapter->Lock);
            return MrvlOidQueryBuffer(Request, &List, sizeof(List));
        }
        case OID_DOT11_SUPPORTED_UNICAST_ALGORITHM_PAIR:
        case OID_DOT11_SUPPORTED_MULTICAST_ALGORITHM_PAIR:
            return MrvlOidQueryList(Request, sizeof(DOT11_AUTH_CIPHER_PAIR_LIST), MrvlAuthCipherPairs,
                                    RTL_NUMBER_OF(MrvlAuthCipherPairs), sizeof(MrvlAuthCipherPairs[0]),
                                    DOT11_AUTH_CIPHER_PAIR_LIST_REVISION_1,
                                    FIELD_OFFSET(DOT11_AUTH_CIPHER_PAIR_LIST, AuthCipherPairs));
        case OID_DOT11_EXTSTA_CAPABILITY:
        {
            DOT11_EXTSTA_CAPABILITY Cap;

            RtlZeroMemory(&Cap, sizeof(Cap));
            Cap.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            Cap.Header.Revision = DOT11_EXTSTA_CAPABILITY_REVISION_1;
            Cap.Header.Size = sizeof(Cap);
            Cap.uScanSSIDListSize = 1;
            Cap.uDesiredBSSIDListSize = 1;
            Cap.uDesiredSSIDListSize = 1;
            Cap.uPrivacyExemptionListSize = 4;
            Cap.uKeyMappingTableSize = 4;
            Cap.uDefaultKeyTableSize = DOT11_MAX_NUM_DEFAULT_KEY;
            Cap.uWEPKeyValueMaxLength = 0;
            Cap.uMaxNumPerSTADefaultKeyTables = 0;
            return MrvlOidQueryBuffer(Request, &Cap, sizeof(Cap));
        }
        case OID_DOT11_CIPHER_DEFAULT_KEY_ID:
        {
            ULONG KeyId;

            NdisAcquireSpinLock(&Adapter->Lock);
            KeyId = Adapter->DefaultKeyId;
            NdisReleaseSpinLock(&Adapter->Lock);
            return MrvlOidQueryUlong(Request, KeyId);
        }
    }

    return NDIS_STATUS_NOT_SUPPORTED;
}

static
NDIS_STATUS
MrvlOidSetInvalidLength(
    _In_ PNDIS_OID_REQUEST Request,
    _In_ ULONG Needed)
{
    Request->DATA.SET_INFORMATION.BytesNeeded = Needed;
    return NDIS_STATUS_INVALID_LENGTH;
}

static
NDIS_STATUS
MrvlOidSetFirstAlgoId(
    _In_ PNDIS_OID_REQUEST Request,
    _Out_ PULONG Algorithm)
{
    PDOT11_AUTH_ALGORITHM_LIST List = Request->DATA.SET_INFORMATION.InformationBuffer;
    ULONG Length = Request->DATA.SET_INFORMATION.InformationBufferLength;
    ULONG Minimum = FIELD_OFFSET(DOT11_AUTH_ALGORITHM_LIST, AlgorithmIds) + sizeof(List->AlgorithmIds[0]);

    if (Length < Minimum)
    {
        return MrvlOidSetInvalidLength(Request, Minimum);
    }
    if (List->Header.Type != NDIS_OBJECT_TYPE_DEFAULT ||
        List->Header.Revision != DOT11_AUTH_ALGORITHM_LIST_REVISION_1 ||
        List->Header.Size < Minimum ||
        List->uNumOfEntries != 1 ||
        List->uTotalNumOfEntries < List->uNumOfEntries)
    {
        return NDIS_STATUS_INVALID_DATA;
    }
    *Algorithm = List->AlgorithmIds[0];
    Request->DATA.SET_INFORMATION.BytesRead = Length;
    return NDIS_STATUS_SUCCESS;
}

static
NDIS_STATUS
MrvlNtStatusToNdis(
    _In_ NTSTATUS Status)
{
    if (NT_SUCCESS(Status))
    {
        return NDIS_STATUS_SUCCESS;
    }
    if (Status == STATUS_INSUFFICIENT_RESOURCES)
    {
        return NDIS_STATUS_RESOURCES;
    }
    if (Status == STATUS_NOT_SUPPORTED)
    {
        return NDIS_STATUS_NOT_SUPPORTED;
    }
    if (Status == STATUS_INVALID_PARAMETER || Status == STATUS_BUFFER_TOO_SMALL)
    {
        return NDIS_STATUS_INVALID_DATA;
    }
    return NDIS_STATUS_FAILURE;
}

static
NTSTATUS
MrvlOidInstallKey(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ BOOLEAN Pairwise,
    _In_ ULONG Algorithm,
    _In_ BOOLEAN Delete,
    _In_reads_bytes_(KeyLength) const UCHAR *Key,
    _In_ ULONG KeyLength)
{
    const UCHAR *Material = NULL;
    ULONG MaterialLength = 0;

    if (Delete)
    {
        UCHAR Zero[MRVL_KEY_LEN_TKIP] = { 0 };

        return MrvlSetKey(Adapter, Pairwise, Algorithm, TRUE, Zero,
                          Algorithm == DOT11_CIPHER_ALGO_TKIP ? MRVL_KEY_LEN_TKIP : MRVL_KEY_LEN_CCMP);
    }

    switch (Algorithm)
    {
        case DOT11_CIPHER_ALGO_CCMP:
        {
            PDOT11_KEY_ALGO_CCMP Ccmp = (PDOT11_KEY_ALGO_CCMP)Key;
            ULONG Header = FIELD_OFFSET(DOT11_KEY_ALGO_CCMP, ucCCMPKey);

            if (KeyLength < Header || Ccmp->ulCCMPKeyLength != MRVL_KEY_LEN_CCMP || Ccmp->ulCCMPKeyLength > KeyLength - Header)
            {
                return STATUS_INVALID_PARAMETER;
            }
            Material = Ccmp->ucCCMPKey;
            MaterialLength = Ccmp->ulCCMPKeyLength;
            break;
        }
        case DOT11_CIPHER_ALGO_TKIP:
        {
            PDOT11_KEY_ALGO_TKIP_MIC Tkip = (PDOT11_KEY_ALGO_TKIP_MIC)Key;
            ULONG Header = FIELD_OFFSET(DOT11_KEY_ALGO_TKIP_MIC, ucTKIPMICKeys);

            /* FIXME: the order of the two MIC keys inside the TKIP key material is not verified for this firmware */
            if (KeyLength < Header || Tkip->ulTKIPKeyLength != 16 || Tkip->ulMICKeyLength != 16 ||
                KeyLength - Header < MRVL_KEY_LEN_TKIP)
            {
                return STATUS_INVALID_PARAMETER;
            }
            Material = Tkip->ucTKIPMICKeys;
            MaterialLength = MRVL_KEY_LEN_TKIP;
            break;
        }
        default:
            return STATUS_NOT_SUPPORTED;
    }
    return MrvlSetKey(Adapter, Pairwise, Algorithm, FALSE, Material, MaterialLength);
}

static
NDIS_STATUS
MrvlOidSet(
    _In_ PMRVL_ADAPTER Adapter,
    _In_ PNDIS_OID_REQUEST Request)
{
    NDIS_OID Oid = Request->DATA.SET_INFORMATION.Oid;
    PVOID Buffer = Request->DATA.SET_INFORMATION.InformationBuffer;
    ULONG Length = Request->DATA.SET_INFORMATION.InformationBufferLength;

    Request->DATA.SET_INFORMATION.BytesRead = 0;
    Request->DATA.SET_INFORMATION.BytesNeeded = 0;
    if (Length != 0 && Buffer == NULL)
    {
        return NDIS_STATUS_INVALID_DATA;
    }

    switch (Oid)
    {
        case OID_DOT11_SCAN_REQUEST:
            return MrvlOidScanRequest(Adapter, Request);
        case OID_DOT11_FLUSH_BSS_LIST:
            MrvlFlushBssList(Adapter);
            Request->DATA.SET_INFORMATION.BytesRead = Length;
            return NDIS_STATUS_SUCCESS;
        case OID_GEN_CURRENT_PACKET_FILTER:
            if (Length < sizeof(ULONG))
            {
                return MrvlOidSetInvalidLength(Request, sizeof(ULONG));
            }
            if (*(PULONG)Buffer & ~(NDIS_PACKET_TYPE_DIRECTED | NDIS_PACKET_TYPE_MULTICAST |
                                    NDIS_PACKET_TYPE_ALL_MULTICAST | NDIS_PACKET_TYPE_BROADCAST))
            {
                return NDIS_STATUS_NOT_SUPPORTED;
            }
            Adapter->PacketFilter = *(PULONG)Buffer;
            Request->DATA.SET_INFORMATION.BytesRead = sizeof(ULONG);
            return NDIS_STATUS_SUCCESS;
        case OID_DOT11_CURRENT_PACKET_FILTER:
            if (Length < sizeof(ULONG))
            {
                return MrvlOidSetInvalidLength(Request, sizeof(ULONG));
            }
            if (*(PULONG)Buffer & ~(DOT11_PACKET_TYPE_DIRECTED_DATA | DOT11_PACKET_TYPE_MULTICAST_DATA |
                                    DOT11_PACKET_TYPE_BROADCAST_DATA | DOT11_PACKET_TYPE_ALL_MULTICAST_DATA))
            {
                return NDIS_STATUS_NOT_SUPPORTED;
            }
            Adapter->Dot11PacketFilter = *(PULONG)Buffer;
            Request->DATA.SET_INFORMATION.BytesRead = sizeof(ULONG);
            return NDIS_STATUS_SUCCESS;
        case OID_GEN_CURRENT_LOOKAHEAD:
            if (Length < sizeof(ULONG))
            {
                return MrvlOidSetInvalidLength(Request, sizeof(ULONG));
            }
            if (*(PULONG)Buffer > DOT11_MAX_PDU_SIZE)
            {
                return NDIS_STATUS_INVALID_DATA;
            }
            Adapter->LookaheadSize = *(PULONG)Buffer;
            Request->DATA.SET_INFORMATION.BytesRead = sizeof(ULONG);
            return NDIS_STATUS_SUCCESS;
        case OID_DOT11_CURRENT_OPERATION_MODE:
            if (Length < sizeof(DOT11_CURRENT_OPERATION_MODE))
            {
                return MrvlOidSetInvalidLength(Request, sizeof(DOT11_CURRENT_OPERATION_MODE));
            }
            if (((PDOT11_CURRENT_OPERATION_MODE)Buffer)->uCurrentOpMode != DOT11_OPERATION_MODE_EXTENSIBLE_STATION)
            {
                return NDIS_STATUS_NOT_SUPPORTED;
            }
            Request->DATA.SET_INFORMATION.BytesRead = sizeof(DOT11_CURRENT_OPERATION_MODE);
            return NDIS_STATUS_SUCCESS;
        case OID_DOT11_NIC_POWER_STATE:
        {
            BOOLEAN On;

            if (Length < sizeof(BOOLEAN))
            {
                return MrvlOidSetInvalidLength(Request, sizeof(BOOLEAN));
            }
            On = *(PBOOLEAN)Buffer ? TRUE : FALSE;
            if (!On)
            {
                (VOID)MrvlDisconnectRequest(Adapter);
            }
            Adapter->RadioOn = On;
            Request->DATA.SET_INFORMATION.BytesRead = sizeof(BOOLEAN);
            return NDIS_STATUS_SUCCESS;
        }
        case OID_DOT11_AUTO_CONFIG_ENABLED:
            if (Length < sizeof(ULONG))
            {
                return MrvlOidSetInvalidLength(Request, sizeof(ULONG));
            }
            if (*(PULONG)Buffer & ~0x00000003UL)
            {
                return NDIS_STATUS_NOT_SUPPORTED;
            }
            Adapter->AutoConfigEnabled = *(PULONG)Buffer;
            Request->DATA.SET_INFORMATION.BytesRead = sizeof(ULONG);
            return NDIS_STATUS_SUCCESS;
        case OID_DOT11_POWER_MGMT_REQUEST:
        {
            NDIS_STATUS Status;

            if (Length < sizeof(ULONG))
            {
                return MrvlOidSetInvalidLength(Request, sizeof(ULONG));
            }
            Status = MrvlPsSetLevel(Adapter, *(PULONG)Buffer);
            if (Status == NDIS_STATUS_SUCCESS)
            {
                Request->DATA.SET_INFORMATION.BytesRead = sizeof(ULONG);
            }
            return Status;
        }
        case OID_DOT11_DESIRED_SSID_LIST:
        {
            PDOT11_SSID_LIST List = Buffer;

            if (Length < sizeof(DOT11_SSID_LIST))
            {
                return MrvlOidSetInvalidLength(Request, sizeof(DOT11_SSID_LIST));
            }
            if (List->Header.Type != NDIS_OBJECT_TYPE_DEFAULT ||
                List->Header.Revision != DOT11_SSID_LIST_REVISION_1 ||
                List->Header.Size < sizeof(DOT11_SSID_LIST) ||
                List->uNumOfEntries != 1 ||
                List->uTotalNumOfEntries < List->uNumOfEntries ||
                List->SSIDs[0].uSSIDLength > DOT11_SSID_MAX_LENGTH)
            {
                return NDIS_STATUS_INVALID_DATA;
            }
            NdisAcquireSpinLock(&Adapter->Lock);
            Adapter->DesiredSsidLength = List->SSIDs[0].uSSIDLength;
            RtlCopyMemory(Adapter->DesiredSsid, List->SSIDs[0].ucSSID, List->SSIDs[0].uSSIDLength);
            NdisReleaseSpinLock(&Adapter->Lock);
            Request->DATA.SET_INFORMATION.BytesRead = Length;
            return NDIS_STATUS_SUCCESS;
        }
        case OID_DOT11_DESIRED_BSSID_LIST:
        {
            PDOT11_BSSID_LIST List = Buffer;
            static const UCHAR Broadcast[MRVL_ADDRESS_LENGTH] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

            if (Length < sizeof(DOT11_BSSID_LIST))
            {
                return MrvlOidSetInvalidLength(Request, sizeof(DOT11_BSSID_LIST));
            }
            if (List->Header.Type != NDIS_OBJECT_TYPE_DEFAULT ||
                List->Header.Revision != DOT11_BSSID_LIST_REVISION_1 ||
                List->Header.Size < sizeof(DOT11_BSSID_LIST) ||
                List->uNumOfEntries != 1 ||
                List->uTotalNumOfEntries < List->uNumOfEntries)
            {
                return NDIS_STATUS_INVALID_DATA;
            }
            NdisAcquireSpinLock(&Adapter->Lock);
            RtlCopyMemory(Adapter->DesiredBssid, List->BSSIDs[0], MRVL_ADDRESS_LENGTH);
            Adapter->HasDesiredBssid = !RtlEqualMemory(List->BSSIDs[0], Broadcast, MRVL_ADDRESS_LENGTH);
            NdisReleaseSpinLock(&Adapter->Lock);
            Request->DATA.SET_INFORMATION.BytesRead = Length;
            return NDIS_STATUS_SUCCESS;
        }
        case OID_DOT11_DESIRED_BSS_TYPE:
            if (Length < sizeof(DOT11_BSS_TYPE))
            {
                return MrvlOidSetInvalidLength(Request, sizeof(DOT11_BSS_TYPE));
            }
            if (*(DOT11_BSS_TYPE *)Buffer != dot11_BSS_type_infrastructure)
            {
                return NDIS_STATUS_NOT_SUPPORTED;
            }
            Request->DATA.SET_INFORMATION.BytesRead = sizeof(DOT11_BSS_TYPE);
            return NDIS_STATUS_SUCCESS;
        case OID_DOT11_ENABLED_AUTHENTICATION_ALGORITHM:
        {
            ULONG Algorithm;
            NDIS_STATUS Status = MrvlOidSetFirstAlgoId(Request, &Algorithm);

            if (Status != NDIS_STATUS_SUCCESS)
            {
                return Status;
            }
            if (Algorithm != DOT11_AUTH_ALGO_80211_OPEN && Algorithm != DOT11_AUTH_ALGO_RSNA_PSK)
            {
                return NDIS_STATUS_NOT_SUPPORTED;
            }
            NdisAcquireSpinLock(&Adapter->Lock);
            Adapter->AuthAlgorithm = Algorithm;
            NdisReleaseSpinLock(&Adapter->Lock);
            return NDIS_STATUS_SUCCESS;
        }
        case OID_DOT11_ENABLED_UNICAST_CIPHER_ALGORITHM:
        case OID_DOT11_ENABLED_MULTICAST_CIPHER_ALGORITHM:
        {
            ULONG Algorithm;
            NDIS_STATUS Status = MrvlOidSetFirstAlgoId(Request, &Algorithm);

            if (Status != NDIS_STATUS_SUCCESS)
            {
                return Status;
            }
            if (Algorithm != DOT11_CIPHER_ALGO_NONE && Algorithm != DOT11_CIPHER_ALGO_TKIP && Algorithm != DOT11_CIPHER_ALGO_CCMP)
            {
                return NDIS_STATUS_NOT_SUPPORTED;
            }
            NdisAcquireSpinLock(&Adapter->Lock);
            if (Oid == OID_DOT11_ENABLED_UNICAST_CIPHER_ALGORITHM)
            {
                Adapter->UnicastCipher = Algorithm;
            }
            else
            {
                Adapter->MulticastCipher = Algorithm;
            }
            NdisReleaseSpinLock(&Adapter->Lock);
            return NDIS_STATUS_SUCCESS;
        }
        case OID_DOT11_CIPHER_KEY_MAPPING_KEY:
        {
            ULONG ArrayHeader = FIELD_OFFSET(DOT11_BYTE_ARRAY, ucBuffer);
            ULONG KeyHeader = FIELD_OFFSET(DOT11_CIPHER_KEY_MAPPING_KEY_VALUE, ucKey);
            PDOT11_BYTE_ARRAY ByteArray = Buffer;
            ULONG Offset = 0;

            if (Length < ArrayHeader + KeyHeader)
            {
                return MrvlOidSetInvalidLength(Request, ArrayHeader + KeyHeader);
            }
            if (ByteArray->Header.Type != NDIS_OBJECT_TYPE_DEFAULT ||
                ByteArray->Header.Revision != DOT11_CIPHER_KEY_MAPPING_KEY_VALUE_BYTE_ARRAY_REVISION_1 ||
                ByteArray->Header.Size < sizeof(DOT11_BYTE_ARRAY) ||
                ByteArray->uTotalNumOfBytes < ByteArray->uNumOfBytes ||
                ByteArray->uNumOfBytes > Length - ArrayHeader ||
                ByteArray->uNumOfBytes < KeyHeader)
            {
                return NDIS_STATUS_INVALID_DATA;
            }
            while (Offset < ByteArray->uNumOfBytes)
            {
                PDOT11_CIPHER_KEY_MAPPING_KEY_VALUE Value;
                ULONG Remaining = ByteArray->uNumOfBytes - Offset;
                NTSTATUS Status;

                if (Remaining < KeyHeader)
                {
                    return NDIS_STATUS_INVALID_DATA;
                }
                Value = (PDOT11_CIPHER_KEY_MAPPING_KEY_VALUE)(ByteArray->ucBuffer + Offset);
                if (Value->usKeyLength > Remaining - KeyHeader ||
                    (Value->Direction != DOT11_DIR_INBOUND && Value->Direction != DOT11_DIR_OUTBOUND &&
                     Value->Direction != DOT11_DIR_BOTH))
                {
                    return NDIS_STATUS_INVALID_DATA;
                }
                Status = MrvlOidInstallKey(Adapter, TRUE, Value->AlgorithmId, Value->bDelete, Value->ucKey, Value->usKeyLength);
                if (!NT_SUCCESS(Status))
                {
                    return MrvlNtStatusToNdis(Status);
                }
                Offset += KeyHeader + Value->usKeyLength;
            }
            Request->DATA.SET_INFORMATION.BytesRead = Length;
            return NDIS_STATUS_SUCCESS;
        }
        case OID_DOT11_CIPHER_DEFAULT_KEY:
        {
            ULONG Header = FIELD_OFFSET(DOT11_CIPHER_DEFAULT_KEY_VALUE, ucKey);
            PDOT11_CIPHER_DEFAULT_KEY_VALUE Value = Buffer;

            if (Length < Header)
            {
                return MrvlOidSetInvalidLength(Request, Header);
            }
            if (Value->Header.Type != NDIS_OBJECT_TYPE_DEFAULT ||
                Value->Header.Revision != DOT11_CIPHER_DEFAULT_KEY_VALUE_REVISION_1 ||
                Value->Header.Size < sizeof(DOT11_CIPHER_DEFAULT_KEY_VALUE) ||
                Value->uKeyIndex >= DOT11_MAX_NUM_DEFAULT_KEY ||
                (!Value->bDelete && Value->usKeyLength > Length - Header))
            {
                return NDIS_STATUS_INVALID_DATA;
            }
            /* The nwifi stack seeds credentials under an Algorithm NONE key for a firmware-side handshake; the host supplicant makes it unused here. */
            if (Value->AlgorithmId != DOT11_CIPHER_ALGO_NONE)
            {
                NTSTATUS Status = MrvlOidInstallKey(Adapter, FALSE, Value->AlgorithmId, Value->bDelete, Value->ucKey, Value->usKeyLength);

                if (!NT_SUCCESS(Status))
                {
                    return MrvlNtStatusToNdis(Status);
                }
            }
            Request->DATA.SET_INFORMATION.BytesRead = Length;
            return NDIS_STATUS_SUCCESS;
        }
        case OID_DOT11_CIPHER_DEFAULT_KEY_ID:
            if (Length < sizeof(ULONG))
            {
                return MrvlOidSetInvalidLength(Request, sizeof(ULONG));
            }
            if (*(PULONG)Buffer >= DOT11_MAX_NUM_DEFAULT_KEY)
            {
                return NDIS_STATUS_INVALID_DATA;
            }
            NdisAcquireSpinLock(&Adapter->Lock);
            Adapter->DefaultKeyId = *(PULONG)Buffer;
            NdisReleaseSpinLock(&Adapter->Lock);
            Request->DATA.SET_INFORMATION.BytesRead = sizeof(ULONG);
            return NDIS_STATUS_SUCCESS;
        case OID_DOT11_CONNECT_REQUEST:
            if (!Adapter->RadioOn)
            {
                return NDIS_STATUS_DOT11_POWER_STATE_INVALID;
            }
            Request->DATA.SET_INFORMATION.BytesRead = Length;
            return MrvlConnectRequest(Adapter, Request);
        case OID_DOT11_DISCONNECT_REQUEST:
        {
            NDIS_STATUS Status = MrvlDisconnectRequest(Adapter);

            Request->DATA.SET_INFORMATION.BytesRead = Length;
            return Status;
        }
        case OID_DOT11_PRIVACY_EXEMPTION_LIST:
        {
            PDOT11_PRIVACY_EXEMPTION_LIST List = Buffer;
            ULONG Needed = FIELD_OFFSET(DOT11_PRIVACY_EXEMPTION_LIST, PrivacyExemptionEntries);

            if (Length < Needed)
            {
                return MrvlOidSetInvalidLength(Request, Needed);
            }
            if (List->Header.Type != NDIS_OBJECT_TYPE_DEFAULT ||
                List->Header.Revision != DOT11_PRIVACY_EXEMPTION_LIST_REVISION_1 ||
                List->uNumOfEntries > (Length - Needed) / sizeof(DOT11_PRIVACY_EXEMPTION))
            {
                return NDIS_STATUS_INVALID_DATA;
            }
            /* FIXME: the exemption list is not enforced; every frame is sent and received through the firmware's own key state */
            Request->DATA.SET_INFORMATION.BytesRead = Needed + List->uNumOfEntries * sizeof(DOT11_PRIVACY_EXEMPTION);
            return NDIS_STATUS_SUCCESS;
        }
    }

    return NDIS_STATUS_NOT_SUPPORTED;
}

static
NDIS_STATUS
MrvlOidResetRequest(
    _Inout_ PMRVL_ADAPTER Adapter,
    _Inout_ PNDIS_OID_REQUEST Request)
{
    PVOID Buffer = Request->DATA.METHOD_INFORMATION.InformationBuffer;
    PDOT11_RESET_REQUEST Reset = Buffer;
    PDOT11_STATUS_INDICATION Confirm = Buffer;
    BOOLEAN SetDefaultMib;
    BOOLEAN ScanPending;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Request->DATA.METHOD_INFORMATION.Oid == OID_DOT11_RESET_REQUEST);

    if (Request->DATA.METHOD_INFORMATION.InputBufferLength < sizeof(DOT11_RESET_REQUEST))
    {
        Request->DATA.METHOD_INFORMATION.BytesNeeded = sizeof(DOT11_RESET_REQUEST);
        return NDIS_STATUS_INVALID_LENGTH;
    }
    if (Request->DATA.METHOD_INFORMATION.OutputBufferLength < sizeof(DOT11_STATUS_INDICATION))
    {
        Request->DATA.METHOD_INFORMATION.BytesNeeded = sizeof(DOT11_STATUS_INDICATION);
        return NDIS_STATUS_BUFFER_OVERFLOW;
    }
    if (Reset->dot11ResetType != dot11_reset_type_phy_and_mac)
    {
        return NDIS_STATUS_INVALID_DATA;
    }
    if (!RtlEqualMemory(Reset->dot11MacAddress, Adapter->CurrentAddress, MRVL_ADDRESS_LENGTH))
    {
        /* TODO: program another station address with 802_11_MAC_ADDRESS */
        return NDIS_STATUS_NOT_SUPPORTED;
    }
    SetDefaultMib = Reset->bSetDefaultMIB;

    NdisAcquireSpinLock(&Adapter->Lock);
    ASSERT(Adapter->PendingConnect == NULL);
    ScanPending = Adapter->ScanPending;
    NdisReleaseSpinLock(&Adapter->Lock);

    if (ScanPending)
    {
        /* FIXME: the firmware scan cannot be aborted; the reset waits for it to end and confirm instead of cancelling it */
        KeWaitForSingleObject(&Adapter->ScanIdle, Executive, KernelMode, FALSE, NULL);
    }

    MrvlIoProcessEvents(Adapter);
    (VOID)MrvlDisconnectRequest(Adapter);
    MrvlIoFailQueuedSends(Adapter, NDIS_STATUS_RESET_IN_PROGRESS);

    if (SetDefaultMib)
    {
        NdisAcquireSpinLock(&Adapter->Lock);
        Adapter->DesiredSsidLength = 0;
        Adapter->HasDesiredBssid = FALSE;
        Adapter->AuthAlgorithm = DOT11_AUTH_ALGO_80211_OPEN;
        Adapter->UnicastCipher = DOT11_CIPHER_ALGO_NONE;
        Adapter->MulticastCipher = DOT11_CIPHER_ALGO_NONE;
        Adapter->DefaultKeyId = 0;
        Adapter->AutoConfigEnabled = DOT11_PHY_AUTO_CONFIG_ENABLED_FLAG | DOT11_MAC_AUTO_CONFIG_ENABLED_FLAG;
        NdisReleaseSpinLock(&Adapter->Lock);
        (VOID)MrvlPsSetLevel(Adapter, DOT11_POWER_SAVING_NO_POWER_SAVING);
    }

    Confirm->uStatusType = DOT11_STATUS_RESET_CONFIRM;
    Confirm->ndisStatus = NDIS_STATUS_SUCCESS;
    Request->DATA.METHOD_INFORMATION.BytesRead = sizeof(DOT11_RESET_REQUEST);
    return NDIS_STATUS_SUCCESS;
}

NDIS_STATUS
NTAPI
MrvlMiniportOidRequest(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_OID_REQUEST OidRequest)
{
    PMRVL_ADAPTER Adapter = MiniportAdapterContext;

    ASSERT(Adapter != NULL);
    ASSERT(OidRequest != NULL);

    switch (OidRequest->RequestType)
    {
        case NdisRequestQueryInformation:
        case NdisRequestQueryStatistics:
            return MrvlOidQuery(Adapter, OidRequest);
        case NdisRequestSetInformation:
            return MrvlOidSet(Adapter, OidRequest);
        case NdisRequestMethod:
            OidRequest->DATA.METHOD_INFORMATION.BytesWritten = 0;
            OidRequest->DATA.METHOD_INFORMATION.BytesRead = 0;
            OidRequest->DATA.METHOD_INFORMATION.BytesNeeded = 0;
            if (OidRequest->DATA.METHOD_INFORMATION.Oid == OID_DOT11_ENUM_BSS_LIST)
            {
                return MrvlOidEnumBssList(Adapter, OidRequest);
            }
            if (OidRequest->DATA.METHOD_INFORMATION.Oid == OID_DOT11_RESET_REQUEST)
            {
                return MrvlOidResetRequest(Adapter, OidRequest);
            }
            return NDIS_STATUS_NOT_SUPPORTED;
        default:
            return NDIS_STATUS_NOT_SUPPORTED;
    }
}
