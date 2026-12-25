/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell firmware host command framing over the SDIO control port
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mrvlwifi.h"

static
VOID
MrvlPutLe16(
    _Out_ PUCHAR Destination,
    _In_ USHORT Value)
{
    Destination[0] = (UCHAR)Value;
    Destination[1] = (UCHAR)(Value >> 8);
}

static
USHORT
MrvlGetLe16(
    _In_ const UCHAR *Source)
{
    return (USHORT)(Source[0] | (Source[1] << 8));
}

NTSTATUS
MrvlCmdBuild(
    _Out_writes_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _In_ USHORT CmdId,
    _In_ USHORT Sequence,
    _In_reads_bytes_opt_(BodyLength) const UCHAR *Body,
    _In_ ULONG BodyLength,
    _Out_ PULONG WireLength)
{
    ULONG Size;
    ULONG Wire;

    ASSERT(Buffer != NULL);
    ASSERT(WireLength != NULL);

    *WireLength = 0;

    if ((CmdId & ~MRVL_CMD_ID_MASK) != 0 ||
        BodyLength > MRVL_CMD_MAX_BODY ||
        (BodyLength != 0 && Body == NULL))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Size = MRVL_SDIO_HDR_LEN + MRVL_HOSTCMD_HDR_LEN + BodyLength;
    Wire = ((Size + MRVL_SDIO_BLOCK_SIZE - 1) / MRVL_SDIO_BLOCK_SIZE) * MRVL_SDIO_BLOCK_SIZE;
    if (BufferLength < Wire)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }
    ASSERT(Wire <= MRVL_CMD_WIRE_MAX);

    RtlZeroMemory(Buffer, Wire);
    MrvlPutLe16(Buffer, (USHORT)Size);
    MrvlPutLe16(Buffer + 2, MRVL_SDIO_TYPE_CMD);
    MrvlPutLe16(Buffer + 4, CmdId);
    MrvlPutLe16(Buffer + 6, (USHORT)(Size - MRVL_SDIO_HDR_LEN));
    MrvlPutLe16(Buffer + 8, Sequence);
    MrvlPutLe16(Buffer + 10, MRVL_CMD_RESULT_OK);
    if (BodyLength != 0)
    {
        RtlCopyMemory(Buffer + MRVL_SDIO_HDR_LEN + MRVL_HOSTCMD_HDR_LEN, Body, BodyLength);
    }

    *WireLength = Wire;
    return STATUS_SUCCESS;
}

NTSTATUS
MrvlCmdParseResponse(
    _In_reads_bytes_(Length) const UCHAR *Buffer,
    _In_ ULONG Length,
    _In_ USHORT CmdId,
    _In_ USHORT Sequence,
    _Out_ PUSHORT Result,
    _Outptr_result_bytebuffer_(*BodyLength) const UCHAR **Body,
    _Out_ PULONG BodyLength)
{
    ULONG PacketLength;
    ULONG CmdSize;
    USHORT Command;

    ASSERT(Buffer != NULL);
    ASSERT(Result != NULL);
    ASSERT(Body != NULL);
    ASSERT(BodyLength != NULL);

    *Result = 0;
    *Body = NULL;
    *BodyLength = 0;

    if (Length < MRVL_SDIO_HDR_LEN + MRVL_HOSTCMD_HDR_LEN)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }

    PacketLength = MrvlGetLe16(Buffer);
    if (MrvlGetLe16(Buffer + 2) != MRVL_SDIO_TYPE_CMD ||
        PacketLength < MRVL_SDIO_HDR_LEN + MRVL_HOSTCMD_HDR_LEN ||
        PacketLength > Length)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }

    Command = MrvlGetLe16(Buffer + 4);
    CmdSize = MrvlGetLe16(Buffer + 6);
    if (CmdSize < MRVL_HOSTCMD_HDR_LEN ||
        CmdSize > PacketLength - MRVL_SDIO_HDR_LEN)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }

    if ((Command & MRVL_CMD_RET_BIT) == 0 ||
        (Command & MRVL_CMD_ID_MASK) != CmdId ||
        MrvlGetLe16(Buffer + 8) != Sequence)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }

    *Result = MrvlGetLe16(Buffer + 10);
    *Body = Buffer + MRVL_SDIO_HDR_LEN + MRVL_HOSTCMD_HDR_LEN;
    *BodyLength = CmdSize - MRVL_HOSTCMD_HDR_LEN;
    return STATUS_SUCCESS;
}
