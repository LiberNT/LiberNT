/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell SDIO Native 802.11 miniport shared declarations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ndis.h>
#include <windot11.h>

#include "fwdl.h"
#include "cmd.h"
#include "port.h"

#include <ntddk.h>
#include <ntddsd.h>

#define MRVL_SDIO_FUNCTION          1
#define MRVL_SDIO_MAX_ADDRESS       0x1FFFFUL
#define MRVL_SDIO_MAX_BLOCK_COUNT   511
#define MRVL_SDIO_MAX_BYTE_COUNT    512

typedef struct _MRVL_SDIO
{
    SDBUS_INTERFACE_STANDARD SdBus;
    BOOLEAN Opened;
    BOOLEAN InterruptRegistered;
    PDEVICE_OBJECT InterruptPdo;
} MRVL_SDIO, *PMRVL_SDIO;

NTSTATUS
MrvlSdioOpen(
    _In_ PDEVICE_OBJECT Pdo,
    _Out_ PMRVL_SDIO Sdio);

VOID
MrvlSdioClose(
    _Inout_ PMRVL_SDIO Sdio);

NTSTATUS
MrvlSdioEnableFunction(
    _In_ PMRVL_SDIO Sdio);

NTSTATUS
MrvlSdioSetBlockSize(
    _In_ PMRVL_SDIO Sdio,
    _In_ ULONG BlockSize);

NTSTATUS
MrvlSdioReadPort(
    _In_ PMRVL_SDIO Sdio,
    _In_ ULONG Port,
    _Out_writes_bytes_(Length) PUCHAR Buffer,
    _In_ ULONG Length);

NTSTATUS
MrvlSdioReadRegs(
    _In_ PMRVL_SDIO Sdio,
    _Out_writes_bytes_(MRVL_MP_REGS_LENGTH) PUCHAR Buffer);

NTSTATUS
MrvlSdioEnableInterrupt(
    _Inout_ PMRVL_SDIO Sdio,
    _In_ PDEVICE_OBJECT Pdo,
    _In_ PSDBUS_CALLBACK_ROUTINE Routine,
    _In_ PVOID Context);

VOID
MrvlSdioDisableInterrupt(
    _Inout_ PMRVL_SDIO Sdio);

NTSTATUS
MrvlSdioSetFunctionInterrupt(
    _In_ PMRVL_SDIO Sdio,
    _In_ BOOLEAN Enable);

VOID
MrvlSdioAcknowledgeInterrupt(
    _In_ PMRVL_SDIO Sdio);

extern const MRVL_SDIO_OPS MrvlSdioOps;

#define MRVL_TAG                'fwrM'
#define MRVL_ADDRESS_LENGTH     6
#define MRVL_MTU_SIZE           1500
#define MRVL_MAX_FRAME_SIZE     1514
#define MRVL_MAX_LINK_SPEED_BPS 300000000ULL
#define MRVL_FW_PATH            L"\\SystemRoot\\System32\\drivers\\mrvl\\sd8797_uapsta.bin"
#define MRVL_CMD_MAX_EVENTS     8
#define MRVL_CMD_POLL_TRIES     500
#define MRVL_CMD_POLL_DELAY_US  2000
#define MRVL_CMD_TIMEOUT_MS     1000
#define MRVL_ASSOC_TIMEOUT_MS   12000
#define MRVL_TX_PORT_TRIES      200
#define MRVL_RX_FRAME_MAX       (MRVL_DOT11_HDR_LEN + MRVL_SNAP_LEN + MRVL_ETH_MAX_PAYLOAD)
#define MRVL_MAC_CONTROL_RX_ON      0x0001
#define MRVL_MAC_CONTROL_TX_ON      0x0002
#define MRVL_MAC_CONTROL_ETHERNETII 0x0010
#define MRVL_EVENT_LINK_LOST        3
#define MRVL_EVENT_DEAUTHENTICATED  8
#define MRVL_EVENT_DISASSOCIATED    9
#define MRVL_EVENT_CHANNEL_SWITCH   0x50
#define MRVL_EVT_DISCONNECT         0x1
#define MRVL_EVT_BLOCK_ACK          0x2
#define MRVL_BA_PENDING_MAX         8
#define MRVL_BA_EXPIRE_POLL_100NS   (MRVL_BA_TIMEOUT_100NS / 2)
#define MRVL_REASON_LEAVING         3

#define MRVL_REG_HOST_INT_RSR   0x01
#define MRVL_REG_HOST_INT_MASK  0x02
#define MRVL_REG_MISC_CFG       0x6C
#define MRVL_INT_RSR_ALL        0x3F
#define MRVL_HOST_INT_ENABLE    (MRVL_INT_UP_LD | MRVL_INT_DN_LD)
#define MRVL_MISC_CFG_AUTO_REENABLE 0x10

#include "scan.h"
#include "assoc.h"
#include "key.h"
#include "frame.h"
#include "reorder.h"
#include "ps.h"

typedef struct _MRVL_RX_BUF
{
    PMDL Mdl;
    DOT11_EXTSTA_RECV_CONTEXT Context;
    UCHAR Frame[MRVL_RX_FRAME_MAX];
} MRVL_RX_BUF, *PMRVL_RX_BUF;

typedef struct _MRVL_ADAPTER
{
    NDIS_HANDLE MiniportAdapterHandle;
    PDEVICE_OBJECT Pdo;
    MRVL_SDIO Sdio;
    MRVL_SDIO_REGS Regs;
    MRVL_PORTS Ports;
    ULONG IoPort;
    KMUTEX CmdLock;
    USHORT CmdSequence;
    PUCHAR CmdBuffer;
    PUCHAR RespBuffer;
    UCHAR MpRegs[MRVL_MP_REGS_LENGTH];
    UCHAR PermanentAddress[MRVL_ADDRESS_LENGTH];
    UCHAR CurrentAddress[MRVL_ADDRESS_LENGTH];
    ULONG FwRelease;
    USHORT MpEndPort;
    ULONG FwCapInfo;
    ULONG Dot11nDevCap;
    UCHAR DevMcsSupport;
    ULONG PacketFilter;
    ULONG LookaheadSize;
    NDIS_SPIN_LOCK Lock;
    PMRVL_BSS_ENTRY Bss;
    ULONG BssCount;
    BOOLEAN ScanPending;
    KEVENT ScanIdle;
    LONG Halting;
    LONG WorkItemsPending;
    KEVENT WorkItemsDrainedEvent;
    KSPIN_LOCK WorkItemLock;
    PUCHAR RxBuffer;
    PUCHAR TxWire;
    PUCHAR TxFrame;
    PKTHREAD ServiceThread;
    KEVENT ServiceStop;
    KEVENT ServiceWake;
    volatile LONG CardInterruptPending;
    LIST_ENTRY TxQueue;
    KSPIN_LOCK TxLock;
    NDIS_HANDLE RxNblPool;
    PNET_BUFFER_LIST RxHead;
    PNET_BUFFER_LIST RxTail;
    ULONG RxCount;
    LONG OutstandingRx;
    KEVENT RxDrained;
    LONG Paused;
    volatile LONG EventFlags;
    MRVL_REORDER Reorder;
    volatile LONG ReorderPending;
    volatile LONG PsState;
    ULONGLONG PsWakeStart;
    ULONG PowerSavingLevel;
    MRVL_BA_REQUEST PendingAddba[MRVL_BA_PENDING_MAX];
    ULONG PendingAddbaCount;
    UCHAR PendingDelba;
    UCHAR PendingDelbaPeer[MRVL_BA_MAX_TID][MRVL_ADDRESS_LENGTH];
    MRVL_TX_BA TxBa;
    KMUTEX EventLock;
    ULONG DisconnectEvent;
    USHORT DisconnectReason;
    UCHAR DesiredSsid[DOT11_SSID_MAX_LENGTH];
    ULONG DesiredSsidLength;
    UCHAR DesiredBssid[MRVL_ADDRESS_LENGTH];
    BOOLEAN HasDesiredBssid;
    ULONG AuthAlgorithm;
    ULONG UnicastCipher;
    ULONG MulticastCipher;
    ULONG DefaultKeyId;
    BOOLEAN Associated;
    UCHAR ConnectedBssid[MRVL_ADDRESS_LENGTH];
    UCHAR ConnectedChannel;
    LONG ConnectedRssi;
    ULONG64 LinkSpeed;
    PNDIS_OID_REQUEST PendingConnect;
    LONG64 TxOkCount;
    LONG64 TxErrCount;
    LONG64 RxOkCount;
    NTSTATUS LastIoStatus;
    BOOLEAN RadioOn;
    ULONG AutoConfigEnabled;
    ULONG Dot11PacketFilter;
} MRVL_ADAPTER, *PMRVL_ADAPTER;

#define MRVL_CMD_LOCK_HELD(_Adapter) ((_Adapter)->CmdLock.OwnerThread == KeGetCurrentThread())

PVOID
MrvlAllocate(
    _In_ SIZE_T Size);

VOID
MrvlFree(
    _In_ PVOID Buffer);

NTSTATUS
MrvlChipBringUp(
    _Inout_ PMRVL_ADAPTER Adapter);

VOID
MrvlChipTearDown(
    _Inout_ PMRVL_ADAPTER Adapter);

NTSTATUS
MrvlCmdExchange(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ USHORT CmdId,
    _In_reads_bytes_opt_(BodyLength) const UCHAR *Body,
    _In_ ULONG BodyLength,
    _Out_writes_bytes_to_opt_(ResponseCapacity, *ResponseLength) PUCHAR Response,
    _In_ ULONG ResponseCapacity,
    _Out_opt_ PULONG ResponseLength);

NTSTATUS
MrvlCmdExchangeTimeout(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ USHORT CmdId,
    _In_reads_bytes_opt_(BodyLength) const UCHAR *Body,
    _In_ ULONG BodyLength,
    _Out_writes_bytes_to_opt_(ResponseCapacity, *ResponseLength) PUCHAR Response,
    _In_ ULONG ResponseCapacity,
    _Out_opt_ PULONG ResponseLength,
    _In_ ULONG TimeoutMs);

NTSTATUS
MrvlIoStart(
    _Inout_ PMRVL_ADAPTER Adapter);

VOID
MrvlIoStop(
    _Inout_ PMRVL_ADAPTER Adapter);

BOOLEAN
MrvlIsAssociated(
    _In_ PMRVL_ADAPTER Adapter);

VOID
MrvlIoWake(
    _Inout_ PMRVL_ADAPTER Adapter);

SDBUS_CALLBACK_ROUTINE MrvlIoCardInterrupt;

NTSTATUS
MrvlIoDrain(
    _Inout_ PMRVL_ADAPTER Adapter,
    _Out_ PBOOLEAN GotResponse);

VOID
MrvlIoIndicateRx(
    _Inout_ PMRVL_ADAPTER Adapter);

VOID
MrvlIoProcessEvents(
    _Inout_ PMRVL_ADAPTER Adapter);

VOID
MrvlIoQueueSend(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ ULONG SendFlags);

VOID
MrvlIoFailQueuedSends(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ NDIS_STATUS Status);

VOID
MrvlIoReturnNbls(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ PNET_BUFFER_LIST NetBufferLists);

MRVL_REORDER_RELEASE MrvlIoDeliverRx;
MRVL_REORDER_RELEASE MrvlIoDiscardRx;

VOID
MrvlIoResetReorder(
    _Inout_ PMRVL_ADAPTER Adapter);

VOID
MrvlIoStartTxBa(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ BOOLEAN Ht);

BOOLEAN
MrvlPsCardAwake(
    _In_ PMRVL_ADAPTER Adapter);

VOID
MrvlPsInterrupted(
    _Inout_ PMRVL_ADAPTER Adapter);

VOID
MrvlPsHandleEvent(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ ULONG EventId);

BOOLEAN
MrvlPsHandleResponse(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length);

NTSTATUS
MrvlPsServiceLocked(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ BOOLEAN SendPending,
    _In_ ULONGLONG Now);

NTSTATUS
MrvlPsWakeLocked(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ ULONG TimeoutMs);

NDIS_STATUS
MrvlPsSetLevel(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ ULONG Level);

NDIS_STATUS
MrvlConnectRequest(
    _Inout_ PMRVL_ADAPTER Adapter,
    _Inout_ PNDIS_OID_REQUEST Request);

NDIS_STATUS
MrvlDisconnectRequest(
    _Inout_ PMRVL_ADAPTER Adapter);

VOID
MrvlConnectionLost(
    _Inout_ PMRVL_ADAPTER Adapter);

NTSTATUS
MrvlSetKey(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ BOOLEAN Pairwise,
    _In_ ULONG Algorithm,
    _In_ BOOLEAN Delete,
    _In_reads_bytes_(KeyLength) const UCHAR *Key,
    _In_ ULONG KeyLength);

NTSTATUS
MrvlSetMacControl(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ USHORT Action);

PMRVL_BSS_ENTRY
MrvlFindBss(
    _In_ PMRVL_ADAPTER Adapter,
    _In_reads_bytes_(SsidLength) const UCHAR *Ssid,
    _In_ ULONG SsidLength,
    _In_opt_ const UCHAR *Bssid,
    _Out_ PMRVL_BSS_ENTRY Copy);

NTSTATUS
MrvlRunScan(
    _Inout_ PMRVL_ADAPTER Adapter,
    _Out_ PULONG Count);

NDIS_STATUS
MrvlOidScanRequest(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ PNDIS_OID_REQUEST Request);

NDIS_STATUS
MrvlOidEnumBssList(
    _In_ PMRVL_ADAPTER Adapter,
    _Inout_ PNDIS_OID_REQUEST Request);

VOID
MrvlFlushBssList(
    _Inout_ PMRVL_ADAPTER Adapter);

VOID
MrvlCancelScan(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ PVOID RequestId);

BOOLEAN
MrvlQueueWorkItem(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ NDIS_IO_WORKITEM_ROUTINE Routine,
    _In_opt_ PVOID Context);

VOID
MrvlCompleteWorkItem(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ NDIS_HANDLE WorkItem);

VOID
MrvlIndicateDot11Status(
    _In_ PMRVL_ADAPTER Adapter,
    _In_ NDIS_STATUS StatusCode,
    _In_reads_bytes_(BufferSize) PVOID Buffer,
    _In_ ULONG BufferSize);

extern NDIS_OID MrvlSupportedOids[];
extern ULONG MrvlSupportedOidCount;

NDIS_STATUS
NTAPI
MrvlMiniportOidRequest(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_OID_REQUEST OidRequest);
