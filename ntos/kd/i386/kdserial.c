/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The serial port of the kernel debugger on x86
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

#include <cportlib/uartinfo.h>

BOOLEAN
NTAPI
KdPortIsComPortNumberValid(
    _In_ ULONG ComPortNumber)
{
    return ComPortNumber - 1 < MAX_COM_PORTS;
}

/* COM port 0 stands for a port the caller found itself: its address is in the port information. */
BOOLEAN
NTAPI
KdPortInitializeEx(
    _In_ PCPPORT PortInformation,
    _In_ ULONG ComPortNumber)
{
    PUCHAR Registers = PortInformation->Address;
    ULONG Speed = PortInformation->BaudRate;

    if (ComPortNumber != 0)
        Registers = UlongToPtr(BaseArray[ComPortNumber]);
    if (Speed == 0)
        Speed = DEFAULT_DEBUG_BAUD_RATE;

    if (!NT_SUCCESS(CpInitialize(PortInformation, Registers, Speed)))
    {
        HalDisplayString("\r\nThe kernel debugger found no serial port\r\n\r\n");
        return FALSE;
    }

    DPRINT("Kernel debugger on COM%lu at %p, %lu baud\n",
           ComPortNumber, PortInformation->Address, PortInformation->BaudRate);
    return TRUE;
}

BOOLEAN
NTAPI
KdPortGetByteEx(
    _In_ PCPPORT PortInformation,
    _Out_ PUCHAR ByteReceived)
{
    return CpGetByte(PortInformation, ByteReceived, FALSE, FALSE) == CP_GET_SUCCESS;
}

VOID
NTAPI
KdPortPutByteEx(
    _In_ PCPPORT PortInformation,
    _In_ UCHAR ByteToSend)
{
    CpPutByte(PortInformation, ByteToSend);
}

VOID
NTAPI
KdPortPutBufferEx(
    _In_ PCPPORT PortInformation,
    _In_ PCCH Buffer,
    _In_ ULONG Length)
{
    const CHAR *End = Buffer + Length;

    while (Buffer < End)
        KdPortPutByteEx(PortInformation, (UCHAR)*Buffer++);
}

BOOLEAN
KdpArchKeyboardControllerPresent(VOID)
{
    return TRUE;
}
