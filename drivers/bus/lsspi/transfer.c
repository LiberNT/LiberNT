/*
 * PROJECT:     LiberNT Loongson SPI controller
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Validate SPI bus descriptors and execute polled eight-bit transactions
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#include "lsspi.h"

#define LS_SPCR          0
#define LS_SPSR          1
#define LS_FIFO          2
#define LS_SPER          3
#define LS_PARAM         4
#define LS_CS            5
#define LS_IRQ_ENABLE    0x80
#define LS_ENABLE        0x40
#define LS_MASTER        0x10
#define LS_RX_EMPTY      0x01
#define LS_TX_EMPTY      0x04
#define LS_WRITE_FAULT   0x40
#define LS_COMPLETE      0x80
#define LS_FLASH_MAPPED  0x01
#define LS_TIMEOUT_US    1000

NTSTATUS
LsSpiConfigure(PLSSPI_CONTROLLER Controller, PUCHAR Descriptor, ULONG Length, PLSSPI_TARGET Target)
{
    static const UCHAR Encoding[] = {0, 1, 4, 2, 3, 5, 6, 7, 8, 9, 10, 11};
    PPNP_SERIAL_BUS_DESCRIPTOR Bus = (PPNP_SERIAL_BUS_DESCRIPTOR)Descriptor;
    ULONG Rate, Index, Divider, Select;

    if (!Descriptor || Length < 21 || Bus->Length < 18 || Bus->Length > Length - 3 ||
        Bus->TypeDataLength < 9 || Bus->TypeDataLength > Bus->Length - 9)
        return STATUS_INVALID_PARAMETER;
    if (Bus->Tag != SERIAL_BUS_DESCRIPTOR || Bus->SerialBusType != SERIAL_BUS_SPI_DESCRIPTOR_TYPE ||
        (Bus->GeneralFlags & 1) || Bus->TypeSpecificFlags || Descriptor[16] != 8 ||
        Descriptor[17] > 1 || Descriptor[18] > 1)
        return STATUS_NOT_SUPPORTED;

    Select = Descriptor[19] | ((ULONG)Descriptor[20] << 8);
    if (Select >= 4 || !(Controller->ChipSelectMask & (1u << Select)))
        return STATUS_ACCESS_DENIED;
    RtlCopyMemory(&Rate, Descriptor + 12, sizeof(Rate));
    if (!Rate || !Controller->InputClockHz)
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    for (Index = 0, Divider = 2; Index < RTL_NUMBER_OF(Encoding); Index++, Divider *= 2)
    {
        if ((ULONGLONG)Rate * Divider >= Controller->InputClockHz)
            break;
    }
    if (Index == RTL_NUMBER_OF(Encoding) || (ULONGLONG)Divider * 8000 >= Controller->InputClockHz)
        return STATUS_NOT_SUPPORTED;

    Target->Select = (UCHAR)(1u << Select);
    Target->Control = (UCHAR)((Descriptor[17] << 2) | (Descriptor[18] << 3) | (Encoding[Index] & 3));
    Target->Extension = Encoding[Index] >> 2;
    return STATUS_SUCCESS;
}

static NTSTATUS
LsSpiByte(PUCHAR Base, UCHAR Out, PUCHAR In)
{
    ULONG Elapsed;
    UCHAR Status, Value;

    WRITE_REGISTER_UCHAR(Base + LS_FIFO, Out);
    for (Elapsed = 0; Elapsed < LS_TIMEOUT_US; Elapsed++)
    {
        Status = READ_REGISTER_UCHAR(Base + LS_SPSR);
        if (Status & LS_WRITE_FAULT)
            return STATUS_IO_DEVICE_ERROR;
        if (!(Status & LS_RX_EMPTY))
        {
            Value = READ_REGISTER_UCHAR(Base + LS_FIFO);
            if (In)
                *In = Value;
            return STATUS_SUCCESS;
        }
        KeStallExecutionProcessor(1);
    }
    return STATUS_IO_TIMEOUT;
}

NTSTATUS
LsSpiExecute(PLSSPI_CONTROLLER Controller, PLSSPI_TARGET Target, PLSSPI_TRANSFER Transfers,
             ULONG Count, PSIZE_T Completed)
{
    PUCHAR Base = Controller->Base;
    UCHAR Control, Extension, Select, StatusBits, Idle;
    ULONG Index;
    SIZE_T Offset, Remaining = PAGE_SIZE;
    NTSTATUS Status = STATUS_SUCCESS;

    *Completed = 0;
    if (!Base || Controller->Faulted)
        return STATUS_DEVICE_NOT_READY;
    if (!Count || !Transfers)
        return STATUS_INVALID_PARAMETER;
    for (Index = 0; Index < Count; Index++)
    {
        if (!Transfers[Index].Data || !Transfers[Index].Length)
            return STATUS_INVALID_PARAMETER;
        if (Transfers[Index].Length > Remaining)
            return STATUS_INVALID_BUFFER_SIZE;
        Remaining -= Transfers[Index].Length;
    }

    if (READ_REGISTER_UCHAR(Base + LS_PARAM) & LS_FLASH_MAPPED)
        return STATUS_DEVICE_BUSY;
    Control = READ_REGISTER_UCHAR(Base + LS_SPCR);
    Select = READ_REGISTER_UCHAR(Base + LS_CS);
    StatusBits = READ_REGISTER_UCHAR(Base + LS_SPSR);
    if ((Control & (LS_IRQ_ENABLE | LS_MASTER)) != LS_MASTER ||
        (Select & ~(Select >> 4) & 0x0f) || StatusBits != (LS_TX_EMPTY | LS_RX_EMPTY))
        return STATUS_DEVICE_BUSY;

    Extension = READ_REGISTER_UCHAR(Base + LS_SPER);
    Idle = (UCHAR)(Select | Target->Select | (Target->Select << 4));
    WRITE_REGISTER_UCHAR(Base + LS_CS, Idle);
    WRITE_REGISTER_UCHAR(Base + LS_SPCR, Control & ~LS_ENABLE);
    WRITE_REGISTER_UCHAR(Base + LS_SPER, (Extension & ~3) | Target->Extension);
    WRITE_REGISTER_UCHAR(Base + LS_SPCR, LS_MASTER | LS_ENABLE | Target->Control);
    WRITE_REGISTER_UCHAR(Base + LS_CS, Idle & ~(Target->Select << 4));
    for (Index = 0; Index < Count && NT_SUCCESS(Status); Index++)
    {
        PLSSPI_TRANSFER Transfer = &Transfers[Index];
        for (Offset = 0; Offset < Transfer->Length; Offset++)
        {
            PUCHAR Byte = Transfer->Data + Offset;
            Status = LsSpiByte(Base, Transfer->Read ? 0 : *Byte, Transfer->Read ? Byte : NULL);
            if (!NT_SUCCESS(Status))
                break;
            ++*Completed;
        }
    }
    WRITE_REGISTER_UCHAR(Base + LS_CS, Idle);
    WRITE_REGISTER_UCHAR(Base + LS_SPCR, LS_MASTER);
    WRITE_REGISTER_UCHAR(Base + LS_SPSR, LS_COMPLETE | LS_WRITE_FAULT);
    WRITE_REGISTER_UCHAR(Base + LS_SPER, Extension);
    WRITE_REGISTER_UCHAR(Base + LS_SPCR, Control);
    WRITE_REGISTER_UCHAR(Base + LS_CS, Select);
    if (!NT_SUCCESS(Status))
        Controller->Faulted = TRUE;
    return Status;
}
