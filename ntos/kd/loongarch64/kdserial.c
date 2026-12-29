/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     KD serial provider over the LoongArch64 firmware 16550 console
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>
#include <cportlib/uartinfo.h>
#include <loongarch64/uart.h>

static
PUCHAR
KdpLaConsolePort(VOID)
{
    PHEADLESS_LOADER_BLOCK Headless;

    if (!KeLoaderBlock || !KeLoaderBlock->Extension)
        return NULL;
    Headless = KeLoaderBlock->Extension->HeadlessLoaderBlock;
    if (!Headless || !Headless->IsMMIODevice || !Headless->PortAddress)
        return NULL;
    return Headless->PortAddress;
}

BOOLEAN
NTAPI
KdPortIsComPortNumberValid(_In_ ULONG ComPortNumber)
{
    return ComPortNumber > 0;
}

BOOLEAN
NTAPI
KdPortInitializeEx(_Inout_ PCPPORT PortInformation, _In_ ULONG ComPortNumber)
{
    PUCHAR Base = KdpLaConsolePort();
    ULONG Drained;

    UNREFERENCED_PARAMETER(ComPortNumber);
    PortInformation->Address = Base;
    if (PortInformation->BaudRate == 0)
        PortInformation->BaudRate = DEFAULT_DEBUG_BAUD_RATE;
    PortInformation->Flags |= CPPORT_FLAG_KEEP_BAUD;
    if (Base == NULL)
        return FALSE;

    for (Drained = 0; Drained < 64; Drained++)
    {
        if (!(READ_REGISTER_UCHAR(Base + LINE_STATUS_REGISTER) & SERIAL_LSR_DR))
            break;
        (VOID)READ_REGISTER_UCHAR(Base + RECEIVE_BUFFER_REGISTER);
    }
    return TRUE;
}

BOOLEAN
NTAPI
KdPortGetByteEx(_Inout_ PCPPORT PortInformation, _Out_ PUCHAR ByteReceived)
{
    PUCHAR Base = PortInformation->Address;

    if (!Base || !(READ_REGISTER_UCHAR(Base + LINE_STATUS_REGISTER) & SERIAL_LSR_DR))
        return FALSE;
    *ByteReceived = READ_REGISTER_UCHAR(Base + RECEIVE_BUFFER_REGISTER);
    return TRUE;
}

VOID
NTAPI
KdPortPutByteEx(_Inout_ PCPPORT PortInformation, _In_ UCHAR ByteToSend)
{
    PUCHAR Base = PortInformation->Address;
    ULONG Spin;

    if (!Base)
        return;
    for (Spin = 0; Spin < 0x100000; ++Spin)
    {
        if (La64SerialWrite(Base, ByteToSend))
            return;
        YieldProcessor();
    }
}

VOID
NTAPI
KdPortPutBufferEx(_Inout_ PCPPORT PortInformation, _In_reads_bytes_(Length) PCCH Buffer, _In_ ULONG Length)
{
    while (Length--)
        KdPortPutByteEx(PortInformation, (UCHAR)*Buffer++);
}

BOOLEAN
KdpArchKeyboardControllerPresent(VOID)
{
    return FALSE;
}
