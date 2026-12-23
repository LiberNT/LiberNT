/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell 802_11_SCAN command construction and scan result parsing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mrvlwifi.h"

static const UCHAR MrvlScanRates[] = MRVL_SCAN_RATES_INIT;

const MRVL_SCAN_CHANNEL MrvlScanChannels[MRVL_SCAN_CHANNEL_COUNT] =
{
    { MRVL_SCAN_BAND_2GHZ, 1, FALSE }, { MRVL_SCAN_BAND_2GHZ, 2, FALSE }, { MRVL_SCAN_BAND_2GHZ, 3, FALSE },
    { MRVL_SCAN_BAND_2GHZ, 4, FALSE }, { MRVL_SCAN_BAND_2GHZ, 5, FALSE }, { MRVL_SCAN_BAND_2GHZ, 6, FALSE },
    { MRVL_SCAN_BAND_2GHZ, 7, FALSE }, { MRVL_SCAN_BAND_2GHZ, 8, FALSE }, { MRVL_SCAN_BAND_2GHZ, 9, FALSE },
    { MRVL_SCAN_BAND_2GHZ, 10, FALSE }, { MRVL_SCAN_BAND_2GHZ, 11, FALSE },
    { MRVL_SCAN_BAND_5GHZ, 36, FALSE }, { MRVL_SCAN_BAND_5GHZ, 40, FALSE }, { MRVL_SCAN_BAND_5GHZ, 44, FALSE },
    { MRVL_SCAN_BAND_5GHZ, 48, FALSE }, { MRVL_SCAN_BAND_5GHZ, 52, TRUE }, { MRVL_SCAN_BAND_5GHZ, 56, TRUE },
    { MRVL_SCAN_BAND_5GHZ, 60, TRUE }, { MRVL_SCAN_BAND_5GHZ, 64, TRUE }, { MRVL_SCAN_BAND_5GHZ, 100, TRUE },
    { MRVL_SCAN_BAND_5GHZ, 104, TRUE }, { MRVL_SCAN_BAND_5GHZ, 108, TRUE }, { MRVL_SCAN_BAND_5GHZ, 112, TRUE },
    { MRVL_SCAN_BAND_5GHZ, 116, TRUE }, { MRVL_SCAN_BAND_5GHZ, 120, TRUE }, { MRVL_SCAN_BAND_5GHZ, 124, TRUE },
    { MRVL_SCAN_BAND_5GHZ, 128, TRUE }, { MRVL_SCAN_BAND_5GHZ, 132, TRUE }, { MRVL_SCAN_BAND_5GHZ, 136, TRUE },
    { MRVL_SCAN_BAND_5GHZ, 140, TRUE }, { MRVL_SCAN_BAND_5GHZ, 149, FALSE }, { MRVL_SCAN_BAND_5GHZ, 153, FALSE },
    { MRVL_SCAN_BAND_5GHZ, 157, FALSE }, { MRVL_SCAN_BAND_5GHZ, 161, FALSE }, { MRVL_SCAN_BAND_5GHZ, 165, FALSE },
};

static
VOID
MrvlScanPutLe16(
    _Out_ PUCHAR Destination,
    _In_ USHORT Value)
{
    Destination[0] = (UCHAR)Value;
    Destination[1] = (UCHAR)(Value >> 8);
}

static
USHORT
MrvlScanGetLe16(
    _In_ const UCHAR *Source)
{
    return (USHORT)(Source[0] | (Source[1] << 8));
}

NTSTATUS
MrvlScanBuild(
    _Out_writes_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _In_reads_bytes_opt_(SsidLength) const UCHAR *Ssid,
    _In_ ULONG SsidLength,
    _In_reads_(ChannelCount) const MRVL_SCAN_CHANNEL *Channels,
    _In_ ULONG ChannelCount,
    _Out_ PULONG Length)
{
    ULONG Offset;
    ULONG i;
    ULONG Needed;

    ASSERT(Buffer != NULL);
    ASSERT(Length != NULL);

    *Length = 0;

    if (ChannelCount == 0 ||
        ChannelCount > MRVL_SCAN_MAX_CHANNELS ||
        Channels == NULL ||
        SsidLength > MRVL_SCAN_MAX_SSID_LENGTH ||
        (SsidLength != 0 && Ssid == NULL))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Needed = MRVL_SCAN_FIXED_LEN;
    if (SsidLength != 0)
    {
        Needed += MRVL_TLV_HDR_LEN + 1 + SsidLength;
    }
    Needed += MRVL_TLV_HDR_LEN + ChannelCount * MRVL_SCAN_CHAN_ENTRY_LEN;
    Needed += MRVL_TLV_HDR_LEN + sizeof(MrvlScanRates);
    if (Needed > MRVL_CMD_MAX_BODY)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (BufferLength < Needed)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    for (i = 0; i < ChannelCount; i++)
    {
        if (Channels[i].Number == 0 || Channels[i].Band > MRVL_SCAN_BAND_5GHZ)
        {
            return STATUS_INVALID_PARAMETER;
        }
    }

    RtlZeroMemory(Buffer, Needed);
    Buffer[0] = MRVL_BSS_MODE_ANY;
    Offset = MRVL_SCAN_FIXED_LEN;

    if (SsidLength != 0)
    {
        MrvlScanPutLe16(Buffer + Offset, MRVL_TLV_WILDCARDSSID);
        MrvlScanPutLe16(Buffer + Offset + 2, (USHORT)(1 + SsidLength));
        Buffer[Offset + 4] = 0;
        RtlCopyMemory(Buffer + Offset + 5, Ssid, SsidLength);
        Offset += MRVL_TLV_HDR_LEN + 1 + SsidLength;
    }

    MrvlScanPutLe16(Buffer + Offset, MRVL_TLV_CHANLIST);
    MrvlScanPutLe16(Buffer + Offset + 2, (USHORT)(ChannelCount * MRVL_SCAN_CHAN_ENTRY_LEN));
    Offset += MRVL_TLV_HDR_LEN;
    for (i = 0; i < ChannelCount; i++)
    {
        Buffer[Offset] = Channels[i].Band;
        Buffer[Offset + 1] = Channels[i].Number;
        Buffer[Offset + 2] = Channels[i].Passive ? MRVL_SCAN_MODE_PASSIVE | MRVL_SCAN_MODE_DISABLE_FILT : MRVL_SCAN_MODE_DISABLE_FILT;
        MrvlScanPutLe16(Buffer + Offset + 3, 0);
        MrvlScanPutLe16(Buffer + Offset + 5, Channels[i].Passive ? MRVL_SCAN_PASSIVE_TIME_MS : MRVL_SCAN_ACTIVE_TIME_MS);
        Offset += MRVL_SCAN_CHAN_ENTRY_LEN;
    }

    MrvlScanPutLe16(Buffer + Offset, MRVL_TLV_RATES);
    MrvlScanPutLe16(Buffer + Offset + 2, sizeof(MrvlScanRates));
    RtlCopyMemory(Buffer + Offset + MRVL_TLV_HDR_LEN, MrvlScanRates, sizeof(MrvlScanRates));
    Offset += MRVL_TLV_HDR_LEN + sizeof(MrvlScanRates);

    ASSERT(Offset == Needed);
    *Length = Offset;
    return STATUS_SUCCESS;
}

static
BOOLEAN
MrvlScanCopyIes(
    _Inout_ PMRVL_BSS_ENTRY Entry,
    _In_reads_bytes_(Length) const UCHAR *Ie,
    _In_ ULONG Length,
    _In_ UCHAR DefaultChannel)
{
    ULONG Offset = 0;
    ULONG Kept = 0;
    BOOLEAN Truncated = FALSE;

    Entry->IeLength = 0;
    Entry->SsidLength = 0;
    Entry->Channel = DefaultChannel;

    while (Length - Offset >= 2)
    {
        UCHAR Id = Ie[Offset];
        UCHAR ElementLength = Ie[Offset + 1];
        ULONG Total = 2 + (ULONG)ElementLength;

        if (Total > Length - Offset)
        {
            return FALSE;
        }

        if (Id == MRVL_IE_SSID && ElementLength <= MRVL_SCAN_MAX_SSID_LENGTH)
        {
            Entry->SsidLength = ElementLength;
            RtlCopyMemory(Entry->Ssid, Ie + Offset + 2, ElementLength);
        }
        else if (Id == MRVL_IE_DS_PARAMS && ElementLength == 1)
        {
            Entry->Channel = Ie[Offset + 2];
        }

        if (!Truncated && Kept + Total <= MRVL_BSS_MAX_IE_LENGTH)
        {
            RtlCopyMemory(Entry->Ie + Kept, Ie + Offset, Total);
            Kept += Total;
        }
        else
        {
            Truncated = TRUE;
        }
        Offset += Total;
    }

    if (Offset != Length)
    {
        return FALSE;
    }

    Entry->IeLength = (USHORT)Kept;
    return TRUE;
}

NTSTATUS
MrvlScanParse(
    _In_reads_bytes_(Length) const UCHAR *Body,
    _In_ ULONG Length,
    _In_ UCHAR DefaultChannel,
    _Out_writes_to_(Capacity, *Count) PMRVL_BSS_ENTRY Entries,
    _In_ ULONG Capacity,
    _Out_ PULONG Count)
{
    ULONG BssBytes;
    ULONG Sets;
    ULONG Offset;
    ULONG Parsed = 0;
    ULONG i;

    ASSERT(Body != NULL);
    ASSERT(Entries != NULL);
    ASSERT(Count != NULL);

    *Count = 0;

    if (Length < MRVL_SCAN_RSP_FIXED_LEN)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }

    BssBytes = MrvlScanGetLe16(Body);
    Sets = Body[2];
    if (Sets > MRVL_SCAN_MAX_RESULTS || BssBytes > Length - MRVL_SCAN_RSP_FIXED_LEN)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }

    Offset = MRVL_SCAN_RSP_FIXED_LEN;
    BssBytes += MRVL_SCAN_RSP_FIXED_LEN;

    for (i = 0; i < Sets && Offset < BssBytes; i++)
    {
        ULONG BeaconSize;
        PMRVL_BSS_ENTRY Entry;
        const UCHAR *Beacon;

        if (BssBytes - Offset < 2)
        {
            return STATUS_DEVICE_PROTOCOL_ERROR;
        }
        BeaconSize = MrvlScanGetLe16(Body + Offset);
        Offset += 2;
        if (BeaconSize < MRVL_SCAN_BSS_FIXED_LEN || BeaconSize > BssBytes - Offset)
        {
            return STATUS_DEVICE_PROTOCOL_ERROR;
        }
        Beacon = Body + Offset;
        Offset += BeaconSize;

        if (Parsed >= Capacity)
        {
            continue;
        }

        Entry = &Entries[Parsed];
        RtlZeroMemory(Entry, sizeof(*Entry));
        RtlCopyMemory(Entry->Bssid, Beacon, MRVL_ADDRESS_LENGTH);
        Entry->RssiDbm = -(LONG)Beacon[6];
        Entry->Timestamp = (ULONGLONG)MrvlScanGetLe16(Beacon + 7) |
                           ((ULONGLONG)MrvlScanGetLe16(Beacon + 9) << 16) |
                           ((ULONGLONG)MrvlScanGetLe16(Beacon + 11) << 32) |
                           ((ULONGLONG)MrvlScanGetLe16(Beacon + 13) << 48);
        Entry->BeaconPeriod = MrvlScanGetLe16(Beacon + 15);
        Entry->Capability = MrvlScanGetLe16(Beacon + 17);

        if (!MrvlScanCopyIes(Entry, Beacon + MRVL_SCAN_BSS_FIXED_LEN, BeaconSize - MRVL_SCAN_BSS_FIXED_LEN, DefaultChannel))
        {
            return STATUS_DEVICE_PROTOCOL_ERROR;
        }
        Parsed++;
    }

    *Count = Parsed;
    return STATUS_SUCCESS;
}
