/*
 * PROJECT:     LiberNT USB EHCI Miniport Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Suspend and resume of a controller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbehci.h"

#define NDEBUG
#include <debug.h>

/* USB 2.0, 7.1.7.7 */
#define EHCI_RESUME_TIME 20

VOID
NTAPI
EHCI_SuspendController(
    _In_ PVOID MiniportExtension)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    PEHCI_OPERATIONAL_REGISTERS Registers = Extension->Registers;
    ULONG Value;
    USHORT Port;

    Extension->PortsToResume = 0;
    Extension->PortsAtCompanion = 0;

    /* A device that nobody has suspended would find a bus without frames */
    for (Port = 1; Port <= Extension->NumberOfPorts; Port++)
    {
        Value = READ_REGISTER_ULONG(EHCI_GetPortRegister(Extension, Port));
        if (Value & EHCI_PORT_COMPANION)
            Extension->PortsAtCompanion |= EHCI_PORT_BIT(Port);

        if ((Value & (EHCI_PORT_ENABLED | EHCI_PORT_SUSPENDED | EHCI_PORT_COMPANION)) == EHCI_PORT_ENABLED)
        {
            EHCI_ChangePort(Extension, Port, 0, EHCI_PORT_SUSPENDED);
            KeStallExecutionProcessor(125);
            Extension->PortsToResume |= EHCI_PORT_BIT(Port);
        }
    }

    Extension->IsSuspended = TRUE;
    EHCI_HaltController(Extension);

    Extension->IsHaltedBySuspend = (READ_REGISTER_ULONG(&Registers->Status) & EHCI_STS_HALTED) != 0;
    EHCI_ContinueReclaim(Extension);

    /* A device can wake the system up */
    WRITE_REGISTER_ULONG(&Registers->InterruptEnable, EHCI_STS_PORT_CHANGE);
}

/* The registers keep their values unless the controller has lost its power */
static
BOOLEAN
EHCI_HasKeptPower(
    _In_ PEHCI_EXTENSION Extension)
{
    PEHCI_OPERATIONAL_REGISTERS Registers = Extension->Registers;
    ULONG Value;
    USHORT Port;

    if (!EHCI_IsPresent(Extension) ||
        (Extension->IsHaltedBySuspend && !(READ_REGISTER_ULONG(&Registers->Status) & EHCI_STS_HALTED)) ||
        !(READ_REGISTER_ULONG(&Registers->ConfigFlag) & EHCI_CONFIG_FLAG_CONFIGURED))
    {
        return FALSE;
    }

    for (Port = 1; Port <= Extension->NumberOfPorts; Port++)
    {
        Value = READ_REGISTER_ULONG(EHCI_GetPortRegister(Extension, Port));
        if (!(Value & EHCI_PORT_POWER) || (Value & EHCI_PORT_OVERCURRENT_CHANGE) ||
            ((Value & EHCI_PORT_COMPANION) && !(Extension->PortsAtCompanion & EHCI_PORT_BIT(Port))))
        {
            return FALSE;
        }
    }

    return TRUE;
}

/* After a failure the port driver starts the controller anew */
MPSTATUS
NTAPI
EHCI_ResumeController(
    _In_ PVOID MiniportExtension)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    ULONG Resumed = 0;
    ULONG Value;
    USHORT Port;

    if (!EHCI_HasKeptPower(Extension))
    {
        DPRINT1("USBEHCI %I64x: the controller has lost its state\n", Extension->RegisterBase.QuadPart);
        return MP_STATUS_HW_ERROR;
    }

    Extension->IsSuspended = FALSE;
    EHCI_RunController(Extension);

    /* The ports of the suspend, and those that a device resumes itself */
    for (Port = 1; Port <= Extension->NumberOfPorts; Port++)
    {
        Value = READ_REGISTER_ULONG(EHCI_GetPortRegister(Extension, Port));
        if ((Value & EHCI_PORT_SUSPENDED) &&
            ((Value & EHCI_PORT_RESUME) || (Extension->PortsToResume & EHCI_PORT_BIT(Port))))
        {
            EHCI_ChangePort(Extension, Port, 0, EHCI_PORT_RESUME);
            Resumed |= EHCI_PORT_BIT(Port);
        }
    }

    if (Resumed)
        EHCI_Port.UsbPortWait(Extension, EHCI_RESUME_TIME);

    for (Port = 1; Port <= Extension->NumberOfPorts; Port++)
    {
        if (Resumed & EHCI_PORT_BIT(Port))
            EHCI_ChangePort(Extension, Port, EHCI_PORT_RESUME | EHCI_PORT_SUSPENDED, 0);
    }

    WRITE_REGISTER_ULONG(&Extension->Registers->InterruptEnable, Extension->InterruptMask);
    EHCI_Port.UsbPortInvalidateRootHub(Extension);

    return MP_STATUS_SUCCESS;
}
