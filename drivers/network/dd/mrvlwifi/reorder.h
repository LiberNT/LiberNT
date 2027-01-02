/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Block Ack receive reordering and the firmware's block ack commands and events
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define MRVL_BA_MAX_TID                 8
#define MRVL_BA_WIN_MAX                 64
#define MRVL_BA_SEQ_MODULO              4096
#define MRVL_BA_SEQ_MASK                (MRVL_BA_SEQ_MODULO - 1)
#define MRVL_BA_SEQ_HALF                2048
#define MRVL_BA_TIMEOUT_100NS           (100 * 10000ULL)

#define MRVL_CMD_11N_ADDBA_REQ          0x00CE
#define MRVL_CMD_11N_ADDBA_RSP          0x00CF
#define MRVL_CMD_11N_DELBA              0x00D0
#define MRVL_EVENT_ADDBA                0x33
#define MRVL_EVENT_DELBA                0x34
#define MRVL_EVENT_BA_STREAM_TIMEOUT    0x37

#define MRVL_BA_ADDBA_REQ_LENGTH        14
#define MRVL_BA_ADDBA_RSP_LENGTH        16
#define MRVL_BA_DELBA_LENGTH            12
#define MRVL_BA_TIMEOUT_EVENT_LENGTH    8
#define MRVL_BA_PARAM_AMSDU             0x0001
#define MRVL_BA_PARAM_IMMEDIATE         0x0002
#define MRVL_BA_PARAM_TID_SHIFT         2
#define MRVL_BA_PARAM_TID_MASK          0x003C
#define MRVL_BA_PARAM_WIN_SHIFT         6
#define MRVL_BA_PARAM_WIN_MASK          0xFFC0
#define MRVL_BA_DELBA_INITIATOR         0x0800
#define MRVL_BA_DELBA_TID_SHIFT         12
#define MRVL_BA_STATUS_SUCCESS          0
#define MRVL_BA_STATUS_DECLINED         37
#define MRVL_BA_REASON_TIMEOUT          39
#define MRVL_BA_RESULT_TIMEOUT          2
#define MRVL_BA_TX_WIN_SIZE             64
#define MRVL_BA_TX_TIMEOUT              0xFFFF
#define MRVL_BA_TX_STREAMS_MAX          2
#define MRVL_BA_TX_PACKET_THRESHOLD     16
#define MRVL_BA_TX_TID_VOICE            6

typedef
VOID
MRVL_REORDER_RELEASE(
    _In_ PVOID Context,
    _In_ PVOID Packet);
typedef MRVL_REORDER_RELEASE *PMRVL_REORDER_RELEASE;

typedef struct _MRVL_REORDER_STREAM
{
    BOOLEAN Active;
    USHORT WinStart;
    USHORT WinSize;
    USHORT Head;
    ULONG Buffered;
    PVOID Slot[MRVL_BA_WIN_MAX];
    ULONGLONG Arrival[MRVL_BA_WIN_MAX];
} MRVL_REORDER_STREAM, *PMRVL_REORDER_STREAM;

typedef struct _MRVL_REORDER
{
    MRVL_REORDER_STREAM Stream[MRVL_BA_MAX_TID];
    ULONG Buffered;
    PMRVL_REORDER_RELEASE Deliver;
    PMRVL_REORDER_RELEASE Discard;
    PVOID Context;
} MRVL_REORDER, *PMRVL_REORDER;

typedef struct _MRVL_BA_REQUEST
{
    UCHAR Peer[MRVL_ADDRESS_LENGTH];
    UCHAR DialogToken;
    USHORT Param;
    USHORT Timeout;
    USHORT Ssn;
} MRVL_BA_REQUEST, *PMRVL_BA_REQUEST;

typedef enum _MRVL_TX_BA_STATE
{
    MrvlTxBaIdle,
    MrvlTxBaWanted,
    MrvlTxBaRequested,
    MrvlTxBaActive,
    MrvlTxBaTeardown,
    MrvlTxBaRefused
} MRVL_TX_BA_STATE;

typedef struct _MRVL_TX_BA
{
    BOOLEAN Enabled;
    UCHAR DialogToken;
    UCHAR State[MRVL_BA_MAX_TID];
    USHORT Packets[MRVL_BA_MAX_TID];
} MRVL_TX_BA, *PMRVL_TX_BA;

VOID
MrvlReorderInit(
    _Out_ PMRVL_REORDER Reorder,
    _In_ PMRVL_REORDER_RELEASE Deliver,
    _In_ PMRVL_REORDER_RELEASE Discard,
    _In_opt_ PVOID Context);

VOID
MrvlReorderStart(
    _Inout_ PMRVL_REORDER Reorder,
    _In_ ULONG Tid,
    _In_ USHORT Ssn,
    _In_ USHORT WinSize);

VOID
MrvlReorderStop(
    _Inout_ PMRVL_REORDER Reorder,
    _In_ ULONG Tid);

VOID
MrvlReorderReset(
    _Inout_ PMRVL_REORDER Reorder);

VOID
MrvlReorderRx(
    _Inout_ PMRVL_REORDER Reorder,
    _In_ ULONG Tid,
    _In_ USHORT Seq,
    _In_ PVOID Packet,
    _In_ ULONGLONG Now);

VOID
MrvlReorderBar(
    _Inout_ PMRVL_REORDER Reorder,
    _In_ ULONG Tid,
    _In_ USHORT Ssn);

VOID
MrvlReorderExpire(
    _Inout_ PMRVL_REORDER Reorder,
    _In_ ULONGLONG Now);

NTSTATUS
MrvlBaParseAddba(
    _In_reads_bytes_(Length) const UCHAR *Body,
    _In_ ULONG Length,
    _Out_ PMRVL_BA_REQUEST Request);

USHORT
MrvlBaBuildAddbaRsp(
    _In_ const MRVL_BA_REQUEST *Request,
    _Out_writes_bytes_(MRVL_BA_ADDBA_RSP_LENGTH) PUCHAR Body,
    _Out_ PUSHORT WinSize);

NTSTATUS
MrvlBaParseAddbaRsp(
    _In_reads_bytes_(Length) const UCHAR *Body,
    _In_ ULONG Length);

NTSTATUS
MrvlBaParseDelba(
    _In_reads_bytes_(Length) const UCHAR *Body,
    _In_ ULONG Length,
    _Out_ PULONG Tid,
    _Out_ PBOOLEAN Initiator);

NTSTATUS
MrvlBaParseTimeout(
    _In_reads_bytes_(Length) const UCHAR *Body,
    _In_ ULONG Length,
    _Out_ PULONG Tid,
    _Out_writes_bytes_(MRVL_ADDRESS_LENGTH) PUCHAR Peer,
    _Out_ PBOOLEAN Originator);

VOID
MrvlBaBuildDelba(
    _In_ ULONG Tid,
    _In_reads_bytes_(MRVL_ADDRESS_LENGTH) const UCHAR *Peer,
    _In_ BOOLEAN Initiator,
    _In_ USHORT Reason,
    _Out_writes_bytes_(MRVL_BA_DELBA_LENGTH) PUCHAR Body);

VOID
MrvlTxBaReset(
    _Inout_ PMRVL_TX_BA TxBa,
    _In_ BOOLEAN Enabled);

BOOLEAN
MrvlTxBaCount(
    _Inout_ PMRVL_TX_BA TxBa,
    _In_ ULONG Tid);

BOOLEAN
MrvlTxBaNextRequest(
    _Inout_ PMRVL_TX_BA TxBa,
    _In_reads_bytes_(MRVL_ADDRESS_LENGTH) const UCHAR *Peer,
    _Out_ PULONG Tid,
    _Out_writes_bytes_(MRVL_BA_ADDBA_REQ_LENGTH) PUCHAR Body);

VOID
MrvlTxBaRequestDone(
    _Inout_ PMRVL_TX_BA TxBa,
    _In_ ULONG Tid,
    _In_ NTSTATUS Status,
    _In_reads_bytes_opt_(Length) const UCHAR *Response,
    _In_ ULONG Length);

VOID
MrvlTxBaStop(
    _Inout_ PMRVL_TX_BA TxBa,
    _In_ ULONG Tid);

BOOLEAN
MrvlTxBaTimeout(
    _Inout_ PMRVL_TX_BA TxBa,
    _In_ ULONG Tid);

BOOLEAN
MrvlTxBaNextTeardown(
    _Inout_ PMRVL_TX_BA TxBa,
    _Out_ PULONG Tid);
