/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Firmware download over the Marvell SDIO function 1 register interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define MRVL_SDIO_BLOCK_SIZE        256
#define MRVL_FW_UPLD_SIZE           2312
#define MRVL_FW_SCRATCH_SIZE        (((MRVL_FW_UPLD_SIZE + MRVL_SDIO_BLOCK_SIZE - 1) / MRVL_SDIO_BLOCK_SIZE) * MRVL_SDIO_BLOCK_SIZE)
#define MRVL_FW_MAX_POLL_TRIES      100
#define MRVL_FW_MAX_CRC_RETRIES     2
#define MRVL_FW_READY               0xFEDC
#define MRVL_FW_POLL_DELAY_US       10
#define MRVL_FW_READY_DELAY_US      100000

#define MRVL_SDIO_CONFIGURATION_REG     0x00
#define MRVL_SDIO_CONFIGURATION_RESET   0x04

#define MRVL_SDIO_DN_LD_CARD_RDY    0x01
#define MRVL_SDIO_CARD_IO_READY     0x08

typedef struct _MRVL_SDIO_REGS
{
    ULONG PollReg;
    ULONG Base0Reg;
    ULONG Base1Reg;
    ULONG FwStatus0Reg;
    ULONG FwStatus1Reg;
    ULONG IoPort0Reg;
    ULONG IoPort1Reg;
    ULONG IoPort2Reg;
} MRVL_SDIO_REGS, *PMRVL_SDIO_REGS;

#define MRVL_SDIO_REGS_87XX { 0x30, 0x40, 0x41, 0x60, 0x61, 0x78, 0x79, 0x7A }

typedef struct _MRVL_SDIO_OPS
{
    NTSTATUS (*ReadReg)(PVOID Context, ULONG Register, PUCHAR Value);
    NTSTATUS (*WriteReg)(PVOID Context, ULONG Register, UCHAR Value);
    NTSTATUS (*WritePort)(PVOID Context, ULONG Port, const UCHAR *Buffer, ULONG Length);
    VOID (*Delay)(PVOID Context, ULONG Microseconds);
} MRVL_SDIO_OPS, *PMRVL_SDIO_OPS;

NTSTATUS
MrvlSdioReadIoPort(
    _In_ const MRVL_SDIO_REGS *Regs,
    _In_ const MRVL_SDIO_OPS *Ops,
    _In_ PVOID Context,
    _Out_ PULONG Port);

NTSTATUS
MrvlFwReadStatus(
    _In_ const MRVL_SDIO_REGS *Regs,
    _In_ const MRVL_SDIO_OPS *Ops,
    _In_ PVOID Context,
    _Out_ PUSHORT Status);

NTSTATUS
MrvlFwDownload(
    _In_ const MRVL_SDIO_REGS *Regs,
    _In_ const MRVL_SDIO_OPS *Ops,
    _In_ PVOID Context,
    _In_ ULONG Port,
    _In_reads_bytes_(ImageLength) const UCHAR *Image,
    _In_ ULONG ImageLength,
    _Inout_updates_bytes_(MRVL_FW_SCRATCH_SIZE) PUCHAR Scratch,
    _Out_ PBOOLEAN AlreadyRunning);
