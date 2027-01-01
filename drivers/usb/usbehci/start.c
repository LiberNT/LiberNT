/*
 * PROJECT:     LiberNT USB EHCI Miniport Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start, stop and reset of a controller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbehci.h"

#define NDEBUG
#include <debug.h>

#define EHCI_RESET_TIMEOUT    1000000
#define EHCI_BIOS_TIMEOUT     100
#define EHCI_HALT_MICROFRAMES 18

/* EHCI 2.3.1: the controller halts within 16 microframes */
VOID
EHCI_HaltController(
    _In_ PEHCI_EXTENSION Extension)
{
    PEHCI_OPERATIONAL_REGISTERS Registers = Extension->Registers;
    ULONG Command = READ_REGISTER_ULONG(&Registers->Command);
    ULONG Waits;

    if (Command == MAXULONG)
        return;

    WRITE_REGISTER_ULONG(&Registers->Command, Command & ~(EHCI_CMD_RUN | EHCI_CMD_DOORBELL));

    for (Waits = 0; Waits < EHCI_HALT_MICROFRAMES; Waits++)
    {
        if (READ_REGISTER_ULONG(&Registers->Status) & EHCI_STS_HALTED)
            break;

        KeStallExecutionProcessor(125);
    }

    if (Waits == EHCI_HALT_MICROFRAMES)
    {
        DPRINT1("USBEHCI %I64x: the controller does not halt, USBSTS %08lx\n",
                Extension->RegisterBase.QuadPart, READ_REGISTER_ULONG(&Registers->Status));
    }
}

/* A reset clears the mode of a controller that can be host or device */
static
VOID
EHCI_SetHostMode(
    _In_ PEHCI_EXTENSION Extension)
{
    PULONG Register;
    ULONG Mode;

    if (!Extension->HasIntegratedTt)
        return;

    Register = (PULONG)((PUCHAR)Extension->Registers + EHCI_TdiUsbModeOffset(Extension->HasHostPc));
    Mode = READ_REGISTER_ULONG(Register);
    WRITE_REGISTER_ULONG(Register, (Mode & ~EHCI_TDI_USBMODE_CM_MASK) | EHCI_TDI_USBMODE_CM_HOST);
}

static
MPSTATUS
EHCI_ResetHardware(
    _In_ PEHCI_EXTENSION Extension)
{
    PEHCI_OPERATIONAL_REGISTERS Registers = Extension->Registers;
    ULONGLONG Deadline;
    ULONG Command;

    /* EHCI 2.3.1: only a halted controller can be reset */
    EHCI_HaltController(Extension);
    WRITE_REGISTER_ULONG(&Registers->Command, EHCI_CMD_RESET);

    Deadline = KeQueryInterruptTime() + EHCI_RESET_TIMEOUT;
    do
    {
        Command = READ_REGISTER_ULONG(&Registers->Command);
        if (!(Command & EHCI_CMD_RESET))
        {
            EHCI_SetHostMode(Extension);
            return MP_STATUS_SUCCESS;
        }

        KeStallExecutionProcessor(20);
    } while (Command != MAXULONG && KeQueryInterruptTime() < Deadline);

    DPRINT1("USBEHCI %I64x: the reset does not end, USBCMD %08lx\n", Extension->RegisterBase.QuadPart, Command);
    return MP_STATUS_HW_ERROR;
}

/* Every port belongs to this controller first, EHCI 4.2 */
VOID
EHCI_RunController(
    _Inout_ PEHCI_EXTENSION Extension)
{
    PEHCI_OPERATIONAL_REGISTERS Registers = Extension->Registers;
    ULONG Command;

    EHCI_WriteScheduleRegisters(Extension);
    if (!(READ_REGISTER_ULONG(&Registers->ConfigFlag) & EHCI_CONFIG_FLAG_CONFIGURED))
        WRITE_REGISTER_ULONG(&Registers->ConfigFlag, EHCI_CONFIG_FLAG_CONFIGURED);

    Command = READ_REGISTER_ULONG(&Registers->Command);
    Command &= ~(EHCI_CMD_THRESHOLD | EHCI_CMD_RESET | EHCI_CMD_LIGHT_RESET | EHCI_CMD_DOORBELL |
                 EHCI_CMD_ASYNC_ENABLE | EHCI_CMD_PERIODIC_ENABLE);
    WRITE_REGISTER_ULONG(&Registers->Command, Command | EHCI_CMD_ONE_MICROFRAME | EHCI_CMD_RUN);

    EHCI_UpdateSchedules(Extension);
}

static
BOOLEAN
EHCI_ReadConfig(
    _In_ PEHCI_EXTENSION Extension,
    _In_ ULONG Offset,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    return EHCI_Port.UsbPortReadWriteConfigSpace(Extension, TRUE, Buffer, Offset, Length) == MP_STATUS_SUCCESS;
}

/* EHCI 2.1.7 and 5.1: the firmware has the controller for its keyboard, and gives it back when it is asked to */
static
VOID
EHCI_TakeFromBios(
    _In_ PEHCI_EXTENSION Extension)
{
    ULONG Offset = EHCI_HCC_EXTENDED_CAPABILITIES(READ_REGISTER_ULONG(&Extension->CapabilityRegisters->Capability));
    ULONG Capabilities = (PAGE_SIZE / 16 - EHCI_FIRST_EXTENDED_CAPABILITY) / sizeof(ULONG);
    ULONG Value;
    ULONG Waits;

    /* A list that is a ring or leads out of the configuration space is no list */
    for (;;)
    {
        if (Offset < EHCI_FIRST_EXTENDED_CAPABILITY || (Offset & 3) || !Capabilities-- ||
            !EHCI_ReadConfig(Extension, Offset, &Value, sizeof(Value)))
        {
            return;
        }

        if (EHCI_EXTENDED_ID(Value) == EHCI_LEGACY_CAPABILITY_ID)
            break;

        Offset = EHCI_EXTENDED_NEXT(Value);
    }

    if (!(Value & EHCI_LEGACY_BIOS_OWNED))
        return;

    Value |= EHCI_LEGACY_OS_OWNED;
    EHCI_Port.UsbPortReadWriteConfigSpace(Extension, FALSE, &Value, Offset, sizeof(Value));

    for (Waits = 0; Waits < EHCI_BIOS_TIMEOUT; Waits++)
    {
        if (!EHCI_ReadConfig(Extension, Offset, &Value, sizeof(Value)) || !(Value & EHCI_LEGACY_BIOS_OWNED))
            return;

        EHCI_Port.UsbPortWait(Extension, 1);
    }

    DPRINT1("USBEHCI %I64x: the firmware keeps the controller, USBLEGSUP %08lx\n",
            Extension->RegisterBase.QuadPart, Value);
}

static
BOOLEAN
EHCI_ReadParameter(
    _In_ PEHCI_EXTENSION Extension,
    _In_ PCWSTR Name,
    _Out_ PULONG Value)
{
    *Value = 0;
    return EHCI_Port.UsbPortGetMiniportRegistryKeyValue(Extension,
                                                        TRUE,
                                                        Name,
                                                        (wcslen(Name) + 1) * sizeof(WCHAR),
                                                        Value,
                                                        sizeof(*Value)) == MP_STATUS_SUCCESS;
}

/* EHCI 2.1.4: the length of a frame, which the registry can correct. It changes only while the controller is halted */
static
VOID
EHCI_AdjustFrameLength(
    _In_ PEHCI_EXTENSION Extension)
{
    UCHAR Adjustment;
    ULONG Value;

    if (!EHCI_ReadParameter(Extension, L"FrameLengthAdjustment", &Value))
        return;

    Adjustment = (UCHAR)Value;
    EHCI_Port.UsbPortReadWriteConfigSpace(Extension,
                                          FALSE,
                                          &Adjustment,
                                          EHCI_FLADJ_CONFIG_OFFSET,
                                          sizeof(Adjustment));
}

/* The port driver has zeroed the extension */
MPSTATUS
NTAPI
EHCI_StartController(
    _In_ PVOID MiniportExtension,
    _In_ PUSBPORT_RESOURCES Resources)
{
    const ULONG NeededTypes = USBPORT_RESOURCES_MEMORY | USBPORT_RESOURCES_INTERRUPT;
    PEHCI_EXTENSION Extension = MiniportExtension;
    PEHCI_CAPABILITY_REGISTERS CapabilityRegisters = Resources->ResourceBase;
    PUCHAR RegisterBase = Resources->ResourceBase;
    ULONG LengthAndVersion;
    MPSTATUS Status;
    ULONG Value;

    if ((Resources->ResourcesTypes & NeededTypes) != NeededTypes)
        return MP_STATUS_ERROR;

    LengthAndVersion = READ_REGISTER_ULONG(&CapabilityRegisters->LengthAndVersion);
    if (LengthAndVersion == MAXULONG)
        return MP_STATUS_HW_ERROR;

    Extension->CapabilityRegisters = CapabilityRegisters;
    Extension->Registers = (PEHCI_OPERATIONAL_REGISTERS)(RegisterBase + EHCI_CAP_LENGTH(LengthAndVersion));
    Extension->RegisterBase = MmGetPhysicalAddress(CapabilityRegisters);
    Extension->Structure = READ_REGISTER_ULONG(&CapabilityRegisters->Structure);
    Extension->NumberOfPorts = EHCI_HCS_PORT_COUNT(Extension->Structure);
    Extension->HasIntegratedTt = (Resources->Reserved & USBPORT_RES_INTEGRATED_TT) != 0;
    Extension->HasHostPc = Extension->HasIntegratedTt &&
                           EHCI_TdiHasHostPc(READ_REGISTER_ULONG(&CapabilityRegisters->Capability));
    Extension->StopsIdleSchedule = EHCI_ReadParameter(Extension, L"EnableIdleSupport", &Value) && Value;

    if (!Extension->NumberOfPorts)
        return MP_STATUS_HW_ERROR;

    EHCI_TakeFromBios(Extension);

    Status = EHCI_ResetHardware(Extension);
    if (Status != MP_STATUS_SUCCESS)
        return Status;

    EHCI_AdjustFrameLength(Extension);

    Extension->Resources = (PEHCI_HC_RESOURCES)Resources->StartVA;
    Extension->ResourcesPA = (ULONG)Resources->StartPA;
    EHCI_InitializeSchedule(Extension);

    /* The root hub adds the changes of the ports once somebody waits for them */
    Extension->InterruptMask = EHCI_STS_INTERRUPTS & ~EHCI_STS_PORT_CHANGE;
    Extension->IsStarted = TRUE;
    EHCI_RunController(Extension);

    DPRINT1("USBEHCI %I64x: controller started, %u port(s)%s\n",
            Extension->RegisterBase.QuadPart,
            Extension->NumberOfPorts,
            Extension->HasIntegratedTt ? ", integrated transaction translator" : "");

    if (Resources->IsChirpHandled)
        EHCI_RH_ChirpAllPorts(Extension);

    return MP_STATUS_SUCCESS;
}

/* The ports go to the companion controllers, whose driver can be there without this one */
VOID
NTAPI
EHCI_StopController(
    _In_ PVOID MiniportExtension,
    _In_ BOOLEAN DisableInterrupts)
{
    PEHCI_EXTENSION Extension = MiniportExtension;

    UNREFERENCED_PARAMETER(DisableInterrupts);

    if (!Extension->Registers)
        return;

    if (EHCI_IsPresent(Extension))
    {
        EHCI_HaltController(Extension);
        WRITE_REGISTER_ULONG(&Extension->Registers->InterruptEnable, 0);
        WRITE_REGISTER_ULONG(&Extension->Registers->Status, EHCI_STS_INTERRUPTS);
        WRITE_REGISTER_ULONG(&Extension->Registers->ConfigFlag, 0);
    }

    Extension->IsStarted = FALSE;
    EHCI_EmptySchedule(Extension);
}

/* The transfers stay where they are, the devices lose their addresses */
VOID
NTAPI
EHCI_ResetController(
    _In_ PVOID MiniportExtension)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    ULONG Enabled = READ_REGISTER_ULONG(&Extension->Registers->InterruptEnable);

    if (EHCI_ResetHardware(Extension) != MP_STATUS_SUCCESS)
        return;

    EHCI_RunController(Extension);
    if (Enabled & EHCI_STS_INTERRUPTS)
        WRITE_REGISTER_ULONG(&Extension->Registers->InterruptEnable, Extension->InterruptMask);
}
