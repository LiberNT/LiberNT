/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell 802_11_KEY_MATERIAL command construction
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mrvlwifi.h"

static
VOID
MrvlKeyPutLe16(
    _Out_ PUCHAR Destination,
    _In_ USHORT Value)
{
    Destination[0] = (UCHAR)Value;
    Destination[1] = (UCHAR)(Value >> 8);
}

NTSTATUS
MrvlKeyBuild(
    _Out_writes_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _In_ UCHAR KeyType,
    _In_ BOOLEAN Unicast,
    _In_ BOOLEAN Enable,
    _In_reads_bytes_(KeyLength) const UCHAR *Key,
    _In_ ULONG KeyLength,
    _Out_ PULONG Length)
{
    ULONG Needed;
    USHORT Info;

    ASSERT(Buffer != NULL);
    ASSERT(Length != NULL);

    *Length = 0;
    if (Key == NULL ||
        (KeyType == MRVL_KEY_TYPE_AES && KeyLength != MRVL_KEY_LEN_CCMP) ||
        (KeyType == MRVL_KEY_TYPE_TKIP && KeyLength != MRVL_KEY_LEN_TKIP) ||
        (KeyType != MRVL_KEY_TYPE_AES && KeyType != MRVL_KEY_TYPE_TKIP))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Needed = 2 + MRVL_TLV_HDR_LEN + MRVL_KEY_FIXED_LEN + KeyLength;
    if (BufferLength < Needed)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    Info = Unicast ? MRVL_KEY_INFO_UNICAST : MRVL_KEY_INFO_MCAST;
    if (Enable)
    {
        Info |= MRVL_KEY_INFO_ENABLED;
    }

    MrvlKeyPutLe16(Buffer, MRVL_KEY_ACTION_SET);
    MrvlKeyPutLe16(Buffer + 2, MRVL_TLV_KEY_MATERIAL);
    MrvlKeyPutLe16(Buffer + 4, (USHORT)(MRVL_KEY_FIXED_LEN + KeyLength));
    MrvlKeyPutLe16(Buffer + 6, KeyType);
    MrvlKeyPutLe16(Buffer + 8, Info);
    MrvlKeyPutLe16(Buffer + 10, (USHORT)KeyLength);
    RtlCopyMemory(Buffer + 12, Key, KeyLength);
    *Length = Needed;
    return STATUS_SUCCESS;
}
