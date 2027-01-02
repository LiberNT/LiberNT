/*
 * PROJECT:     LiberNT Realtek RTL8188EU USB Native 802.11 Miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Driver definitions for the Realtek RTL8188ETV USB wireless adapter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ntddk.h>
#include <ndis.h>
#include <windot11.h>
#include <nwifi_sae.h>
#include <usb.h>
#include <usbdlib.h>
#include <usbioctl.h>

#include "rtl8188eu_reg.h"
#include "rtl8188eu_tables.h"

#define R8E_TAG                          'U8ER'

#define R8E_ADDRESS_LENGTH               6
#define R8E_MTU_SIZE                     1500
#define R8E_MAX_80211_FRAME              2346
#define R8E_MAX_BSS                      48
#define R8E_MAX_IE_BYTES                 768
#define R8E_RX_URBS                      8
#define R8E_RX_BUFFER_SIZE               16384
#define R8E_TX_URBS                      16
#define R8E_HELD_RX_MAX                  8
#define R8E_TX_BUFFER_SIZE               2560
#define R8E_TX_DESC_SIZE                 32
#define R8E_RX_DESC_SIZE                 24
#define R8E_EFUSE_MAP_LEN                512
#define R8E_EFUSE_REAL_CONTENT_LEN       512
#define R8E_FIRMWARE_PATH                L"\\SystemRoot\\System32\\drivers\\realtek\\rtl8188eufw.bin"
#define R8E_LINK_SPEED_BPS               54000000ULL
#define R8E_SCAN_DWELL_MS                120
#define R8E_AUTH_TIMEOUT_MS              300
#define R8E_ASSOC_TIMEOUT_MS             300
#define R8E_MLME_RETRIES                 3
#define R8E_ASSOC_COMEBACK_MAX           8
#define R8E_JOIN_ATTEMPTS                2
#define R8E_SA_QUERY_MAX_TIMEOUT_MS      1024
#define R8E_SAE_TIMEOUT_MS               500
#define R8E_SAE_PARAMS_TIMEOUT_MS        3000
#define R8E_SAE_ROUNDS                   8
#define R8E_BEACON_LOSS_MS               8000
#define R8E_BUSY_COUNT                   500
#define R8E_FIRMWARE_POLL_COUNT          1000
#define R8E_FW_PAGE_SIZE                 4096
#define R8E_FW_WRITE_BLOCK_SIZE          196

#define R8E_TXDESC_OWN                   (1u << 7)
#define R8E_TXDESC_FIRST_SEGMENT         (1u << 3)
#define R8E_TXDESC_LAST_SEGMENT          (1u << 2)
#define R8E_TXDESC_BROADMULTICAST        (1u << 0)
#define R8E_TXDESC_QUEUE_SHIFT           8
#define R8E_TXDESC_QUEUE_BK              0x02
#define R8E_TXDESC_QUEUE_BE              0x00
#define R8E_TXDESC_QUEUE_MGNT            0x12
#define R8E_TXDESC_SEC_RC4               0x00400000
#define R8E_TXDESC_SEC_AES               0x00c00000
#define R8E_TXDESC_EN_DESC_ID            0x00200000
#define R8E_TXDESC_AGG_BREAK             (1u << 6)
#define R8E_TXDESC_ANTENNA_SELECT_A      (1u << 24)
#define R8E_TXDESC_ANTENNA_SELECT_B      (1u << 25)
#define R8E_TXDESC_ANTENNA_SELECT_C      (1u << 29)
#define R8E_TXDESC_SEQ_SHIFT             16
#define R8E_TXDESC_RTS_RATE_SHIFT        0
#define R8E_TXDESC_QOS                   (1u << 6)
#define R8E_TXDESC_USE_DRIVER_RATE       (1u << 8)
#define R8E_TXDESC_SHORT_PREAMBLE        (1u << 24)
#define R8E_TXDESC_RETRY_LIMIT_ENABLE    (1u << 17)
#define R8E_TXDESC_RETRY_LIMIT_SHIFT     18
#define R8E_TXDESC_DATA_RATE_FB          0x0001ff00UL

#define R8E_DESC_RATE_1M                 0x00
#define R8E_DESC_RATE_11M                0x03
#define R8E_DESC_RATE_54M                0x0b
#define R8E_DESC_RATE_MCS0               0x0c

#define R8E_RXD_PKT_LEN_MASK             0x00003fff
#define R8E_RXD_CRC32                    (1u << 14)
#define R8E_RXD_ICVERR                   (1u << 15)
#define R8E_RXD_DRVINFO_SHIFT            16
#define R8E_RXD_DRVINFO_MASK             0x000f0000
#define R8E_RXD_SECURITY_SHIFT           20
#define R8E_RXD_SECURITY_MASK            0x00700000
#define R8E_RXD_SHIFT_SHIFT              24
#define R8E_RXD_SHIFT_MASK               0x03000000
#define R8E_RXD_PHY_STATS                (1u << 26)
#define R8E_RXD_SWDEC                    (1u << 27)
#define R8E_RXD_PKT_CNT_SHIFT            16
#define R8E_RXD_RXMCS_MASK               0x0000003f
#define R8E_RXD_RXMCS_RXHT               (1u << 6)
#define R8E_RXD_RPT_SEL_SHIFT            14
#define R8E_RXD_RPT_SEL_MASK             0x0000c000

#define R8E_PHY_CCK                      0
#define R8E_PHY_OFDM                     1

#define R8E_CIPHER_NONE                  0
#define R8E_CIPHER_WEP64                 1
#define R8E_CIPHER_WEP128                2
#define R8E_CIPHER_TKIP                  3
#define R8E_CIPHER_AES                   4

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
#define DOT11_FC1_PROTECTED             0x40
#define DOT11_HEADER_LENGTH             24
#define DOT11_QOS_SUBTYPE               0x80

#define DOT11_IE_SSID                   0
#define DOT11_IE_RATES                  1
#define DOT11_IE_DS_PARAMS              3
#define DOT11_IE_RSN                    48
#define DOT11_IE_TIMEOUT_INTERVAL       56
#define DOT11_IE_EXT_RATES              50
#define DOT11_IE_VENDOR                 221

typedef struct _R8E_BSS
{
    UCHAR Bssid[R8E_ADDRESS_LENGTH];
    UCHAR Ssid[DOT11_SSID_MAX_LENGTH];
    ULONG SsidLength;
    ULONG Channel;
    LONG Rssi;
    USHORT Capability;
    USHORT BeaconPeriod;
    ULONGLONG Timestamp;
    ULONGLONG LastSeen;
    ULONG IeLength;
    UCHAR Ies[R8E_MAX_IE_BYTES];
} R8E_BSS, *PR8E_BSS;

typedef enum _R8E_LINK_STATE
{
    Rtl8LinkIdle,
    Rtl8LinkAuthenticating,
    Rtl8LinkAssociating,
    Rtl8LinkAssociated
} R8E_LINK_STATE;

typedef enum _R8E_COMMAND
{
    Rtl8CommandNone,
    Rtl8CommandScan,
    Rtl8CommandConnect,
    Rtl8CommandDisconnect,
    Rtl8CommandReset
} R8E_COMMAND;

typedef struct _R8E_ADAPTER R8E_ADAPTER, *PR8E_ADAPTER;

typedef struct _R8E_URB_CONTEXT
{
    PR8E_ADAPTER Adapter;
    PIRP Irp;
    URB Urb;
    PUCHAR Buffer;
    ULONG Index;
    PNET_BUFFER_LIST Nbl;
    BOOLEAN InUse;
} R8E_URB_CONTEXT, *PR8E_URB_CONTEXT;

struct _R8E_ADAPTER
{
    NDIS_HANDLE MiniportAdapterHandle;
    PDEVICE_OBJECT PhysicalDeviceObject;
    PDEVICE_OBJECT LowerDeviceObject;
    PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor;
    USBD_CONFIGURATION_HANDLE ConfigurationHandle;
    USBD_PIPE_HANDLE BulkInPipe;
    USBD_PIPE_HANDLE BulkOutPipe;
    USHORT BulkOutPacketSize;

    KMUTEX RegisterLock;
    NDIS_SPIN_LOCK Lock;
    NDIS_SPIN_LOCK TxLock;

    ULONG ChipCut;
    BOOLEAN DualBand;
    UCHAR EfuseRaw[R8E_EFUSE_MAP_LEN];
    UCHAR CckTxPower[6];
    UCHAR Ht40TxPower[5];
    UCHAR DefaultCrystalCap;
    BOOLEAN PiEnabled;
    ULONG FirmwareSize;
    ULONG AddBackup[16];
    ULONG MacBackup[4];
    ULONG BbBackup[9];
    ULONG BbRecoveryBackup[9];

    UCHAR PermanentAddress[R8E_ADDRESS_LENGTH];
    UCHAR CurrentAddress[R8E_ADDRESS_LENGTH];
    ULONG CurrentChannel;
    BOOLEAN HardwareReady;

    PETHREAD WorkerThread;
    KEVENT WorkerEvent;
    KEVENT WorkerStopped;
    BOOLEAN WorkerStop;
    R8E_COMMAND PendingCommand;
    BOOLEAN ScanQueued;
    BOOLEAN ConnectQueued;
    BOOLEAN DisconnectQueued;
    DOT11_SSID ScanSsid;

    R8E_BSS Bss[R8E_MAX_BSS];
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
    UCHAR DesiredBssid[R8E_ADDRESS_LENGTH];
    BOOLEAN HaveDesiredBssid;
    DOT11_BSS_TYPE DesiredBssType;
    DOT11_AUTH_ALGORITHM AuthAlgorithm;
    DOT11_CIPHER_ALGORITHM UnicastCipher;
    DOT11_CIPHER_ALGORITHM MulticastCipher;

    R8E_LINK_STATE LinkState;
    UCHAR ConnectedBssid[R8E_ADDRESS_LENGTH];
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
    UCHAR AssocRequestIes[R8E_MAX_IE_BYTES];
    ULONG AssocResponseIeLength;
    UCHAR AssocResponseIes[R8E_MAX_IE_BYTES];
    UCHAR SupportedRates[16];
    ULONG SupportedRateCount;
    BOOLEAN PairwiseKeyInstalled;
    ULONG PairwiseCipher;
    ULONG PairwiseCamIndex;
    ULONG PairwiseKeyIndex;
    ULONGLONG PairwiseTxPn;
    BOOLEAN GroupKeyInstalled;
    ULONG GroupCipher;
    ULONG GroupCamIndex[4];
    ULONG GroupKeyIndex;
    ULONGLONG GroupTxPn[4];
    ULONG CamMap;
    BOOLEAN PmfActive;
    BOOLEAN SoftwareCrypto;
    BOOLEAN MgmtKeyValid;
    ULONGLONG DataRxPn;
    BOOLEAN GroupKeyValid[4];
    UCHAR GroupKey[4][16];
    ULONGLONG GroupRxPn[4];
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
    R8E_URB_CONTEXT Rx[R8E_RX_URBS];
    R8E_URB_CONTEXT Tx[R8E_TX_URBS];
    LONG RxPending;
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
};

PVOID Rtl8Allocate(_In_ SIZE_T Size);
VOID Rtl8Free(_In_opt_ PVOID Buffer);
VOID Rtl8Sleep(_In_ ULONG Milliseconds);
VOID Rtl8WakeWorker(_In_ PR8E_ADAPTER Adapter);

NTSTATUS Rtl8UsbInitialize(_In_ PR8E_ADAPTER Adapter);
VOID Rtl8UsbCleanup(_In_ PR8E_ADAPTER Adapter);
NTSTATUS Rtl8VendorRequest(_In_ PR8E_ADAPTER Adapter, _In_ UCHAR Request, _In_ BOOLEAN In, _In_ USHORT Value, _In_ USHORT Index, _Inout_updates_bytes_opt_(Length) PVOID Buffer, _In_ USHORT Length);
UCHAR Rtl8Read8(_In_ PR8E_ADAPTER Adapter, _In_ USHORT Offset);
USHORT Rtl8Read16(_In_ PR8E_ADAPTER Adapter, _In_ USHORT Offset);
ULONG Rtl8Read32(_In_ PR8E_ADAPTER Adapter, _In_ USHORT Offset);
VOID Rtl8Write8(_In_ PR8E_ADAPTER Adapter, _In_ USHORT Offset, _In_ UCHAR Value);
VOID Rtl8Write16(_In_ PR8E_ADAPTER Adapter, _In_ USHORT Offset, _In_ USHORT Value);
VOID Rtl8Write32(_In_ PR8E_ADAPTER Adapter, _In_ USHORT Offset, _In_ ULONG Value);
NTSTATUS Rtl8WriteBlock(_In_ PR8E_ADAPTER Adapter, _In_ USHORT Offset, _In_reads_bytes_(Length) const VOID* Buffer, _In_ ULONG Length);
NTSTATUS Rtl8StartReceive(_In_ PR8E_ADAPTER Adapter);
VOID Rtl8StopIo(_In_ PR8E_ADAPTER Adapter);
NTSTATUS Rtl8SendFrame(_In_ PR8E_ADAPTER Adapter, _In_reads_bytes_(Length) const UCHAR* Frame, _In_ ULONG Length, _In_ BOOLEAN Management, _In_opt_ PNET_BUFFER_LIST Nbl);
ULONG Rtl8FreeTxCount(_In_ PR8E_ADAPTER Adapter);
VOID Rtl8TxPump(_In_ PR8E_ADAPTER Adapter, _In_ BOOLEAN AtDispatch);
MINIPORT_RETURN_NET_BUFFER_LISTS Rtl8MiniportReturnNetBufferLists;
NTSTATUS Rtl8SendNetBuffer(_In_ PR8E_ADAPTER Adapter, _In_ PNET_BUFFER NetBuffer, _In_ BOOLEAN Exempt, _In_opt_ PNET_BUFFER_LIST Nbl);

NTSTATUS Rtl8HardwareInitialize(_In_ PR8E_ADAPTER Adapter);
VOID Rtl8HardwareShutdown(_In_ PR8E_ADAPTER Adapter);
VOID Rtl8SetChannel(_In_ PR8E_ADAPTER Adapter, _In_ ULONG Channel);
VOID Rtl8SetBssid(_In_ PR8E_ADAPTER Adapter, _In_reads_bytes_opt_(R8E_ADDRESS_LENGTH) const UCHAR* Bssid);
VOID Rtl8SetRxFilter(_In_ PR8E_ADAPTER Adapter, _In_ BOOLEAN Scanning);
VOID Rtl8SetAssociated(_In_ PR8E_ADAPTER Adapter, _In_ BOOLEAN Associated, _In_ USHORT BeaconInterval);
NTSTATUS Rtl8InstallKey(_In_ PR8E_ADAPTER Adapter, _In_ BOOLEAN Pairwise, _In_ ULONG KeyIndex, _In_ ULONG Cipher, _In_reads_bytes_(KeyLength) const UCHAR* Key, _In_ ULONG KeyLength, _In_reads_bytes_opt_(R8E_ADDRESS_LENGTH) const UCHAR* Peer);
VOID Rtl8RemoveKeys(_In_ PR8E_ADAPTER Adapter);
ULONG Rtl8ReadRf(_In_ PR8E_ADAPTER Adapter, _In_ UCHAR Reg);
VOID Rtl8WriteRf(_In_ PR8E_ADAPTER Adapter, _In_ UCHAR Reg, _In_ ULONG Value);

VOID Rtl8MlmeReceive(_In_ PR8E_ADAPTER Adapter, _In_reads_bytes_(Length) const UCHAR* Frame, _In_ ULONG Length, _In_ LONG Rssi, _In_ BOOLEAN HwDecrypted);
KSTART_ROUTINE Rtl8WorkerThread;
VOID Rtl8IndicateLinkState(_In_ PR8E_ADAPTER Adapter, _In_ BOOLEAN Connected);
VOID Rtl8IndicateDot11Status(_In_ PR8E_ADAPTER Adapter, _In_ NDIS_STATUS StatusCode, _In_reads_bytes_opt_(BufferSize) PVOID Buffer, _In_ ULONG BufferSize);
ULONG Rtl8BuildBssList(_In_ PR8E_ADAPTER Adapter, _Out_writes_bytes_opt_(BufferLength) PUCHAR Buffer, _In_ ULONG BufferLength, _Out_ PULONG BytesNeeded);
ULONG Rtl8ChannelToFrequency(_In_ ULONG Channel);

VOID Rtl8ReceiveData(_In_ PR8E_ADAPTER Adapter, _In_reads_bytes_(Length) const UCHAR* Frame, _In_ ULONG Length, _In_ LONG Rssi, _In_ ULONG Rate);

MINIPORT_OID_REQUEST Rtl8MiniportOidRequest;
MINIPORT_CANCEL_OID_REQUEST Rtl8MiniportCancelOidRequest;
extern NDIS_OID Rtl8SupportedOids[];
extern ULONG Rtl8SupportedOidCount;
