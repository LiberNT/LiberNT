/*
 * PROJECT:     LiberNT DDK
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Select and access byte-addressed 16550 firmware consoles
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <acpitabl.h>
#include <drivers/serial/ns16550.h>

C_ASSERT(FIELD_OFFSET(SERIAL_PORT_REDIRECTION_TABLE, BaseAddress) == 40);
C_ASSERT(sizeof(SERIAL_PORT_REDIRECTION_TABLE) == 80);

static inline PUCHAR
La64SerialPort(const SERIAL_PORT_REDIRECTION_TABLE *Table)
{
    ULONG64 Address;

    if (!Table || Table->Header.Signature != SPCR_SIGNATURE || Table->Header.Length < sizeof(*Table) ||
        Table->InterfaceType != 0 || Table->BaseAddress.AddressSpaceID != 0 ||
        Table->BaseAddress.BitOffset || Table->BaseAddress.AccessSize != 1)
    {
        return NULL;
    }

    Address = Table->BaseAddress.Address.QuadPart;
    if (!Address || Address > MAXULONG_PTR - SCRATCH_REGISTER)
        return NULL;
    return (PUCHAR)(ULONG_PTR)Address;
}

static inline BOOLEAN
La64SerialWrite(PUCHAR Port, UCHAR Character)
{
    if (!Port || (READ_REGISTER_UCHAR(Port + LINE_CONTROL_REGISTER) & SERIAL_LCR_DLAB) ||
        !(READ_REGISTER_UCHAR(Port + LINE_STATUS_REGISTER) & SERIAL_LSR_THRE))
    {
        return FALSE;
    }

    WRITE_REGISTER_UCHAR(Port + TRANSMIT_HOLDING_REGISTER, Character);
    return TRUE;
}
