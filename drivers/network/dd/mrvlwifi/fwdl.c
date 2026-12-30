/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Firmware download over the Marvell SDIO function 1 register interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mrvlwifi.h"

static
NTSTATUS
MrvlFwPollCard(
    _In_ const MRVL_SDIO_REGS *Regs,
    _In_ const MRVL_SDIO_OPS *Ops,
    _In_ PVOID Context,
    _In_ UCHAR Mask)
{
    ULONG Tries;
    UCHAR Value;
    NTSTATUS Status;

    ASSERT(Mask != 0);

    for (Tries = 0; Tries < MRVL_FW_MAX_POLL_TRIES; Tries++)
    {
        Status = Ops->ReadReg(Context, Regs->PollReg, &Value);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
        if ((Value & Mask) == Mask)
        {
            return STATUS_SUCCESS;
        }
        Ops->Delay(Context, MRVL_FW_POLL_DELAY_US);
    }

    return STATUS_IO_TIMEOUT;
}

NTSTATUS
MrvlSdioReadIoPort(
    _In_ const MRVL_SDIO_REGS *Regs,
    _In_ const MRVL_SDIO_OPS *Ops,
    _In_ PVOID Context,
    _Out_ PULONG Port)
{
    UCHAR Byte0, Byte1, Byte2;
    NTSTATUS Status;

    ASSERT(Regs != NULL);
    ASSERT(Ops != NULL);
    ASSERT(Port != NULL);

    Status = Ops->ReadReg(Context, Regs->IoPort0Reg, &Byte0);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = Ops->ReadReg(Context, Regs->IoPort1Reg, &Byte1);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = Ops->ReadReg(Context, Regs->IoPort2Reg, &Byte2);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    *Port = (ULONG)Byte0 | ((ULONG)Byte1 << 8) | ((ULONG)Byte2 << 16);
    return STATUS_SUCCESS;
}

NTSTATUS
MrvlFwReadStatus(
    _In_ const MRVL_SDIO_REGS *Regs,
    _In_ const MRVL_SDIO_OPS *Ops,
    _In_ PVOID Context,
    _Out_ PUSHORT Status)
{
    UCHAR Low, High;
    NTSTATUS Result;

    ASSERT(Regs != NULL);
    ASSERT(Ops != NULL);
    ASSERT(Status != NULL);

    Result = Ops->ReadReg(Context, Regs->FwStatus0Reg, &Low);
    if (!NT_SUCCESS(Result))
    {
        return Result;
    }
    Result = Ops->ReadReg(Context, Regs->FwStatus1Reg, &High);
    if (!NT_SUCCESS(Result))
    {
        return Result;
    }

    *Status = (USHORT)(Low | (High << 8));
    return STATUS_SUCCESS;
}

static
NTSTATUS
MrvlFwWaitReady(
    _In_ const MRVL_SDIO_REGS *Regs,
    _In_ const MRVL_SDIO_OPS *Ops,
    _In_ PVOID Context)
{
    ULONG Tries;
    USHORT Value;
    NTSTATUS Status;

    for (Tries = 0; Tries < MRVL_FW_MAX_POLL_TRIES; Tries++)
    {
        Status = MrvlFwReadStatus(Regs, Ops, Context, &Value);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
        if (Value == MRVL_FW_READY)
        {
            return STATUS_SUCCESS;
        }
        Ops->Delay(Context, MRVL_FW_READY_DELAY_US);
    }

    return STATUS_IO_TIMEOUT;
}

NTSTATUS
MrvlFwDownload(
    _In_ const MRVL_SDIO_REGS *Regs,
    _In_ const MRVL_SDIO_OPS *Ops,
    _In_ PVOID Context,
    _In_ ULONG Port,
    _In_reads_bytes_(ImageLength) const UCHAR *Image,
    _In_ ULONG ImageLength,
    _Inout_updates_bytes_(MRVL_FW_SCRATCH_SIZE) PUCHAR Scratch,
    _Out_ PBOOLEAN AlreadyRunning)
{
    ULONG Offset = 0;
    ULONG Tries;
    ULONG CrcRetries = 0;
    ULONG TxLength;
    ULONG LastBlocks = 0;
    USHORT Length;
    USHORT FwStatus;
    UCHAR Base0, Base1;
    NTSTATUS Status;

    ASSERT(Regs != NULL);
    ASSERT(Ops != NULL);
    ASSERT(Scratch != NULL);
    ASSERT(AlreadyRunning != NULL);

    *AlreadyRunning = FALSE;

    if (Image == NULL || ImageLength == 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = MrvlFwReadStatus(Regs, Ops, Context, &FwStatus);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    if (FwStatus == MRVL_FW_READY)
    {
        *AlreadyRunning = TRUE;
        return STATUS_SUCCESS;
    }

    for (;;)
    {
        Status = MrvlFwPollCard(Regs, Ops, Context, MRVL_SDIO_CARD_IO_READY | MRVL_SDIO_DN_LD_CARD_RDY);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }

        if (Offset >= ImageLength)
        {
            break;
        }

        Length = 0;
        for (Tries = 0; Tries < MRVL_FW_MAX_POLL_TRIES; Tries++)
        {
            Status = Ops->ReadReg(Context, Regs->Base0Reg, &Base0);
            if (!NT_SUCCESS(Status))
            {
                return Status;
            }
            Status = Ops->ReadReg(Context, Regs->Base1Reg, &Base1);
            if (!NT_SUCCESS(Status))
            {
                return Status;
            }
            Length = (USHORT)(Base0 | (Base1 << 8));
            if (Length != 0)
            {
                break;
            }
            Ops->Delay(Context, MRVL_FW_POLL_DELAY_US);
        }

        if (Length == 0)
        {
            break;
        }
        if (Length > MRVL_FW_UPLD_SIZE)
        {
            return STATUS_DEVICE_DATA_ERROR;
        }

        if (Length & 1)
        {
            CrcRetries++;
            if (CrcRetries > MRVL_FW_MAX_CRC_RETRIES || LastBlocks == 0)
            {
                return STATUS_DEVICE_DATA_ERROR;
            }
            TxLength = 0;
        }
        else
        {
            CrcRetries = 0;
            TxLength = Length;
            if (ImageLength - Offset < TxLength)
            {
                TxLength = ImageLength - Offset;
            }
            LastBlocks = (TxLength + MRVL_SDIO_BLOCK_SIZE - 1) / MRVL_SDIO_BLOCK_SIZE;
            ASSERT(LastBlocks * MRVL_SDIO_BLOCK_SIZE <= MRVL_FW_SCRATCH_SIZE);
            RtlCopyMemory(Scratch, Image + Offset, TxLength);
            RtlZeroMemory(Scratch + TxLength, LastBlocks * MRVL_SDIO_BLOCK_SIZE - TxLength);
        }

        Status = Ops->WritePort(Context, Port, Scratch, LastBlocks * MRVL_SDIO_BLOCK_SIZE);
        if (!NT_SUCCESS(Status))
        {
            (void)Ops->WriteReg(Context, MRVL_SDIO_CONFIGURATION_REG, MRVL_SDIO_CONFIGURATION_RESET);
            return Status;
        }

        ASSERT(Offset + TxLength >= Offset);
        Offset += TxLength;
    }

    return MrvlFwWaitReady(Regs, Ops, Context);
}
