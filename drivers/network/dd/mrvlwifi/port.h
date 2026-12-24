/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell SDIO multiport read and write bitmaps
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define MRVL_CTRL_PORT              0
#define MRVL_CTRL_PORT_MASK         0x0001
#define MRVL_MAX_PORTS              16
#define MRVL_MP_REGS_LENGTH         64

#define MRVL_INT_UP_LD              0x01
#define MRVL_INT_DN_LD              0x02

#define MRVL_MP_REG_HOST_INT_STATUS 0x03
#define MRVL_MP_REG_RD_BITMAP_L     0x04
#define MRVL_MP_REG_RD_BITMAP_U     0x05
#define MRVL_MP_REG_WR_BITMAP_L     0x06
#define MRVL_MP_REG_WR_BITMAP_U     0x07
#define MRVL_MP_REG_RD_LEN_P0_L     0x08

#define MRVL_MPA_ADDR_BASE          0x1000
#define MRVL_RX_AGGR_MAX_PACKETS    8
#define MRVL_RX_AGGR_PORT_SPAN      8
#define MRVL_RX_AGGR_BUFFER_SIZE    16384
#define MRVL_RX_DATA_MAX            4096
#define MRVL_RX_AGGR_ADDR_MASK      0x1FFF

typedef struct _MRVL_PORTS
{
    ULONG RdBitmap;
    ULONG WrBitmap;
    ULONG ConfiguredDataMask;
    ULONG DataMask;
    ULONG CurRdPort;
    ULONG CurWrPort;
    ULONG StartRdPort;
    ULONG StartWrPort;
    ULONG EndPort;
} MRVL_PORTS, *PMRVL_PORTS;

typedef struct _MRVL_RX_AGGR
{
    ULONG StartPort;
    ULONG Count;
    ULONG PortBits;
    ULONG Length;
    ULONG Lengths[MRVL_RX_AGGR_MAX_PACKETS];
} MRVL_RX_AGGR, *PMRVL_RX_AGGR;

VOID
MrvlPortsInit(
    _Out_ PMRVL_PORTS Ports,
    _In_ ULONG StartRdPort,
    _In_ ULONG StartWrPort,
    _In_ ULONG DataMask);

NTSTATUS
MrvlPortsSetEndPort(
    _Inout_ PMRVL_PORTS Ports,
    _In_ ULONG EndPort);

VOID
MrvlPortsLoadRdBitmap(
    _Inout_ PMRVL_PORTS Ports,
    _In_reads_bytes_(MRVL_MP_REGS_LENGTH) const UCHAR *MpRegs);

VOID
MrvlPortsLoadWrBitmap(
    _Inout_ PMRVL_PORTS Ports,
    _In_reads_bytes_(MRVL_MP_REGS_LENGTH) const UCHAR *MpRegs);

NTSTATUS
MrvlPortsGetRdPort(
    _Inout_ PMRVL_PORTS Ports,
    _Out_ PULONG Port);

NTSTATUS
MrvlPortsGetWrPort(
    _Inout_ PMRVL_PORTS Ports,
    _Out_ PULONG Port);

VOID
MrvlPortsReleaseWrPort(
    _Inout_ PMRVL_PORTS Ports,
    _In_ ULONG Port);

USHORT
MrvlPortsRdLength(
    _In_reads_bytes_(MRVL_MP_REGS_LENGTH) const UCHAR *MpRegs,
    _In_ ULONG Port);

VOID
MrvlRxAggrReset(
    _Out_ PMRVL_RX_AGGR Aggr);

BOOLEAN
MrvlRxAggrAdd(
    _Inout_ PMRVL_RX_AGGR Aggr,
    _In_ ULONG Port,
    _In_ ULONG Length);

ULONG
MrvlRxAggrAddress(
    _In_ const MRVL_RX_AGGR *Aggr,
    _In_ ULONG IoPort);
