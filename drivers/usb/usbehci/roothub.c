/*
 * PROJECT:     ReactOS USB EHCI Miniport Driver
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     USBEHCI root hub functions
 * COPYRIGHT:   Copyright 2017-2018 Vadim Galyant <vgal@rambler.ru>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbehci.h"

#define NDEBUG
#include <debug.h>

/* USB 2.0, 7.1.7.5 and 11.5.1.10, in milliseconds */
#define EHCI_PORT_RESET_TIME  50
#define EHCI_PORT_CHIRP_TIME  10
#define EHCI_PORT_RESUME_TIME 50

/* EHCI 2.3.9: the controller ends a reset within 2 ms */
#define EHCI_RESET_END_TRIES  10
#define EHCI_RESET_END_STALLS 25

#define EHCI_PORT_POWER_ON_TIME 200

static
BOOLEAN
EHCI_CallLater(
    _In_ PEHCI_EXTENSION Extension,
    _In_ USHORT Port,
    _In_ ULONG Milliseconds,
    _In_ ASYNC_TIMER_CALLBACK *Routine)
{
    return !EHCI_Port.UsbPortRequestAsyncCallback(Extension, Milliseconds, &Port, sizeof(Port), Routine);
}

/* The low-speed device pulls D- up, so the idle bus is in the K state. Only right while the port is not enabled */
static
BOOLEAN
EHCI_IsLowSpeedPort(
    _In_ PEHCI_EXTENSION Extension,
    _In_ ULONG Value)
{
    return !Extension->HasIntegratedTt && (Value & EHCI_PORT_LINE_STATUS) == EHCI_PORT_LINE_K &&
           (Value & (EHCI_PORT_CONNECTED | EHCI_PORT_ENABLED | EHCI_PORT_SUSPENDED | EHCI_PORT_COMPANION)) ==
           EHCI_PORT_CONNECTED;
}

static
ULONG
EHCI_GetTtPortSpeed(
    _In_ PEHCI_EXTENSION Extension,
    _In_ USHORT Port,
    _In_ ULONG Value)
{
    ULONG HostPc = 0;

    if (Extension->HasHostPc)
    {
        HostPc = READ_REGISTER_ULONG((PULONG)((PUCHAR)Extension->Registers + EHCI_TDI_LPM_HOSTPC) + Port - 1);
    }

    return EHCI_TdiPortSpeed(Extension->HasHostPc, Value, HostPc);
}

static
PCSTR
EHCI_GetPortSpeedName(
    _In_ PEHCI_EXTENSION Extension,
    _In_ USHORT Port,
    _In_ ULONG Value)
{
    if (!Extension->HasIntegratedTt)
        return "high";

    switch (EHCI_GetTtPortSpeed(Extension, Port, Value))
    {
        case EHCI_TDI_PORT_SPEED_LOW:
            return "low";

        case EHCI_TDI_PORT_SPEED_FULL:
            return "full";

        case EHCI_TDI_PORT_SPEED_HIGH:
            return "high";

        default:
            return "unknown";
    }
}

static
VOID
EHCI_GivePortToCompanion(
    _In_ PEHCI_EXTENSION Extension,
    _In_ USHORT Port)
{
    EHCI_ChangePort(Extension, Port, 0, EHCI_PORT_COMPANION);
    DPRINT1("USBEHCI %I64x: port %u handed to the companion controller\n", Extension->RegisterBase.QuadPart, Port);
}

/* The hub driver waits for the change, whatever has become of the reset */
static
VOID
EHCI_ReportReset(
    _Inout_ PEHCI_EXTENSION Extension,
    _In_ USHORT Port)
{
    InterlockedAnd(&Extension->PortsInReset, ~EHCI_PORT_BIT(Port));
    InterlockedOr(&Extension->ResetChanges, EHCI_PORT_BIT(Port));
    EHCI_Port.UsbPortInvalidateRootHub(Extension);
}

static
VOID
EHCI_BeginPortReset(
    _In_ PEHCI_EXTENSION Extension,
    _In_ USHORT Port)
{
    EHCI_ChangePort(Extension, Port, EHCI_PORT_ENABLED, EHCI_PORT_RESET);
}

/* Returns the port register, with the reset bit when the reset does not end */
static
ULONG
EHCI_EndPortReset(
    _In_ PEHCI_EXTENSION Extension,
    _In_ USHORT Port)
{
    ULONG Value = 0;
    ULONG Tries;
    ULONG Stalls;

    for (Tries = 0; Tries < EHCI_RESET_END_TRIES; Tries++)
    {
        EHCI_ChangePort(Extension, Port, EHCI_PORT_RESET, 0);

        for (Stalls = 0; Stalls < EHCI_RESET_END_STALLS; Stalls++)
        {
            KeStallExecutionProcessor(20);
            Value = READ_REGISTER_ULONG(EHCI_GetPortRegister(Extension, Port));
            if (!(Value & EHCI_PORT_RESET))
                return Value;
        }
    }

    DPRINT1("USBEHCI %I64x: the reset of port %u does not end, PORTSC %08lx\n",
            Extension->RegisterBase.QuadPart, Port, Value);
    return Value;
}

/* A device that is not enabled by now has not answered the chirp, EHCI 4.2.2 */
static
VOID
NTAPI
EHCI_FinishPortReset(
    _In_ PVOID MiniportExtension,
    _In_ PVOID Context)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    USHORT Port = *(PUSHORT)Context;
    ULONG Value = READ_REGISTER_ULONG(EHCI_GetPortRegister(Extension, Port));

    /* Nobody asks for the port of a controller that is gone */
    if (Value == MAXULONG)
        return;

    if (Value & EHCI_PORT_ENABLED)
    {
        DPRINT1("USBEHCI %I64x: port %u enabled, %s speed\n",
                Extension->RegisterBase.QuadPart, Port, EHCI_GetPortSpeedName(Extension, Port, Value));
    }
    else if (Value & EHCI_PORT_CONNECTED)
    {
        if ((Value & EHCI_PORT_CONNECT_CHANGE) || Extension->HasIntegratedTt)
        {
            DPRINT1("USBEHCI %I64x: port %u not enabled after reset, PORTSC %08lx\n",
                    Extension->RegisterBase.QuadPart, Port, Value);
        }
        else
        {
            EHCI_GivePortToCompanion(Extension, Port);
        }
    }

    EHCI_ReportReset(Extension, Port);
}

static
VOID
NTAPI
EHCI_EndTimedPortReset(
    _In_ PVOID MiniportExtension,
    _In_ PVOID Context)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    USHORT Port = *(PUSHORT)Context;

    if (EHCI_EndPortReset(Extension, Port) == MAXULONG)
        return;

    /* The device has some time to recover */
    if (!EHCI_CallLater(Extension, Port, EHCI_PORT_RESET_TIME, EHCI_FinishPortReset))
        EHCI_ReportReset(Extension, Port);
}

static
MPSTATUS
NTAPI
EHCI_RH_SetFeaturePortReset(
    _In_ PVOID MiniportExtension,
    _In_ USHORT Port)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    ULONG Value = READ_REGISTER_ULONG(EHCI_GetPortRegister(Extension, Port));

    if (Value == MAXULONG)
        return MP_STATUS_HW_ERROR;

    /* The end of the reset that is on its way counts for this request as well */
    if (InterlockedOr(&Extension->PortsInReset, EHCI_PORT_BIT(Port)) & EHCI_PORT_BIT(Port))
        return MP_STATUS_SUCCESS;

    if (EHCI_IsLowSpeedPort(Extension, Value) && !(Value & EHCI_PORT_CONNECT_CHANGE))
    {
        EHCI_GivePortToCompanion(Extension, Port);
        EHCI_ReportReset(Extension, Port);
        return MP_STATUS_SUCCESS;
    }

    if ((Value & (EHCI_PORT_CONNECTED | EHCI_PORT_COMPANION)) != EHCI_PORT_CONNECTED)
    {
        EHCI_ReportReset(Extension, Port);
        return MP_STATUS_SUCCESS;
    }

    InterlockedAnd(&Extension->PortsChirped, ~EHCI_PORT_BIT(Port));
    EHCI_BeginPortReset(Extension, Port);

    if (!EHCI_CallLater(Extension, Port, EHCI_PORT_RESET_TIME, EHCI_EndTimedPortReset))
    {
        EHCI_EndPortReset(Extension, Port);
        InterlockedAnd(&Extension->PortsInReset, ~EHCI_PORT_BIT(Port));
        return MP_STATUS_NO_RESOURCES;
    }

    return MP_STATUS_SUCCESS;
}

/*
 * A short reset tells a high-speed device from the others, which go to their companion controller. The port is disabled
 * again, and stays so until the hub driver resets it.
 */
static
MPSTATUS
NTAPI
EHCI_RH_ChirpRootPort(
    _In_ PVOID MiniportExtension,
    _In_ USHORT Port)
{
    const ULONG Needed = EHCI_PORT_CONNECTED | EHCI_PORT_POWER;
    PEHCI_EXTENSION Extension = MiniportExtension;
    ULONG Value;

    if (!Port || Port > Extension->NumberOfPorts)
        return MP_STATUS_FAILURE;

    if (Extension->HasIntegratedTt || ((Extension->PortsInReset | Extension->PortsChirped) & EHCI_PORT_BIT(Port)))
        return MP_STATUS_SUCCESS;

    Value = READ_REGISTER_ULONG(EHCI_GetPortRegister(Extension, Port));
    if (Value == MAXULONG)
        return MP_STATUS_HW_ERROR;

    if ((Value & (Needed | EHCI_PORT_ENABLED | EHCI_PORT_COMPANION)) != Needed)
        return MP_STATUS_SUCCESS;

    if (EHCI_IsLowSpeedPort(Extension, Value))
    {
        EHCI_GivePortToCompanion(Extension, Port);
        return MP_STATUS_SUCCESS;
    }

    EHCI_BeginPortReset(Extension, Port);
    EHCI_Port.UsbPortWait(Extension, EHCI_PORT_CHIRP_TIME);

    Value = EHCI_EndPortReset(Extension, Port);
    if ((Value & EHCI_PORT_RESET) || !(Value & EHCI_PORT_CONNECTED))
        return MP_STATUS_FAILURE;

    if (!(Value & EHCI_PORT_ENABLED))
    {
        EHCI_GivePortToCompanion(Extension, Port);
        return MP_STATUS_SUCCESS;
    }

    EHCI_Port.UsbPortWait(Extension, EHCI_PORT_CHIRP_TIME);
    InterlockedOr(&Extension->PortsChirped, EHCI_PORT_BIT(Port));
    EHCI_ChangePort(Extension, Port, EHCI_PORT_ENABLED, 0);

    return MP_STATUS_SUCCESS;
}

static
MPSTATUS
NTAPI
EHCI_RH_SetFeaturePortPower(
    _In_ PVOID MiniportExtension,
    _In_ USHORT Port)
{
    EHCI_ChangePort(MiniportExtension, Port, 0, EHCI_PORT_POWER);
    return MP_STATUS_SUCCESS;
}

VOID
EHCI_RH_ChirpAllPorts(
    _Inout_ PEHCI_EXTENSION Extension)
{
    USHORT Port;

    for (Port = 1; Port <= Extension->NumberOfPorts; Port++)
        EHCI_RH_SetFeaturePortPower(Extension, Port);

    EHCI_Port.UsbPortWait(Extension, EHCI_PORT_POWER_ON_TIME);

    for (Port = 1; Port <= Extension->NumberOfPorts; Port++)
        EHCI_RH_ChirpRootPort(Extension, Port);
}

static
MPSTATUS
NTAPI
EHCI_RH_ClearFeaturePortPower(
    _In_ PVOID MiniportExtension,
    _In_ USHORT Port)
{
    EHCI_ChangePort(MiniportExtension, Port, EHCI_PORT_POWER, 0);
    return MP_STATUS_SUCCESS;
}

/* USB 2.0, 11.24.2.13: no hub enables a port on request, only a reset does */
static
MPSTATUS
NTAPI
EHCI_RH_SetFeaturePortEnable(
    _In_ PVOID MiniportExtension,
    _In_ USHORT Port)
{
    UNREFERENCED_PARAMETER(MiniportExtension);
    UNREFERENCED_PARAMETER(Port);

    return MP_STATUS_SUCCESS;
}

static
MPSTATUS
NTAPI
EHCI_RH_ClearFeaturePortEnable(
    _In_ PVOID MiniportExtension,
    _In_ USHORT Port)
{
    EHCI_ChangePort(MiniportExtension, Port, EHCI_PORT_ENABLED, 0);
    return MP_STATUS_SUCCESS;
}

/* The port is suspended at the end of the current microframe */
static
MPSTATUS
NTAPI
EHCI_RH_SetFeaturePortSuspend(
    _In_ PVOID MiniportExtension,
    _In_ USHORT Port)
{
    PEHCI_EXTENSION Extension = MiniportExtension;

    EHCI_ChangePort(Extension, Port, 0, EHCI_PORT_SUSPENDED);
    KeStallExecutionProcessor(125);
    InterlockedOr(&Extension->PortsSuspended, EHCI_PORT_BIT(Port));

    return MP_STATUS_SUCCESS;
}

static
VOID
NTAPI
EHCI_FinishPortResume(
    _In_ PVOID MiniportExtension,
    _In_ PVOID Context)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    USHORT Port = *(PUSHORT)Context;

    EHCI_ChangePort(Extension, Port, EHCI_PORT_RESUME | EHCI_PORT_SUSPENDED, 0);

    InterlockedAnd(&Extension->PortsInResume, ~EHCI_PORT_BIT(Port));
    InterlockedAnd(&Extension->PortsSuspended, ~EHCI_PORT_BIT(Port));
    InterlockedOr(&Extension->SuspendChanges, EHCI_PORT_BIT(Port));
    EHCI_Port.UsbPortInvalidateRootHub(Extension);
}

/* The resume signal is on the port already, this is for its end */
static
BOOLEAN
EHCI_TimePortResume(
    _Inout_ PEHCI_EXTENSION Extension,
    _In_ USHORT Port)
{
    if (InterlockedOr(&Extension->PortsInResume, EHCI_PORT_BIT(Port)) & EHCI_PORT_BIT(Port))
        return TRUE;

    if (EHCI_CallLater(Extension, Port, EHCI_PORT_RESUME_TIME, EHCI_FinishPortResume))
        return TRUE;

    InterlockedAnd(&Extension->PortsInResume, ~EHCI_PORT_BIT(Port));
    return FALSE;
}

static
MPSTATUS
NTAPI
EHCI_RH_ClearFeaturePortSuspend(
    _In_ PVOID MiniportExtension,
    _In_ USHORT Port)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    ULONG Value = READ_REGISTER_ULONG(EHCI_GetPortRegister(Extension, Port));

    if (Value == MAXULONG)
        return MP_STATUS_HW_ERROR;

    /* EHCI 2.3.9: the effect on a port that is not suspended is undefined */
    if (!(Value & EHCI_PORT_SUSPENDED))
        return MP_STATUS_SUCCESS;

    EHCI_ChangePort(Extension, Port, 0, EHCI_PORT_RESUME);
    if (EHCI_TimePortResume(Extension, Port))
        return MP_STATUS_SUCCESS;

    EHCI_ChangePort(Extension, Port, EHCI_PORT_RESUME, 0);
    return MP_STATUS_NO_RESOURCES;
}

VOID
EHCI_RH_NoticeResume(
    _Inout_ PEHCI_EXTENSION Extension)
{
    ULONG Value;
    USHORT Port;

    /* EHCI_ResumeController looks after them */
    if (Extension->IsSuspended)
        return;

    for (Port = 1; Port <= Extension->NumberOfPorts; Port++)
    {
        Value = READ_REGISTER_ULONG(EHCI_GetPortRegister(Extension, Port));
        if (Value != MAXULONG && (Value & EHCI_PORT_RESUME))
            EHCI_TimePortResume(Extension, Port);
    }
}

static
MPSTATUS
NTAPI
EHCI_RH_ClearFeaturePortEnableChange(
    _In_ PVOID MiniportExtension,
    _In_ USHORT Port)
{
    EHCI_ChangePort(MiniportExtension, Port, 0, EHCI_PORT_ENABLE_CHANGE);
    return MP_STATUS_SUCCESS;
}

static
MPSTATUS
NTAPI
EHCI_RH_ClearFeaturePortConnectChange(
    _In_ PVOID MiniportExtension,
    _In_ USHORT Port)
{
    PEHCI_EXTENSION Extension = MiniportExtension;

    EHCI_ChangePort(Extension, Port, 0, EHCI_PORT_CONNECT_CHANGE);
    InterlockedAnd(&Extension->ConnectChanges, ~EHCI_PORT_BIT(Port));
    return MP_STATUS_SUCCESS;
}

static
MPSTATUS
NTAPI
EHCI_RH_ClearFeaturePortResetChange(
    _In_ PVOID MiniportExtension,
    _In_ USHORT Port)
{
    PEHCI_EXTENSION Extension = MiniportExtension;

    InterlockedAnd(&Extension->ResetChanges, ~EHCI_PORT_BIT(Port));
    return MP_STATUS_SUCCESS;
}

static
MPSTATUS
NTAPI
EHCI_RH_ClearFeaturePortSuspendChange(
    _In_ PVOID MiniportExtension,
    _In_ USHORT Port)
{
    PEHCI_EXTENSION Extension = MiniportExtension;

    InterlockedAnd(&Extension->SuspendChanges, ~EHCI_PORT_BIT(Port));
    return MP_STATUS_SUCCESS;
}

static
MPSTATUS
NTAPI
EHCI_RH_ClearFeaturePortOvercurrentChange(
    _In_ PVOID MiniportExtension,
    _In_ USHORT Port)
{
    EHCI_ChangePort(MiniportExtension, Port, 0, EHCI_PORT_OVERCURRENT_CHANGE);
    return MP_STATUS_SUCCESS;
}

static
VOID
NTAPI
EHCI_RH_GetRootHubData(
    _In_ PVOID MiniportExtension,
    _Out_ PVOID RootHubData)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    PUSBPORT_ROOT_HUB_DATA Data = RootHubData;

    RtlZeroMemory(&Data->HubCharacteristics, sizeof(Data->HubCharacteristics));
    Data->HubCharacteristics.Usb20HubCharacteristics.PowerControlMode =
        (Extension->Structure & EHCI_HCS_PORT_POWER_CONTROL) != 0;
    Data->NumberOfPorts = Extension->NumberOfPorts;
    Data->PowerOnToPowerGood = 2;
    Data->HubControlCurrent = 0;
}

static
MPSTATUS
NTAPI
EHCI_RH_GetStatus(
    _In_ PVOID MiniportExtension,
    _Out_ PUSHORT Status)
{
    UNREFERENCED_PARAMETER(MiniportExtension);

    *Status = USB_GETSTATUS_SELF_POWERED;
    return MP_STATUS_SUCCESS;
}

static
MPSTATUS
NTAPI
EHCI_RH_GetHubStatus(
    _In_ PVOID MiniportExtension,
    _Out_ PUSB_HUB_STATUS_AND_CHANGE HubStatus)
{
    UNREFERENCED_PARAMETER(MiniportExtension);

    HubStatus->AsUlong32 = 0;
    return MP_STATUS_SUCCESS;
}

static
MPSTATUS
NTAPI
EHCI_RH_GetPortStatus(
    _In_ PVOID MiniportExtension,
    _In_ USHORT Port,
    _Out_ PUSB_PORT_STATUS_AND_CHANGE PortStatus)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    ULONG Value = READ_REGISTER_ULONG(EHCI_GetPortRegister(Extension, Port));
    BOOLEAN IsConnected = (Value & EHCI_PORT_CONNECTED) != 0;
    LONG Bit = EHCI_PORT_BIT(Port);
    USB_20_PORT_STATUS Status;
    USB_20_PORT_CHANGE Change;
    LONG WasConnected;
    ULONG Speed;

    if (Value == MAXULONG)
        return MP_STATUS_HW_ERROR;

    Status.AsUshort16 = 0;
    Status.CurrentConnectStatus = IsConnected;
    Status.PortEnabledDisabled = (Value & EHCI_PORT_ENABLED) != 0;
    Status.Suspend = (Value & EHCI_PORT_SUSPENDED) != 0;
    Status.OverCurrent = (Value & EHCI_PORT_OVERCURRENT) != 0;
    Status.Reset = (Value & EHCI_PORT_RESET) != 0;
    Status.PortPower = (Value & EHCI_PORT_POWER) != 0;
    if (Value & EHCI_PORT_COMPANION)
        Status.Reserved1 = USB20_PORT_STATUS_RESERVED1_OWNED_BY_COMPANION;

    /* Without a translator only a high-speed device gets its port enabled */
    if (Extension->HasIntegratedTt)
    {
        Speed = EHCI_GetTtPortSpeed(Extension, Port, Value);
        Status.LowSpeedDeviceAttached = IsConnected && Speed == EHCI_TDI_PORT_SPEED_LOW;
        Status.HighSpeedDeviceAttached = IsConnected && Speed == EHCI_TDI_PORT_SPEED_HIGH;
    }
    else
    {
        Status.HighSpeedDeviceAttached = IsConnected && (Value & EHCI_PORT_ENABLED);
    }

    /* A device that came or went while nobody looked shows as well */
    WasConnected = IsConnected ? InterlockedOr(&Extension->LastConnected, Bit) :
                                 InterlockedAnd(&Extension->LastConnected, ~Bit);
    if ((Value & EHCI_PORT_CONNECT_CHANGE) || IsConnected != !!(WasConnected & Bit))
        InterlockedOr(&Extension->ConnectChanges, Bit);
    if (IsConnected != !!(WasConnected & Bit))
    {
        DPRINT1("USBEHCI %I64x: port %u device %s\n",
                Extension->RegisterBase.QuadPart, Port, IsConnected ? "arrived" : "removed");
    }

    /* The port has left the suspended state without a request, for example because the device is gone */
    if (!(Value & (EHCI_PORT_SUSPENDED | EHCI_PORT_RESUME)) && (InterlockedAnd(&Extension->PortsSuspended, ~Bit) & Bit))
        InterlockedOr(&Extension->SuspendChanges, Bit);

    Change.AsUshort16 = 0;
    Change.ConnectStatusChange = (Extension->ConnectChanges & Bit) != 0;
    Change.PortEnableDisableChange = (Value & EHCI_PORT_ENABLE_CHANGE) != 0;
    Change.SuspendChange = (Extension->SuspendChanges & Bit) != 0;
    Change.OverCurrentIndicatorChange = (Value & EHCI_PORT_OVERCURRENT_CHANGE) != 0;
    Change.ResetChange = (Extension->ResetChanges & Bit) != 0;

    PortStatus->PortStatus.Usb20PortStatus = Status;
    PortStatus->PortChange.Usb20PortChange = Change;
    return MP_STATUS_SUCCESS;
}

/* The mask counts from the next time that the port driver enables the interrupts, or at once when they are enabled */
static
VOID
EHCI_ApplyPortInterrupt(
    _In_ PEHCI_EXTENSION Extension)
{
    PULONG Register = &Extension->Registers->InterruptEnable;
    ULONG Enabled = READ_REGISTER_ULONG(Register);

    if (Enabled & EHCI_STS_INTERRUPT)
        WRITE_REGISTER_ULONG(Register, Extension->InterruptMask);
}

static
VOID
NTAPI
EHCI_RH_DisableIrq(
    _In_ PVOID MiniportExtension)
{
    PEHCI_EXTENSION Extension = MiniportExtension;

    Extension->InterruptMask &= ~EHCI_STS_PORT_CHANGE;
    EHCI_ApplyPortInterrupt(Extension);
}

static
VOID
NTAPI
EHCI_RH_EnableIrq(
    _In_ PVOID MiniportExtension)
{
    PEHCI_EXTENSION Extension = MiniportExtension;

    Extension->InterruptMask |= EHCI_STS_PORT_CHANGE;
    EHCI_ApplyPortInterrupt(Extension);
}

VOID
EHCI_RegisterRootHub(
    _Out_ PUSBPORT_REGISTRATION_PACKET Packet)
{
    Packet->RH_GetRootHubData = EHCI_RH_GetRootHubData;
    Packet->RH_GetStatus = EHCI_RH_GetStatus;
    Packet->RH_GetPortStatus = EHCI_RH_GetPortStatus;
    Packet->RH_GetHubStatus = EHCI_RH_GetHubStatus;
    Packet->RH_SetFeaturePortReset = EHCI_RH_SetFeaturePortReset;
    Packet->RH_SetFeaturePortPower = EHCI_RH_SetFeaturePortPower;
    Packet->RH_SetFeaturePortEnable = EHCI_RH_SetFeaturePortEnable;
    Packet->RH_SetFeaturePortSuspend = EHCI_RH_SetFeaturePortSuspend;
    Packet->RH_ClearFeaturePortEnable = EHCI_RH_ClearFeaturePortEnable;
    Packet->RH_ClearFeaturePortPower = EHCI_RH_ClearFeaturePortPower;
    Packet->RH_ClearFeaturePortSuspend = EHCI_RH_ClearFeaturePortSuspend;
    Packet->RH_ClearFeaturePortEnableChange = EHCI_RH_ClearFeaturePortEnableChange;
    Packet->RH_ClearFeaturePortConnectChange = EHCI_RH_ClearFeaturePortConnectChange;
    Packet->RH_ClearFeaturePortResetChange = EHCI_RH_ClearFeaturePortResetChange;
    Packet->RH_ClearFeaturePortSuspendChange = EHCI_RH_ClearFeaturePortSuspendChange;
    Packet->RH_ClearFeaturePortOvercurrentChange = EHCI_RH_ClearFeaturePortOvercurrentChange;
    Packet->RH_DisableIrq = EHCI_RH_DisableIrq;
    Packet->RH_EnableIrq = EHCI_RH_EnableIrq;
    Packet->RH_ChirpRootPort = EHCI_RH_ChirpRootPort;
}
