/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Native 802.11 data frame conversion to and from the firmware's SDIO data packets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mrvlwifi.h"

static
VOID
MrvlFramePutLe16(
    _Out_ PUCHAR Destination,
    _In_ USHORT Value)
{
    Destination[0] = (UCHAR)Value;
    Destination[1] = (UCHAR)(Value >> 8);
}

static
USHORT
MrvlFrameGetLe16(
    _In_ const UCHAR *Source)
{
    return (USHORT)(Source[0] | (Source[1] << 8));
}

NTSTATUS
MrvlFrameBuildTx(
    _Out_writes_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _In_reads_bytes_(FrameLength) const UCHAR *Frame,
    _In_ ULONG FrameLength,
    _Out_ PULONG WireLength,
    _Out_ PUSHORT EtherType)
{
    const UCHAR *Snap;
    ULONG PayloadLength;
    ULONG Used;
    ULONG Wire;

    ASSERT(Buffer != NULL);
    ASSERT(Frame != NULL);
    ASSERT(WireLength != NULL);
    ASSERT(EtherType != NULL);

    *WireLength = 0;
    *EtherType = 0;

    if (FrameLength < MRVL_DOT11_HDR_LEN + MRVL_SNAP_LEN)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Snap = Frame + MRVL_DOT11_HDR_LEN;
    PayloadLength = FrameLength - MRVL_DOT11_HDR_LEN - MRVL_SNAP_LEN;
    if (Frame[0] != MRVL_DOT11_FC0_DATA ||
        (Frame[1] & MRVL_DOT11_FC1_DIR_MASK) != MRVL_DOT11_FC1_TODS ||
        (Frame[1] & MRVL_DOT11_FC1_PROTECTED) != 0 ||
        Snap[0] != 0xAA || Snap[1] != 0xAA || Snap[2] != 0x03 ||
        Snap[3] != 0 || Snap[4] != 0 || (Snap[5] != 0 && Snap[5] != 0xF8) ||
        PayloadLength > MRVL_ETH_MAX_PAYLOAD)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Used = MRVL_SDIO_HDR_LEN + MRVL_TXPD_LEN + MRVL_ETH_HDR_LEN + PayloadLength;
    Wire = ((Used + MRVL_SDIO_BLOCK_SIZE - 1) / MRVL_SDIO_BLOCK_SIZE) * MRVL_SDIO_BLOCK_SIZE;
    if (BufferLength < Wire)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    RtlZeroMemory(Buffer, Wire);
    MrvlFramePutLe16(Buffer, (USHORT)Used);
    MrvlFramePutLe16(Buffer + 2, MRVL_SDIO_TYPE_DATA);
    MrvlFramePutLe16(Buffer + MRVL_SDIO_HDR_LEN + 2, (USHORT)(MRVL_ETH_HDR_LEN + PayloadLength));
    MrvlFramePutLe16(Buffer + MRVL_SDIO_HDR_LEN + 4, MRVL_TXPD_LEN);

    Buffer += MRVL_SDIO_HDR_LEN + MRVL_TXPD_LEN;
    RtlCopyMemory(Buffer, Frame + 16, MRVL_ADDRESS_LENGTH);
    RtlCopyMemory(Buffer + MRVL_ADDRESS_LENGTH, Frame + 10, MRVL_ADDRESS_LENGTH);
    Buffer[12] = Snap[6];
    Buffer[13] = Snap[7];
    RtlCopyMemory(Buffer + MRVL_ETH_HDR_LEN, Snap + MRVL_SNAP_LEN, PayloadLength);

    *EtherType = (USHORT)((Snap[6] << 8) | Snap[7]);
    *WireLength = Wire;
    return STATUS_SUCCESS;
}

static
NTSTATUS
MrvlFrameRxBody(
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length,
    _Out_ const UCHAR **Body,
    _Out_ PULONG BodyLength)
{
    const UCHAR *Pd;
    ULONG PacketLength;
    ULONG PdOffset;
    ULONG PdLength;

    ASSERT(Packet != NULL);
    ASSERT(Body != NULL);
    ASSERT(BodyLength != NULL);

    *Body = NULL;
    *BodyLength = 0;

    if (Length < MRVL_SDIO_HDR_LEN + MRVL_RXPD_LEN)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    PacketLength = MrvlFrameGetLe16(Packet);
    if (MrvlFrameGetLe16(Packet + 2) != MRVL_SDIO_TYPE_DATA ||
        PacketLength > Length ||
        PacketLength < MRVL_SDIO_HDR_LEN + MRVL_RXPD_LEN)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }

    Pd = Packet + MRVL_SDIO_HDR_LEN;
    PdLength = MrvlFrameGetLe16(Pd + 2);
    PdOffset = MrvlFrameGetLe16(Pd + 4);
    if (PdOffset < MRVL_RXPD_LEN ||
        PdOffset > PacketLength - MRVL_SDIO_HDR_LEN ||
        PdLength > PacketLength - MRVL_SDIO_HDR_LEN - PdOffset ||
        PdLength < MRVL_ETH_HDR_LEN)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }

    *Body = Pd + PdOffset;
    *BodyLength = PdLength;
    return STATUS_SUCCESS;
}

NTSTATUS
MrvlFrameParseRx(
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length,
    _In_reads_bytes_(MRVL_ADDRESS_LENGTH) const UCHAR *Bssid,
    _Out_writes_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _Out_ PULONG FrameLength,
    _Out_ PMRVL_RX_INFO Info)
{
    const UCHAR *Eth;
    ULONG PdLength;
    ULONG PayloadOffset;
    ULONG PayloadLength;
    ULONG Total;
    NTSTATUS Status;

    ASSERT(Packet != NULL);
    ASSERT(Bssid != NULL);
    ASSERT(Buffer != NULL);
    ASSERT(FrameLength != NULL);
    ASSERT(Info != NULL);

    *FrameLength = 0;
    Info->Rate = 0;

    Status = MrvlFrameRxBody(Packet, Length, &Eth, &PdLength);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Info->Rate = Packet[MRVL_SDIO_HDR_LEN + 11];

    if (PdLength >= MRVL_ETH_HDR_LEN + MRVL_SNAP_LEN &&
        Eth[14] == 0xAA && Eth[15] == 0xAA && Eth[16] == 0x03)
    {
        PayloadOffset = MRVL_ETH_HDR_LEN + MRVL_SNAP_LEN;
    }
    else if (((Eth[12] << 8) | Eth[13]) >= 0x0600)
    {
        PayloadOffset = MRVL_ETH_HDR_LEN;
    }
    else
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    PayloadLength = PdLength - PayloadOffset;
    if (PayloadLength > MRVL_ETH_MAX_PAYLOAD)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }

    Total = MRVL_DOT11_HDR_LEN + MRVL_SNAP_LEN + PayloadLength;
    if (BufferLength < Total)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    RtlZeroMemory(Buffer, MRVL_DOT11_HDR_LEN);
    Buffer[0] = MRVL_DOT11_FC0_DATA;
    Buffer[1] = MRVL_DOT11_FC1_FROMDS;
    RtlCopyMemory(Buffer + 4, Eth, MRVL_ADDRESS_LENGTH);
    RtlCopyMemory(Buffer + 10, Bssid, MRVL_ADDRESS_LENGTH);
    RtlCopyMemory(Buffer + 16, Eth + MRVL_ADDRESS_LENGTH, MRVL_ADDRESS_LENGTH);

    if (PayloadOffset == MRVL_ETH_HDR_LEN + MRVL_SNAP_LEN)
    {
        RtlCopyMemory(Buffer + MRVL_DOT11_HDR_LEN, Eth + MRVL_ETH_HDR_LEN, MRVL_SNAP_LEN);
    }
    else
    {
        static const UCHAR SnapPrefix[6] = { 0xAA, 0xAA, 0x03, 0x00, 0x00, 0x00 };

        RtlCopyMemory(Buffer + MRVL_DOT11_HDR_LEN, SnapPrefix, sizeof(SnapPrefix));
        Buffer[MRVL_DOT11_HDR_LEN + 6] = Eth[12];
        Buffer[MRVL_DOT11_HDR_LEN + 7] = Eth[13];
    }
    RtlCopyMemory(Buffer + MRVL_DOT11_HDR_LEN + MRVL_SNAP_LEN, Eth + PayloadOffset, PayloadLength);

    *FrameLength = Total;
    return STATUS_SUCCESS;
}

NTSTATUS
MrvlFrameAmsduNext(
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length,
    _In_reads_bytes_(MRVL_ADDRESS_LENGTH) const UCHAR *Bssid,
    _Inout_ PULONG Offset,
    _Out_writes_bytes_opt_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _Out_ PULONG FrameLength)
{
    static const UCHAR Rfc1042[MRVL_ADDRESS_LENGTH] = { 0xAA, 0xAA, 0x03, 0x00, 0x00, 0x00 };
    const UCHAR *Body;
    const UCHAR *Subframe;
    ULONG BodyLength;
    ULONG MsduLength;
    ULONG End;
    NTSTATUS Status;

    ASSERT(Packet != NULL);
    ASSERT(Bssid != NULL);
    ASSERT(Offset != NULL);
    ASSERT(FrameLength != NULL);

    *FrameLength = 0;

    Status = MrvlFrameRxBody(Packet, Length, &Body, &BodyLength);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    if (*Offset > BodyLength)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    if (*Offset == BodyLength)
    {
        return *Offset == 0 ? STATUS_DEVICE_PROTOCOL_ERROR : STATUS_NO_MORE_ENTRIES;
    }
    if (BodyLength - *Offset < MRVL_ETH_HDR_LEN)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }

    Subframe = Body + *Offset;
    MsduLength = (Subframe[12] << 8) | Subframe[13];
    if (MsduLength == 0 ||
        MsduLength > MRVL_SNAP_LEN + MRVL_ETH_MAX_PAYLOAD ||
        MsduLength > BodyLength - *Offset - MRVL_ETH_HDR_LEN)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    /* An A-MSDU whose first DA reads as an LLC/SNAP header is a plain MSDU forged into one (FragAttacks). */
    if (*Offset == 0 && RtlEqualMemory(Subframe, Rfc1042, sizeof(Rfc1042)))
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }

    if (Buffer != NULL)
    {
        if (BufferLength < MRVL_DOT11_HDR_LEN + MsduLength)
        {
            return STATUS_BUFFER_TOO_SMALL;
        }
        RtlZeroMemory(Buffer, MRVL_DOT11_HDR_LEN);
        Buffer[0] = MRVL_DOT11_FC0_DATA;
        Buffer[1] = MRVL_DOT11_FC1_FROMDS;
        RtlCopyMemory(Buffer + 4, Subframe, MRVL_ADDRESS_LENGTH);
        RtlCopyMemory(Buffer + 10, Bssid, MRVL_ADDRESS_LENGTH);
        RtlCopyMemory(Buffer + 16, Subframe + MRVL_ADDRESS_LENGTH, MRVL_ADDRESS_LENGTH);
        RtlCopyMemory(Buffer + MRVL_DOT11_HDR_LEN, Subframe + MRVL_ETH_HDR_LEN, MsduLength);
    }

    End = *Offset + MRVL_ETH_HDR_LEN + MsduLength;
    ASSERT(End <= BodyLength);
    *Offset = min((End + 3) & ~3UL, BodyLength);
    *FrameLength = MRVL_DOT11_HDR_LEN + MsduLength;
    return STATUS_SUCCESS;
}

NTSTATUS
MrvlFrameRxPd(
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length,
    _Out_ PMRVL_RX_PD Pd)
{
    const UCHAR *Rxpd;
    ULONG PacketLength;

    ASSERT(Packet != NULL);
    ASSERT(Pd != NULL);

    RtlZeroMemory(Pd, sizeof(*Pd));
    if (Length < MRVL_SDIO_HDR_LEN + MRVL_RXPD_LEN)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    PacketLength = MrvlFrameGetLe16(Packet);
    if (MrvlFrameGetLe16(Packet + 2) != MRVL_SDIO_TYPE_DATA ||
        PacketLength > Length ||
        PacketLength < MRVL_SDIO_HDR_LEN + MRVL_RXPD_LEN)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    Rxpd = Packet + MRVL_SDIO_HDR_LEN;
    Pd->PktType = MrvlFrameGetLe16(Rxpd + MRVL_RXPD_TYPE_OFFSET);
    Pd->Seq = MrvlFrameGetLe16(Rxpd + MRVL_RXPD_SEQ_OFFSET) & MRVL_RX_SEQ_MASK;
    Pd->Priority = Rxpd[MRVL_RXPD_PRIORITY_OFFSET];
    return STATUS_SUCCESS;
}

NTSTATUS
MrvlEventParse(
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length,
    _Out_ PULONG EventId)
{
    ASSERT(Packet != NULL);
    ASSERT(EventId != NULL);

    *EventId = 0;
    if (Length < MRVL_EVENT_HDR_LEN ||
        MrvlFrameGetLe16(Packet) > Length ||
        MrvlFrameGetLe16(Packet) < MRVL_EVENT_HDR_LEN ||
        MrvlFrameGetLe16(Packet + 2) != MRVL_SDIO_TYPE_EVENT)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    *EventId = (ULONG)MrvlFrameGetLe16(Packet + 4) | ((ULONG)MrvlFrameGetLe16(Packet + 6) << 16);
    return STATUS_SUCCESS;
}

USHORT
MrvlEventReason(
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length)
{
    ASSERT(Packet != NULL);
    ASSERT(Length >= MRVL_EVENT_HDR_LEN);
    ASSERT(MrvlFrameGetLe16(Packet) <= Length);
    ASSERT(MrvlFrameGetLe16(Packet + 2) == MRVL_SDIO_TYPE_EVENT);

    if (MrvlFrameGetLe16(Packet) < MRVL_EVENT_HDR_LEN + sizeof(USHORT))
    {
        return 0;
    }
    return MrvlFrameGetLe16(Packet + MRVL_EVENT_HDR_LEN);
}
