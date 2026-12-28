/*
 * PROJECT:     LiberNT serial driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Access to byte-spaced UART registers in port or memory space
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define SERIAL_REGISTER_COUNT 8

typedef struct _SERIAL_REGISTERS
{
    PUCHAR Base;
    BOOLEAN Mapped;
} SERIAL_REGISTERS, *PSERIAL_REGISTERS;

static __inline UCHAR
SerialReadRegister(PSERIAL_REGISTERS Registers, ULONG Offset)
{
    ASSERT(Registers->Base != NULL);
    ASSERT(Offset < SERIAL_REGISTER_COUNT);
    if (Registers->Mapped)
        return READ_REGISTER_UCHAR(Registers->Base + Offset);
    return READ_PORT_UCHAR(Registers->Base + Offset);
}

static __inline VOID
SerialWriteRegister(PSERIAL_REGISTERS Registers, ULONG Offset, UCHAR Value)
{
    ASSERT(Registers->Base != NULL);
    ASSERT(Offset < SERIAL_REGISTER_COUNT);
    if (Registers->Mapped)
        WRITE_REGISTER_UCHAR(Registers->Base + Offset, Value);
    else
        WRITE_PORT_UCHAR(Registers->Base + Offset, Value);
}

NTSTATUS
SerialPrepareRegisters(
    PSERIAL_REGISTERS Registers,
    PCM_PARTIAL_RESOURCE_LIST Raw,
    PCM_PARTIAL_RESOURCE_LIST Resources,
    PCM_PARTIAL_RESOURCE_DESCRIPTOR *Interrupt);

VOID
SerialReleaseRegisters(PSERIAL_REGISTERS Registers);
