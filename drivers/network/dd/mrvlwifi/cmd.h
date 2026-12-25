/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell firmware host command framing over the SDIO control port
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define MRVL_SDIO_TYPE_DATA     0
#define MRVL_SDIO_TYPE_CMD      1
#define MRVL_SDIO_TYPE_EVENT    3

#define MRVL_SDIO_HDR_LEN       4
#define MRVL_HOSTCMD_HDR_LEN    8
#define MRVL_CMD_RET_BIT        0x8000
#define MRVL_CMD_ID_MASK        0x0FFF
#define MRVL_CMD_RESULT_OK      0
#define MRVL_CMD_SEQ_MASK       0x00FF

#define MRVL_CMD_GET_HW_SPEC            0x0003
#define MRVL_CMD_802_11_SCAN            0x0006
#define MRVL_CMD_MAC_MULTICAST_ADR      0x0010
#define MRVL_CMD_802_11_SNMP_MIB        0x0016
#define MRVL_CMD_802_11_ASSOCIATE       0x0012
#define MRVL_CMD_802_11_DEAUTHENTICATE  0x0024
#define MRVL_CMD_MAC_CONTROL            0x0028
#define MRVL_CMD_802_11_MAC_ADDRESS     0x004D
#define MRVL_CMD_802_11D_DOMAIN_INFO    0x005B
#define MRVL_CMD_802_11_KEY_MATERIAL    0x005E
#define MRVL_CMD_VERSION_EXT            0x0097
#define MRVL_CMD_FUNC_INIT              0x00A9
#define MRVL_CMD_11N_CFG                0x00CD
#define MRVL_CMD_802_11_PS_MODE_ENH     0x00E4

#define MRVL_CMD_ACT_SET                0x0001
#define MRVL_SNMP_OID_DOT11H            10
#define MRVL_SNMP_SET_BODY_LEN          8

#define MRVL_CMD_MAX_BODY \
    (MRVL_FW_UPLD_SIZE - MRVL_SDIO_HDR_LEN - MRVL_HOSTCMD_HDR_LEN)

#define MRVL_CMD_WIRE_MAX   MRVL_FW_SCRATCH_SIZE

NTSTATUS
MrvlCmdBuild(
    _Out_writes_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _In_ USHORT CmdId,
    _In_ USHORT Sequence,
    _In_reads_bytes_opt_(BodyLength) const UCHAR *Body,
    _In_ ULONG BodyLength,
    _Out_ PULONG WireLength);

NTSTATUS
MrvlCmdParseResponse(
    _In_reads_bytes_(Length) const UCHAR *Buffer,
    _In_ ULONG Length,
    _In_ USHORT CmdId,
    _In_ USHORT Sequence,
    _Out_ PUSHORT Result,
    _Outptr_result_bytebuffer_(*BodyLength) const UCHAR **Body,
    _Out_ PULONG BodyLength);
