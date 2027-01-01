/*
 * PROJECT:     LiberNT USB EHCI Miniport Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Interrupts, the frame number and the checks of the port driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbehci.h"

#define NDEBUG
#include <debug.h>

/* EHCI 2.3.4: the frame number has 11 bits, the list half of them */
#define EHCI_FRAME_HALF EHCI_FRAME_LIST_LENGTH

/* At the interrupt level of the controller, beside anything else */
BOOLEAN
NTAPI
EHCI_InterruptService(
    _In_ PVOID MiniportExtension)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    PEHCI_OPERATIONAL_REGISTERS Registers = Extension->Registers;
    ULONG Status;
    ULONG Frame;

    Status = READ_REGISTER_ULONG(&Registers->Status);
    if (Status == MAXULONG)
        return FALSE;

    Status &= READ_REGISTER_ULONG(&Registers->InterruptEnable) & EHCI_STS_INTERRUPTS;
    if (!Status)
        return FALSE;

    InterlockedOr(&Extension->InterruptStatus, Status);
    WRITE_REGISTER_ULONG(&Registers->Status, Status);

    if (Status & EHCI_STS_SYSTEM_ERROR)
        InterlockedExchange(&Extension->IsResetNeeded, TRUE);

    /* The rollover interrupt comes with each half, so the high part misses none */
    Frame = (READ_REGISTER_ULONG(&Registers->FrameIndex) / EHCI_MICROFRAMES) & EHCI_FRAME_MASK;
    if ((Frame ^ Extension->FrameHighPart) & EHCI_FRAME_HALF)
        Extension->FrameHighPart += EHCI_FRAME_HALF;

    return TRUE;
}

VOID
NTAPI
EHCI_InterruptDpc(
    _In_ PVOID MiniportExtension,
    _In_ BOOLEAN EnableInterrupts)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    ULONG Status = InterlockedExchange(&Extension->InterruptStatus, 0);

    if (Status & (EHCI_STS_INTERRUPT | EHCI_STS_ERROR | EHCI_STS_ASYNC_ADVANCE))
        EHCI_Port.UsbPortInvalidateEndpoint(Extension, NULL);

    if (Status & EHCI_STS_PORT_CHANGE)
    {
        EHCI_RH_NoticeResume(Extension);
        EHCI_Port.UsbPortInvalidateRootHub(Extension);
    }

    if (EnableInterrupts)
        EHCI_EnableInterrupts(Extension);
}

VOID
NTAPI
EHCI_EnableInterrupts(
    _In_ PVOID MiniportExtension)
{
    PEHCI_EXTENSION Extension = MiniportExtension;

    WRITE_REGISTER_ULONG(&Extension->Registers->InterruptEnable, Extension->InterruptMask);
}

VOID
NTAPI
EHCI_DisableInterrupts(
    _In_ PVOID MiniportExtension)
{
    PEHCI_EXTENSION Extension = MiniportExtension;

    WRITE_REGISTER_ULONG(&Extension->Registers->InterruptEnable, 0);
}

VOID
NTAPI
EHCI_FlushInterrupts(
    _In_ PVOID MiniportExtension)
{
    PEHCI_EXTENSION Extension = MiniportExtension;

    WRITE_REGISTER_ULONG(&Extension->Registers->Status, EHCI_STS_INTERRUPTS);
}

/* The controller has no interrupt for the next frame, the port driver has a timer for it */
VOID
NTAPI
EHCI_InterruptNextSOF(
    _In_ PVOID MiniportExtension)
{
    EHCI_RequestSoftInterrupt(MiniportExtension);
}

/* Bit 10 of the high part tells for which half of the frame number it stands */
ULONG
NTAPI
EHCI_Get32BitFrameNumber(
    _In_ PVOID MiniportExtension)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    ULONG HighPart = Extension->FrameHighPart;
    ULONG Frame = (READ_REGISTER_ULONG(&Extension->Registers->FrameIndex) / EHCI_MICROFRAMES) & EHCI_FRAME_MASK;

    return ((Frame & (EHCI_FRAME_HALF - 1)) | HighPart) + ((Frame ^ HighPart) & EHCI_FRAME_HALF);
}

VOID
NTAPI
EHCI_CheckController(
    _In_ PVOID MiniportExtension)
{
    PEHCI_EXTENSION Extension = MiniportExtension;

    if (!Extension->IsStarted || Extension->IsSuspended)
        return;

    if (!EHCI_IsPresent(Extension))
    {
        EHCI_Port.UsbPortInvalidateController(Extension, USBPORT_INVALIDATE_CONTROLLER_SURPRISE_REMOVE);
        return;
    }

    if (InterlockedExchange(&Extension->IsResetNeeded, FALSE))
    {
        DPRINT1("USBEHCI %I64x: the controller has stopped with a system error\n", Extension->RegisterBase.QuadPart);
        EHCI_Port.UsbPortInvalidateController(Extension, USBPORT_INVALIDATE_CONTROLLER_RESET);

        /* FIXME: the port driver carries out no reset yet, so the controller goes on where it has stopped */
        if (READ_REGISTER_ULONG(&Extension->Registers->Status) & EHCI_STS_HALTED)
            EHCI_RunController(Extension);
    }

    EHCI_ContinueReclaim(Extension);
    if (Extension->IsScheduleLate)
        EHCI_UpdateSchedules(Extension);
}

VOID
NTAPI
EHCI_PollController(
    _In_ PVOID MiniportExtension)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    ULONG Value;
    USHORT Port;

    if (!Extension->IsSuspended)
    {
        EHCI_Port.UsbPortInvalidateRootHub(Extension);
        return;
    }

    for (Port = 1; Port <= Extension->NumberOfPorts; Port++)
    {
        Value = READ_REGISTER_ULONG(EHCI_GetPortRegister(Extension, Port));
        if (Value & EHCI_PORT_CONNECT_CHANGE)
        {
            EHCI_Port.UsbPortInvalidateRootHub(Extension);
            return;
        }
    }
}
