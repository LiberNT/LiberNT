/*
 * PROJECT:     LiberNT polled network adapter drivers
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Single-queue Ethernet on Loongson GNET and Motorcomm YT6801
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

#define NOEXTAPI
#include <ntifs.h>
#include <kdnetextensibility.h>
#include "basicnic.h"

extern PKDNET_EXTENSIBILITY_IMPORTS KdNetExtensibilityImports;

#define DW_COUNT 32
#define DW_BUFFER 1536
#define DW_FRAME 1514
#define DW_OWN 0x80000000u
#define DW_ERROR 0x8000
#define DW_GNET_END (1u << 25)
#define DW_GNET_SEGMENTS (3u << 8)
#define DW_YT_SEGMENTS (3u << 28)
#define DW_PORT_MII (1u << 15)
#define DW_FAST (1u << 14)
#define DW_RESET 0x1000
#define DW_GNET_RUN 0x1018
#define DW_YT_BASE 0x2000
#define DW_YT_TX 0x1104
#define DW_YT_RX 0x1108
#define DW_YT_TX_TAIL 0x1120
#define DW_YT_RX_TAIL 0x1128

typedef struct _DW_DESC
{
    volatile ULONG Word[4];
} DW_DESC;

C_ASSERT(sizeof(DW_DESC) == 16);

typedef struct _DW_ADAPTER
{
    DW_DESC Rx[DW_COUNT];
    DW_DESC Tx[DW_COUNT];
    UCHAR RxData[DW_COUNT][DW_BUFFER];
    UCHAR TxData[DW_COUNT][DW_BUFFER];
    PKDNET_SHARED_DATA Shared;
    PUCHAR Bar;
    ULONG Base;
    ULONG Physical;
    ULONG Phy;
    ULONG RxNext;
    ULONG TxNext;
    ULONG RxLength;
    ULONG Poll;
    BOOLEAN Enhanced;
    BOOLEAN ReservedTx;
} DW_ADAPTER, *PDW_ADAPTER;

static ULONG
DwRead(PDW_ADAPTER A, ULONG Offset)
{
    return KdNetExtensibilityImports->ReadRegisterULong((PULONG)(A->Bar + A->Base + Offset));
}

static VOID
DwWrite(PDW_ADAPTER A, ULONG Offset, ULONG Value)
{
    KdNetExtensibilityImports->WriteRegisterULong((PULONG)(A->Bar + A->Base + Offset), Value);
}

static ULONG
DwAddress(PDW_ADAPTER A, PVOID Buffer)
{
    return A->Physical + (ULONG)((PUCHAR)Buffer - (PUCHAR)A);
}

static BOOLEAN
DwWait(PDW_ADAPTER A, ULONG Offset, ULONG Mask, ULONG Expected, ULONG Delay, ULONG Attempts)
{
    do
    {
        ULONG Value = DwRead(A, Offset);
        if (Value == MAXULONG)
            return FALSE;
        if ((Value & Mask) == Expected)
            return TRUE;
        KdNetExtensibilityImports->StallExecutionProcessor(Delay);
    } while (--Attempts);
    return FALSE;
}

static BOOLEAN
DwPci(PDW_ADAPTER A, BOOLEAN Start)
{
    PDEBUG_DEVICE_DESCRIPTOR D = A->Shared->Device;
    ULONG Offset = FIELD_OFFSET(PCI_COMMON_HEADER, Command);
    USHORT Command, Actual;

    if (KdNetExtensibilityImports->GetPciDataByOffset(D->Bus, D->Slot, &Command, Offset, sizeof(Command)) != sizeof(Command) ||
        Command == MAXUSHORT)
        return FALSE;
    if (Start)
        Command |= PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER;
    else
        Command &= ~PCI_ENABLE_BUS_MASTER;
    return KdNetExtensibilityImports->SetPciDataByOffset(D->Bus, D->Slot, &Command, Offset, sizeof(Command)) == sizeof(Command) &&
           KdNetExtensibilityImports->GetPciDataByOffset(D->Bus, D->Slot, &Actual, Offset, sizeof(Actual)) == sizeof(Actual) &&
           Actual == Command;
}

static BOOLEAN
DwYtAddress(PDW_ADAPTER A, PUCHAR Mac)
{
    ULONG Reset = DwRead(A, 0x152c), Found = 0, Row, Byte;
    UCHAR Patch[6];

    if (Reset == MAXULONG)
        return FALSE;
    DwWrite(A, 0x152c, Reset & ~(1u << 31));
    DwWrite(A, 0x152c, Reset | (1u << 31));
    DwWrite(A, 0x1004, DwRead(A, 0x1004) | 1);
    KdNetExtensibilityImports->StallExecutionProcessor(3000);
    DwWrite(A, 0x1100, 0);
    DwWrite(A, 0x1010, 1);
    for (Row = 18; Row < 18 + 39 * 6; Row += 6)
    {
        for (Byte = 0; Byte < 6; Byte++)
        {
            DwWrite(A, 0x1500, ((Row + Byte) << 8) | 5);
            if (!DwWait(A, 0x1504, 2, 2, 100, 201))
                return FALSE;
            Patch[Byte] = (UCHAR)(DwRead(A, 0x1504) >> 24);
        }
        if (!Patch[0] && !Patch[1])
            break;
        if (Patch[1] != 0x15)
            continue;
        if (Patch[0] == 0x20 && !(Found & 1))
        {
            for (Byte = 2; Byte < 6; Byte++)
                Mac[Byte] = Patch[7 - Byte];
            Found |= 1;
        }
        if (Patch[0] == 0x24 && !(Found & 2))
        {
            Mac[0] = Patch[3];
            Mac[1] = Patch[2];
            Found |= 2;
        }
        if (Found == 3)
            return TRUE;
    }
    return FALSE;
}

static BOOLEAN
DwMdio(PDW_ADAPTER A, ULONG Reg, BOOLEAN Write, PULONG Data)
{
    ULONG Mii = A->Base ? 0x200 : 0x10;
    ULONG Cmd;

    if (!DwWait(A, Mii, 1, 0, 2, 50))
        return FALSE;
    if (A->Base)
        Cmd = (A->Phy << 21) | (Reg << 16) | (2 << 8) | (Write ? 4 : 12);
    else
        Cmd = (A->Phy << 11) | (Reg << 6) | (1 << 2) | (Write ? 2 : 0);
    if (Write)
        DwWrite(A, Mii + 4, *Data);
    DwWrite(A, Mii, Cmd | 1);
    if (!DwWait(A, Mii, 1, 0, 2, 50))
        return FALSE;
    if (!Write)
        *Data = DwRead(A, Mii + 4) & 0xffff;
    return TRUE;
}

static BOOLEAN
DwStartPhy(PDW_ADAPTER A)
{
    ULONG Id, Model, Control, Advertise;

    for (A->Phy = A->Base ? 0 : 2; A->Phy < (A->Base ? 32u : 3u); A->Phy++)
    {
        if (DwMdio(A, 2, FALSE, &Id) && DwMdio(A, 3, FALSE, &Model) &&
            (Id || Model) && !(Id == 0xffff && Model == 0xffff))
            break;
    }
    if (A->Phy >= (A->Base ? 32u : 3u) || !DwMdio(A, 0, FALSE, &Control) || Control == 0xffff ||
        !DwMdio(A, 4, FALSE, &Advertise) || Advertise == 0xffff)
        return FALSE;
    Advertise = (Advertise & ~0x0fe0u) | 0x140;
    if (!DwMdio(A, 4, TRUE, &Advertise) || !DwMdio(A, 9, FALSE, &Advertise) || Advertise == 0xffff)
        return FALSE;
    Advertise = (Advertise & ~0x100u) | 0x200;
    Control = (Control & ~0x0c00u) | 0x1200;
    return DwMdio(A, 9, TRUE, &Advertise) && DwMdio(A, 0, TRUE, &Control);
}

static VOID
DwLink(PDW_ADAPTER A)
{
    PKDNET_SHARED_DATA S = A->Shared;
    ULONG Status, Partner, Gigabit, Speed, Value, Control;

    *S->LinkState = 0;
    if (!DwMdio(A, 1, FALSE, &Status) || !DwMdio(A, 1, FALSE, &Status) ||
        Status == 0xffff || (Status & 0x24) != 0x24 ||
        !DwMdio(A, 10, FALSE, &Gigabit) || Gigabit == 0xffff ||
        !DwMdio(A, 5, FALSE, &Partner) || Partner == 0xffff)
        return;
    if (Gigabit & 0x800)
        Speed = 1000;
    else if (Partner & 0x100)
        Speed = 100;
    else if (Partner & 0x40)
        Speed = 10;
    else
        return;
    Value = DwRead(A, 0);
    if (Value == MAXULONG)
        return;
    Control = Value & ~(DW_PORT_MII | DW_FAST);
    Control |= A->Base ? (1u << 13) | 3 : (1u << 11) | 12;
    if (Speed != 1000)
        Control |= DW_PORT_MII | (Speed == 100 ? DW_FAST : 0);
    if (Value != Control)
        DwWrite(A, 0, Control);
    if (!A->Base && Speed == 1000 && (Value & DW_PORT_MII))
    {
        if (DwMdio(A, 0, FALSE, &Control) && Control != 0xffff)
        {
            Control |= 0x1200;
            DwMdio(A, 0, TRUE, &Control);
        }
        return;
    }
    S->LinkSpeed = Speed;
    S->LinkDuplex = 1;
    *S->LinkState = 1;
}

static VOID
DwArm(PDW_ADAPTER A, ULONG Index)
{
    DW_DESC *D = &A->Rx[Index];
    ULONG Address = DwAddress(A, A->RxData[Index]);

    if (A->Base)
    {
        D->Word[0] = Address;
        D->Word[1] = D->Word[2] = 0;
        KeMemoryBarrier();
        D->Word[3] = DW_OWN | (1u << 24);
    }
    else
    {
        D->Word[1] = DW_BUFFER | (Index == DW_COUNT - 1 ? (A->Enhanced ? 0x8000 : DW_GNET_END) : 0);
        D->Word[2] = Address;
        D->Word[3] = 0;
        KeMemoryBarrier();
        D->Word[0] = DW_OWN;
    }
}

static VOID
DwRecycleRx(PDW_ADAPTER A)
{
    DwArm(A, A->RxNext);
    A->RxNext = (A->RxNext + 1) % DW_COUNT;
    A->RxLength = 0;
    KeMemoryBarrier();
    if (A->Base)
        DwWrite(A, DW_YT_RX_TAIL, DwAddress(A, &A->Rx[A->RxNext]));
    else
        DwWrite(A, 0x1008, 1);
}

static VOID NTAPI
DwReleaseRx(PVOID Context, ULONG Handle)
{
    PDW_ADAPTER A = Context;
    if (A->RxLength && !(Handle & TRANSMIT_HANDLE) && (Handle & ~HANDLE_FLAGS) == A->RxNext)
        DwRecycleRx(A);
}

static NTSTATUS NTAPI
DwGetRx(PVOID Context, PULONG Handle, PVOID *Packet, PULONG Length)
{
    PDW_ADAPTER A = Context;
    ULONG Status, Size, Count, Segments = A->Base ? DW_YT_SEGMENTS : DW_GNET_SEGMENTS;

    if (!(++A->Poll % 64))
        DwLink(A);
    if (A->RxLength)
        return STATUS_IO_TIMEOUT;
    for (Count = 0; Count < DW_COUNT; Count++)
    {
        Status = A->Rx[A->RxNext].Word[A->Base ? 3 : 0];
        if (Status & DW_OWN)
            break;
        KeMemoryBarrier();
        Size = A->Base ? Status & 0x7fff : (Status >> 16) & 0x3fff;
        if ((Status & (Segments | DW_ERROR)) == Segments && Size >= 18 && Size <= DW_FRAME + 4)
        {
            *Handle = A->RxNext;
            *Packet = A->RxData[A->RxNext];
            *Length = A->RxLength = Size - 4;
            return STATUS_SUCCESS;
        }
        DwRecycleRx(A);
    }
    return STATUS_IO_TIMEOUT;
}

static NTSTATUS NTAPI
DwGetTx(PVOID Context, PULONG Handle)
{
    PDW_ADAPTER A = Context;
    if (A->ReservedTx || (A->Tx[A->TxNext].Word[A->Base ? 3 : 0] & DW_OWN))
        return STATUS_IO_TIMEOUT;
    KeMemoryBarrier();
    A->ReservedTx = TRUE;
    *Handle = TRANSMIT_HANDLE | A->TxNext;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
DwSend(PVOID Context, ULONG Handle, ULONG Length)
{
    PDW_ADAPTER A = Context;
    ULONG Index = Handle & ~HANDLE_FLAGS;
    ULONG Address, Flags, Retry;
    DW_DESC *D;

    if (!A->ReservedTx || !(Handle & TRANSMIT_HANDLE) || Index != A->TxNext)
        return STATUS_INVALID_PARAMETER;
    A->ReservedTx = FALSE;
    if (Length < 14 || Length > DW_FRAME)
        return STATUS_INVALID_PARAMETER;
    while (Length < 60)
        A->TxData[Index][Length++] = 0;
    D = &A->Tx[Index];
    Address = DwAddress(A, A->TxData[Index]);
    if (A->Base)
    {
        D->Word[0] = Address;
        D->Word[1] = 0;
        D->Word[2] = Length;
        Flags = DW_YT_SEGMENTS | Length;
    }
    else
    {
        D->Word[1] = Length;
        D->Word[2] = Address;
        D->Word[3] = 0;
        Flags = 0;
        if (A->Enhanced)
            Flags = (3u << 28) | (Index == DW_COUNT - 1 ? 1u << 21 : 0);
        else
            D->Word[1] |= (3u << 29) | (Index == DW_COUNT - 1 ? DW_GNET_END : 0);
    }
    KeMemoryBarrier();
    D->Word[A->Base ? 3 : 0] = Flags | DW_OWN;
    KeMemoryBarrier();
    A->TxNext = (Index + 1) % DW_COUNT;
    if (A->Base)
        DwWrite(A, DW_YT_TX_TAIL, DwAddress(A, &A->Tx[A->TxNext]));
    else
        DwWrite(A, 0x1004, 1);
    if (Handle & TRANSMIT_ASYNC)
        return STATUS_SUCCESS;
    for (Retry = 0; Retry < 10000; Retry++)
    {
        Flags = D->Word[A->Base ? 3 : 0];
        if (!(Flags & DW_OWN))
            return Flags & DW_ERROR ? STATUS_IO_DEVICE_ERROR : STATUS_SUCCESS;
        KdNetExtensibilityImports->StallExecutionProcessor(10);
    }
    return STATUS_IO_TIMEOUT;
}

static PVOID NTAPI
DwPacket(PVOID Context, ULONG Handle)
{
    PDW_ADAPTER A = Context;
    ULONG Index = Handle & ~HANDLE_FLAGS;
    if (Index >= DW_COUNT)
        return NULL;
    return Handle & TRANSMIT_HANDLE ? A->TxData[Index] : A->RxData[Index];
}

static ULONG NTAPI
DwLength(PVOID Context, ULONG Handle)
{
    PDW_ADAPTER A = Context;
    ULONG Index = Handle & ~HANDLE_FLAGS;
    if (Index >= DW_COUNT)
        return 0;
    if (Handle & TRANSMIT_HANDLE)
        return DW_FRAME;
    return Index == A->RxNext ? A->RxLength : 0;
}

static BOOLEAN
DwStartYt(PDW_ADAPTER A)
{
    ULONG Features = DwRead(A, 0x120);
    ULONG Rx = Features & 31, Tx = (Features >> 6) & 31;
    if (Rx < 4 || Rx > 11 || Tx < 4 || Tx > 10)
        return FALSE;
    DwWrite(A, 0xb4, 0);
    DwWrite(A, 0x1134, 0);
    DwWrite(A, 0x1004, (1u << 24) | (1u << 16) | (1u << 14) | (1u << 11) | 0x1e);
    DwWrite(A, 0x1100, 1u << 16);
    DwWrite(A, 0xd00, (((1u << (Tx - 1)) - 1) << 16) | 0x0a);
    DwWrite(A, 0xd30, (((1u << (Rx - 1)) - 1) << 20) | 0x20);
    DwWrite(A, 0xa0, 2);
    DwWrite(A, 0x1110, 0);
    DwWrite(A, 0x1114, DwAddress(A, A->Tx));
    DwWrite(A, 0x1118, 0);
    DwWrite(A, 0x111c, DwAddress(A, A->Rx));
    DwWrite(A, 0x112c, DW_COUNT - 1);
    DwWrite(A, 0x1130, DW_COUNT - 1);
    DwWrite(A, DW_YT_TX_TAIL, DwAddress(A, A->Tx));
    DwWrite(A, DW_YT_RX_TAIL, DwAddress(A, A->Rx + DW_COUNT));
    DwWrite(A, DW_YT_TX, (32u << 16) | 1);
    DwWrite(A, DW_YT_RX, (32u << 16) | (DW_BUFFER << 1) | 1);
    return TRUE;
}

static VOID
DwStartGnet(PDW_ADAPTER A)
{
    DwWrite(A, 0x3c, 0x20f);
    DwWrite(A, 0x101c, 0);
    DwWrite(A, DW_RESET, (1u << 24) | (1u << 23) | (32u << 17) | (32u << 8));
    DwWrite(A, 0x100c, DwAddress(A, A->Rx));
    DwWrite(A, 0x1010, DwAddress(A, A->Tx));
    DwWrite(A, DW_GNET_RUN, (1u << 25) | (1u << 21) | (1u << 13) | 2);
}

static VOID NTAPI
DwShutdown(PVOID Context)
{
    PDW_ADAPTER A = Context;
    *A->Shared->LinkState = 0;
    if (DwRead(A, 0) != MAXULONG)
    {
        DwWrite(A, 0, DwRead(A, 0) & ~(A->Base ? 3u : 12u));
        if (A->Base)
        {
            DwWrite(A, DW_YT_RX, 0);
            DwWrite(A, DW_YT_TX, 0);
        }
        else
            DwWrite(A, DW_GNET_RUN, 0);
        DwWrite(A, DW_RESET, 1);
        DwWait(A, DW_RESET, 1, 0, 10, 1000);
    }
    DwPci(A, FALSE);
}

static BOOLEAN
DwValidAddress(PUCHAR Mac)
{
    return !(Mac[0] & 1) && (Mac[0] | Mac[1] | Mac[2] | Mac[3] | Mac[4] | Mac[5]);
}

static NTSTATUS NTAPI
DwInitialize(PKDNET_SHARED_DATA Shared)
{
    PDEBUG_DEVICE_DESCRIPTOR D = Shared->Device;
    PDW_ADAPTER A = Shared->Hardware;
    BOOLEAN Yt = D->VendorID == 0x1f0a;
    ULONG High, Low, Reg, Index, Features;
    ULONGLONG Address = D->Memory.Start.QuadPart;
    UCHAR Mac[6];

    if (!D->BaseAddress[0].Valid || D->BaseAddress[0].Type != CmResourceTypeMemory ||
        !D->BaseAddress[0].TranslatedAddress || D->BaseAddress[0].Length < (Yt ? 0x3164u : 0x105cu) ||
        D->Memory.Length < sizeof(*A) || !Address || (Address & 15) || Address > MAXULONG - sizeof(*A))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    A->Shared = Shared;
    A->Bar = D->BaseAddress[0].TranslatedAddress;
    A->Physical = (ULONG)Address;
    A->Base = 0;
    *Shared->LinkState = 0;
    if (!DwPci(A, TRUE))
        goto Failed;
    if (Yt)
    {
        if (!DwYtAddress(A, Mac))
            goto Failed;
        A->Base = DW_YT_BASE;
    }
    else if (DwValidAddress(Shared->TargetMacAddress))
    {
        for (Index = 0; Index < 6; Index++)
            Mac[Index] = Shared->TargetMacAddress[Index];
    }
    else
    {
        Low = DwRead(A, 0x44);
        High = DwRead(A, 0x40);
        for (Index = 0; Index < 6; Index++)
            Mac[Index] = (UCHAR)(Index < 4 ? Low >> (Index * 8) : High >> ((Index - 4) * 8));
    }
    if (!DwValidAddress(Mac))
        goto Failed;
    if (!DwWait(A, DW_RESET, 1, 0, 100, 20001))
        goto Failed;
    DwWrite(A, DW_RESET, 1);
    if (!DwWait(A, DW_RESET, 1, 0, 100, 20001) || !DwStartPhy(A))
        goto Failed;
    Reg = Yt ? 0x300 : 0x40;
    High = Mac[4] | ((ULONG)Mac[5] << 8);
    Low = Mac[0] | ((ULONG)Mac[1] << 8) | ((ULONG)Mac[2] << 16) | ((ULONG)Mac[3] << 24);
    DwWrite(A, Reg, High | (1u << 31));
    DwWrite(A, Reg + 4, Low);
    DwWrite(A, Yt ? 8 : 4, BasicNicMulticast ? 0x10 : 0);
    Features = Yt ? 0 : DwRead(A, 0x1058);
    if (Features == MAXULONG)
        goto Failed;
    A->Enhanced = !!(Features & (1u << 24));
    A->TxNext = A->RxNext = A->RxLength = A->Poll = 0;
    A->ReservedTx = FALSE;
    for (Index = 0; Index < DW_COUNT; Index++)
    {
        A->Tx[Index].Word[0] = A->Tx[Index].Word[3] = 0;
        DwArm(A, Index);
    }
    KeMemoryBarrier();
    if (Yt)
    {
        if (!DwStartYt(A))
            goto Failed;
    }
    else
        DwStartGnet(A);
    for (Index = 0; Index < 6; Index++)
        Shared->TargetMacAddress[Index] = Mac[Index];
    DwLink(A);
    return STATUS_SUCCESS;

Failed:
    DwPci(A, FALSE);
    return STATUS_IO_DEVICE_ERROR;
}

static ULONG NTAPI
DwSize(PDEBUG_DEVICE_DESCRIPTOR Device)
{
    UNREFERENCED_PARAMETER(Device);
    return sizeof(DW_ADAPTER);
}

BOOLEAN
BasicNicBindDwMac(PDEBUG_DEVICE_DESCRIPTOR Device, PKDNET_EXTENSIBILITY_EXPORTS Exports)
{
    if (!((Device->VendorID == 0x0014 && Device->DeviceID == 0x7a13) ||
          (Device->VendorID == 0x1f0a && Device->DeviceID == 0x6801)))
        return FALSE;
    Exports->KdInitializeController = DwInitialize;
    Exports->KdShutdownController = DwShutdown;
    Exports->KdGetRxPacket = DwGetRx;
    Exports->KdReleaseRxPacket = DwReleaseRx;
    Exports->KdGetTxPacket = DwGetTx;
    Exports->KdSendTxPacket = DwSend;
    Exports->KdGetPacketAddress = DwPacket;
    Exports->KdGetPacketLength = DwLength;
    Exports->KdGetHardwareContextSize = DwSize;
    Device->Memory.Length = DwSize(Device);
    return TRUE;
}
