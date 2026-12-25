/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell 802_11_KEY_MATERIAL command construction
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define MRVL_KEY_ACTION_SET         1
#define MRVL_TLV_KEY_MATERIAL       0x0100
#define MRVL_KEY_TYPE_TKIP          1
#define MRVL_KEY_TYPE_AES           2
#define MRVL_KEY_INFO_MCAST         0x0001
#define MRVL_KEY_INFO_UNICAST       0x0002
#define MRVL_KEY_INFO_ENABLED       0x0004
#define MRVL_KEY_LEN_CCMP           16
#define MRVL_KEY_LEN_TKIP           32
#define MRVL_KEY_FIXED_LEN          6
#define MRVL_KEY_BODY_MAX           (2 + MRVL_TLV_HDR_LEN + MRVL_KEY_FIXED_LEN + MRVL_KEY_LEN_TKIP)

NTSTATUS
MrvlKeyBuild(
    _Out_writes_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _In_ UCHAR KeyType,
    _In_ BOOLEAN Unicast,
    _In_ BOOLEAN Enable,
    _In_reads_bytes_(KeyLength) const UCHAR *Key,
    _In_ ULONG KeyLength,
    _Out_ PULONG Length);
