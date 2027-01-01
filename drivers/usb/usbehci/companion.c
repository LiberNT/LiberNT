/*
 * PROJECT:     LiberNT USB EHCI Miniport Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Companion controllers and the ports that they share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbehci.h"

/* EHCI 2.2.5: the companion controller of a port, counted from 1. 0 when there is none */
static
USHORT
EHCI_GetCompanion(
    _In_ PEHCI_EXTENSION Extension,
    _In_ USHORT Port)
{
    ULONG Companions = EHCI_HCS_COMPANION_COUNT(Extension->Structure);
    ULONG PortsPerCompanion = EHCI_HCS_PORTS_PER_COMPANION(Extension->Structure);
    ULONG Companion = 0;
    ULONG Route;

    if (Extension->Structure & EHCI_HCS_PORT_ROUTE_RULES)
    {
        Route = READ_REGISTER_ULONG(&Extension->CapabilityRegisters->PortRoute[(Port - 1) / 8]);
        Companion = ((Route >> ((Port - 1) % 8 * 4)) & 0xF) + 1;
    }
    else if (PortsPerCompanion)
    {
        Companion = (Port - 1) / PortsPerCompanion + 1;
    }

    return Companion <= Companions ? (USHORT)Companion : 0;
}

BOOLEAN
NTAPI
EHCI_QueryCompanionPortInfo(
    _In_ PVOID MiniportExtension,
    _In_ USHORT Port,
    _Out_ PUSBPORT_COMPANION_PORT_INFO PortInfo)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    USHORT Companion;
    USHORT Number = 0;
    USHORT i;

    if (!Port || Port > Extension->NumberOfPorts)
        return FALSE;

    Companion = EHCI_GetCompanion(Extension, Port);
    if (!Companion)
        return FALSE;

    /* A companion counts its ports in the order of this controller */
    for (i = 1; i <= Port; i++)
    {
        if (EHCI_GetCompanion(Extension, i) == Companion)
            Number++;
    }

    PortInfo->CompanionIndex = Companion;
    PortInfo->CompanionPortNumber = Number;
    return TRUE;
}

BOOLEAN
NTAPI
EHCI_QueryPortAttributes(
    _In_ PVOID MiniportExtension,
    _In_ USHORT Port,
    _Out_ PULONG Attributes)
{
    PEHCI_EXTENSION Extension = MiniportExtension;

    *Attributes = Port && Port == EHCI_HCS_DEBUG_PORT(Extension->Structure) ? USB_PORTATTR_DEBUG_CAPABLE : 0;
    return *Attributes != 0;
}

VOID
NTAPI
EHCI_TakePortControl(
    _In_ PVOID MiniportExtension)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    USHORT Port;

    WRITE_REGISTER_ULONG(&Extension->Registers->ConfigFlag, EHCI_CONFIG_FLAG_CONFIGURED);

    for (Port = 1; Port <= Extension->NumberOfPorts; Port++)
        EHCI_ChangePort(Extension, Port, EHCI_PORT_COMPANION, EHCI_PORT_POWER);
}
