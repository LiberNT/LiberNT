/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell 802_11_SCAN command construction and scan result parsing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define MRVL_TLV_HDR_LEN            4
#define MRVL_TLV_SSID               0x0000
#define MRVL_TLV_RATES              0x0001
#define MRVL_TLV_CHANLIST           0x0101
#define MRVL_TLV_NUMPROBES          0x0102
#define MRVL_TLV_WILDCARDSSID       0x0112

#define MRVL_BSS_MODE_ANY           3

#define MRVL_SCAN_BAND_2GHZ         0
#define MRVL_SCAN_BAND_5GHZ         1
#define MRVL_SCAN_MODE_PASSIVE      0x01
#define MRVL_SCAN_MODE_DISABLE_FILT 0x02
#define MRVL_SCAN_ACTIVE_TIME_MS    40
#define MRVL_SCAN_PASSIVE_TIME_MS   110
#define MRVL_SCAN_CHANNEL_COUNT     35
#define MRVL_SCAN_MAX_CHANNELS      14
#define MRVL_SCAN_CHAN_ENTRY_LEN    7
#define MRVL_SCAN_MAX_SSID_LENGTH   32
#define MRVL_SCAN_MAX_RESULTS       64
#define MRVL_SCAN_FIXED_LEN         7
#define MRVL_SCAN_RSP_FIXED_LEN     3
#define MRVL_SCAN_BSS_FIXED_LEN     19

#define MRVL_BSS_MAX_IE_LENGTH      512
#define MRVL_BSS_MAX_ENTRIES        32

#define MRVL_SCAN_RATES_INIT { 0x82, 0x84, 0x8B, 0x96, 0x0C, 0x12, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6C }

#define MRVL_IE_SSID                0
#define MRVL_IE_DS_PARAMS           3

typedef struct _MRVL_SCAN_CHANNEL
{
    UCHAR Band;
    UCHAR Number;
    BOOLEAN Passive;
} MRVL_SCAN_CHANNEL, *PMRVL_SCAN_CHANNEL;

extern const MRVL_SCAN_CHANNEL MrvlScanChannels[MRVL_SCAN_CHANNEL_COUNT];

typedef struct _MRVL_BSS_ENTRY
{
    UCHAR Bssid[MRVL_ADDRESS_LENGTH];
    LONG RssiDbm;
    USHORT BeaconPeriod;
    USHORT Capability;
    ULONGLONG Timestamp;
    UCHAR Channel;
    UCHAR SsidLength;
    UCHAR Ssid[MRVL_SCAN_MAX_SSID_LENGTH];
    USHORT IeLength;
    UCHAR Ie[MRVL_BSS_MAX_IE_LENGTH];
} MRVL_BSS_ENTRY, *PMRVL_BSS_ENTRY;

NTSTATUS
MrvlScanBuild(
    _Out_writes_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _In_reads_bytes_opt_(SsidLength) const UCHAR *Ssid,
    _In_ ULONG SsidLength,
    _In_reads_(ChannelCount) const MRVL_SCAN_CHANNEL *Channels,
    _In_ ULONG ChannelCount,
    _Out_ PULONG Length);

NTSTATUS
MrvlScanParse(
    _In_reads_bytes_(Length) const UCHAR *Body,
    _In_ ULONG Length,
    _In_ UCHAR DefaultChannel,
    _Out_writes_to_(Capacity, *Count) PMRVL_BSS_ENTRY Entries,
    _In_ ULONG Capacity,
    _Out_ PULONG Count);
