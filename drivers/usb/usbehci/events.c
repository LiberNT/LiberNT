/*
 * PROJECT:     LiberNT driver for USB 2.0 host controllers
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Interrupts and the frame number
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "ehci.h"

/* Everything but the changes of the ports, which the hub driver asks for */
#define USUAL_EVENTS (USBSTS_EVENTS & ~USBSTS_PCD)

/* Somebody has to look at the endpoints again, although the controller has no interrupt for it */
#define EVENT_LATER (1u << 30)

static ULONG WantedEvents(PEHCI_HOST Host)
{
    if (Host->IsAsleep)
        return USBSTS_PCD;
    return Host->IsHubListening ? USBSTS_EVENTS : USUAL_EVENTS;
}

VOID EhciWriteInterruptMask(PEHCI_HOST Host)
{
    EhciWrite(Host, USBINTR, Host->AreInterruptsOn ? WantedEvents(Host) : 0);
}

VOID EhciComeBack(PEHCI_HOST Host)
{
    /* The crash dump polls, and has no timer */
    if (KeGetCurrentIrql() > DISPATCH_LEVEL)
        return;
    InterlockedOr(&Host->Events, EVENT_LATER);
    EhciPacket.UsbPortInvalidateController(Host, USBPORT_INVALIDATE_CONTROLLER_SOFT_INTERRUPT);
}

/* The register has 11 bits of the number, and an interrupt comes at every 1024th frame */
static ULONG CountFrames(PEHCI_HOST Host)
{
    const ULONG Last = Host->LastFrame, Now = EhciRead(Host, FRINDEX);

    return Now == MAXULONG ? Last : Last + ((Now / FRINDEX_FRAME - Last) & FRINDEX_FRAMES);
}

VOID EhciNoteFrame(PEHCI_HOST Host)
{
    Host->LastFrame = CountFrames(Host);
}

ULONG NTAPI EhciGetFrameNumber(PVOID Extension)
{
    PEHCI_HOST Host = Extension;

    return Host->IsRunning ? CountFrames(Host) : Host->LastFrame;
}

BOOLEAN NTAPI EhciInterruptService(PVOID Extension)
{
    PEHCI_HOST Host = Extension;
    ULONG Status;

    if (!Host->IsRunning)
        return FALSE;
    Status = EhciRead(Host, USBSTS);
    if (Status == MAXULONG)
        return FALSE;
    Status &= WantedEvents(Host);
    if (!Status)
        return FALSE;

    EhciWrite(Host, USBSTS, Status);
    InterlockedOr(&Host->Events, Status);
    EhciNoteFrame(Host);
    return TRUE;
}

VOID NTAPI EhciInterruptDpc(PVOID Extension, BOOLEAN EnableInterrupts)
{
    PEHCI_HOST Host = Extension;
    const ULONG Events = InterlockedExchange(&Host->Events, 0);

    if (Events & (USBSTS_USBINT | USBSTS_USBERRINT | USBSTS_IAA | EVENT_LATER))
        EhciPacket.UsbPortInvalidateEndpoint(Host, NULL);
    if (Events & USBSTS_PCD)
    {
        EhciNoticeWakeUp(Host);
        EhciPacket.UsbPortInvalidateRootHub(Host);
    }
    if (EnableInterrupts)
        EhciEnableInterrupts(Host);
}

VOID NTAPI EhciEnableInterrupts(PVOID Extension)
{
    PEHCI_HOST Host = Extension;

    Host->AreInterruptsOn = TRUE;
    EhciWriteInterruptMask(Host);
}

VOID NTAPI EhciDisableInterrupts(PVOID Extension)
{
    PEHCI_HOST Host = Extension;

    Host->AreInterruptsOn = FALSE;
    EhciWriteInterruptMask(Host);
}

VOID NTAPI EhciEnableHubInterrupt(PVOID Extension)
{
    PEHCI_HOST Host = Extension;

    Host->IsHubListening = TRUE;
    EhciWriteInterruptMask(Host);
}

VOID NTAPI EhciDisableHubInterrupt(PVOID Extension)
{
    PEHCI_HOST Host = Extension;

    Host->IsHubListening = FALSE;
    EhciWriteInterruptMask(Host);
}

VOID NTAPI EhciFlushInterrupts(PVOID Extension)
{
    EhciWrite(Extension, USBSTS, USBSTS_EVENTS);
}

/* The controller has no interrupt for the next frame */
VOID NTAPI EhciInterruptNextSOF(PVOID Extension)
{
    EhciComeBack(Extension);
}

VOID NTAPI EhciPollController(PVOID Extension)
{
    PEHCI_HOST Host = Extension;

    if (!Host->IsAsleep || EhciHasPortWoken(Host))
        EhciPacket.UsbPortInvalidateRootHub(Host);
}
