/*
 * PROJECT:     LiberNT Special Administration Console Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Events given by applications, and the characters read from the serial port
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sacdrv.h"

LONG SerialPortConsumerIndex, SerialPortProducerIndex;
PCHAR SerialPortBuffer;

BOOLEAN
NTAPI
VerifyEventWaitable(
    _In_ HANDLE Handle,
    _Out_ PVOID *WaitObject,
    _Out_ PVOID *ActualWaitObject)
{
    PVOID Event = NULL;
    NTSTATUS Status;

    Status = ObReferenceObjectByHandle(Handle,
                                       EVENT_ALL_ACCESS,
                                       *ExEventObjectType,
                                       ExGetPreviousMode(),
                                       &Event,
                                       NULL);
    if (!NT_SUCCESS(Status))
        Event = NULL;

    *WaitObject = Event;
    *ActualWaitObject = Event;
    return Event != NULL;
}

VOID
NTAPI
InitializeCmdEventInfo(VOID)
{
    /* TODO: the events that the command prompt service registers */
}

NTSTATUS
NTAPI
SerialBufferGetChar(
    _Out_ PCHAR Char)
{
    LONG Index = SerialPortConsumerIndex;

    if (Index == SerialPortProducerIndex)
        return STATUS_NO_DATA_DETECTED;

    *Char = SerialPortBuffer[Index];
    SerialPortBuffer[Index] = ANSI_NULL;
    InterlockedExchange(&SerialPortConsumerIndex, (Index + 1) & (SAC_SERIAL_PORT_BUFFER_SIZE - 1));
    return STATUS_SUCCESS;
}
