/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell SDIO multiport read and write bitmaps
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mrvlwifi.h"

VOID
MrvlPortsInit(
    _Out_ PMRVL_PORTS Ports,
    _In_ ULONG StartRdPort,
    _In_ ULONG StartWrPort,
    _In_ ULONG DataMask)
{
    ASSERT(Ports != NULL);
    ASSERT(StartRdPort < MRVL_MAX_PORTS);
    ASSERT(StartWrPort < MRVL_MAX_PORTS);
    ASSERT((DataMask & MRVL_CTRL_PORT_MASK) == 0);
    ASSERT((DataMask >> MRVL_MAX_PORTS) == 0);

    RtlZeroMemory(Ports, sizeof(*Ports));
    Ports->ConfiguredDataMask = DataMask;
    Ports->DataMask = DataMask;
    Ports->StartRdPort = StartRdPort;
    Ports->StartWrPort = StartWrPort;
    Ports->CurRdPort = StartRdPort;
    Ports->CurWrPort = StartWrPort;
    Ports->EndPort = MRVL_MAX_PORTS;
}

NTSTATUS
MrvlPortsSetEndPort(
    _Inout_ PMRVL_PORTS Ports,
    _In_ ULONG EndPort)
{
    ULONG Mask;
    ULONG i;

    ASSERT(Ports != NULL);

    if (EndPort <= Ports->StartWrPort || EndPort > MRVL_MAX_PORTS)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Mask = Ports->ConfiguredDataMask;
    for (i = EndPort; i < MRVL_MAX_PORTS; i++)
    {
        Mask &= ~(1UL << i);
    }

    Ports->EndPort = EndPort;
    Ports->DataMask = Mask;
    Ports->CurWrPort = Ports->StartWrPort;
    return STATUS_SUCCESS;
}

VOID
MrvlPortsLoadRdBitmap(
    _Inout_ PMRVL_PORTS Ports,
    _In_reads_bytes_(MRVL_MP_REGS_LENGTH) const UCHAR *MpRegs)
{
    ASSERT(Ports != NULL);
    ASSERT(MpRegs != NULL);

    Ports->RdBitmap = (ULONG)MpRegs[MRVL_MP_REG_RD_BITMAP_L] |
                      ((ULONG)MpRegs[MRVL_MP_REG_RD_BITMAP_U] << 8);
}

VOID
MrvlPortsLoadWrBitmap(
    _Inout_ PMRVL_PORTS Ports,
    _In_reads_bytes_(MRVL_MP_REGS_LENGTH) const UCHAR *MpRegs)
{
    ASSERT(Ports != NULL);
    ASSERT(MpRegs != NULL);

    Ports->WrBitmap = (ULONG)MpRegs[MRVL_MP_REG_WR_BITMAP_L] |
                      ((ULONG)MpRegs[MRVL_MP_REG_WR_BITMAP_U] << 8);
}

NTSTATUS
MrvlPortsGetRdPort(
    _Inout_ PMRVL_PORTS Ports,
    _Out_ PULONG Port)
{
    ASSERT(Ports != NULL);
    ASSERT(Port != NULL);
    ASSERT(Ports->CurRdPort < MRVL_MAX_PORTS);

    if ((Ports->RdBitmap & (MRVL_CTRL_PORT_MASK | Ports->DataMask)) == 0)
    {
        return STATUS_NO_MORE_ENTRIES;
    }

    if ((Ports->RdBitmap & MRVL_CTRL_PORT_MASK) != 0)
    {
        Ports->RdBitmap &= ~MRVL_CTRL_PORT_MASK;
        *Port = MRVL_CTRL_PORT;
        return STATUS_SUCCESS;
    }

    if ((Ports->RdBitmap & (1UL << Ports->CurRdPort)) == 0)
    {
        return STATUS_NO_MORE_ENTRIES;
    }

    Ports->RdBitmap &= ~(1UL << Ports->CurRdPort);
    *Port = Ports->CurRdPort;
    if (++Ports->CurRdPort == MRVL_MAX_PORTS)
    {
        Ports->CurRdPort = Ports->StartRdPort;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
MrvlPortsGetWrPort(
    _Inout_ PMRVL_PORTS Ports,
    _Out_ PULONG Port)
{
    ASSERT(Ports != NULL);
    ASSERT(Port != NULL);
    ASSERT(Ports->CurWrPort != MRVL_CTRL_PORT);
    ASSERT(Ports->CurWrPort < Ports->EndPort);

    if ((Ports->WrBitmap & Ports->DataMask) == 0 ||
        (Ports->WrBitmap & (1UL << Ports->CurWrPort)) == 0)
    {
        return STATUS_DEVICE_BUSY;
    }

    Ports->WrBitmap &= ~(1UL << Ports->CurWrPort);
    *Port = Ports->CurWrPort;
    if (++Ports->CurWrPort == Ports->EndPort)
    {
        Ports->CurWrPort = Ports->StartWrPort;
    }
    return STATUS_SUCCESS;
}

VOID
MrvlPortsReleaseWrPort(
    _Inout_ PMRVL_PORTS Ports,
    _In_ ULONG Port)
{
    ASSERT(Ports != NULL);
    ASSERT(Port != MRVL_CTRL_PORT);
    ASSERT(Port < Ports->EndPort);
    ASSERT((Ports->WrBitmap & (1UL << Port)) == 0);
    ASSERT(Ports->CurWrPort == (Port + 1 == Ports->EndPort ? Ports->StartWrPort : Port + 1));

    Ports->CurWrPort = Port;
    Ports->WrBitmap |= 1UL << Port;
}

USHORT
MrvlPortsRdLength(
    _In_reads_bytes_(MRVL_MP_REGS_LENGTH) const UCHAR *MpRegs,
    _In_ ULONG Port)
{
    ASSERT(MpRegs != NULL);
    ASSERT(Port < MRVL_MAX_PORTS);

    return (USHORT)(MpRegs[MRVL_MP_REG_RD_LEN_P0_L + (Port << 1)] |
                    (MpRegs[MRVL_MP_REG_RD_LEN_P0_L + (Port << 1) + 1] << 8));
}

VOID
MrvlRxAggrReset(
    _Out_ PMRVL_RX_AGGR Aggr)
{
    ASSERT(Aggr != NULL);

    RtlZeroMemory(Aggr, sizeof(*Aggr));
}

BOOLEAN
MrvlRxAggrAdd(
    _Inout_ PMRVL_RX_AGGR Aggr,
    _In_ ULONG Port,
    _In_ ULONG Length)
{
    ULONG Offset;

    ASSERT(Aggr != NULL);
    ASSERT(Port != MRVL_CTRL_PORT);
    ASSERT(Port < MRVL_MAX_PORTS);
    ASSERT(Length != 0);
    ASSERT(Length <= MRVL_RX_AGGR_BUFFER_SIZE);
    ASSERT(Aggr->Count <= MRVL_RX_AGGR_MAX_PACKETS);
    ASSERT(Aggr->Length <= MRVL_RX_AGGR_BUFFER_SIZE);
    ASSERT((Aggr->Count == 0) == (Aggr->PortBits == 0));

    if (Aggr->Count == 0)
    {
        Aggr->StartPort = Port;
        Aggr->PortBits = 1;
        Aggr->Length = Length;
        Aggr->Lengths[0] = Length;
        Aggr->Count = 1;
        return TRUE;
    }

    Offset = (Port - Aggr->StartPort) & (MRVL_MAX_PORTS - 1);
    if (Aggr->Count == MRVL_RX_AGGR_MAX_PACKETS ||
        Offset >= MRVL_RX_AGGR_PORT_SPAN ||
        (Aggr->PortBits >> Offset) != 0 ||
        Length > MRVL_RX_AGGR_BUFFER_SIZE - Aggr->Length)
    {
        return FALSE;
    }

    Aggr->PortBits |= 1UL << Offset;
    Aggr->Length += Length;
    Aggr->Lengths[Aggr->Count++] = Length;
    return TRUE;
}

ULONG
MrvlRxAggrAddress(
    _In_ const MRVL_RX_AGGR *Aggr,
    _In_ ULONG IoPort)
{
    ASSERT(Aggr != NULL);
    ASSERT(Aggr->Count != 0);
    ASSERT(Aggr->StartPort != MRVL_CTRL_PORT);
    ASSERT((Aggr->PortBits >> MRVL_RX_AGGR_PORT_SPAN) == 0);
    ASSERT(Aggr->Count == 1 || (IoPort & MRVL_RX_AGGR_ADDR_MASK) == 0);

    if (Aggr->Count == 1)
    {
        return IoPort + Aggr->StartPort;
    }
    return (IoPort | MRVL_MPA_ADDR_BASE | (Aggr->PortBits << 4)) + Aggr->StartPort;
}
