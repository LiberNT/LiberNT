/*
 * PROJECT:     LiberNT Intel Wi-Fi 6 AX201 Miniport
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     NDIS and Native 802.11 OID handling
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "iwlax.h"

#define NDEBUG
#include <debug.h>

const NDIS_OID IwlSupportedOids[] =
{
    OID_GEN_SUPPORTED_LIST,
    OID_GEN_HARDWARE_STATUS,
    OID_GEN_MEDIA_SUPPORTED,
    OID_GEN_MEDIA_IN_USE,
    OID_GEN_MAXIMUM_FRAME_SIZE,
    OID_GEN_MAXIMUM_TOTAL_SIZE,
    OID_GEN_TRANSMIT_BLOCK_SIZE,
    OID_GEN_RECEIVE_BLOCK_SIZE,
    OID_GEN_TRANSMIT_BUFFER_SPACE,
    OID_GEN_RECEIVE_BUFFER_SPACE,
    OID_GEN_VENDOR_ID,
    OID_GEN_VENDOR_DESCRIPTION,
    OID_GEN_VENDOR_DRIVER_VERSION,
    OID_GEN_DRIVER_VERSION,
    OID_GEN_PHYSICAL_MEDIUM,
    OID_GEN_CURRENT_PACKET_FILTER,
    OID_GEN_CURRENT_LOOKAHEAD,
    OID_GEN_MAXIMUM_LOOKAHEAD,
    OID_GEN_LINK_SPEED,
    OID_GEN_MEDIA_CONNECT_STATUS,
    OID_GEN_MAXIMUM_SEND_PACKETS,
    OID_GEN_MAC_OPTIONS,
    OID_GEN_XMIT_OK,
    OID_GEN_RCV_OK,
    OID_GEN_XMIT_ERROR,
    OID_GEN_RCV_ERROR,
    OID_GEN_RCV_NO_BUFFER,
    OID_GEN_STATISTICS,
    OID_DOT11_MPDU_MAX_LENGTH,
    OID_DOT11_OPERATION_MODE_CAPABILITY,
    OID_DOT11_CURRENT_OPERATION_MODE,
    OID_DOT11_CURRENT_PACKET_FILTER,
    OID_DOT11_CURRENT_PHY_TYPE,
    OID_DOT11_SUPPORTED_PHY_TYPES,
    OID_DOT11_NIC_POWER_STATE,
    OID_DOT11_HARDWARE_PHY_STATE,
    OID_DOT11_MAC_ADDRESS,
    OID_DOT11_PERMANENT_ADDRESS,
    OID_DOT11_CURRENT_ADDRESS,
    OID_DOT11_OPERATIONAL_RATE_SET,
    OID_DOT11_BEACON_PERIOD,
    OID_DOT11_CURRENT_CHANNEL_NUMBER,
    OID_DOT11_RTS_THRESHOLD,
    OID_DOT11_FRAGMENTATION_THRESHOLD,
    OID_DOT11_AUTO_CONFIG_ENABLED,
    OID_DOT11_SCAN_REQUEST,
    OID_DOT11_ENUM_BSS_LIST,
    OID_DOT11_FLUSH_BSS_LIST,
    OID_DOT11_DESIRED_SSID_LIST,
    OID_DOT11_DESIRED_BSSID_LIST,
    OID_DOT11_DESIRED_BSS_TYPE,
    OID_DOT11_CONNECT_REQUEST,
    OID_DOT11_DISCONNECT_REQUEST,
    OID_DOT11_RESET_REQUEST,
    OID_DOT11_EXCLUDE_UNENCRYPTED,
    OID_DOT11_PRIVACY_EXEMPTION_LIST,
    OID_DOT11_SUPPORTED_UNICAST_ALGORITHM_PAIR,
    OID_DOT11_SUPPORTED_MULTICAST_ALGORITHM_PAIR,
    OID_DOT11_ENABLED_AUTHENTICATION_ALGORITHM,
    OID_DOT11_ENABLED_UNICAST_CIPHER_ALGORITHM,
    OID_DOT11_ENABLED_MULTICAST_CIPHER_ALGORITHM,
    OID_DOT11_CIPHER_DEFAULT_KEY_ID,
    OID_DOT11_CIPHER_DEFAULT_KEY,
    OID_DOT11_CIPHER_KEY_MAPPING_KEY,
};

const ULONG IwlSupportedOidCount = RTL_NUMBER_OF(IwlSupportedOids);

static const DOT11_AUTH_CIPHER_PAIR IwlSupportedPairs[] =
{
    { DOT11_AUTH_ALGO_80211_OPEN, DOT11_CIPHER_ALGO_NONE },
    { DOT11_AUTH_ALGO_RSNA_PSK, DOT11_CIPHER_ALGO_CCMP },
    { DOT11_AUTH_ALGO_RSNA, DOT11_CIPHER_ALGO_CCMP },
};

static
NDIS_STATUS
IwlQueryBuffer(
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
IwlQueryUlong(
    _In_ PNDIS_OID_REQUEST Request,
    _In_ ULONG Value)
{
    return IwlQueryBuffer(Request, &Value, sizeof(Value));
}

static
NDIS_STATUS
IwlQueryCounter(
    _In_ PNDIS_OID_REQUEST Request,
    _In_ ULONG64 Value)
{
    if (Request->DATA.QUERY_INFORMATION.InformationBufferLength >= sizeof(ULONG64))
        return IwlQueryBuffer(Request, &Value, sizeof(ULONG64));
    return IwlQueryUlong(Request, (ULONG)Value);
}

static
NDIS_STATUS
IwlQueryAuthCipherPairs(
    _In_ PNDIS_OID_REQUEST Request)
{
    UCHAR Buffer[FIELD_OFFSET(DOT11_AUTH_CIPHER_PAIR_LIST, AuthCipherPairs) + sizeof(IwlSupportedPairs)];
    PDOT11_AUTH_CIPHER_PAIR_LIST List = (PDOT11_AUTH_CIPHER_PAIR_LIST)Buffer;

    RtlZeroMemory(Buffer, sizeof(Buffer));
    List->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    List->Header.Revision = DOT11_AUTH_CIPHER_PAIR_LIST_REVISION_1;
    List->Header.Size = sizeof(DOT11_AUTH_CIPHER_PAIR_LIST);
    List->uNumOfEntries = RTL_NUMBER_OF(IwlSupportedPairs);
    List->uTotalNumOfEntries = RTL_NUMBER_OF(IwlSupportedPairs);
    RtlCopyMemory(List->AuthCipherPairs, IwlSupportedPairs, sizeof(IwlSupportedPairs));
    return IwlQueryBuffer(Request, Buffer, sizeof(Buffer));
}

static
NDIS_STATUS
IwlQueryBssList(
    _In_ PIWL_ADAPTER Adapter,
    _Out_writes_bytes_opt_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG Written,
    _Out_ PULONG Needed)
{
    *Written = IwlBuildBssList(Adapter, Buffer, Length, Needed);
    return *Written != 0 ? NDIS_STATUS_SUCCESS : NDIS_STATUS_BUFFER_TOO_SHORT;
}

static
NDIS_STATUS
IwlDot11Query(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PNDIS_OID_REQUEST Request)
{
    switch (Request->DATA.QUERY_INFORMATION.Oid)
    {
        case OID_DOT11_MPDU_MAX_LENGTH:
            return IwlQueryUlong(Request, IWL_MAX_80211_FRAME);

        case OID_DOT11_OPERATION_MODE_CAPABILITY:
        {
            DOT11_OPERATION_MODE_CAPABILITY Capability;

            RtlZeroMemory(&Capability, sizeof(Capability));
            Capability.uMajorVersion = 2;
            Capability.uNumOfTXBuffers = IWL_TX_QUEUE_DEPTH;
            Capability.uNumOfRXBuffers = IWL_RX_QUEUE_SIZE;
            Capability.uOpModeCapability = DOT11_OPERATION_MODE_EXTENSIBLE_STATION;
            return IwlQueryBuffer(Request, &Capability, sizeof(Capability));
        }

        case OID_DOT11_CURRENT_OPERATION_MODE:
        {
            DOT11_CURRENT_OPERATION_MODE Mode;

            RtlZeroMemory(&Mode, sizeof(Mode));
            Mode.uCurrentOpMode = Adapter->OperationMode;
            return IwlQueryBuffer(Request, &Mode, sizeof(Mode));
        }

        case OID_DOT11_CURRENT_PHY_TYPE:
            return IwlQueryUlong(Request, (ULONG)Adapter->CurrentPhyType);

        case OID_DOT11_SUPPORTED_PHY_TYPES:
        {
            UCHAR Buffer[FIELD_OFFSET(DOT11_SUPPORTED_PHY_TYPES, dot11PHYType) + 2 * sizeof(DOT11_PHY_TYPE)];
            PDOT11_SUPPORTED_PHY_TYPES Types = (PDOT11_SUPPORTED_PHY_TYPES)Buffer;

            RtlZeroMemory(Buffer, sizeof(Buffer));
            Types->uNumOfEntries = 2;
            Types->uTotalNumOfEntries = 2;
            Types->dot11PHYType[0] = dot11_phy_type_erp;
            Types->dot11PHYType[1] = dot11_phy_type_ofdm;
            return IwlQueryBuffer(Request, Buffer, sizeof(Buffer));
        }

        case OID_DOT11_CURRENT_PACKET_FILTER:
            return IwlQueryUlong(Request, Adapter->PacketFilter);

        case OID_DOT11_CURRENT_CHANNEL_NUMBER:
            return IwlQueryUlong(Request, Adapter->Target.Channel != 0 ? Adapter->Target.Channel : 1);

        case OID_DOT11_RTS_THRESHOLD:
            return IwlQueryUlong(Request, Adapter->RtsThreshold);

        case OID_DOT11_FRAGMENTATION_THRESHOLD:
            return IwlQueryUlong(Request, Adapter->FragmentationThreshold);

        case OID_DOT11_BEACON_PERIOD:
            return IwlQueryUlong(Request, Adapter->Target.BeaconPeriod != 0 ? Adapter->Target.BeaconPeriod : 100);

        case OID_DOT11_NIC_POWER_STATE:
        case OID_DOT11_HARDWARE_PHY_STATE:
        {
            BOOLEAN On = Adapter->RadioOn;

            return IwlQueryBuffer(Request, &On, sizeof(On));
        }

        case OID_DOT11_AUTO_CONFIG_ENABLED:
            return IwlQueryUlong(Request, Adapter->AutoConfigEnabled ? 1 : 0);

        case OID_DOT11_MAC_ADDRESS:
        case OID_DOT11_CURRENT_ADDRESS:
        case OID_DOT11_PERMANENT_ADDRESS:
            return IwlQueryBuffer(Request, Adapter->PermanentAddress, IWL_ADDRESS_LENGTH);

        case OID_DOT11_OPERATIONAL_RATE_SET:
        {
            static const UCHAR Rates[] = { 2, 4, 11, 22, 12, 18, 24, 36, 48, 72, 96, 108 };
            DOT11_RATE_SET RateSet;

            RtlZeroMemory(&RateSet, sizeof(RateSet));
            RateSet.uRateSetLength = sizeof(Rates);
            RtlCopyMemory(RateSet.ucRateSet, Rates, sizeof(Rates));
            return IwlQueryBuffer(Request, &RateSet, sizeof(RateSet));
        }

        case OID_DOT11_SUPPORTED_UNICAST_ALGORITHM_PAIR:
        case OID_DOT11_SUPPORTED_MULTICAST_ALGORITHM_PAIR:
            return IwlQueryAuthCipherPairs(Request);

        case OID_DOT11_EXCLUDE_UNENCRYPTED:
        {
            BOOLEAN Exclude = Adapter->ExcludeUnencrypted;

            return IwlQueryBuffer(Request, &Exclude, sizeof(Exclude));
        }

        case OID_DOT11_ENABLED_AUTHENTICATION_ALGORITHM:
            return IwlQueryUlong(Request, (ULONG)Adapter->AuthAlgorithm);

        case OID_DOT11_ENABLED_UNICAST_CIPHER_ALGORITHM:
            return IwlQueryUlong(Request, (ULONG)Adapter->UnicastCipher);

        case OID_DOT11_ENABLED_MULTICAST_CIPHER_ALGORITHM:
            return IwlQueryUlong(Request, (ULONG)Adapter->MulticastCipher);

        case OID_DOT11_DESIRED_BSS_TYPE:
            return IwlQueryUlong(Request, (ULONG)Adapter->DesiredBssType);

        case OID_DOT11_ENUM_BSS_LIST:
        {
            ULONG Written;
            ULONG Needed;
            NDIS_STATUS Status;

            Status = IwlQueryBssList(Adapter,
                                     Request->DATA.QUERY_INFORMATION.InformationBuffer,
                                     Request->DATA.QUERY_INFORMATION.InformationBufferLength,
                                     &Written, &Needed);
            Request->DATA.QUERY_INFORMATION.BytesWritten = Written;
            Request->DATA.QUERY_INFORMATION.BytesNeeded = Needed;
            return Status;
        }

        default:
            return NDIS_STATUS_NOT_SUPPORTED;
    }
}

static
NDIS_STATUS
IwlOidQuery(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PNDIS_OID_REQUEST Request)
{
    switch (Request->DATA.QUERY_INFORMATION.Oid)
    {
        case OID_GEN_SUPPORTED_LIST:
            return IwlQueryBuffer(Request, IwlSupportedOids, IwlSupportedOidCount * sizeof(NDIS_OID));

        case OID_GEN_HARDWARE_STATUS:
            return IwlQueryUlong(Request, Adapter->HardwareReady ? NdisHardwareStatusReady : NdisHardwareStatusNotReady);

        case OID_GEN_MEDIA_SUPPORTED:
        case OID_GEN_MEDIA_IN_USE:
            return IwlQueryUlong(Request, NdisMediumNative802_11);

        case OID_GEN_PHYSICAL_MEDIUM:
            return IwlQueryUlong(Request, NdisPhysicalMediumNative802_11);

        case OID_GEN_MAXIMUM_FRAME_SIZE:
            return IwlQueryUlong(Request, IWL_MTU_SIZE);

        case OID_GEN_MAXIMUM_TOTAL_SIZE:
        case OID_GEN_TRANSMIT_BLOCK_SIZE:
        case OID_GEN_RECEIVE_BLOCK_SIZE:
        case OID_GEN_CURRENT_LOOKAHEAD:
        case OID_GEN_MAXIMUM_LOOKAHEAD:
            return IwlQueryUlong(Request, IWL_MAX_80211_FRAME);

        case OID_GEN_TRANSMIT_BUFFER_SPACE:
            return IwlQueryUlong(Request, IWL_MAX_80211_FRAME * IWL_TX_QUEUE_DEPTH);

        case OID_GEN_RECEIVE_BUFFER_SPACE:
            return IwlQueryUlong(Request, IWL_RX_BUFFER_SIZE * IWL_RX_QUEUE_SIZE);

        case OID_GEN_VENDOR_ID:
            return IwlQueryUlong(Request,
                                 ((ULONG)Adapter->PermanentAddress[0] << 16) |
                                 ((ULONG)Adapter->PermanentAddress[1] << 8) |
                                 Adapter->PermanentAddress[2]);

        case OID_GEN_VENDOR_DESCRIPTION:
        {
            static const CHAR Description[] = "Intel Wi-Fi 6 AX201 160MHz";

            return IwlQueryBuffer(Request, Description, sizeof(Description));
        }

        case OID_GEN_VENDOR_DRIVER_VERSION:
            return IwlQueryUlong(Request, 0x00010000);

        case OID_GEN_DRIVER_VERSION:
        {
            USHORT Version = (6 << 8) | 20;

            return IwlQueryBuffer(Request, &Version, sizeof(Version));
        }

        case OID_GEN_CURRENT_PACKET_FILTER:
            return IwlQueryUlong(Request, Adapter->PacketFilter);

        case OID_GEN_LINK_SPEED:
            return IwlQueryUlong(Request,
                                 Adapter->LinkState == IwlLinkAssociated ? (ULONG)(IwlLinkSpeed(Adapter) / 100) : 0);

        case OID_GEN_MEDIA_CONNECT_STATUS:
            return IwlQueryUlong(Request,
                                 Adapter->LinkState == IwlLinkAssociated ? NdisMediaStateConnected : NdisMediaStateDisconnected);

        case OID_GEN_MAXIMUM_SEND_PACKETS:
            return IwlQueryUlong(Request, IWL_TX_QUEUE_DEPTH);

        case OID_GEN_MAC_OPTIONS:
            return IwlQueryUlong(Request,
                                 NDIS_MAC_OPTION_COPY_LOOKAHEAD_DATA |
                                 NDIS_MAC_OPTION_TRANSFERS_NOT_PEND |
                                 NDIS_MAC_OPTION_NO_LOOPBACK);

        case OID_GEN_XMIT_OK:
            return IwlQueryCounter(Request, (ULONG)Adapter->TxOk);

        case OID_GEN_RCV_OK:
            return IwlQueryCounter(Request, (ULONG)Adapter->RxOk);

        case OID_GEN_XMIT_ERROR:
            return IwlQueryCounter(Request, (ULONG)Adapter->TxError);

        case OID_GEN_RCV_ERROR:
            return IwlQueryCounter(Request, (ULONG)Adapter->RxError);

        case OID_GEN_RCV_NO_BUFFER:
            return IwlQueryCounter(Request, 0);

        case OID_GEN_STATISTICS:
        {
            NDIS_STATISTICS_INFO Statistics;

            RtlZeroMemory(&Statistics, sizeof(Statistics));
            Statistics.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            Statistics.Header.Revision = NDIS_STATISTICS_INFO_REVISION_1;
            Statistics.Header.Size = NDIS_SIZEOF_STATISTICS_INFO_REVISION_1;
            Statistics.SupportedStatistics = NDIS_STATISTICS_FLAGS_VALID_DIRECTED_FRAMES_RCV |
                                             NDIS_STATISTICS_FLAGS_VALID_DIRECTED_FRAMES_XMIT |
                                             NDIS_STATISTICS_FLAGS_VALID_RCV_ERROR |
                                             NDIS_STATISTICS_FLAGS_VALID_XMIT_ERROR;
            Statistics.ifHCInUcastPkts = (ULONG)Adapter->RxOk;
            Statistics.ifInErrors = (ULONG)Adapter->RxError;
            Statistics.ifHCOutUcastPkts = (ULONG)Adapter->TxOk;
            Statistics.ifOutErrors = (ULONG)Adapter->TxError;
            return IwlQueryBuffer(Request, &Statistics, sizeof(Statistics));
        }

        case OID_PNP_QUERY_POWER:
            Request->DATA.QUERY_INFORMATION.BytesWritten = 0;
            return NDIS_STATUS_SUCCESS;

        default:
            return IwlDot11Query(Adapter, Request);
    }
}

static
NDIS_STATUS
IwlPendOid(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PNDIS_OID_REQUEST Request,
    _In_ IWL_OID_WORK Work,
    _In_opt_ PIWL_KEY_REQUEST KeyRequest)
{
    KIRQL OldIrql;

    ASSERT(Work != IwlOidWorkNone);

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    if (Adapter->Halting || Adapter->WorkerStop)
    {
        KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
        return NDIS_STATUS_ADAPTER_REMOVED;
    }
    if (Work == IwlOidWorkDisconnect &&
        Adapter->LinkState == IwlLinkIdle &&
        !Adapter->ConnectQueued &&
        Adapter->FwContexts == 0)
    {
        KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
        return NDIS_STATUS_INVALID_STATE;
    }
    if (Adapter->PendingOid != NULL)
    {
        KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
        return NDIS_STATUS_RESOURCES;
    }
    Adapter->PendingOid = Request;
    Adapter->PendingOidWork = Work;
    if (KeyRequest != NULL)
        Adapter->KeyRequest = *KeyRequest;
    if (Work == IwlOidWorkDisconnect || Work == IwlOidWorkReset)
        Adapter->ConnectQueued = FALSE;
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    KeSetEvent(&Adapter->WorkerEvent, IO_NETWORK_INCREMENT, FALSE);
    return NDIS_STATUS_PENDING;
}

static
BOOLEAN
IwlDecodeCcmpKey(
    _In_reads_bytes_(Length) const UCHAR *Encoded,
    _In_ ULONG Length,
    _Out_writes_bytes_(IWL_CCMP_KEY_LENGTH) PUCHAR Key)
{
    const DOT11_KEY_ALGO_CCMP UNALIGNED *Ccmp = (const DOT11_KEY_ALGO_CCMP UNALIGNED *)Encoded;

    if (Length < FIELD_OFFSET(DOT11_KEY_ALGO_CCMP, ucCCMPKey) + IWL_CCMP_KEY_LENGTH ||
        Ccmp->ulCCMPKeyLength != IWL_CCMP_KEY_LENGTH)
    {
        return FALSE;
    }

    RtlCopyMemory(Key, Ccmp->ucCCMPKey, IWL_CCMP_KEY_LENGTH);
    return TRUE;
}

static
NDIS_STATUS
IwlSetDefaultKey(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PNDIS_OID_REQUEST Request,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    PDOT11_CIPHER_DEFAULT_KEY_VALUE Value = Buffer;
    IWL_KEY_REQUEST KeyRequest;
    NDIS_STATUS Status;

    if (Length < FIELD_OFFSET(DOT11_CIPHER_DEFAULT_KEY_VALUE, ucKey))
    {
        Request->DATA.SET_INFORMATION.BytesNeeded = FIELD_OFFSET(DOT11_CIPHER_DEFAULT_KEY_VALUE, ucKey);
        return NDIS_STATUS_INVALID_LENGTH;
    }
    if (Length - FIELD_OFFSET(DOT11_CIPHER_DEFAULT_KEY_VALUE, ucKey) < Value->usKeyLength)
    {
        Request->DATA.SET_INFORMATION.BytesNeeded = FIELD_OFFSET(DOT11_CIPHER_DEFAULT_KEY_VALUE, ucKey) + Value->usKeyLength;
        return NDIS_STATUS_INVALID_LENGTH;
    }

    if (Value->AlgorithmId == DOT11_CIPHER_ALGO_BIP)
        return NDIS_STATUS_NOT_SUPPORTED;
    if (Value->uKeyIndex >= IWL_GROUP_KEY_SLOTS)
        return NDIS_STATUS_INVALID_DATA;

    RtlZeroMemory(&KeyRequest, sizeof(KeyRequest));
    KeyRequest.Group = TRUE;
    KeyRequest.KeyIndex = Value->uKeyIndex;
    KeyRequest.Delete = Value->bDelete != FALSE;

    if (!KeyRequest.Delete)
    {
        if (Value->AlgorithmId != DOT11_CIPHER_ALGO_CCMP ||
            !IwlDecodeCcmpKey(Value->ucKey, Value->usKeyLength, KeyRequest.Key))
        {
            return NDIS_STATUS_NOT_SUPPORTED;
        }
    }

    Status = IwlPendOid(Adapter, Request, IwlOidWorkKey, &KeyRequest);
    RtlSecureZeroMemory(&KeyRequest, sizeof(KeyRequest));
    return Status;
}

static
NDIS_STATUS
IwlSetKeyMappingKey(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PNDIS_OID_REQUEST Request,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    PDOT11_BYTE_ARRAY Array = Buffer;
    PDOT11_CIPHER_KEY_MAPPING_KEY_VALUE Value;
    IWL_KEY_REQUEST KeyRequest;
    NDIS_STATUS Status;

    if (Length < FIELD_OFFSET(DOT11_BYTE_ARRAY, ucBuffer))
    {
        Request->DATA.SET_INFORMATION.BytesNeeded = FIELD_OFFSET(DOT11_BYTE_ARRAY, ucBuffer);
        return NDIS_STATUS_INVALID_LENGTH;
    }
    if (Array->uNumOfBytes < FIELD_OFFSET(DOT11_CIPHER_KEY_MAPPING_KEY_VALUE, ucKey))
    {
        Request->DATA.SET_INFORMATION.BytesNeeded = FIELD_OFFSET(DOT11_BYTE_ARRAY, ucBuffer) +
                                                    FIELD_OFFSET(DOT11_CIPHER_KEY_MAPPING_KEY_VALUE, ucKey);
        return NDIS_STATUS_INVALID_LENGTH;
    }
    if (Length - FIELD_OFFSET(DOT11_BYTE_ARRAY, ucBuffer) < Array->uNumOfBytes)
    {
        Request->DATA.SET_INFORMATION.BytesNeeded = FIELD_OFFSET(DOT11_BYTE_ARRAY, ucBuffer) + Array->uNumOfBytes;
        return NDIS_STATUS_INVALID_LENGTH;
    }

    Value = (PDOT11_CIPHER_KEY_MAPPING_KEY_VALUE)Array->ucBuffer;
    if (Array->uNumOfBytes - FIELD_OFFSET(DOT11_CIPHER_KEY_MAPPING_KEY_VALUE, ucKey) < Value->usKeyLength)
    {
        Request->DATA.SET_INFORMATION.BytesNeeded = FIELD_OFFSET(DOT11_BYTE_ARRAY, ucBuffer) +
                                                    FIELD_OFFSET(DOT11_CIPHER_KEY_MAPPING_KEY_VALUE, ucKey) +
                                                    Value->usKeyLength;
        return NDIS_STATUS_INVALID_LENGTH;
    }

    RtlZeroMemory(&KeyRequest, sizeof(KeyRequest));
    KeyRequest.Group = FALSE;
    KeyRequest.KeyIndex = 0;
    KeyRequest.Delete = Value->bDelete != FALSE;

    if (!KeyRequest.Delete)
    {
        if (Value->AlgorithmId != DOT11_CIPHER_ALGO_CCMP ||
            !IwlDecodeCcmpKey(Value->ucKey, Value->usKeyLength, KeyRequest.Key))
        {
            return NDIS_STATUS_NOT_SUPPORTED;
        }
    }

    Status = IwlPendOid(Adapter, Request, IwlOidWorkKey, &KeyRequest);
    RtlSecureZeroMemory(&KeyRequest, sizeof(KeyRequest));
    return Status;
}

VOID
IwlCancelPendingOid(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PVOID RequestId)
{
    PNDIS_OID_REQUEST Request = NULL;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    if (Adapter->PendingOid != NULL && Adapter->PendingOid->RequestId == RequestId)
    {
        Request = Adapter->PendingOid;
        Adapter->PendingOid = NULL;
        Adapter->PendingOidWork = IwlOidWorkNone;
        RtlSecureZeroMemory(&Adapter->KeyRequest, sizeof(Adapter->KeyRequest));
    }
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    if (Request != NULL)
        NdisMOidRequestComplete(Adapter->MiniportAdapterHandle, Request, NDIS_STATUS_REQUEST_ABORTED);
}

VOID
IwlCompletePendingOid(
    _In_ PIWL_ADAPTER Adapter)
{
    PNDIS_OID_REQUEST Request;
    IWL_OID_WORK Work;
    IWL_KEY_REQUEST KeyRequest;
    NDIS_STATUS OidStatus = NDIS_STATUS_SUCCESS;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    Request = Adapter->PendingOid;
    Work = Adapter->PendingOidWork;
    KeyRequest = Adapter->KeyRequest;
    Adapter->PendingOid = NULL;
    Adapter->PendingOidWork = IwlOidWorkNone;
    RtlSecureZeroMemory(&Adapter->KeyRequest, sizeof(Adapter->KeyRequest));
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    if (Request == NULL)
        return;

    if (Adapter->Halting || Adapter->WorkerStop)
    {
        RtlSecureZeroMemory(&KeyRequest, sizeof(KeyRequest));
        NdisMOidRequestComplete(Adapter->MiniportAdapterHandle, Request, NDIS_STATUS_ADAPTER_REMOVED);
        return;
    }

    switch (Work)
    {
        case IwlOidWorkKey:
        {
            NTSTATUS Status = IwlCtxtSetKey(Adapter, &KeyRequest);

            RtlSecureZeroMemory(&KeyRequest, sizeof(KeyRequest));
            OidStatus = NT_SUCCESS(Status) ? NDIS_STATUS_SUCCESS : NDIS_STATUS_FAILURE;
            if (OidStatus == NDIS_STATUS_SUCCESS)
                Request->DATA.SET_INFORMATION.BytesRead = Request->DATA.SET_INFORMATION.InformationBufferLength;
            break;
        }

        case IwlOidWorkDisconnect:
            IwlMlmeLeave(Adapter, TRUE, DOT11_DISASSOC_REASON_OS);
            Request->DATA.SET_INFORMATION.BytesRead = Request->DATA.SET_INFORMATION.InformationBufferLength;
            break;

        case IwlOidWorkReset:
        {
            PDOT11_RESET_REQUEST ResetReq = Request->DATA.METHOD_INFORMATION.InformationBuffer;
            PDOT11_STATUS_INDICATION Confirm = Request->DATA.METHOD_INFORMATION.InformationBuffer;
            BOOLEAN SetDefaultMib = ResetReq->bSetDefaultMIB != FALSE;

            IwlMlmeLeave(Adapter, TRUE, DOT11_ASSOC_STATUS_DISASSOCIATED_BY_RESET);
            IwlFlushBssList(Adapter);

            KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
            RtlZeroMemory(&Adapter->DesiredSsid, sizeof(Adapter->DesiredSsid));
            Adapter->HaveDesiredBssid = FALSE;
            RtlZeroMemory(Adapter->DesiredBssid, sizeof(Adapter->DesiredBssid));
            if (SetDefaultMib)
            {
                Adapter->AuthAlgorithm = DOT11_AUTH_ALGO_80211_OPEN;
                Adapter->UnicastCipher = DOT11_CIPHER_ALGO_NONE;
                Adapter->MulticastCipher = DOT11_CIPHER_ALGO_NONE;
                Adapter->ExcludeUnencrypted = FALSE;
                Adapter->DesiredBssType = dot11_BSS_type_infrastructure;
            }
            KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

            Confirm->uStatusType = DOT11_STATUS_RESET_CONFIRM;
            Confirm->ndisStatus = NDIS_STATUS_SUCCESS;
            Request->DATA.METHOD_INFORMATION.BytesRead = sizeof(DOT11_RESET_REQUEST);
            Request->DATA.METHOD_INFORMATION.BytesWritten = sizeof(DOT11_STATUS_INDICATION);
            break;
        }

        default:
            OidStatus = NDIS_STATUS_FAILURE;
            break;
    }

    NdisMOidRequestComplete(Adapter->MiniportAdapterHandle, Request, OidStatus);
}

static
NDIS_STATUS
IwlSetScanRequest(
    _In_ PIWL_ADAPTER Adapter,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG BytesNeeded)
{
    PDOT11_SCAN_REQUEST_V2 Scan = Buffer;
    ULONG Payload;
    PDOT11_SSID Ssid = NULL;
    KIRQL OldIrql;
    BOOLEAN Busy;

    *BytesNeeded = 0;
    if (Length < FIELD_OFFSET(DOT11_SCAN_REQUEST_V2, ucBuffer))
    {
        *BytesNeeded = FIELD_OFFSET(DOT11_SCAN_REQUEST_V2, ucBuffer);
        return NDIS_STATUS_INVALID_LENGTH;
    }
    if (!Adapter->RadioOn)
        return NDIS_STATUS_DOT11_POWER_STATE_INVALID;

    Payload = Length - FIELD_OFFSET(DOT11_SCAN_REQUEST_V2, ucBuffer);
    if (Scan->uNumOfdot11SSIDs != 0)
    {
        if (Scan->udot11SSIDsOffset > Payload || Payload - Scan->udot11SSIDsOffset < sizeof(DOT11_SSID))
            return NDIS_STATUS_INVALID_DATA;
        Ssid = (PDOT11_SSID)(Scan->ucBuffer + Scan->udot11SSIDsOffset);
        if (Ssid->uSSIDLength > DOT11_SSID_MAX_LENGTH)
            return NDIS_STATUS_INVALID_DATA;
    }

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    Busy = Adapter->ScanQueued || Adapter->ScanInProgress;
    if (!Busy)
    {
        RtlZeroMemory(&Adapter->ScanSsid, sizeof(Adapter->ScanSsid));
        if (Ssid != NULL)
            Adapter->ScanSsid = *Ssid;
        Adapter->ScanForcePassive = Scan->dot11ScanType == dot11_scan_type_passive;
    }
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    if (Busy)
        return NDIS_STATUS_DOT11_MEDIA_IN_USE;

    IwlQueueWork(Adapter, TRUE, FALSE);
    return NDIS_STATUS_SUCCESS;
}

static
NDIS_STATUS
IwlDot11Set(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PNDIS_OID_REQUEST Request)
{
    PVOID Buffer = Request->DATA.SET_INFORMATION.InformationBuffer;
    ULONG Length = Request->DATA.SET_INFORMATION.InformationBufferLength;
    ULONG BytesNeeded = 0;
    NDIS_STATUS Status = NDIS_STATUS_SUCCESS;
    KIRQL OldIrql;

    switch (Request->DATA.SET_INFORMATION.Oid)
    {
        case OID_DOT11_CURRENT_PHY_TYPE:
            if (Length < sizeof(ULONG))
            {
                Request->DATA.SET_INFORMATION.BytesNeeded = sizeof(ULONG);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            Adapter->CurrentPhyType = (DOT11_PHY_TYPE)*(PULONG)Buffer;
            break;

        case OID_DOT11_CURRENT_PACKET_FILTER:
            if (Length < sizeof(ULONG))
            {
                Request->DATA.SET_INFORMATION.BytesNeeded = sizeof(ULONG);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            Adapter->PacketFilter = *(PULONG)Buffer;
            break;

        case OID_DOT11_CURRENT_OPERATION_MODE:
            if (Length < sizeof(DOT11_CURRENT_OPERATION_MODE))
            {
                Request->DATA.SET_INFORMATION.BytesNeeded = sizeof(DOT11_CURRENT_OPERATION_MODE);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            if (((PDOT11_CURRENT_OPERATION_MODE)Buffer)->uCurrentOpMode != DOT11_OPERATION_MODE_EXTENSIBLE_STATION)
                return NDIS_STATUS_INVALID_DATA;
            Adapter->OperationMode = DOT11_OPERATION_MODE_EXTENSIBLE_STATION;
            break;

        case OID_DOT11_NIC_POWER_STATE:
            if (Length < sizeof(BOOLEAN))
            {
                Request->DATA.SET_INFORMATION.BytesNeeded = sizeof(BOOLEAN);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            /* TODO: turn the radio off in the firmware when the NIC power state is cleared */
            Adapter->RadioOn = *(PBOOLEAN)Buffer != FALSE;
            if (!Adapter->RadioOn)
            {
                KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
                Adapter->ConnectQueued = FALSE;
                Adapter->DisconnectQueued = TRUE;
                KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
                KeSetEvent(&Adapter->WorkerEvent, IO_NETWORK_INCREMENT, FALSE);
            }
            break;

        case OID_DOT11_RTS_THRESHOLD:
            if (Length < sizeof(ULONG))
            {
                Request->DATA.SET_INFORMATION.BytesNeeded = sizeof(ULONG);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            Adapter->RtsThreshold = *(PULONG)Buffer;
            break;

        case OID_DOT11_FRAGMENTATION_THRESHOLD:
            if (Length < sizeof(ULONG))
            {
                Request->DATA.SET_INFORMATION.BytesNeeded = sizeof(ULONG);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            Adapter->FragmentationThreshold = *(PULONG)Buffer;
            break;

        case OID_DOT11_AUTO_CONFIG_ENABLED:
            if (Length < sizeof(ULONG))
            {
                Request->DATA.SET_INFORMATION.BytesNeeded = sizeof(ULONG);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            Adapter->AutoConfigEnabled = *(PULONG)Buffer != 0;
            break;

        case OID_DOT11_FLUSH_BSS_LIST:
            IwlFlushBssList(Adapter);
            break;

        case OID_DOT11_BEACON_PERIOD:
        case OID_DOT11_CURRENT_CHANNEL_NUMBER:
        case OID_DOT11_OPERATIONAL_RATE_SET:
            break;

        case OID_DOT11_EXCLUDE_UNENCRYPTED:
            if (Length < sizeof(BOOLEAN))
            {
                Request->DATA.SET_INFORMATION.BytesNeeded = sizeof(BOOLEAN);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
            Adapter->ExcludeUnencrypted = *(PBOOLEAN)Buffer != FALSE;
            KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
            break;

        case OID_DOT11_PRIVACY_EXEMPTION_LIST:
            if (Length < FIELD_OFFSET(DOT11_PRIVACY_EXEMPTION_LIST, PrivacyExemptionEntries))
            {
                Request->DATA.SET_INFORMATION.BytesNeeded = FIELD_OFFSET(DOT11_PRIVACY_EXEMPTION_LIST, PrivacyExemptionEntries);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            break;

        case OID_DOT11_ENABLED_AUTHENTICATION_ALGORITHM:
        {
            PDOT11_AUTH_ALGORITHM_LIST List = Buffer;
            DOT11_AUTH_ALGORITHM Algo;

            if (Length < FIELD_OFFSET(DOT11_AUTH_ALGORITHM_LIST, AlgorithmIds) + sizeof(DOT11_AUTH_ALGORITHM) ||
                List->uNumOfEntries < 1)
            {
                Request->DATA.SET_INFORMATION.BytesNeeded = FIELD_OFFSET(DOT11_AUTH_ALGORITHM_LIST, AlgorithmIds) +
                                                            sizeof(DOT11_AUTH_ALGORITHM);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            Algo = List->AlgorithmIds[0];
            if (Algo != DOT11_AUTH_ALGO_80211_OPEN &&
                Algo != DOT11_AUTH_ALGO_RSNA_PSK &&
                Algo != DOT11_AUTH_ALGO_RSNA)
            {
                return NDIS_STATUS_NOT_SUPPORTED;
            }
            KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
            Adapter->AuthAlgorithm = Algo;
            KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
            break;
        }

        case OID_DOT11_ENABLED_UNICAST_CIPHER_ALGORITHM:
        case OID_DOT11_ENABLED_MULTICAST_CIPHER_ALGORITHM:
        {
            PDOT11_CIPHER_ALGORITHM_LIST List = Buffer;
            DOT11_CIPHER_ALGORITHM Cipher;

            if (Length < FIELD_OFFSET(DOT11_CIPHER_ALGORITHM_LIST, AlgorithmIds) + sizeof(DOT11_CIPHER_ALGORITHM) ||
                List->uNumOfEntries < 1)
            {
                Request->DATA.SET_INFORMATION.BytesNeeded = FIELD_OFFSET(DOT11_CIPHER_ALGORITHM_LIST, AlgorithmIds) +
                                                            sizeof(DOT11_CIPHER_ALGORITHM);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            Cipher = List->AlgorithmIds[0];
            if (Cipher != DOT11_CIPHER_ALGO_NONE && Cipher != DOT11_CIPHER_ALGO_CCMP)
                return NDIS_STATUS_NOT_SUPPORTED;
            KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
            if (Request->DATA.SET_INFORMATION.Oid == OID_DOT11_ENABLED_UNICAST_CIPHER_ALGORITHM)
                Adapter->UnicastCipher = Cipher;
            else
                Adapter->MulticastCipher = Cipher;
            KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
            break;
        }

        case OID_DOT11_DESIRED_BSS_TYPE:
            if (Length < sizeof(ULONG))
            {
                Request->DATA.SET_INFORMATION.BytesNeeded = sizeof(ULONG);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            if (*(PULONG)Buffer != dot11_BSS_type_infrastructure && *(PULONG)Buffer != dot11_BSS_type_any)
                return NDIS_STATUS_NOT_SUPPORTED;
            Adapter->DesiredBssType = (DOT11_BSS_TYPE)*(PULONG)Buffer;
            break;

        case OID_DOT11_DESIRED_SSID_LIST:
        {
            PDOT11_SSID_LIST List = Buffer;

            if (Length < FIELD_OFFSET(DOT11_SSID_LIST, SSIDs))
            {
                Request->DATA.SET_INFORMATION.BytesNeeded = FIELD_OFFSET(DOT11_SSID_LIST, SSIDs);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            if (List->uNumOfEntries >= 1)
            {
                if (Length < FIELD_OFFSET(DOT11_SSID_LIST, SSIDs) + sizeof(DOT11_SSID))
                {
                    Request->DATA.SET_INFORMATION.BytesNeeded = FIELD_OFFSET(DOT11_SSID_LIST, SSIDs) + sizeof(DOT11_SSID);
                    return NDIS_STATUS_INVALID_LENGTH;
                }
                if (List->SSIDs[0].uSSIDLength > DOT11_SSID_MAX_LENGTH)
                    return NDIS_STATUS_INVALID_DATA;
            }
            KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
            RtlZeroMemory(&Adapter->DesiredSsid, sizeof(Adapter->DesiredSsid));
            if (List->uNumOfEntries >= 1)
                Adapter->DesiredSsid = List->SSIDs[0];
            KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
            break;
        }

        case OID_DOT11_DESIRED_BSSID_LIST:
        {
            static const UCHAR Broadcast[IWL_ADDRESS_LENGTH] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
            PDOT11_BSSID_LIST List = Buffer;

            if (Length < FIELD_OFFSET(DOT11_BSSID_LIST, BSSIDs))
            {
                Request->DATA.SET_INFORMATION.BytesNeeded = FIELD_OFFSET(DOT11_BSSID_LIST, BSSIDs);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            if (List->uNumOfEntries >= 1 &&
                Length < FIELD_OFFSET(DOT11_BSSID_LIST, BSSIDs) + sizeof(DOT11_MAC_ADDRESS))
            {
                Request->DATA.SET_INFORMATION.BytesNeeded = FIELD_OFFSET(DOT11_BSSID_LIST, BSSIDs) + sizeof(DOT11_MAC_ADDRESS);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
            if (List->uNumOfEntries >= 1 &&
                !RtlEqualMemory(List->BSSIDs[0], Broadcast, IWL_ADDRESS_LENGTH))
            {
                RtlCopyMemory(Adapter->DesiredBssid, List->BSSIDs[0], IWL_ADDRESS_LENGTH);
                Adapter->HaveDesiredBssid = TRUE;
            }
            else
            {
                Adapter->HaveDesiredBssid = FALSE;
                RtlZeroMemory(Adapter->DesiredBssid, sizeof(Adapter->DesiredBssid));
            }
            KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
            break;
        }

        case OID_DOT11_SCAN_REQUEST:
            Status = IwlSetScanRequest(Adapter, Buffer, Length, &BytesNeeded);
            if (Status == NDIS_STATUS_INVALID_LENGTH)
                Request->DATA.SET_INFORMATION.BytesNeeded = BytesNeeded;
            break;

        case OID_DOT11_CONNECT_REQUEST:
            if (!Adapter->RadioOn)
                return NDIS_STATUS_DOT11_POWER_STATE_INVALID;
            IwlQueueWork(Adapter, FALSE, TRUE);
            break;

        case OID_DOT11_DISCONNECT_REQUEST:
            return IwlPendOid(Adapter, Request, IwlOidWorkDisconnect, NULL);

        case OID_DOT11_CIPHER_DEFAULT_KEY_ID:
            if (Length < sizeof(ULONG))
            {
                Request->DATA.SET_INFORMATION.BytesNeeded = sizeof(ULONG);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            if (*(PULONG)Buffer >= IWL_GROUP_KEY_SLOTS)
                return NDIS_STATUS_INVALID_DATA;
            break;

        case OID_DOT11_CIPHER_DEFAULT_KEY:
            return IwlSetDefaultKey(Adapter, Request, Buffer, Length);

        case OID_DOT11_CIPHER_KEY_MAPPING_KEY:
            return IwlSetKeyMappingKey(Adapter, Request, Buffer, Length);

        default:
            return NDIS_STATUS_NOT_SUPPORTED;
    }

    if (Status == NDIS_STATUS_SUCCESS)
        Request->DATA.SET_INFORMATION.BytesRead = Length;
    return Status;
}

static
NDIS_STATUS
IwlOidSet(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PNDIS_OID_REQUEST Request)
{
    PVOID Buffer = Request->DATA.SET_INFORMATION.InformationBuffer;
    ULONG Length = Request->DATA.SET_INFORMATION.InformationBufferLength;

    switch (Request->DATA.SET_INFORMATION.Oid)
    {
        case OID_GEN_CURRENT_PACKET_FILTER:
        case OID_GEN_CURRENT_LOOKAHEAD:
            if (Length < sizeof(ULONG))
            {
                Request->DATA.SET_INFORMATION.BytesNeeded = sizeof(ULONG);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            if (Request->DATA.SET_INFORMATION.Oid == OID_GEN_CURRENT_PACKET_FILTER)
                Adapter->PacketFilter = *(PULONG)Buffer;
            Request->DATA.SET_INFORMATION.BytesRead = sizeof(ULONG);
            return NDIS_STATUS_SUCCESS;

        case OID_GEN_NETWORK_LAYER_ADDRESSES:
        case OID_PNP_SET_POWER:
            Request->DATA.SET_INFORMATION.BytesRead = Length;
            return NDIS_STATUS_SUCCESS;

        default:
            return IwlDot11Set(Adapter, Request);
    }
}

static
NDIS_STATUS
IwlOidMethod(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PNDIS_OID_REQUEST Request)
{
    switch (Request->DATA.METHOD_INFORMATION.Oid)
    {
        case OID_DOT11_ENUM_BSS_LIST:
        {
            ULONG Written;
            ULONG Needed;
            NDIS_STATUS Status;

            Status = IwlQueryBssList(Adapter,
                                     Request->DATA.METHOD_INFORMATION.InformationBuffer,
                                     Request->DATA.METHOD_INFORMATION.OutputBufferLength,
                                     &Written, &Needed);
            Request->DATA.METHOD_INFORMATION.BytesWritten = Written;
            Request->DATA.METHOD_INFORMATION.BytesNeeded = Needed;
            return Status;
        }

        case OID_DOT11_SCAN_REQUEST:
        {
            ULONG Needed;
            NDIS_STATUS Status;

            Request->DATA.METHOD_INFORMATION.BytesWritten = 0;
            Status = IwlSetScanRequest(Adapter,
                                       Request->DATA.METHOD_INFORMATION.InformationBuffer,
                                       Request->DATA.METHOD_INFORMATION.InputBufferLength,
                                       &Needed);
            if (Status == NDIS_STATUS_SUCCESS)
                Request->DATA.METHOD_INFORMATION.BytesRead = Request->DATA.METHOD_INFORMATION.InputBufferLength;
            else if (Status == NDIS_STATUS_INVALID_LENGTH)
                Request->DATA.METHOD_INFORMATION.BytesNeeded = Needed;
            return Status;
        }

        case OID_DOT11_RESET_REQUEST:
            if (Request->DATA.METHOD_INFORMATION.InputBufferLength < sizeof(DOT11_RESET_REQUEST))
            {
                Request->DATA.METHOD_INFORMATION.BytesNeeded = sizeof(DOT11_RESET_REQUEST);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            if (Request->DATA.METHOD_INFORMATION.OutputBufferLength < sizeof(DOT11_STATUS_INDICATION))
            {
                Request->DATA.METHOD_INFORMATION.BytesNeeded = sizeof(DOT11_STATUS_INDICATION);
                return NDIS_STATUS_BUFFER_TOO_SHORT;
            }
            return IwlPendOid(Adapter, Request, IwlOidWorkReset, NULL);

        default:
            return NDIS_STATUS_NOT_SUPPORTED;
    }
}

NDIS_STATUS
NTAPI
IwlMiniportOidRequest(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_OID_REQUEST OidRequest)
{
    PIWL_ADAPTER Adapter = MiniportAdapterContext;

    switch (OidRequest->RequestType)
    {
        case NdisRequestQueryInformation:
        case NdisRequestQueryStatistics:
            return IwlOidQuery(Adapter, OidRequest);

        case NdisRequestSetInformation:
            return IwlOidSet(Adapter, OidRequest);

        case NdisRequestMethod:
            return IwlOidMethod(Adapter, OidRequest);

        default:
            return NDIS_STATUS_NOT_SUPPORTED;
    }
}
