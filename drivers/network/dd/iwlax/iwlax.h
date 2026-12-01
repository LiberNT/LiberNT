/*
 * PROJECT:     LiberNT Intel Wi-Fi 6 AX201 Miniport
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Adapter state and internal interfaces
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#pragma once

#ifndef UNIT_TEST
#include <ntddk.h>
#include <ndis.h>
#endif
#include <windot11.h>

#include "iwlhw.h"

#define IWL_TAG                         'xalI'
#define IWL_ADDRESS_LENGTH              6

#define IWL_RX_QUEUE_SIZE               256
#define IWL_RX_QUEUE_CB_SIZE            8
#define IWL_RX_BUFFER_SIZE              4096

#define IWL_CMD_QUEUE_ID                0
#define IWL_CMD_QUEUE_SIZE              32
#define IWL_CMD_QUEUE_CB_SIZE           2
#define IWL_TFD_QUEUE_SIZE_MAX          256
#define IWL_FIRST_TB_SIZE               20
#define IWL_FIRST_TB_STRIDE             64
#define IWL_CMD_BUFFER_SIZE             2048
#define IWL_CMD_MAX_PAYLOAD             (IWL_CMD_BUFFER_SIZE - sizeof(IWL_CMD_HEADER_WIDE))

#define IWL_MAX_SECTIONS                (3 * IWL_MAX_DRAM_ENTRY + 2)
#define IWL_MAX_CMD_VERSIONS            256

#define IWL_MTU_SIZE                    1500
#define IWL_MAX_80211_FRAME             2346
#define IWL_TX_QUEUE_DEPTH              16
#define IWL_LINK_SPEED_MAX_BPS          866666666ULL
#define IWL_MAX_BSS                     64
#define IWL_MAX_IE_BYTES                1024
#define IWL_BSS_EXPIRY_100NS            (60ULL * 10000000ULL)
#define IWL_SCAN_TIMEOUT_MS             30000

#define IWL_STATION_ID                  0
#define IWL_MAC_ID                      0
#define IWL_PHY_ID                      0
#define IWL_DATA_QUEUE_SIZE             64
#define IWL_DATA_QUEUE_CB_SIZE          3
#define IWL_DATA_QUEUE_MAX_INFLIGHT     (IWL_DATA_QUEUE_SIZE - 2)
#define IWL_TX_SLOT_SIZE                4096
#define IWL_TX_HEADROOM                 (sizeof(IWL_CMD_HEADER) + sizeof(IWL_TX_CMD_GEN2))
#define IWL_TX_PENDING_MAX              256
#define IWL_HELD_RX_MAX                 16
#define IWL_MAX_ASSOC_REQ_IES           256
#define IWL_RX_SEQ_SLOTS                17
#define IWL_GROUP_KEY_SLOTS             4
#define IWL_CCMP_KEY_LENGTH             16
#define IWL_CCMP_HEADER_LENGTH          8
#define IWL_DOT11_HEADER_LENGTH         24
#define IWL_WORKER_PERIOD_MS            1000
#define IWL_RX_BA_MAX_TID               8
#define IWL_RX_BA_MAX_BAID              32
#define IWL_RX_BA_WINDOW                64
#define IWL_RX_BA_FLUSH_MS              100
#define IWL_RX_BA_POLL_MS               20

C_ASSERT((IWL_RX_QUEUE_SIZE & (IWL_RX_QUEUE_SIZE - 1)) == 0);
C_ASSERT((1 << IWL_RX_QUEUE_CB_SIZE) == IWL_RX_QUEUE_SIZE);
C_ASSERT((1 << (IWL_CMD_QUEUE_CB_SIZE + 3)) == IWL_CMD_QUEUE_SIZE);
C_ASSERT(IWL_CMD_MAX_PAYLOAD >= sizeof(IWL_SCAN_REQ_UMAC_V17));
C_ASSERT(IWL_CMD_MAX_PAYLOAD <= MAXUSHORT);
C_ASSERT((1 << (IWL_DATA_QUEUE_CB_SIZE + 3)) == IWL_DATA_QUEUE_SIZE);
C_ASSERT(IWL_DATA_QUEUE_SIZE <= IWL_TFD_QUEUE_SIZE_MAX);
C_ASSERT(IWL_TX_HEADROOM + 32 + 4 + IWL_MAX_80211_FRAME <= IWL_TX_SLOT_SIZE);

typedef struct _IWL_DMA
{
    PVOID Va;
    NDIS_PHYSICAL_ADDRESS Pa;
    ULONG Length;
} IWL_DMA, *PIWL_DMA;

typedef struct _IWL_FW_SECTION
{
    ULONG Offset;
    const UCHAR *Data;
    ULONG Length;
} IWL_FW_SECTION, *PIWL_FW_SECTION;

typedef struct _IWL_FIRMWARE
{
    PUCHAR File;
    ULONG FileLength;
    ULONG Version;
    ULONG Build;
    ULONG PagingSize;
    ULONG PhySku;
    ULONG FwVersion[3];
    ULONG SectionCount;
    IWL_FW_SECTION Sections[IWL_MAX_SECTIONS];
    ULONG CmdVersionCount;
    IWL_FW_CMD_VERSION CmdVersions[IWL_MAX_CMD_VERSIONS];
    ULONG Capabilities[IWL_UCODE_CAPA_WORDS];
    ULONG Api[IWL_UCODE_CAPA_WORDS];
} IWL_FIRMWARE, *PIWL_FIRMWARE;

typedef struct _IWL_NOTIFICATION_WAIT
{
    UCHAR Group;
    UCHAR Command;
    BOOLEAN Armed;
    BOOLEAN Received;
    ULONG Length;
    UCHAR Data[512];
    KEVENT Event;
} IWL_NOTIFICATION_WAIT, *PIWL_NOTIFICATION_WAIT;

typedef struct _IWL_BSS
{
    UCHAR Bssid[IWL_ADDRESS_LENGTH];
    UCHAR Channel;
    BOOLEAN FiveGhz;
    LONG Rssi;
    USHORT Capability;
    USHORT BeaconPeriod;
    ULONGLONG Timestamp;
    ULONGLONG LastSeen;
    ULONG BeaconGp2;
    ULONGLONG BeaconTsf;
    UCHAR DtimCount;
    UCHAR DtimPeriod;
    ULONG IeLength;
    UCHAR Ies[IWL_MAX_IE_BYTES];
} IWL_BSS, *PIWL_BSS;

typedef struct _IWL_RX_BA_FRAME
{
    struct _IWL_RX_BA_FRAME *Next;
    ULONG MpduLength;
    IWL_RX_MPDU_DESC_V1 Descriptor;
    UCHAR Frame[ANYSIZE_ARRAY];
} IWL_RX_BA_FRAME, *PIWL_RX_BA_FRAME;

typedef struct _IWL_RX_BA_SLOT
{
    PIWL_RX_BA_FRAME Head;
    PIWL_RX_BA_FRAME Tail;
} IWL_RX_BA_SLOT, *PIWL_RX_BA_SLOT;

typedef struct _IWL_RX_BA
{
    BOOLEAN Active;
    BOOLEAN Valid;
    UCHAR Baid;
    USHORT HeadSn;
    USHORT WinSize;
    ULONG Stored;
    ULONGLONG StoredSince;
    IWL_RX_BA_SLOT Slots[IWL_RX_BA_WINDOW];
} IWL_RX_BA, *PIWL_RX_BA;

typedef struct _IWL_ADDBA_REQUEST
{
    UCHAR Dialog;
    USHORT Parameters;
    USHORT Timeout;
    USHORT Ssn;
} IWL_ADDBA_REQUEST, *PIWL_ADDBA_REQUEST;

typedef struct _IWL_RX_CHAIN
{
    PNET_BUFFER_LIST Head;
    PNET_BUFFER_LIST Tail;
    ULONG Count;
} IWL_RX_CHAIN, *PIWL_RX_CHAIN;

typedef struct _IWL_LINK
{
    BOOLEAN Wmm;
    BOOLEAN Ht;
    BOOLEAN Vht;
    BOOLEAN Ldpc;
    BOOLEAN Stbc;
    UCHAR Width;
    UCHAR ControlPosition;
    UCHAR Streams;
    UCHAR RxChains;
    UCHAR SgiWidths;
    UCHAR HtProtection;
    UCHAR AmpduFactor;
    UCHAR AmpduDensity;
    USHORT McsMask[IWL_TLC_NSS_MAX];
    ULONGLONG Speed;
} IWL_LINK, *PIWL_LINK;

#define IWL_LINK_ASSOC_IES_MAX          (28 + 14 + 9)

typedef enum _IWL_LINK_STATE
{
    IwlLinkIdle = 0,
    IwlLinkJoining,
    IwlLinkAssociating,
    IwlLinkAssociated
} IWL_LINK_STATE;

#define IWL_CTXT_PHY                    0x01
#define IWL_CTXT_MAC                    0x02
#define IWL_CTXT_BINDING                0x04
#define IWL_CTXT_STA                    0x08
#define IWL_CTXT_QUEUE                  0x10
#define IWL_CTXT_SESSION                0x20

typedef enum _IWL_OID_WORK
{
    IwlOidWorkNone = 0,
    IwlOidWorkKey,
    IwlOidWorkDisconnect,
    IwlOidWorkReset
} IWL_OID_WORK;

typedef struct _IWL_KEY_REQUEST
{
    BOOLEAN Delete;
    BOOLEAN Group;
    ULONG KeyIndex;
    UCHAR Key[IWL_CCMP_KEY_LENGTH];
} IWL_KEY_REQUEST, *PIWL_KEY_REQUEST;

typedef struct _IWL_ADAPTER
{
    NDIS_HANDLE MiniportAdapterHandle;
    NDIS_HANDLE InterruptHandle;
    NDIS_HANDLE DmaHandle;
    BOOLEAN MessageInterrupt;
    BOOLEAN MsixMode;
    BOOLEAN DeviceEnabled;
    BOOLEAN FirmwareStarted;

    volatile UCHAR *Regs;
    ULONG RegsLength;

    ULONG HwRev;
    ULONG HwRfId;
    UCHAR PermanentAddress[IWL_ADDRESS_LENGTH];

    IWL_FIRMWARE Firmware;
    ULONG SectionDmaCount;
    IWL_DMA SectionDma[IWL_MAX_SECTIONS];
    IWL_DMA ContextInfo;

    IWL_DMA RxFree;
    IWL_DMA RxUsed;
    IWL_DMA RxStatus;
    IWL_DMA RxBuffers[IWL_RX_QUEUE_SIZE];
    ULONG RxRead;
    ULONG RxWrite;

    IWL_DMA CmdTfds;
    IWL_DMA CmdFirstTbs;
    IWL_DMA CmdBuffers;
    IWL_DMA DataTfds;
    IWL_DMA DataByteCounts;
    IWL_DMA DataFirstTbs;
    IWL_DMA DataBuffers[IWL_DATA_QUEUE_SIZE];
    ULONG CmdWritePtr;
    ULONG CmdReadPtr;
    KSPIN_LOCK CmdLock;
    KEVENT CmdSerialize;
    USHORT CmdPendingSequence;
    BOOLEAN CmdPending;
    BOOLEAN CmdFailed;
    ULONG CmdResponseLength;
    UCHAR CmdResponse[512];
    KEVENT CmdEvent;

    KSPIN_LOCK NotifyLock;
    IWL_NOTIFICATION_WAIT AliveWait;
    IWL_NOTIFICATION_WAIT InitCompleteWait;
    IWL_NOTIFICATION_WAIT SessionWait;

    ULONG InterruptMask;
    volatile LONG PendingCauses;
    volatile LONG MsixFhCauses;
    volatile LONG MsixHwCauses;
    volatile LONG ErrorCauses;

    ULONG NvmTxChains;
    ULONG NvmRxChains;
    BOOLEAN LarEnabled;
    BOOLEAN RegulatoryValid;
    USHORT CurrentMcc;
    USHORT ChannelFlags[IWL_NVM_NUM_CHANNELS_EXT];

    BOOLEAN HardwareReady;
    volatile BOOLEAN Halting;
    volatile BOOLEAN DataPathRunning;
    PKTHREAD WorkerThread;
    KEVENT WorkerEvent;
    volatile BOOLEAN WorkerStop;

    KSPIN_LOCK StateLock;
    BOOLEAN ScanQueued;
    BOOLEAN ConnectQueued;
    BOOLEAN ScanForcePassive;
    DOT11_SSID ScanSsid;
    BOOLEAN ScanInProgress;
    ULONG ScanUid;
    UCHAR ScanCompleteStatus;
    KEVENT ScanCompleteEvent;

    ULONG OperationMode;
    DOT11_PHY_TYPE CurrentPhyType;
    ULONG PacketFilter;
    BOOLEAN RadioOn;
    BOOLEAN AutoConfigEnabled;
    ULONG RtsThreshold;
    ULONG FragmentationThreshold;
    DOT11_SSID DesiredSsid;
    BOOLEAN HaveDesiredBssid;
    UCHAR DesiredBssid[IWL_ADDRESS_LENGTH];
    DOT11_BSS_TYPE DesiredBssType;
    DOT11_AUTH_ALGORITHM AuthAlgorithm;
    DOT11_CIPHER_ALGORITHM UnicastCipher;
    DOT11_CIPHER_ALGORITHM MulticastCipher;
    BOOLEAN ExcludeUnencrypted;

    KSPIN_LOCK TxLock;
    BOOLEAN TxEnabled;
    USHORT TxQueueId;
    ULONG TxWrite;
    ULONG TxTail;
    ULONG TxInFlight;
    PNET_BUFFER_LIST TxPendingHead;
    PNET_BUFFER_LIST TxPendingTail;
    ULONG TxPendingCount;
    ULONG MgmtRate;
    USHORT MgmtSequence;
    UCHAR ValidTxAntenna;

    IWL_LINK_STATE LinkState;
    ULONG FwContexts;
    IWL_BSS Target;
    IWL_LINK Link;
    USHORT AssociationId;
    BOOLEAN DisconnectQueued;
    BOOLEAN LinkLost;
    ULONG LinkLostReason;
    ULONGLONG LastBeaconTime;
    UCHAR MlmeExpect;
    BOOLEAN MlmeAnswered;
    USHORT MlmeStatus;
    USHORT MlmeAid;
    KEVENT MlmeEvent;
    ULONG AssocRequestIeLength;
    UCHAR AssocRequestIes[IWL_MAX_ASSOC_REQ_IES];
    ULONG AssocResponseIeLength;
    UCHAR AssocResponseIes[IWL_MAX_IE_BYTES];

    BOOLEAN PairwiseKeyValid;
    ULONG GroupKeyMask;
    ULONGLONG RxPnUnicast[IWL_RX_SEQ_SLOTS];
    ULONGLONG RxPnGroup[IWL_GROUP_KEY_SLOTS];
    USHORT RxLastSequence[IWL_RX_SEQ_SLOTS];
    BOOLEAN RxLastSequenceValid[IWL_RX_SEQ_SLOTS];

    KSPIN_LOCK RxBaLock;
    IWL_RX_BA RxBa[IWL_RX_BA_MAX_TID];
    volatile LONG RxBaStored;
    ULONG AddbaStartMask;
    ULONG AddbaStopMask;
    IWL_ADDBA_REQUEST AddbaRequest[IWL_RX_BA_MAX_TID];

    NDIS_HANDLE RxNblPool;
    volatile LONG RxOutstanding;
    BOOLEAN PausePending;
    PNET_BUFFER_LIST HeldRxHead;
    PNET_BUFFER_LIST HeldRxTail;
    ULONG HeldRxCount;

    PNDIS_OID_REQUEST PendingOid;
    IWL_OID_WORK PendingOidWork;
    IWL_KEY_REQUEST KeyRequest;

    volatile LONG TxOk;
    volatile LONG TxError;
    volatile LONG RxOk;
    volatile LONG RxError;

    KSPIN_LOCK BssLock;
    ULONG BssCount;
    IWL_BSS Bss[IWL_MAX_BSS];
} IWL_ADAPTER, *PIWL_ADAPTER;

extern const NDIS_OID IwlSupportedOids[];
extern const ULONG IwlSupportedOidCount;

PVOID
IwlAllocate(
    _In_ SIZE_T Size);

VOID
IwlFree(
    _In_opt_ PVOID Buffer);

VOID
IwlSleepMs(
    _In_ ULONG Milliseconds);

ULONG
IwlRead32(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Offset);

VOID
IwlWrite32(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Offset,
    _In_ ULONG Value);

NTSTATUS
IwlAllocateDma(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Length,
    _Out_ PIWL_DMA Dma);

VOID
IwlFreeDma(
    _In_ PIWL_ADAPTER Adapter,
    _Inout_ PIWL_DMA Dma);

NTSTATUS
IwlTransOpen(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PNDIS_RESOURCE_LIST Resources);

VOID
IwlTransClose(
    _In_ PIWL_ADAPTER Adapter);

NTSTATUS
IwlTransStartHardware(
    _In_ PIWL_ADAPTER Adapter);

NTSTATUS
IwlTransStartFirmware(
    _In_ PIWL_ADAPTER Adapter);

VOID
IwlTransStopDevice(
    _In_ PIWL_ADAPTER Adapter);

VOID
IwlTransFirmwareAlive(
    _In_ PIWL_ADAPTER Adapter);

NTSTATUS
IwlTransSendCommand(
    _In_ PIWL_ADAPTER Adapter,
    _In_ UCHAR Group,
    _In_ UCHAR Command,
    _In_ UCHAR Version,
    _In_reads_bytes_opt_(Length) const VOID *Data,
    _In_ USHORT Length,
    _Out_writes_bytes_opt_(ResponseLength) PVOID Response,
    _In_ ULONG ResponseLength,
    _Out_opt_ PULONG ReturnedLength);

VOID
IwlArmNotification(
    _In_ PIWL_ADAPTER Adapter,
    _Inout_ PIWL_NOTIFICATION_WAIT Wait,
    _In_ UCHAR Group,
    _In_ UCHAR Command);

NTSTATUS
IwlWaitNotification(
    _In_ PIWL_ADAPTER Adapter,
    _Inout_ PIWL_NOTIFICATION_WAIT Wait,
    _In_ ULONG TimeoutMs);

NTSTATUS
IwlFirmwareLoad(
    _In_ PIWL_ADAPTER Adapter);

VOID
IwlFirmwareRelease(
    _In_ PIWL_ADAPTER Adapter);

UCHAR
IwlFirmwareCommandVersion(
    _In_ PIWL_ADAPTER Adapter,
    _In_ UCHAR Group,
    _In_ UCHAR Command,
    _In_ BOOLEAN Notification,
    _In_ UCHAR Default);

BOOLEAN
IwlFirmwareHasCapability(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Capability);

BOOLEAN
IwlFirmwareHasApi(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Api);

NTSTATUS
IwlMvmStart(
    _In_ PIWL_ADAPTER Adapter);

UCHAR
IwlMvmValidTxAntennas(
    _In_ PIWL_ADAPTER Adapter);

UCHAR
IwlMvmValidRxAntennas(
    _In_ PIWL_ADAPTER Adapter);

VOID
IwlMvmRxNotification(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_RX_PACKET Packet,
    _In_ ULONG PayloadLength);

NTSTATUS
IwlScanConfigure(
    _In_ PIWL_ADAPTER Adapter);

NTSTATUS
IwlScanRun(
    _In_ PIWL_ADAPTER Adapter,
    _In_opt_ PDOT11_SSID Ssid,
    _In_ BOOLEAN ForcePassive);

VOID
IwlScanComplete(
    _In_ PIWL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ ULONG Length);

VOID
IwlScanRxMpdu(
    _In_ PIWL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length);

ULONG
IwlBuildBssList(
    _In_ PIWL_ADAPTER Adapter,
    _Out_writes_bytes_opt_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _Out_ PULONG BytesNeeded);

VOID
IwlFlushBssList(
    _In_ PIWL_ADAPTER Adapter);

VOID
IwlIndicateStatus(
    _In_ PIWL_ADAPTER Adapter,
    _In_ NDIS_STATUS StatusCode,
    _In_reads_bytes_opt_(BufferSize) PVOID Buffer,
    _In_ ULONG BufferSize);

VOID
IwlQueueWork(
    _In_ PIWL_ADAPTER Adapter,
    _In_ BOOLEAN Scan,
    _In_ BOOLEAN Connect);

VOID
IwlIndicateLinkState(
    _In_ PIWL_ADAPTER Adapter,
    _In_ BOOLEAN Connected);

const UCHAR *
IwlFindIe(
    _In_reads_bytes_(Length) const UCHAR *Ies,
    _In_ ULONG Length,
    _In_ UCHAR Id);

ULONG
IwlChannelToFrequency(
    _In_ ULONG Channel,
    _In_ BOOLEAN FiveGhz);

USHORT
IwlChannelFlags(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Channel,
    _In_ BOOLEAN FiveGhz);

VOID
IwlLinkNegotiate(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_BSS Bss,
    _In_reads_bytes_(IeLength) const UCHAR *Ies,
    _In_ ULONG IeLength,
    _Out_ PIWL_LINK Link);

ULONG
IwlLinkBuildAssocIes(
    _In_ PIWL_ADAPTER Adapter,
    _In_ const IWL_LINK *Link,
    _Out_writes_bytes_(IWL_LINK_ASSOC_IES_MAX) PUCHAR Out);

ULONGLONG
IwlLinkSpeed(
    _In_ PIWL_ADAPTER Adapter);

NTSTATUS
IwlCtxtCheckFirmware(
    _In_ PIWL_ADAPTER Adapter);

NTSTATUS
IwlCtxtJoin(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_BSS Bss);

NTSTATUS
IwlCtxtRun(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_BSS Bss,
    _In_ const IWL_LINK *Link,
    _In_ ULONG NonHtRates);

VOID
IwlCtxtLeave(
    _In_ PIWL_ADAPTER Adapter);

NTSTATUS
IwlCtxtSetKey(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_KEY_REQUEST Request);

NTSTATUS
IwlCtxtSendSmartFifo(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG State);

NTSTATUS
IwlCtxtDisableBeaconFilter(
    _In_ PIWL_ADAPTER Adapter);

NTSTATUS
IwlTxEnableQueue(
    _In_ PIWL_ADAPTER Adapter,
    _In_ USHORT QueueId,
    _In_ USHORT WritePointer);

VOID
IwlTxDisableQueue(
    _In_ PIWL_ADAPTER Adapter);

NTSTATUS
IwlTxSendManagement(
    _In_ PIWL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length);

VOID
IwlTxSendNetBufferLists(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ BOOLEAN AtDispatch);

VOID
IwlTxFlushPending(
    _In_ PIWL_ADAPTER Adapter,
    _In_ NDIS_STATUS Status);

VOID
IwlTxComplete(
    _In_ PIWL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ ULONG Length,
    _In_ USHORT Sequence);

VOID
IwlRxMpdu(
    _In_ PIWL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length);

VOID
IwlRxReturnNetBufferLists(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PNET_BUFFER_LIST NetBufferLists);

VOID
IwlRxDeliverData(
    _In_ PIWL_ADAPTER Adapter,
    _In_ const IWL_RX_MPDU_DESC_V1 UNALIGNED *Descriptor,
    _In_reads_bytes_(MpduLength) const UCHAR *Frame,
    _In_ ULONG MpduLength,
    _Inout_ PIWL_RX_CHAIN Chain);

VOID
IwlRxIndicateChain(
    _In_ PIWL_ADAPTER Adapter,
    _Inout_ PIWL_RX_CHAIN Chain);

VOID
IwlSendAddbaResponse(
    _In_ PIWL_ADAPTER Adapter,
    _In_reads_bytes_(IWL_ADDRESS_LENGTH) const UCHAR *Bssid,
    _In_ const IWL_ADDBA_REQUEST *Request,
    _In_ USHORT Status,
    _In_ USHORT WinSize);

VOID
IwlRxBaInitialize(
    _Inout_ PIWL_ADAPTER Adapter);

BOOLEAN
IwlRxBaProcess(
    _In_ PIWL_ADAPTER Adapter,
    _In_ const IWL_RX_MPDU_DESC_V1 UNALIGNED *Descriptor,
    _In_reads_bytes_(MpduLength) const UCHAR *Frame,
    _In_ ULONG MpduLength,
    _Inout_ PIWL_RX_CHAIN Chain);

VOID
IwlRxBaBarRelease(
    _In_ PIWL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length);

VOID
IwlRxBaWork(
    _In_ PIWL_ADAPTER Adapter);

VOID
IwlRxBaStopAll(
    _In_ PIWL_ADAPTER Adapter,
    _In_ BOOLEAN SendCommands);

ULONG
IwlRxBaPollMs(
    _In_ PIWL_ADAPTER Adapter);

VOID
IwlMlmeConnect(
    _In_ PIWL_ADAPTER Adapter);

VOID
IwlMlmeLeave(
    _In_ PIWL_ADAPTER Adapter,
    _In_ BOOLEAN SendDeauth,
    _In_ ULONG Reason);

VOID
IwlMlmeCheckLink(
    _In_ PIWL_ADAPTER Adapter);

VOID
IwlCompletePendingOid(
    _In_ PIWL_ADAPTER Adapter);

VOID
IwlCancelPendingOid(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PVOID RequestId);

NDIS_STATUS
NTAPI
IwlMiniportOidRequest(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_OID_REQUEST OidRequest);
