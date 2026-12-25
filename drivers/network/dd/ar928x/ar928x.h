/*
 * PROJECT:     LiberNT Atheros AR928X PCIe Native 802.11 Miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Driver definitions for the AR9280/AR9281 PCIe wireless adapters
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 *              Copyright 2026 LiberNT
 */

#pragma once

#include <ntddk.h>
#include <ndis.h>
#include <windot11.h>
#include <nwifi_sae.h>
#include <rsna_ccmp.h>

#include "athnhw.h"

#define ATHN_TAG                        'N82A'

#define ATHN_ADDRESS_LENGTH             6
#define ATHN_MTU_SIZE                   1500
#define ATHN_MAX_80211_FRAME            2346
#define ATHN_MAX_BSS                    48
#define ATHN_MAX_IE_BYTES               768
#define ATHN_HELD_RX_MAX                8
#define ATHN_LINK_SPEED_BPS             54000000ULL
#define ATHN_SCAN_DWELL_MS              120
#define ATHN_AUTH_TIMEOUT_MS            300
#define ATHN_ASSOC_TIMEOUT_MS           300
#define ATHN_MLME_RETRIES               3
#define ATHN_ASSOC_COMEBACK_MAX         8
#define ATHN_JOIN_ATTEMPTS              2
#define ATHN_SA_QUERY_MAX_TIMEOUT_MS    1024
#define ATHN_SAE_TIMEOUT_MS             500
#define ATHN_SAE_PARAMS_TIMEOUT_MS      3000
#define ATHN_SAE_ROUNDS                 8
#define ATHN_BEACON_LOSS_MS             8000
#define ATHN_CRC_LENGTH                 4
#define ATHN_REPLAY_COUNTERS            17
#define ATHN_MAX_PRIVACY_EXEMPTIONS     16

#define ATHN_CIPHER_NONE                0
#define ATHN_CIPHER_WEP64               1
#define ATHN_CIPHER_WEP128              2
#define ATHN_CIPHER_TKIP                3
#define ATHN_CIPHER_AES                 4

#define DOT11_FC0_TYPE_MASK             0x0c
#define DOT11_FC0_TYPE_MGMT             0x00
#define DOT11_FC0_TYPE_CTRL             0x04
#define DOT11_FC0_TYPE_DATA             0x08
#define DOT11_FC0_SUBTYPE_MASK          0xf0
#define DOT11_SUBTYPE_ASSOC_REQ         0x00
#define DOT11_SUBTYPE_ASSOC_RESP        0x10
#define DOT11_SUBTYPE_PROBE_REQ         0x40
#define DOT11_SUBTYPE_PROBE_RESP        0x50
#define DOT11_SUBTYPE_BEACON            0x80
#define DOT11_SUBTYPE_DISASSOC          0xa0
#define DOT11_SUBTYPE_AUTH              0xb0
#define DOT11_SUBTYPE_DEAUTH            0xc0
#define DOT11_SUBTYPE_ACTION            0xd0
#define DOT11_FC1_TODS                  0x01
#define DOT11_FC1_FROMDS                0x02
#define DOT11_FC1_MORE_FRAG             0x04
#define DOT11_FC1_PROTECTED             0x40
#define DOT11_HEADER_LENGTH             24
#define DOT11_QOS_SUBTYPE               0x80
#define DOT11_QOS_AMSDU_PRESENT         0x80
#define DOT11_QOS_TID_MASK              0x0f
#define DOT11_FRAGMENT_NUMBER_MASK      0x0f
#define DOT11_ACK_LENGTH                14

#define DOT11_IE_SSID                   0
#define DOT11_IE_RATES                  1
#define DOT11_IE_DS_PARAMS              3
#define DOT11_IE_RSN                    48
#define DOT11_IE_TIMEOUT_INTERVAL       56
#define DOT11_IE_EXT_RATES              50
#define DOT11_IE_VENDOR                 221

typedef struct _ATHN_BSS
{
    UCHAR Bssid[ATHN_ADDRESS_LENGTH];
    UCHAR Ssid[DOT11_SSID_MAX_LENGTH];
    ULONG SsidLength;
    ULONG Channel;
    LONG Rssi;
    USHORT Capability;
    USHORT BeaconPeriod;
    ULONGLONG Timestamp;
    ULONGLONG LastSeen;
    ULONG IeLength;
    UCHAR Ies[ATHN_MAX_IE_BYTES];
} ATHN_BSS, *PATHN_BSS;

typedef enum _ATHN_LINK_STATE
{
    AthnLinkIdle,
    AthnLinkAuthenticating,
    AthnLinkAssociating,
    AthnLinkAssociated
} ATHN_LINK_STATE;

typedef enum _ATHN_COMMAND
{
    AthnCommandNone,
    AthnCommandScan,
    AthnCommandConnect,
    AthnCommandDisconnect,
    AthnCommandReset
} ATHN_COMMAND;

typedef struct _ATHN_TX_SLOT
{
    PNET_BUFFER_LIST Nbl;
    BOOLEAN InUse;
} ATHN_TX_SLOT, *PATHN_TX_SLOT;

typedef struct _ATHN_ADAPTER
{
    NDIS_HANDLE MiniportAdapterHandle;
    NDIS_HANDLE InterruptHandle;
    NDIS_HANDLE DmaHandle;
    PUCHAR Registers;
    NDIS_PHYSICAL_ADDRESS RegistersAddress;
    ULONG RegistersLength;

    KMUTEX HardwareLock;
    PKTHREAD HardwareOwner;
    NDIS_SPIN_LOCK Lock;
    NDIS_SPIN_LOCK TxLock;

    ULONG MacVersion;
    ULONG MacRevision;
    ULONG Flags;
    ULONG EepromRevision;
    struct ar5416_eeprom Eeprom;
    UCHAR TxChainMask;
    UCHAR RxChainMask;
    UCHAR TxChains;
    UCHAR RxChains;
    ULONG Workaround;
    ULONG RfSilentPin;
    const struct athn_ini* Ini;
    const struct athn_serdes* Serdes;
    const struct athn_gain* RxGain;
    const struct athn_gain* TxGain;
    SHORT CcaMin2G;
    SHORT CcaMax2G;
    SHORT CcaMin5G;
    SHORT CcaMax5G;
    CHAR TxGainTable[AR9280_TX_GAIN_TABLE_SIZE];
    CHAR Pdadc;
    CHAR TempCompensation;
    ULONG InterruptMask;
    ULONG SyncInterruptMask;

    UCHAR SupportedCalibrations;
    UCHAR PendingCalibrations;
    struct athn_calib Calibration;
    struct
    {
        SHORT Nf[AR_MAX_CHAINS];
        SHORT NfExt[AR_MAX_CHAINS];
    } NfHistory[ATHN_NF_CAL_HIST_MAX];
    ULONG NfHistoryCurrent;
    ULONG NfHistoryValid;
    SHORT NfPrivate[AR_MAX_CHAINS];
    SHORT NfExtPrivate[AR_MAX_CHAINS];
    BOOLEAN NfCalibrationPending;
    ULONGLONG NfCalibrationTime;
    ULONGLONG IqCalibrationTime;
    ULONGLONG OlpcTime;

    struct ar_tx_desc* TxDescriptors;
    NDIS_PHYSICAL_ADDRESS TxDescriptorsAddress;
    PUCHAR TxBufferVa[ATHN_NTXBUFS];
    NDIS_PHYSICAL_ADDRESS TxBufferPa[ATHN_NTXBUFS];
    ATHN_TX_SLOT Tx[ATHN_NTXBUFS];
    ULONG TxHead;
    ULONG TxQueued;
    BOOLEAN TxStopped;
    struct ar_rx_desc* RxDescriptors;
    NDIS_PHYSICAL_ADDRESS RxDescriptorsAddress;
    PUCHAR RxBufferVa[ATHN_NRXBUFS];
    NDIS_PHYSICAL_ADDRESS RxBufferPa[ATHN_NRXBUFS];
    ULONG RxHead;
    ULONG RxTail;

    UCHAR PermanentAddress[ATHN_ADDRESS_LENGTH];
    UCHAR CurrentAddress[ATHN_ADDRESS_LENGTH];
    ULONG CurrentChannel;
    BOOLEAN DualBand;
    BOOLEAN HardwareReady;
    volatile BOOLEAN InterruptsEnabled;

    PETHREAD WorkerThread;
    KEVENT WorkerEvent;
    KEVENT WorkerStopped;
    BOOLEAN WorkerStop;
    BOOLEAN ScanQueued;
    BOOLEAN ConnectQueued;
    BOOLEAN DisconnectQueued;
    DOT11_SSID ScanSsid;

    ATHN_BSS Bss[ATHN_MAX_BSS];
    ULONG BssCount;
    BOOLEAN Scanning;
    PNDIS_OID_REQUEST PendingScanOid;

    ULONG OperationMode;
    DOT11_PHY_TYPE CurrentPhyType;
    ULONG PacketFilter;
    BOOLEAN RadioOn;
    BOOLEAN AutoConfigEnabled;
    ULONG RtsThreshold;
    ULONG FragmentationThreshold;
    DOT11_SSID DesiredSsid;
    BOOLEAN HaveDesiredSsid;
    UCHAR DesiredBssid[ATHN_ADDRESS_LENGTH];
    BOOLEAN HaveDesiredBssid;
    DOT11_BSS_TYPE DesiredBssType;
    DOT11_AUTH_ALGORITHM AuthAlgorithm;
    DOT11_CIPHER_ALGORITHM UnicastCipher;
    DOT11_CIPHER_ALGORITHM MulticastCipher;

    ATHN_LINK_STATE LinkState;
    UCHAR ConnectedBssid[ATHN_ADDRESS_LENGTH];
    ULONG ConnectedChannel;
    USHORT AssociationId;
    USHORT SequenceNumber;
    LONG ConnectedRssi;
    ULONGLONG LastBeaconTime;
    KEVENT MlmeEvent;
    KEVENT SaeEvent;
    BOOLEAN SaeParamsValid;
    NWIFI_SAE_PARAMS SaeParams;
    USHORT SaeSequence;
    BOOLEAN SaeH2e;
    ULONG SaeFrameLength;
    UCHAR SaeFrame[NWIFI_SAE_MAX_FRAME];
    UCHAR MlmeExpect;
    USHORT MlmeStatus;
    USHORT MlmeAid;
    ULONG AssocRequestIeLength;
    UCHAR AssocRequestIes[ATHN_MAX_IE_BYTES];
    ULONG AssocResponseIeLength;
    UCHAR AssocResponseIes[ATHN_MAX_IE_BYTES];
    UCHAR SupportedRates[16];
    ULONG SupportedRateCount;
    BOOLEAN PairwiseKeyInstalled;
    BOOLEAN PmfActive;
    BOOLEAN SoftwareCrypto;
    BOOLEAN MgmtKeyValid;
    BOOLEAN ExcludeUnencrypted;
    ULONG PrivacyExemptionCount;
    DOT11_PRIVACY_EXEMPTION PrivacyExemptions[ATHN_MAX_PRIVACY_EXEMPTIONS];
    ULONGLONG DataRxPn[ATHN_REPLAY_COUNTERS];
    BOOLEAN GroupKeyValid[4];
    UCHAR GroupKey[4][16];
    ULONGLONG GroupRxPn[4][ATHN_REPLAY_COUNTERS];
    UCHAR MgmtTk[16];
    ULONGLONG MgmtTxPn;
    ULONGLONG MgmtRxPn;
    BOOLEAN SaQueryPending;
    USHORT SaQueryId;
    ULONGLONG SaQueryDeadline;
    BOOLEAN IgtkValid;
    USHORT IgtkKeyId;
    UCHAR Igtk[16];
    ULONGLONG IgtkRxIpn;

    NDIS_HANDLE RxNblPool;
    LONG TxPending;
    PNET_BUFFER_LIST TxQueueHead;
    PNET_BUFFER_LIST TxQueueTail;
    BOOLEAN Halting;
    BOOLEAN Paused;
    BOOLEAN DataPathRunning;
    LONG RxIndicated;
    BOOLEAN HoldRx;
    PNET_BUFFER_LIST HeldRxHead;
    PNET_BUFFER_LIST HeldRxTail;
    ULONG HeldRxCount;

    ULONG64 TxOk;
    ULONG64 TxError;
    ULONG64 TxBytes;
    ULONG64 RxOk;
    ULONG64 RxError;
    ULONG64 RxBytes;
} ATHN_ADAPTER, *PATHN_ADAPTER;

FORCEINLINE
ULONG
AthnRead(
    _In_ PATHN_ADAPTER Adapter,
    _In_ ULONG Offset)
{
    ASSERT(Offset + sizeof(ULONG) <= Adapter->RegistersLength);
    return READ_REGISTER_ULONG((PULONG)(Adapter->Registers + Offset));
}

FORCEINLINE
VOID
AthnWrite(
    _In_ PATHN_ADAPTER Adapter,
    _In_ ULONG Offset,
    _In_ ULONG Value)
{
    ASSERT(Offset + sizeof(ULONG) <= Adapter->RegistersLength);
    WRITE_REGISTER_ULONG((PULONG)(Adapter->Registers + Offset), Value);
}

#define AR_READ(sc, reg)                AthnRead((sc), (reg))
#define AR_WRITE(sc, reg, val)          AthnWrite((sc), (reg), (val))
#define AR_WRITE_BARRIER(sc)            KeMemoryBarrier()
#define AR_SETBITS(sc, reg, mask)       AR_WRITE(sc, reg, AR_READ(sc, reg) | (mask))
#define AR_CLRBITS(sc, reg, mask)       AR_WRITE(sc, reg, AR_READ(sc, reg) & ~(mask))
#define MS(val, field)                  (((ULONG)(val) & field##_M) >> field##_S)
#define SM(field, val)                  (((ULONG)(val) << field##_S) & field##_M)
#define RW(var, field, val)             (((var) & ~field##_M) | SM(field, val))

PVOID AthnAllocate(_In_ SIZE_T Size);
VOID AthnFree(_In_opt_ PVOID Buffer);
VOID AthnSleep(_In_ ULONG Milliseconds);
VOID AthnWakeWorker(_In_ PATHN_ADAPTER Adapter);

NTSTATUS AthnHardwareAttach(_In_ PATHN_ADAPTER Adapter);
NTSTATUS AthnHardwareInitialize(_In_ PATHN_ADAPTER Adapter);
VOID AthnHardwareShutdown(_In_ PATHN_ADAPTER Adapter);
VOID AthnHardwareCalibrate(_In_ PATHN_ADAPTER Adapter);
VOID AthnSetChannel(_In_ PATHN_ADAPTER Adapter, _In_ ULONG Channel);
VOID AthnSetBssid(_In_ PATHN_ADAPTER Adapter, _In_reads_bytes_opt_(ATHN_ADDRESS_LENGTH) const UCHAR* Bssid);
VOID AthnSetAssociated(_In_ PATHN_ADAPTER Adapter, _In_ BOOLEAN Associated, _In_ USHORT BeaconInterval);
NTSTATUS AthnInstallKey(_In_ PATHN_ADAPTER Adapter, _In_ BOOLEAN Pairwise, _In_ ULONG KeyIndex, _In_ ULONG Cipher, _In_reads_bytes_(KeyLength) const UCHAR* Key, _In_ ULONG KeyLength, _In_reads_bytes_opt_(ATHN_ADDRESS_LENGTH) const UCHAR* Peer);
VOID AthnRemoveKeys(_In_ PATHN_ADAPTER Adapter);
VOID AthnEnableInterrupts(_In_ PATHN_ADAPTER Adapter);
VOID AthnDisableInterrupts(_In_ PATHN_ADAPTER Adapter);
BOOLEAN AthnInterruptPending(_In_ PATHN_ADAPTER Adapter, _Out_ PULONG Cause, _Out_ PULONG SyncCause);
VOID AthnIncreaseTxTriggerLevel(_In_ PATHN_ADAPTER Adapter);
VOID AthnStopTxDma(_In_ PATHN_ADAPTER Adapter);
NTSTATUS AthnStopRxDma(_In_ PATHN_ADAPTER Adapter);
VOID AthnSetupTxDescriptor(_In_ PATHN_ADAPTER Adapter, _Out_ struct ar_tx_desc* Descriptor, _In_ ULONG BufferAddress, _In_reads_bytes_(Length) const UCHAR* Frame, _In_ ULONG Length, _In_ BOOLEAN Management);
VOID AthnStartTxQueue(_In_ PATHN_ADAPTER Adapter, _In_opt_ struct ar_tx_desc* Previous, _In_ ULONG DescriptorAddress);
VOID AthnStartRxQueue(_In_ PATHN_ADAPTER Adapter, _In_ ULONG DescriptorAddress);
VOID AthnKickRx(_In_ PATHN_ADAPTER Adapter);

NDIS_STATUS AthnPciInitialize(_In_ PATHN_ADAPTER Adapter, _In_ PNDIS_MINIPORT_INIT_PARAMETERS InitParameters);
VOID AthnPciCleanup(_In_ PATHN_ADAPTER Adapter);
VOID AthnRxEnable(_In_ PATHN_ADAPTER Adapter);
VOID AthnDmaQuiesce(_In_ PATHN_ADAPTER Adapter);
VOID AthnDmaResume(_In_ PATHN_ADAPTER Adapter, _In_ BOOLEAN Running);
VOID AthnTxReclaimAll(_In_ PATHN_ADAPTER Adapter);
VOID AthnRxInterrupt(_In_ PATHN_ADAPTER Adapter);
VOID AthnTxInterrupt(_In_ PATHN_ADAPTER Adapter);
NTSTATUS AthnSendFrame(_In_ PATHN_ADAPTER Adapter, _In_reads_bytes_(Length) const UCHAR* Frame, _In_ ULONG Length, _In_ BOOLEAN Management, _In_opt_ PNET_BUFFER_LIST Nbl);
NTSTATUS AthnSendNetBuffer(_In_ PATHN_ADAPTER Adapter, _In_ PNET_BUFFER NetBuffer, _In_ USHORT ExemptionAction, _In_opt_ PNET_BUFFER_LIST Nbl);
ULONG AthnFreeTxCount(_In_ PATHN_ADAPTER Adapter);
VOID AthnTxPump(_In_ PATHN_ADAPTER Adapter, _In_ BOOLEAN AtDispatch);

ULONG AthnFrameHeaderLength(_In_reads_bytes_(Length) const UCHAR* Frame, _In_ ULONG Length);
BOOLEAN AthnSoftwareDecrypt(_In_ PATHN_ADAPTER Adapter, _Inout_updates_bytes_(*Length) PUCHAR Frame, _Inout_ PULONG Length);
BOOLEAN AthnSoftwareEncrypt(_In_ PATHN_ADAPTER Adapter, _Inout_updates_bytes_(*Length + RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN) PUCHAR Frame, _Inout_ PULONG Length);
BOOLEAN AthnProtectFrame(_In_ PATHN_ADAPTER Adapter, _Inout_updates_bytes_(*Length + RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN) PUCHAR Frame, _Inout_ PULONG Length, _In_ USHORT ExemptionAction);
VOID AthnProcessFrame(_In_ PATHN_ADAPTER Adapter, _Inout_updates_bytes_(Length) PUCHAR Frame, _In_ ULONG Length, _In_ LONG Rssi);

VOID AthnMlmeReceive(_In_ PATHN_ADAPTER Adapter, _In_reads_bytes_(Length) const UCHAR* Frame, _In_ ULONG Length, _In_ LONG Rssi, _In_ BOOLEAN HwDecrypted);
KSTART_ROUTINE AthnWorkerThread;
VOID AthnIndicateLinkState(_In_ PATHN_ADAPTER Adapter, _In_ BOOLEAN Connected);
VOID AthnIndicateDot11Status(_In_ PATHN_ADAPTER Adapter, _In_ NDIS_STATUS StatusCode, _In_reads_bytes_opt_(BufferSize) PVOID Buffer, _In_ ULONG BufferSize);
ULONG AthnBuildBssList(_In_ PATHN_ADAPTER Adapter, _Out_writes_bytes_opt_(BufferLength) PUCHAR Buffer, _In_ ULONG BufferLength, _Out_ PULONG BytesNeeded);
ULONG AthnChannelToFrequency(_In_ ULONG Channel);
VOID AthnReceiveData(_In_ PATHN_ADAPTER Adapter, _In_reads_bytes_(Length) const UCHAR* Frame, _In_ ULONG Length, _In_ LONG Rssi, _In_ ULONG Rate);
MINIPORT_RETURN_NET_BUFFER_LISTS AthnMiniportReturnNetBufferLists;
MINIPORT_OID_REQUEST AthnMiniportOidRequest;
MINIPORT_CANCEL_OID_REQUEST AthnMiniportCancelOidRequest;

extern NDIS_OID AthnSupportedOids[];
extern ULONG AthnSupportedOidCount;
