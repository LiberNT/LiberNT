/*
 * PROJECT:     LiberNT driver for USB 2.0 host controllers
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ports of the root hub, and who of the controllers has them
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "ehci.h"

/* In milliseconds: USB 2.0, 7.1.7.5 and 7.1.7.7, and the time that a device has afterwards */
#define RESET_TIME 52
#define RESET_RECOVERY_TIME 50
#define CHIRP_RECOVERY_TIME 12
#define HAND_OVER_TIME 1
#define RESUME_TIME 25
#define RESUME_RECOVERY_TIME 10
#define WAKE_UP_TIME 20

/* In units of 2 ms, as the descriptor of a hub has it */
#define POWER_GOOD_TIME 2

/* In microframes. EHCI 2.3.9: the end of a reset can take 2 ms */
#define RESET_END_TIME 16

/* Written as 1 these are cleared */
#define PORT_CHANGES (PORTSC_CSC | PORTSC_PEDC | PORTSC_OCC)

/* What a timer was started for. With EhciPortQuiet it is a device that has woken up */
typedef struct _PORT_NOTE
{
    EHCI_PHASE Phase;
    USHORT Number;
} PORT_NOTE, *PPORT_NOTE;

static ASYNC_TIMER_CALLBACK OnPortTime;

static PEHCI_PORT FindPort(PEHCI_HOST Host, USHORT Number)
{
    return Number && Number <= Host->PortCount ? &Host->Ports[Number] : NULL;
}

static VOID ChangePort(PEHCI_HOST Host, ULONG Number, ULONG Clear, ULONG Set)
{
    const ULONG Value = EhciRead(Host, PORTSC(Number));

    if (Value != MAXULONG)
        EhciWrite(Host, PORTSC(Number), (Value & ~(PORT_CHANGES | Clear)) | Set);
}

/* For a request of the hub driver that is only a matter of the register */
static MPSTATUS ChangeForHub(PEHCI_HOST Host, USHORT Number, ULONG Clear, ULONG Set)
{
    if (!FindPort(Host, Number))
        return MP_STATUS_FAILURE;
    ChangePort(Host, Number, Clear, Set);
    return MP_STATUS_SUCCESS;
}

/* EHCI 2.2.3 and 2.2.5: the ports of a companion count in the order of ours */
VOID EhciMakePorts(PEHCI_HOST Host, ULONG Structure, ULONGLONG Route)
{
    const ULONG Companions = Host->HasTranslator ? 0 : HCSPARAMS_N_CC(Structure), Each = HCSPARAMS_N_PCC(Structure);
    USHORT Used[16] = { 0 };
    ULONG Number, Companion;

    Host->PortCount = HCSPARAMS_N_PORTS(Structure);
    Host->HasPortPower = (Structure & HCSPARAMS_PPC) != 0;
    Host->DebugPort = HCSPARAMS_DEBUG_N(Structure);
    for (Number = 1; Number <= Host->PortCount; Number++, Route >>= 4)
    {
        if (Structure & HCSPARAMS_PRR)
            Companion = (ULONG)(Route & 15);
        else
            Companion = Each ? (Number - 1) / Each : Companions;
        if (Companion >= Companions)
            continue;
        Host->Ports[Number].Companion.CompanionIndex = (USHORT)(Companion + 1);
        Host->Ports[Number].Companion.CompanionPortNumber = ++Used[Companion];
    }
}

static BOOLEAN StartPhase(PEHCI_HOST Host, USHORT Number, EHCI_PHASE Phase, ULONG Milliseconds)
{
    PORT_NOTE Note;

    RtlZeroMemory(&Note, sizeof(Note));
    Note.Phase = Phase;
    Note.Number = Number;
    if (EhciPacket.UsbPortRequestAsyncCallback(Host, Milliseconds, &Note, sizeof(Note), OnPortTime))
        return FALSE;
    Host->Ports[Number].Phase = Phase;
    return TRUE;
}

/* A device that nobody has enabled can only be one for the companion */
static BOOLEAN IsSlowDevice(PEHCI_PORT Port, ULONG Value)
{
    return Port->Companion.CompanionIndex && (Value & (PORTSC_CCS | PORTSC_PED | PORTSC_PR | PORTSC_PO)) == PORTSC_CCS;
}

/* A device that the hub driver has not heard of yet stays, or its arrival would be lost */
static BOOLEAN IsNews(PEHCI_PORT Port, ULONG Value)
{
    return (Value & PORTSC_CSC) || !Port->IsDeviceKnown;
}

static VOID EndReset(PEHCI_HOST Host, USHORT Number)
{
    PEHCI_PORT Port = &Host->Ports[Number];
    const ULONG Value = EhciRead(Host, PORTSC(Number));

    if (IsSlowDevice(Port, Value) && !IsNews(Port, Value))
        ChangePort(Host, Number, 0, PORTSC_PO);
    Port->Phase = EhciPortQuiet;
    Port->HasEndedReset = TRUE;
    EhciPacket.UsbPortInvalidateRootHub(Host);
}

static VOID EndResume(PEHCI_HOST Host, USHORT Number)
{
    PEHCI_PORT Port = &Host->Ports[Number];

    Port->Phase = EhciPortQuiet;
    Port->IsSuspended = FALSE;
    Port->HasEndedSuspend = TRUE;
    EhciPacket.UsbPortInvalidateRootHub(Host);
}

static BOOLEAN IsResuming(PEHCI_HOST Host, ULONG Number)
{
    const ULONG Value = EhciRead(Host, PORTSC(Number));

    return Value != MAXULONG && (Value & PORTSC_FPR);
}

static VOID EndResumeSignal(PEHCI_HOST Host, USHORT Number)
{
    ChangePort(Host, Number, PORTSC_FPR, 0);
    if (!StartPhase(Host, Number, EhciPortAfterResume, RESUME_RECOVERY_TIME))
        EndResume(Host, Number);
}

static VOID EndResetSignal(PEHCI_HOST Host, USHORT Number)
{
    ChangePort(Host, Number, PORTSC_PR, 0);
    if (StartPhase(Host, Number, EhciPortAfterReset, RESET_RECOVERY_TIME))
        return;
    EhciAwait(Host, PORTSC(Number), PORTSC_PR, 0, RESET_END_TIME);
    EndReset(Host, Number);
}

static VOID NTAPI OnPortTime(PVOID Extension, PVOID Context)
{
    PEHCI_HOST Host = Extension;
    const PORT_NOTE *Note = Context;
    const USHORT Number = Note->Number;

    /* The phase can have ended in another way, and the sleep ends all of them */
    if (!Host->IsRunning || Host->IsAsleep || Host->Ports[Number].Phase != Note->Phase)
        return;

    switch (Note->Phase)
    {
        case EhciPortQuiet:
            if (IsResuming(Host, Number) && !StartPhase(Host, Number, EhciPortInResume, RESUME_TIME))
                EndResumeSignal(Host, Number);
            break;
        case EhciPortInReset:
            EndResetSignal(Host, Number);
            break;
        case EhciPortAfterReset:
            EndReset(Host, Number);
            break;
        case EhciPortInResume:
            EndResumeSignal(Host, Number);
            break;
        case EhciPortAfterResume:
            EndResume(Host, Number);
            break;
    }
}

/* EHCI 4.3.1: a device has begun with its resume, and the host has to end it */
VOID EhciNoticeWakeUp(PEHCI_HOST Host)
{
    PORT_NOTE Note;
    USHORT Number;

    RtlZeroMemory(&Note, sizeof(Note));
    Note.Phase = EhciPortQuiet;
    for (Number = 1; Number <= Host->PortCount; Number++)
    {
        if (!IsResuming(Host, Number))
            continue;
        Note.Number = Number;
        EhciPacket.UsbPortRequestAsyncCallback(Host, 0, &Note, sizeof(Note), OnPortTime);
    }
}

BOOLEAN EhciHasPortWoken(PEHCI_HOST Host)
{
    ULONG Number, Value;

    for (Number = 1; Number <= Host->PortCount; Number++)
    {
        Value = EhciRead(Host, PORTSC(Number));
        if (Value != MAXULONG && (Value & (PORTSC_CSC | PORTSC_FPR)))
            return TRUE;
    }
    return FALSE;
}

VOID EhciPowerPorts(PEHCI_HOST Host)
{
    ULONG Number;

    for (Number = 1; Number <= Host->PortCount; Number++)
        ChangePort(Host, Number, 0, PORTSC_PP);
}

/* EHCI 4.2.2: the reset shows who is a high speed device. The others go to their companion before anybody asks for them */
MPSTATUS EhciSortPorts(PEHCI_HOST Host, ULONG Ports, ULONG PowerTime)
{
    MPSTATUS Status = MP_STATUS_SUCCESS;
    ULONG Number, Value, InReset = 0;

    if (Host->HasTranslator)
        return MP_STATUS_SUCCESS;
    if (PowerTime)
        EhciPacket.UsbPortWait(Host, PowerTime);

    for (Number = 1; Number <= Host->PortCount; Number++)
    {
        PEHCI_PORT Port = &Host->Ports[Number];

        Value = EhciRead(Host, PORTSC(Number));
        if (!(Ports & (1u << Number)) || Port->IsSorted || Port->Phase != EhciPortQuiet || !IsSlowDevice(Port, Value))
            continue;
        if (PORTSC_LS(Value) == PORTSC_LS_K)
        {
            ChangePort(Host, Number, 0, PORTSC_PO);
            continue;
        }
        ChangePort(Host, Number, PORTSC_PED, PORTSC_PR);
        InReset |= 1u << Number;
    }
    if (!InReset)
        return MP_STATUS_SUCCESS;

    EhciPacket.UsbPortWait(Host, RESET_TIME);
    for (Number = 1; Number <= Host->PortCount; Number++)
    {
        if (InReset & (1u << Number))
            ChangePort(Host, Number, PORTSC_PR, 0);
    }
    EhciPacket.UsbPortWait(Host, CHIRP_RECOVERY_TIME);

    for (Number = 1; Number <= Host->PortCount; Number++)
    {
        if (!(InReset & (1u << Number)))
            continue;
        Value = EhciRead(Host, PORTSC(Number));
        if (!(Value & PORTSC_CCS) || (Value & PORTSC_PR))
        {
            Status = MP_STATUS_FAILURE;
            continue;
        }
        Host->Ports[Number].IsSorted = (Value & PORTSC_PED) != 0;
        if (Value & PORTSC_PED)
            ChangePort(Host, Number, PORTSC_PED, 0);
        else
            ChangePort(Host, Number, 0, PORTSC_PO);
    }
    return Status;
}

/* EHCI 4.3: a device that nobody has suspended would stand on a bus without frames */
VOID EhciHoldPorts(PEHCI_HOST Host)
{
    ULONG Number, Value;

    for (Number = 1; Number <= Host->PortCount; Number++)
    {
        PEHCI_PORT Port = &Host->Ports[Number];

        Value = EhciRead(Host, PORTSC(Number));
        Port->WasAway = (Value & PORTSC_PO) != 0;
        Port->IsHeld = (Value & (PORTSC_PED | PORTSC_SUSPEND | PORTSC_PO)) == PORTSC_PED;
        if (Port->IsHeld)
            ChangePort(Host, Number, 0, PORTSC_SUSPEND);
    }
    KeStallExecutionProcessor(250);
}

BOOLEAN EhciHavePortsKeptPower(PEHCI_HOST Host)
{
    ULONG Number, Value;

    for (Number = 1; Number <= Host->PortCount; Number++)
    {
        Value = EhciRead(Host, PORTSC(Number));
        if (Value == MAXULONG || !(Value & PORTSC_PP) || (Value & PORTSC_OCC))
            return FALSE;
        if ((Value & PORTSC_PO) && !Host->Ports[Number].WasAway)
            return FALSE;
    }
    return TRUE;
}

/* The ports that were held go on, and so do those whose device has woken up. What was under way before the sleep ends here */
VOID EhciReleasePorts(PEHCI_HOST Host)
{
    ULONG Number, Value, Resuming = 0;

    for (Number = 1; Number <= Host->PortCount; Number++)
    {
        PEHCI_PORT Port = &Host->Ports[Number];

        if (Port->Phase == EhciPortInReset || Port->Phase == EhciPortAfterReset)
        {
            ChangePort(Host, Number, PORTSC_PR, 0);
            Port->HasEndedReset = TRUE;
        }
        Port->Phase = EhciPortQuiet;

        Value = EhciRead(Host, PORTSC(Number));
        if (!(Value & PORTSC_SUSPEND) || (!Port->IsHeld && !(Value & PORTSC_FPR)))
            continue;
        ChangePort(Host, Number, 0, PORTSC_FPR);
        Resuming |= 1u << Number;
    }

    if (Resuming)
        EhciPacket.UsbPortWait(Host, WAKE_UP_TIME);
    for (Number = 1; Number <= Host->PortCount; Number++)
    {
        PEHCI_PORT Port = &Host->Ports[Number];

        if (Resuming & (1u << Number))
        {
            ChangePort(Host, Number, PORTSC_FPR, 0);
            Port->HasEndedSuspend = Port->HasEndedSuspend || !Port->IsHeld;
            Port->IsSuspended = FALSE;
        }
        Port->IsHeld = FALSE;
    }
    if (Resuming)
        EhciPacket.UsbPortWait(Host, RESUME_RECOVERY_TIME);
}

VOID NTAPI EhciGetRootHubData(PVOID Extension, PVOID Data)
{
    PEHCI_HOST Host = Extension;
    PUSBPORT_ROOT_HUB_DATA Hub = Data;

    RtlZeroMemory(Hub, sizeof(*Hub));
    Hub->NumberOfPorts = Host->PortCount;
    Hub->HubCharacteristics.Usb20HubCharacteristics.PowerControlMode = Host->HasPortPower;
    Hub->PowerOnToPowerGood = POWER_GOOD_TIME;
}

MPSTATUS NTAPI EhciGetStatus(PVOID Extension, PUSHORT Status)
{
    UNREFERENCED_PARAMETER(Extension);

    *Status = USB_GETSTATUS_SELF_POWERED;
    return MP_STATUS_SUCCESS;
}

MPSTATUS NTAPI EhciGetHubStatus(PVOID Extension, PUSB_HUB_STATUS_AND_CHANGE Status)
{
    UNREFERENCED_PARAMETER(Extension);

    RtlZeroMemory(Status, sizeof(*Status));
    return MP_STATUS_SUCCESS;
}

/* Without a translator only a high speed device is ever enabled */
static USHORT SpeedOfDevice(PEHCI_HOST Host, ULONG Number, ULONG Value)
{
    ULONG Speed;

    if (!(Value & PORTSC_CCS))
        return 0;
    if (!Host->HasTranslator)
        return Value & PORTSC_PED ? USB_PORT_STATUS_HIGH_SPEED : 0;
    Speed = EHCI_TdiPortSpeed(Host->HasHostPc, Value, Host->HasHostPc ? EhciRead(Host, EHCI_TDI_LPM_HOSTPC + 4 * (Number - 1)) : 0);
    if (Speed == EHCI_TDI_PORT_SPEED_HIGH)
        return USB_PORT_STATUS_HIGH_SPEED;
    return Speed == EHCI_TDI_PORT_SPEED_LOW ? USB_PORT_STATUS_LOW_SPEED : 0;
}

MPSTATUS NTAPI EhciGetPortStatus(PVOID Extension, USHORT Number, PUSB_PORT_STATUS_AND_CHANGE Status)
{
    static const struct { ULONG Bit; USHORT Status, Change; } Meanings[] =
    {
        { PORTSC_CCS, USB_PORT_STATUS_CONNECT, 0 }, { PORTSC_PED, USB_PORT_STATUS_ENABLE, 0 }, { PORTSC_SUSPEND, USB_PORT_STATUS_SUSPEND, 0 },
        { PORTSC_OCA, USB_PORT_STATUS_OVER_CURRENT, 0 }, { PORTSC_PR, USB_PORT_STATUS_RESET, 0 }, { PORTSC_PP, USB_PORT_STATUS_POWER, 0 },
        { PORTSC_CSC, 0, USB_PORT_STATUS_CONNECT }, { PORTSC_PEDC, 0, USB_PORT_STATUS_ENABLE }, { PORTSC_OCC, 0, USB_PORT_STATUS_OVER_CURRENT }
    };
    PEHCI_HOST Host = Extension;
    PEHCI_PORT Port = FindPort(Host, Number);
    USHORT Now = 0, Changes = 0;
    ULONG Value, i;

    if (!Port)
        return MP_STATUS_FAILURE;
    Value = EhciRead(Host, PORTSC(Number));
    if (Value == MAXULONG)
        return MP_STATUS_HW_ERROR;

    for (i = 0; i < RTL_NUMBER_OF(Meanings); i++)
    {
        if (!(Value & Meanings[i].Bit))
            continue;
        Now |= Meanings[i].Status;
        Changes |= Meanings[i].Change;
    }
    Now |= SpeedOfDevice(Host, Number, Value);

    /* The device needs some time after the signal, and the hub driver does not begin with it before the end */
    if (Port->Phase == EhciPortInReset || Port->Phase == EhciPortAfterReset)
        Now = (Now & ~(USB_PORT_STATUS_ENABLE | USB_PORT_STATUS_HIGH_SPEED)) | USB_PORT_STATUS_RESET;

    /* A loss of power takes the bit for the change with it */
    Port->IsDeviceReported = (Value & PORTSC_CCS) != 0;
    if (Port->IsDeviceReported != Port->IsDeviceKnown)
        Changes |= USB_PORT_STATUS_CONNECT;
    if (Port->IsSuspended && Port->Phase == EhciPortQuiet && !(Value & PORTSC_SUSPEND))
    {
        Port->IsSuspended = FALSE;
        Port->HasEndedSuspend = TRUE;
    }
    if (Port->HasEndedSuspend)
        Changes |= USB_PORT_STATUS_SUSPEND;
    if (Port->HasEndedReset)
        Changes |= USB_PORT_STATUS_RESET;

    Status->PortStatus.AsUshort16 = Now;
    Status->PortChange.AsUshort16 = Changes;
    if (Value & PORTSC_PO)
        Status->PortStatus.Usb20PortStatus.Reserved1 = USB20_PORT_STATUS_RESERVED1_OWNED_BY_COMPANION;
    return MP_STATUS_SUCCESS;
}

MPSTATUS NTAPI EhciResetPort(PVOID Extension, USHORT Number)
{
    PEHCI_HOST Host = Extension;
    PEHCI_PORT Port = FindPort(Host, Number);
    ULONG Value;

    if (!Port)
        return MP_STATUS_FAILURE;
    if (Port->Phase == EhciPortInReset || Port->Phase == EhciPortAfterReset)
        return MP_STATUS_SUCCESS;
    Value = EhciRead(Host, PORTSC(Number));
    if (Value == MAXULONG)
        return MP_STATUS_HW_ERROR;

    /* EHCI 4.2.2: the lines of a low speed device tell it without a reset. In a resume they look the same */
    if (IsSlowDevice(Port, Value) && !IsNews(Port, Value) && PORTSC_LS(Value) == PORTSC_LS_K && !(Value & (PORTSC_SUSPEND | PORTSC_FPR)))
    {
        ChangePort(Host, Number, 0, PORTSC_PO);
        Value |= PORTSC_PO;
    }

    /* The port at the companion is not ours, but the hub driver waits for an end */
    if (Value & PORTSC_PO)
    {
        if (!StartPhase(Host, Number, EhciPortAfterReset, HAND_OVER_TIME))
            return MP_STATUS_NO_RESOURCES;
        Port->HasEndedReset = FALSE;
        return MP_STATUS_SUCCESS;
    }

    if (!StartPhase(Host, Number, EhciPortInReset, RESET_TIME))
        return MP_STATUS_NO_RESOURCES;
    Port->HasEndedReset = FALSE;
    Port->IsSuspended = FALSE;
    ChangePort(Host, Number, PORTSC_PED | PORTSC_SUSPEND | PORTSC_FPR, PORTSC_PR);
    return MP_STATUS_SUCCESS;
}

MPSTATUS NTAPI EhciSuspendPort(PVOID Extension, USHORT Number)
{
    PEHCI_HOST Host = Extension;
    PEHCI_PORT Port = FindPort(Host, Number);
    ULONG Value;

    if (!Port || Port->Phase != EhciPortQuiet)
        return MP_STATUS_FAILURE;
    Value = EhciRead(Host, PORTSC(Number));
    if (Value == MAXULONG)
        return MP_STATUS_HW_ERROR;
    if (!(Value & PORTSC_PED) || (Value & PORTSC_SUSPEND))
        return MP_STATUS_SUCCESS;

    /* EHCI 4.3.1: the microframe comes to its end first */
    ChangePort(Host, Number, 0, PORTSC_SUSPEND);
    Port->IsSuspended = TRUE;
    KeStallExecutionProcessor(EHCI_MICROFRAME);
    return MP_STATUS_SUCCESS;
}

MPSTATUS NTAPI EhciResumePort(PVOID Extension, USHORT Number)
{
    PEHCI_HOST Host = Extension;
    PEHCI_PORT Port = FindPort(Host, Number);
    ULONG Value;

    if (!Port)
        return MP_STATUS_FAILURE;
    if (Port->Phase == EhciPortInResume || Port->Phase == EhciPortAfterResume)
        return MP_STATUS_SUCCESS;
    Value = EhciRead(Host, PORTSC(Number));
    if (Value == MAXULONG)
        return MP_STATUS_HW_ERROR;
    if (!(Value & PORTSC_SUSPEND))
        return MP_STATUS_SUCCESS;

    if (!StartPhase(Host, Number, EhciPortInResume, RESUME_TIME))
        return MP_STATUS_NO_RESOURCES;
    ChangePort(Host, Number, 0, PORTSC_FPR);
    return MP_STATUS_SUCCESS;
}

MPSTATUS NTAPI EhciPowerPort(PVOID Extension, USHORT Number)
{
    return ChangeForHub(Extension, Number, 0, PORTSC_PP);
}

MPSTATUS NTAPI EhciUnpowerPort(PVOID Extension, USHORT Number)
{
    return ChangeForHub(Extension, Number, PORTSC_PP, 0);
}

/* EHCI 2.3.9: only a reset enables a port */
MPSTATUS NTAPI EhciEnablePort(PVOID Extension, USHORT Number)
{
    return FindPort(Extension, Number) ? MP_STATUS_SUCCESS : MP_STATUS_FAILURE;
}

MPSTATUS NTAPI EhciDisablePort(PVOID Extension, USHORT Number)
{
    return ChangeForHub(Extension, Number, PORTSC_PED, 0);
}

MPSTATUS NTAPI EhciClearEnableChange(PVOID Extension, USHORT Number)
{
    return ChangeForHub(Extension, Number, 0, PORTSC_PEDC);
}

/* Port 0 is the hub, which has no over-current state of its own */
MPSTATUS NTAPI EhciClearOvercurrentChange(PVOID Extension, USHORT Number)
{
    return Number ? ChangeForHub(Extension, Number, 0, PORTSC_OCC) : MP_STATUS_SUCCESS;
}

/* What counts is the state that the hub driver has read. It can have changed once more since then */
MPSTATUS NTAPI EhciClearConnectChange(PVOID Extension, USHORT Number)
{
    PEHCI_PORT Port = FindPort(Extension, Number);

    if (!Port)
        return MP_STATUS_FAILURE;
    Port->IsDeviceKnown = Port->IsDeviceReported;
    Port->IsSorted = FALSE;
    return ChangeForHub(Extension, Number, 0, PORTSC_CSC);
}

MPSTATUS NTAPI EhciClearResetChange(PVOID Extension, USHORT Number)
{
    PEHCI_PORT Port = FindPort(Extension, Number);

    if (!Port)
        return MP_STATUS_FAILURE;
    Port->HasEndedReset = FALSE;
    return MP_STATUS_SUCCESS;
}

MPSTATUS NTAPI EhciClearSuspendChange(PVOID Extension, USHORT Number)
{
    PEHCI_PORT Port = FindPort(Extension, Number);

    if (!Port)
        return MP_STATUS_FAILURE;
    Port->HasEndedSuspend = FALSE;
    return MP_STATUS_SUCCESS;
}

MPSTATUS NTAPI EhciChirpPort(PVOID Extension, USHORT Number)
{
    return FindPort(Extension, Number) ? EhciSortPorts(Extension, 1u << Number, 0) : MP_STATUS_FAILURE;
}

/* Another driver had the controller, and its ports are wherever that one has left them */
VOID NTAPI EhciTakePortControl(PVOID Extension)
{
    PEHCI_HOST Host = Extension;
    ULONG Number;

    EhciWrite(Host, CONFIGFLAG, CONFIGFLAG_CF);
    for (Number = 1; Number <= Host->PortCount; Number++)
        ChangePort(Host, Number, PORTSC_PO, PORTSC_PP);
}

BOOLEAN NTAPI EhciQueryCompanionPortInfo(PVOID Extension, USHORT Number, PUSBPORT_COMPANION_PORT_INFO Info)
{
    PEHCI_PORT Port = FindPort(Extension, Number);

    if (!Port || !Port->Companion.CompanionIndex)
        return FALSE;
    *Info = Port->Companion;
    return TRUE;
}

BOOLEAN NTAPI EhciQueryPortAttributes(PVOID Extension, USHORT Number, PULONG Attributes)
{
    PEHCI_HOST Host = Extension;

    if (!FindPort(Host, Number))
        return FALSE;
    *Attributes = Number == Host->DebugPort ? USB_PORTATTR_DEBUG_CAPABLE : 0;
    return TRUE;
}
