/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Native 802.11 data frame conversion to and from the firmware's SDIO data packets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define MRVL_TXPD_LEN               20
#define MRVL_TXPD_PRIORITY_OFFSET   12
#define MRVL_RXPD_LEN               19
#define MRVL_DOT11_HDR_LEN          24
#define MRVL_SNAP_LEN               8
#define MRVL_ETH_HDR_LEN            14
#define MRVL_ETH_MAX_PAYLOAD        1500
#define MRVL_DATA_MAX_WIRE          (MRVL_SDIO_HDR_LEN + MRVL_TXPD_LEN + MRVL_ETH_HDR_LEN + MRVL_ETH_MAX_PAYLOAD)
#define MRVL_DOT11_FC0_DATA         0x08
#define MRVL_DOT11_FC1_DIR_MASK     0x03
#define MRVL_DOT11_FC1_TODS         0x01
#define MRVL_DOT11_FC1_FROMDS       0x02
#define MRVL_DOT11_FC1_PROTECTED    0x40
#define MRVL_ETHERTYPE_EAPOL        0x888E
#define MRVL_EVENT_HDR_LEN          8
#define MRVL_RXPD_TYPE_OFFSET       6
#define MRVL_RXPD_SEQ_OFFSET        8
#define MRVL_RXPD_PRIORITY_OFFSET   10
#define MRVL_RX_SEQ_MASK            0x0FFF
#define MRVL_RX_PKT_TYPE_AMSDU      0xE6
#define MRVL_RX_PKT_TYPE_BAR        0xE7

typedef struct _MRVL_RX_INFO
{
    UCHAR Rate;
} MRVL_RX_INFO, *PMRVL_RX_INFO;

typedef struct _MRVL_RX_PD
{
    USHORT PktType;
    USHORT Seq;
    UCHAR Priority;
} MRVL_RX_PD, *PMRVL_RX_PD;

NTSTATUS
MrvlFrameBuildTx(
    _Out_writes_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _In_reads_bytes_(FrameLength) const UCHAR *Frame,
    _In_ ULONG FrameLength,
    _Out_ PULONG WireLength,
    _Out_ PUSHORT EtherType);

NTSTATUS
MrvlFrameParseRx(
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length,
    _In_reads_bytes_(MRVL_ADDRESS_LENGTH) const UCHAR *Bssid,
    _Out_writes_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _Out_ PULONG FrameLength,
    _Out_ PMRVL_RX_INFO Info);

NTSTATUS
MrvlFrameAmsduNext(
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length,
    _In_reads_bytes_(MRVL_ADDRESS_LENGTH) const UCHAR *Bssid,
    _Inout_ PULONG Offset,
    _Out_writes_bytes_opt_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _Out_ PULONG FrameLength);

NTSTATUS
MrvlFrameRxPd(
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length,
    _Out_ PMRVL_RX_PD Pd);

NTSTATUS
MrvlEventParse(
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length,
    _Out_ PULONG EventId);

USHORT
MrvlEventReason(
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length);
