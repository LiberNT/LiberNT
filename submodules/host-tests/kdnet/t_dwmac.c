/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the GNET and YT6801 data paths with simulated PCI, MDIO and DMA
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 *
 * Adapted from the Motorcomm YT6801 driver 1.0.35
 * (https://www.motor-comm.com/Cn/Skippower/downloadFile.html?id=1817),
 * whose register definitions carry:
 *
 *   SPDX-License-Identifier: GPL-2.0+
 *   Copyright (c) 2021 Motor-comm Corporation. All rights reserved.
 *   This program is free software: you can redistribute it and/or modify
 *   it under the terms of the GNU General Public License as published by
 *   the Free Software Foundation, either version 2 of the License, or
 *   (at your option) any later version.
 *   This program is distributed in the hope that it will be useful,
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *   GNU General Public License for more details.
 *   You should have received a copy of the GNU General Public License
 *   along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * GPL-2.0-or-later is compatible with the vendor's GPL-2.0+ terms.
 */

#include "sdk/lib/drivers/basicnic/dwmac.c"
#include <hostrt.h>

static DW_ADAPTER Adapter;
static ULONG Registers[0x4000 / 4], Phy[32], Base, Stalls;
static USHORT Command;
static BOOLEAN Stuck, Empty;
static KDNET_EXTENSIBILITY_IMPORTS Imports;
PKDNET_EXTENSIBILITY_IMPORTS KdNetExtensibilityImports = &Imports;
BOOLEAN BasicNicMulticast = TRUE;

static ULONG NTAPI Read(PULONG Register) { return *Register; }
static VOID NTAPI Delay(ULONG Us) { Stalls += Us; }

static VOID NTAPI
Write(PULONG Register, ULONG Value)
{
    static const UCHAR Patches[] = {0x24, 0x15, 0x11, 0x02, 0, 0, 0x20, 0x15, 0x55, 0x44, 0x33, 0x22};
    ULONG Offset = (ULONG)((PUCHAR)Register - (PUCHAR)Registers);
    *Register = Value;
    if (Offset == 0x1500)
    {
        ULONG Index = (Value >> 8) - 18;
        HOST_CHECK((Value & 255) == 5);
        Registers[0x1504 / 4] = 2;
        if (!Empty && Index < sizeof(Patches))
            Registers[0x1504 / 4] |= (ULONG)Patches[Index] << 24;
    }
    if (Offset == Base + 0x1000 && (Value & 1) && !Stuck)
        *Register = 0;
    if (Offset == (Base ? 0x2200 : 0x10))
    {
        ULONG Address = (Value >> (Base ? 21 : 11)) & 31;
        ULONG Reg = (Value >> (Base ? 16 : 6)) & 31;
        HOST_CHECK((Value & (Base ? 0xf00 : 0x3c)) == (Base ? 0x200 : 4));
        if (Address != (Base ? 1u : 2u))
            Register[1] = 0xffff;
        else if (Base ? (Value & 12) == 4 : (Value & 2) != 0)
            Phy[Reg] = Register[1];
        else
            Register[1] = Phy[Reg];
        *Register &= ~1u;
    }
}

static ULONG NTAPI
Get(ULONG Bus, ULONG Slot, PVOID Data, ULONG Offset, ULONG Size)
{
    HOST_CHECK(Offset == 4 && Size == 2);
    *(PUSHORT)Data = Command;
    return Size;
}

static ULONG NTAPI
Set(ULONG Bus, ULONG Slot, PVOID Data, ULONG Offset, ULONG Size)
{
    HOST_CHECK(Offset == 4 && Size == 2);
    Command = *(PUSHORT)Data;
    return Size;
}

static void
Run(BOOLEAN Yt, BOOLEAN Enhanced)
{
    DEBUG_DEVICE_DESCRIPTOR D = {0};
    KDNET_EXTENSIBILITY_EXPORTS E = {0};
    KDNET_SHARED_DATA S = {0};
    ULONG Handle, Size, I, Owner = Yt ? 3 : 0;
    UCHAR Mac[6] = {0}, Up = 0;
    PVOID Packet;
    NTSTATUS Status;

    RtlZeroMemory(Registers, sizeof(Registers));
    RtlZeroMemory(Phy, sizeof(Phy));
    Base = Yt ? 0x2000 : 0;
    Command = 0;
    Registers[0x40 / 4] = 0x5544;
    Registers[0x44 / 4] = 0x33221102;
    Registers[0x1058 / 4] = Enhanced ? 1 << 24 : 0;
    Registers[0x2120 / 4] = (6 << 6) | 6;
    Phy[1] = 0x24;
    Phy[2] = Yt ? 0 : 0x14;
    Phy[3] = 0x11a;
    Phy[4] = 1;
    Phy[10] = 0x800;
    S.Hardware = &Adapter;
    S.TargetMacAddress = Mac;
    S.LinkState = &Up;
    S.Device = &D;
    D.VendorID = Yt ? 0x1f0a : 0x14;
    HOST_CHECK(!BasicNicBindDwMac(&D, &E));
    D.DeviceID = Yt ? 0x6801 : 0x7a13;
    HOST_CHECK(BasicNicBindDwMac(&D, &E));
    HOST_CHECK(D.Memory.Length == sizeof(Adapter));
    D.BaseAddress[0].Type = CmResourceTypeMemory;
    D.BaseAddress[0].Valid = TRUE;
    D.BaseAddress[0].TranslatedAddress = (PUCHAR)Registers;
    D.Memory.Start.QuadPart = 0x100000;
    HOST_CHECK(!NT_SUCCESS(E.KdInitializeController(&S)) && !Command);
    D.BaseAddress[0].Length = sizeof(Registers);
    D.Memory.Start.QuadPart = 0xfffffff0;
    HOST_CHECK(!NT_SUCCESS(E.KdInitializeController(&S)) && !Command);
    D.Memory.Start.QuadPart = 0x100000;
    if (Yt)
    {
        Empty = TRUE;
        HOST_CHECK(!NT_SUCCESS(E.KdInitializeController(&S)) && !(Command & 4));
        Empty = FALSE;
    }
    Stalls = 0;
    Stuck = TRUE;
    HOST_CHECK(!NT_SUCCESS(E.KdInitializeController(&S)) && !(Command & 4));
    HOST_CHECK(Stalls >= 2000000 && Stalls < 2100000);
    Stuck = FALSE;
    Registers[(Base + 0x1000) / 4] = 0;
    Status = E.KdInitializeController(&S);
    HOST_CHECK(NT_SUCCESS(Status));
    if (!NT_SUCCESS(Status))
        return;
    HOST_CHECK(Up && S.LinkSpeed == 1000 && S.LinkDuplex && (Command & 6) == 6);
    HOST_CHECK(Mac[0] == 2 && Mac[1] == 0x11 && Mac[2] == 0x22 && Mac[3] == 0x33 && Mac[4] == 0x44 && Mac[5] == 0x55);
    HOST_CHECK(Registers[(Yt ? 0x311c : 0x100c) / 4] == 0x100000);
    HOST_CHECK(Registers[(Yt ? 0x3114 : 0x1010) / 4] == 0x100200);
    HOST_CHECK(Registers[(Yt ? 0x3134 : 0x101c) / 4] == 0);
    HOST_CHECK(Adapter.Rx[31].Word[Yt ? 3 : 1] == (Yt ? 0x81000000u : (Enhanced ? 0x8600u : 0x02000600u)));
    HOST_CHECK(!NT_SUCCESS(E.KdGetRxPacket(&Adapter, &Handle, &Packet, &Size)));
    Adapter.Rx[0].Word[Owner] = Yt ? 0x30008040 : 0x00408300;
    Adapter.Rx[1].Word[Owner] = Yt ? 0x20000040 : 0x00400200;
    Adapter.Rx[2].Word[Owner] = Yt ? 0x30000003 : 0x00030300;
    Adapter.Rx[3].Word[Owner] = Yt ? 0x30000040 : 0x00400300;
    HOST_CHECK(NT_SUCCESS(E.KdGetRxPacket(&Adapter, &Handle, &Packet, &Size)));
    HOST_CHECK(Handle == 3 && Size == 60 && Packet == Adapter.RxData[3]);
    E.KdReleaseRxPacket(&Adapter, 4);
    HOST_CHECK(E.KdGetPacketLength(&Adapter, 3) == 60);
    E.KdReleaseRxPacket(&Adapter, 3);
    HOST_CHECK(Adapter.RxNext == 4 && (Adapter.Rx[3].Word[Owner] & DW_OWN));
    for (I = 0; I < DW_COUNT; I++)
    {
        HOST_CHECK(NT_SUCCESS(E.KdGetTxPacket(&Adapter, &Handle)));
        HOST_CHECK(!NT_SUCCESS(E.KdGetTxPacket(&Adapter, &Handle)));
        HOST_CHECK(E.KdGetPacketAddress(&Adapter, Handle) == Adapter.TxData[I]);
        Adapter.TxData[I][59] = 0xff;
        HOST_CHECK(NT_SUCCESS(E.KdSendTxPacket(&Adapter, Handle | TRANSMIT_ASYNC, 42)));
        HOST_CHECK(!Adapter.TxData[I][59] && (Adapter.Tx[I].Word[Owner] & DW_OWN));
    }
    HOST_CHECK(!NT_SUCCESS(E.KdGetTxPacket(&Adapter, &Handle)));
    if (Yt)
        HOST_CHECK(Adapter.Tx[31].Word[3] == 0xb000003c && Registers[0x3120 / 4] == 0x100200);
    else if (Enhanced)
        HOST_CHECK(Adapter.Tx[31].Word[0] == 0xb0200000);
    else
        HOST_CHECK(Adapter.Tx[31].Word[1] == 0x6200003c);
    Adapter.Tx[0].Word[Owner] = 0;
    HOST_CHECK(NT_SUCCESS(E.KdGetTxPacket(&Adapter, &Handle)));
    HOST_CHECK(!NT_SUCCESS(E.KdSendTxPacket(&Adapter, Handle, 1515)));
    Phy[1] = 0;
    DwLink(&Adapter);
    HOST_CHECK(!Up);
    Phy[1] = 0x24;
    Phy[10] = 0;
    Phy[5] = 0x100;
    DwLink(&Adapter);
    HOST_CHECK(Up && S.LinkSpeed == 100 && (Registers[Base / 4] & 0xc000) == 0xc000);
    E.KdShutdownController(&Adapter);
    HOST_CHECK(!Up && !(Command & 4));
    Registers[0x40 / 4] = Registers[0x44 / 4] = 0;
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    Status = E.KdInitializeController(&S);
    HOST_CHECK(NT_SUCCESS(Status));
    HOST_CHECK(Registers[(Base + (Yt ? 0x304 : 0x44)) / 4] == 0x33221102);
    if (NT_SUCCESS(Status))
        E.KdShutdownController(&Adapter);
}

int main(void)
{
    Imports.GetPciDataByOffset = Get;
    Imports.SetPciDataByOffset = Set;
    Imports.StallExecutionProcessor = Delay;
    Imports.ReadRegisterULong = Read;
    Imports.WriteRegisterULong = Write;
    Run(FALSE, FALSE);
    Run(FALSE, TRUE);
    Run(TRUE, FALSE);
    return HOST_CHECK_DONE();
}
