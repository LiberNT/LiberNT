/*
 * PROJECT:     ReactOS Drivers
 * LICENSE:     BSD - See COPYING.ARM in the top level directory
 * FILE:        drivers/sac/driver/util.c
 * PURPOSE:     Driver for the Server Administration Console (SAC) for EMS
 * PROGRAMMERS: ReactOS Portable Systems Group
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
