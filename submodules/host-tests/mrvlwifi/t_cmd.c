/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell host command framing and response validation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/dd/mrvlwifi/cmd.c"
#include <hostrt.h>

static UCHAR Wire[MRVL_CMD_WIRE_MAX];

static void MakeResponse(UCHAR *B, USHORT Cmd, USHORT Seq, USHORT Result, ULONG Body)
{
    ULONG Size = MRVL_SDIO_HDR_LEN + MRVL_HOSTCMD_HDR_LEN + Body;
    memset(B, 0, MRVL_CMD_WIRE_MAX);
    B[0] = (UCHAR)Size; B[1] = (UCHAR)(Size >> 8);
    B[2] = MRVL_SDIO_TYPE_CMD;
    B[4] = (UCHAR)Cmd; B[5] = (UCHAR)(Cmd >> 8);
    B[6] = (UCHAR)(Size - 4); B[7] = (UCHAR)((Size - 4) >> 8);
    B[8] = (UCHAR)Seq; B[9] = (UCHAR)(Seq >> 8);
    B[10] = (UCHAR)Result; B[11] = (UCHAR)(Result >> 8);
}

int main(void)
{
    UCHAR Body[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    UCHAR Big[MRVL_CMD_MAX_BODY + 1];
    UCHAR Resp[MRVL_CMD_WIRE_MAX];
    const UCHAR *RBody;
    ULONG WireLen, RLen, i;
    USHORT Result;
    NTSTATUS S;

    memset(Wire, 0xAA, sizeof(Wire));
    S = MrvlCmdBuild(Wire, sizeof(Wire), MRVL_CMD_GET_HW_SPEC, 0x1234, Body, 8, &WireLen);
    HOST_CHECK(S == STATUS_SUCCESS);
    HOST_CHECK(WireLen == MRVL_SDIO_BLOCK_SIZE);
    HOST_CHECK(Wire[0] == 20 && Wire[1] == 0);
    HOST_CHECK(Wire[2] == MRVL_SDIO_TYPE_CMD && Wire[3] == 0);
    HOST_CHECK(Wire[4] == 0x03 && Wire[5] == 0x00);
    HOST_CHECK(Wire[6] == 16 && Wire[7] == 0);
    HOST_CHECK(Wire[8] == 0x34 && Wire[9] == 0x12);
    HOST_CHECK(Wire[10] == 0 && Wire[11] == 0);
    HOST_CHECK(memcmp(Wire + 12, Body, 8) == 0);
    for (i = 20; i < WireLen; i++)
        HOST_CHECK(Wire[i] == 0);

    S = MrvlCmdBuild(Wire, sizeof(Wire), MRVL_CMD_FUNC_INIT, 1, NULL, 0, &WireLen);
    HOST_CHECK(S == STATUS_SUCCESS && WireLen == MRVL_SDIO_BLOCK_SIZE);
    HOST_CHECK(Wire[0] == 12 && Wire[6] == 8);

    memset(Big, 0, sizeof(Big));
    S = MrvlCmdBuild(Wire, sizeof(Wire), MRVL_CMD_802_11_SCAN, 1, Big, MRVL_CMD_MAX_BODY, &WireLen);
    HOST_CHECK(S == STATUS_SUCCESS && WireLen == MRVL_FW_SCRATCH_SIZE);
    HOST_CHECK(Wire[0] == (MRVL_FW_UPLD_SIZE & 0xFF) && Wire[1] == (MRVL_FW_UPLD_SIZE >> 8));
    S = MrvlCmdBuild(Wire, sizeof(Wire), MRVL_CMD_802_11_SCAN, 1, Big, MRVL_CMD_MAX_BODY + 1, &WireLen);
    HOST_CHECK(S == STATUS_INVALID_PARAMETER && WireLen == 0);
    S = MrvlCmdBuild(Wire, MRVL_SDIO_BLOCK_SIZE - 1, MRVL_CMD_GET_HW_SPEC, 1, NULL, 0, &WireLen);
    HOST_CHECK(S == STATUS_BUFFER_TOO_SMALL && WireLen == 0);
    S = MrvlCmdBuild(Wire, sizeof(Wire), 0x8003, 1, NULL, 0, &WireLen);
    HOST_CHECK(S == STATUS_INVALID_PARAMETER);
    S = MrvlCmdBuild(Wire, sizeof(Wire), MRVL_CMD_GET_HW_SPEC, 1, NULL, 4, &WireLen);
    HOST_CHECK(S == STATUS_INVALID_PARAMETER);

    MakeResponse(Resp, MRVL_CMD_GET_HW_SPEC | MRVL_CMD_RET_BIT, 7, 0, 6);
    memcpy(Resp + 12, "abcdef", 6);
    S = MrvlCmdParseResponse(Resp, 256, MRVL_CMD_GET_HW_SPEC, 7, &Result, &RBody, &RLen);
    HOST_CHECK(S == STATUS_SUCCESS && Result == 0 && RLen == 6 && RBody == Resp + 12);
    HOST_CHECK(memcmp(RBody, "abcdef", 6) == 0);

    MakeResponse(Resp, MRVL_CMD_GET_HW_SPEC | MRVL_CMD_RET_BIT, 7, 2, 0);
    S = MrvlCmdParseResponse(Resp, 256, MRVL_CMD_GET_HW_SPEC, 7, &Result, &RBody, &RLen);
    HOST_CHECK(S == STATUS_SUCCESS && Result == 2 && RLen == 0);

    MakeResponse(Resp, MRVL_CMD_GET_HW_SPEC | MRVL_CMD_RET_BIT, 7, 0, 0);
    S = MrvlCmdParseResponse(Resp, 256, MRVL_CMD_GET_HW_SPEC, 8, &Result, &RBody, &RLen);
    HOST_CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR && RBody == NULL && RLen == 0);
    S = MrvlCmdParseResponse(Resp, 256, MRVL_CMD_FUNC_INIT, 7, &Result, &RBody, &RLen);
    HOST_CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);

    MakeResponse(Resp, MRVL_CMD_GET_HW_SPEC, 7, 0, 0);
    S = MrvlCmdParseResponse(Resp, 256, MRVL_CMD_GET_HW_SPEC, 7, &Result, &RBody, &RLen);
    HOST_CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);

    MakeResponse(Resp, MRVL_CMD_GET_HW_SPEC | MRVL_CMD_RET_BIT, 7, 0, 0);
    Resp[2] = MRVL_SDIO_TYPE_EVENT;
    S = MrvlCmdParseResponse(Resp, 256, MRVL_CMD_GET_HW_SPEC, 7, &Result, &RBody, &RLen);
    HOST_CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);

    MakeResponse(Resp, MRVL_CMD_GET_HW_SPEC | MRVL_CMD_RET_BIT, 7, 0, 0);
    S = MrvlCmdParseResponse(Resp, 11, MRVL_CMD_GET_HW_SPEC, 7, &Result, &RBody, &RLen);
    HOST_CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);
    S = MrvlCmdParseResponse(Resp, 12, MRVL_CMD_GET_HW_SPEC, 7, &Result, &RBody, &RLen);
    HOST_CHECK(S == STATUS_SUCCESS);

    MakeResponse(Resp, MRVL_CMD_GET_HW_SPEC | MRVL_CMD_RET_BIT, 7, 0, 0);
    Resp[0] = 200;
    S = MrvlCmdParseResponse(Resp, 100, MRVL_CMD_GET_HW_SPEC, 7, &Result, &RBody, &RLen);
    HOST_CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);

    MakeResponse(Resp, MRVL_CMD_GET_HW_SPEC | MRVL_CMD_RET_BIT, 7, 0, 0);
    Resp[6] = 100;
    S = MrvlCmdParseResponse(Resp, 256, MRVL_CMD_GET_HW_SPEC, 7, &Result, &RBody, &RLen);
    HOST_CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);
    Resp[6] = 4;
    S = MrvlCmdParseResponse(Resp, 256, MRVL_CMD_GET_HW_SPEC, 7, &Result, &RBody, &RLen);
    HOST_CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);

    S = MrvlCmdBuild(Wire, sizeof(Wire), MRVL_CMD_MAC_CONTROL, 9, Body, 4, &WireLen);
    HOST_CHECK(S == STATUS_SUCCESS);
    memcpy(Resp, Wire, WireLen);
    Resp[5] |= 0x80;
    S = MrvlCmdParseResponse(Resp, WireLen, MRVL_CMD_MAC_CONTROL, 9, &Result, &RBody, &RLen);
    HOST_CHECK(S == STATUS_SUCCESS && Result == 0 && RLen == 4 && memcmp(RBody, Body, 4) == 0);

    return HOST_CHECK_DONE();
}
