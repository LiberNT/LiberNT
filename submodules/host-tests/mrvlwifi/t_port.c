/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell SDIO multiport bitmap allocation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/dd/mrvlwifi/port.c"
#include <hostrt.h>

static void Regs(UCHAR *R, ULONG Rd, ULONG Wr)
{
    memset(R, 0, MRVL_MP_REGS_LENGTH);
    R[4] = (UCHAR)Rd; R[5] = (UCHAR)(Rd >> 8);
    R[6] = (UCHAR)Wr; R[7] = (UCHAR)(Wr >> 8);
}

int main(void)
{
    MRVL_PORTS P;
    UCHAR R[MRVL_MP_REGS_LENGTH];
    ULONG Port;
    NTSTATUS S;

    MrvlPortsInit(&P, 1, 1, 0xFFFE);

    Regs(R, 0, 0);
    MrvlPortsLoadRdBitmap(&P, R);
    S = MrvlPortsGetRdPort(&P, &Port);
    HOST_CHECK(S == STATUS_NO_MORE_ENTRIES);

    Regs(R, 0x0001 | 0x0002 | 0x0004, 0);
    MrvlPortsLoadRdBitmap(&P, R);
    S = MrvlPortsGetRdPort(&P, &Port);
    HOST_CHECK(S == STATUS_SUCCESS && Port == MRVL_CTRL_PORT);
    S = MrvlPortsGetRdPort(&P, &Port);
    HOST_CHECK(S == STATUS_SUCCESS && Port == 1);
    S = MrvlPortsGetRdPort(&P, &Port);
    HOST_CHECK(S == STATUS_SUCCESS && Port == 2);
    S = MrvlPortsGetRdPort(&P, &Port);
    HOST_CHECK(S == STATUS_NO_MORE_ENTRIES);

    Regs(R, 0x0010, 0);
    MrvlPortsLoadRdBitmap(&P, R);
    S = MrvlPortsGetRdPort(&P, &Port);
    HOST_CHECK(S == STATUS_NO_MORE_ENTRIES);
    HOST_CHECK(P.CurRdPort == 3);

    MrvlPortsInit(&P, 1, 1, 0xFFFE);
    Regs(R, 0x8000, 0);
    P.CurRdPort = 15;
    MrvlPortsLoadRdBitmap(&P, R);
    S = MrvlPortsGetRdPort(&P, &Port);
    HOST_CHECK(S == STATUS_SUCCESS && Port == 15 && P.CurRdPort == 1);

    MrvlPortsInit(&P, 1, 1, 0xFFFE);
    S = MrvlPortsSetEndPort(&P, 14);
    HOST_CHECK(S == STATUS_SUCCESS && P.DataMask == 0x3FFE && P.EndPort == 14);
    S = MrvlPortsSetEndPort(&P, 17);
    HOST_CHECK(S == STATUS_INVALID_PARAMETER && P.EndPort == 14);
    S = MrvlPortsSetEndPort(&P, 1);
    HOST_CHECK(S == STATUS_INVALID_PARAMETER && P.EndPort == 14);

    Regs(R, 0, 0);
    MrvlPortsLoadWrBitmap(&P, R);
    S = MrvlPortsGetWrPort(&P, &Port);
    HOST_CHECK(S == STATUS_DEVICE_BUSY);

    Regs(R, 0, 0x0001 | 0x0006);
    MrvlPortsLoadWrBitmap(&P, R);
    S = MrvlPortsGetWrPort(&P, &Port);
    HOST_CHECK(S == STATUS_SUCCESS && Port == 1 && P.CurWrPort == 2);
    S = MrvlPortsGetWrPort(&P, &Port);
    HOST_CHECK(S == STATUS_SUCCESS && Port == 2 && P.CurWrPort == 3);
    S = MrvlPortsGetWrPort(&P, &Port);
    HOST_CHECK(S == STATUS_DEVICE_BUSY && P.CurWrPort == 3);

    MrvlPortsReleaseWrPort(&P, 2);
    HOST_CHECK(P.CurWrPort == 2 && (P.WrBitmap & 0x4));
    S = MrvlPortsGetWrPort(&P, &Port);
    HOST_CHECK(S == STATUS_SUCCESS && Port == 2);

    Regs(R, 0, 0x2000);
    MrvlPortsLoadWrBitmap(&P, R);
    P.CurWrPort = 13;
    S = MrvlPortsGetWrPort(&P, &Port);
    HOST_CHECK(S == STATUS_SUCCESS && Port == 13 && P.CurWrPort == 1);

    Regs(R, 0, 0x4000);
    MrvlPortsLoadWrBitmap(&P, R);
    P.CurWrPort = 14 - 1;
    S = MrvlPortsGetWrPort(&P, &Port);
    HOST_CHECK(S == STATUS_DEVICE_BUSY);

    Regs(R, 0, 0);
    R[8] = 0x34; R[9] = 0x12;
    R[8 + 2 * 3] = 0x00; R[9 + 2 * 3] = 0x09;
    R[8 + 2 * 15] = 0xFF; R[9 + 2 * 15] = 0xFF;
    HOST_CHECK(MrvlPortsRdLength(R, 0) == 0x1234);
    HOST_CHECK(MrvlPortsRdLength(R, 1) == 0);
    HOST_CHECK(MrvlPortsRdLength(R, 3) == 0x0900);
    HOST_CHECK(MrvlPortsRdLength(R, 15) == 0xFFFF);

    return HOST_CHECK_DONE();
}
