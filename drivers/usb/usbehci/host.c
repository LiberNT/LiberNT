/*
 * PROJECT:     LiberNT driver for USB 2.0 host controllers
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The controller as a whole: start, stop, sleep and recovery
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "ehci.h"

/* In microframes. EHCI 2.3.1 gives 16 for a halt and no limit for a reset */
#define HALT_TIME 18
#define RESTART_TIME 2000

/* In milliseconds */
#define FIRMWARE_TIME 500
#define FIRMWARE_LOOK 1
#define PORT_POWER_TIME 120

/* A list of capabilities that is longer has a loop */
#define MOST_CAPABILITIES 48
#define FIRST_CAPABILITY 0x40

/* FALSE when it takes longer, and at once when the controller is gone */
BOOLEAN EhciAwait(PEHCI_HOST Host, ULONG Register, ULONG Mask, ULONG Value, ULONG Microframes)
{
    for (;; Microframes--)
    {
        const ULONG Now = EhciRead(Host, Register);

        if (Now == MAXULONG)
            return FALSE;
        if ((Now & Mask) == Value)
            return TRUE;
        if (!Microframes)
            return FALSE;
        KeStallExecutionProcessor(EHCI_MICROFRAME);
    }
}

VOID EhciHalt(PEHCI_HOST Host)
{
    Host->Command = EhciRead(Host, USBCMD) & ~(USBCMD_RS | USBCMD_IAAD);
    EhciWrite(Host, USBCMD, Host->Command);
    EhciAwait(Host, USBSTS, USBSTS_HCHALTED, USBSTS_HCHALTED, HALT_TIME);
    Host->Command &= ~(USBCMD_PSE | USBCMD_ASE);
    EhciWrite(Host, USBCMD, Host->Command);
}

static BOOLEAN ResetRegisters(PEHCI_HOST Host)
{
    EhciWrite(Host, USBINTR, 0);
    EhciHalt(Host);
    if (!(EhciRead(Host, USBSTS) & USBSTS_HCHALTED))
        return FALSE;
    EhciWrite(Host, USBCMD, USBCMD_HCRESET);
    if (!EhciAwait(Host, USBCMD, USBCMD_HCRESET, 0, RESTART_TIME))
        return FALSE;

    if (Host->HasTranslator)
    {
        const ULONG Mode = EHCI_TdiUsbModeOffset(Host->HasHostPc);

        EhciWrite(Host, Mode, EhciRead(Host, Mode) | EHCI_TDI_USBMODE_HOST);
    }
    return TRUE;
}

/* EHCI 4.1. The frame number goes on where it was */
static BOOLEAN Run(PEHCI_HOST Host)
{
    EhciWrite(Host, CTRLDSSEGMENT, 0);
    EhciWrite(Host, PERIODICLISTBASE, Host->FrameListAddress);
    EhciWrite(Host, ASYNCLISTADDR, Host->Ring.Address);
    EhciWrite(Host, FRINDEX, (Host->LastFrame & FRINDEX_FRAMES) * FRINDEX_FRAME);
    Host->Command = (EhciRead(Host, USBCMD) & USBCMD_ASPM) | USBCMD_ITC(1) | USBCMD_RS;
    EhciWrite(Host, USBCMD, Host->Command);
    if (!(EhciRead(Host, CONFIGFLAG) & CONFIGFLAG_CF))
        EhciWrite(Host, CONFIGFLAG, CONFIGFLAG_CF);
    return EhciAwait(Host, USBSTS, USBSTS_HCHALTED, 0, HALT_TIME);
}

/* EHCI 5.1. A firmware that does not answer loses the controller all the same */
static VOID AskFirmware(PEHCI_HOST Host, ULONG Register)
{
    const ULONGLONG Due = KeQueryInterruptTime() + EHCI_MS(FIRMWARE_TIME);
    UCHAR Owned = 1, Free = 0;
    ULONG Support, Clear = USBLEGCTLSTS_CLEAR;

    EhciPacket.UsbPortReadWriteConfigSpace(Host, FALSE, &Owned, Register + USBLEGSUP_OS_OWNED_BYTE, sizeof(Owned));
    for (;;)
    {
        if (EhciPacket.UsbPortReadWriteConfigSpace(Host, TRUE, &Support, Register, sizeof(Support)) != MP_STATUS_SUCCESS)
            return;
        if (!(Support & USBLEGSUP_BIOS_OWNED))
            break;
        if (KeQueryInterruptTime() >= Due)
        {
            EhciPacket.UsbPortReadWriteConfigSpace(Host, FALSE, &Free, Register + USBLEGSUP_BIOS_OWNED_BYTE, sizeof(Free));
            break;
        }
        EhciPacket.UsbPortWait(Host, FIRMWARE_LOOK);
    }

    if (Register + USBLEGCTLSTS < sizeof(PCI_COMMON_CONFIG))
        EhciPacket.UsbPortReadWriteConfigSpace(Host, FALSE, &Clear, Register + USBLEGCTLSTS, sizeof(Clear));
}

static VOID TakeFromFirmware(PEHCI_HOST Host, ULONG Register)
{
    ULONG Capability, i;

    for (i = 0; i < MOST_CAPABILITIES && Register >= FIRST_CAPABILITY && !(Register % sizeof(ULONG)); i++)
    {
        if (EhciPacket.UsbPortReadWriteConfigSpace(Host, TRUE, &Capability, Register, sizeof(Capability)) != MP_STATUS_SUCCESS)
            return;
        if (CAPABILITY_ID(Capability) == USBLEGSUP_ID && (Capability & USBLEGSUP_BIOS_OWNED))
            AskFirmware(Host, Register);
        Register = CAPABILITY_NEXT(Capability);
    }
}

/* With 0 in the registry a schedule stays on, whether it has work or not */
static ULONG ReadIdleSetting(PEHCI_HOST Host, PCWSTR Name, SIZE_T Size, ULONG Schedule)
{
    ULONG IsIdleAllowed;

    if (EhciPacket.UsbPortGetMiniportRegistryKeyValue(Host, TRUE, Name, Size, &IsIdleAllowed, sizeof(IsIdleAllowed)) != MP_STATUS_SUCCESS)
        return 0;
    return IsIdleAllowed ? 0 : Schedule;
}

MPSTATUS NTAPI EhciStartController(PVOID Extension, PUSBPORT_RESOURCES Resources)
{
    static const WCHAR AsyncIdle[] = L"EnHcAsyncIdle", PeriodicIdle[] = L"EnHcPeriodicIdle";
    PUCHAR Base = Resources->ResourceBase;
    PEHCI_HOST Host = Extension;
    PEHCI_MEMORY Memory;
    ULONG Structure, Abilities;
    ULONGLONG Route = 0;

    if (!(Resources->ResourcesTypes & USBPORT_RESOURCES_MEMORY) || !(Resources->ResourcesTypes & USBPORT_RESOURCES_INTERRUPT))
        return MP_STATUS_NO_RESOURCES;

    RtlZeroMemory(Host, sizeof(*Host));
    Structure = READ_REGISTER_ULONG((volatile ULONG *)(Base + HCSPARAMS));
    Abilities = READ_REGISTER_ULONG((volatile ULONG *)(Base + HCCPARAMS));
    if (Structure == MAXULONG || !HCSPARAMS_N_PORTS(Structure))
        return MP_STATUS_HW_ERROR;
    if (Structure & HCSPARAMS_PRR)
    {
        Route = READ_REGISTER_ULONG((volatile ULONG *)(Base + HCSP_PORTROUTE));
        Route |= (ULONGLONG)READ_REGISTER_ULONG((volatile ULONG *)(Base + HCSP_PORTROUTE + sizeof(ULONG))) << 32;
    }

    Host->Registers = Base + READ_REGISTER_UCHAR(Base + CAPLENGTH);
    Host->HasTranslator = (Resources->Reserved & USBPORT_RES_INTEGRATED_TT) != 0;
    Host->HasHostPc = Host->HasTranslator && EHCI_TdiHasHostPc(Abilities);
    Host->NeverOff = ReadIdleSetting(Host, AsyncIdle, sizeof(AsyncIdle), USBCMD_ASE) |
                     ReadIdleSetting(Host, PeriodicIdle, sizeof(PeriodicIdle), USBCMD_PSE);
    Host->Needed = Host->NeverOff;
    EhciMakePorts(Host, Structure, Route);

    TakeFromFirmware(Host, HCCPARAMS_EECP(Abilities));
    if (!ResetRegisters(Host))
        return MP_STATUS_HW_ERROR;

    Memory = (PEHCI_MEMORY)Resources->StartVA;
    EhciMakeRing(Host, &Memory->Ring, (ULONG)Resources->StartPA);
    Host->FrameList = Memory->Frames;
    Host->FrameListAddress = Host->Ring.Address + EHCI_PAGE;
    EhciMakeFrames(Host);
    if (!Run(Host))
    {
        EhciHalt(Host);
        return MP_STATUS_HW_ERROR;
    }

    Host->IsRunning = TRUE;
    EhciServeSchedules(Host);

    /* A port that does not answer the chirp is no reason to go without the others */
    if (Resources->IsChirpHandled)
    {
        EhciPowerPorts(Host);
        EhciSortPorts(Host, MAXULONG, PORT_POWER_TIME);
    }
    return MP_STATUS_SUCCESS;
}

VOID NTAPI EhciStopController(PVOID Extension, BOOLEAN DisableInterrupts)
{
    PEHCI_HOST Host = Extension;

    UNREFERENCED_PARAMETER(DisableInterrupts);

    if (!Host->IsRunning)
        return;
    Host->IsRunning = FALSE;
    Host->AreInterruptsOn = FALSE;
    EhciWrite(Host, USBINTR, 0);
    EhciHalt(Host);
    EhciWrite(Host, CONFIGFLAG, 0);
    EhciWrite(Host, USBSTS, USBSTS_EVENTS);
    EhciEmptyRing(Host);
    EhciEmptyFrames(Host);
}

VOID NTAPI EhciSuspendController(PVOID Extension)
{
    PEHCI_HOST Host = Extension;

    EhciWrite(Host, USBINTR, 0);
    EhciHoldPorts(Host);
    EhciHalt(Host);
    EhciNoteFrame(Host);

    /* A halted controller holds no queue head */
    EhciServeSchedules(Host);
    Host->IsAsleep = TRUE;
    EhciWrite(Host, USBSTS, USBSTS_EVENTS & ~USBSTS_PCD);
    EhciWriteInterruptMask(Host);
}

/* Without its power the controller has lost what it knew, and the port driver starts it anew */
MPSTATUS NTAPI EhciResumeController(PVOID Extension)
{
    PEHCI_HOST Host = Extension;
    const ULONG Status = EhciRead(Host, USBSTS);

    if (Status == MAXULONG || !(Status & USBSTS_HCHALTED) || !(EhciRead(Host, CONFIGFLAG) & CONFIGFLAG_CF))
        return MP_STATUS_HW_ERROR;
    if (!EhciHavePortsKeptPower(Host) || !Run(Host))
        return MP_STATUS_HW_ERROR;

    EhciReleasePorts(Host);
    Host->IsAsleep = FALSE;
    EhciServeSchedules(Host);
    EhciWriteInterruptMask(Host);
    EhciPacket.UsbPortInvalidateRootHub(Host);
    return MP_STATUS_SUCCESS;
}

VOID NTAPI EhciResetController(PVOID Extension)
{
    PEHCI_HOST Host = Extension;

    if (!Host->IsRunning || Host->IsAsleep)
        return;
    if (!ResetRegisters(Host))
        return;

    /* The queues stay as they are, and the controller begins with them again */
    EhciServeSchedules(Host);
    if (!Run(Host))
        return;
    EhciPowerPorts(Host);
    EhciServeSchedules(Host);
    EhciWriteInterruptMask(Host);
}

VOID NTAPI EhciCheckController(PVOID Extension)
{
    PEHCI_HOST Host = Extension;
    ULONG Status;

    if (!Host->IsRunning || Host->IsAsleep)
        return;

    Status = EhciRead(Host, USBSTS);
    if (Status == MAXULONG)
    {
        if (!Host->IsGone)
            EhciPacket.UsbPortInvalidateController(Host, USBPORT_INVALIDATE_CONTROLLER_SURPRISE_REMOVE);
        Host->IsGone = TRUE;
        return;
    }

    /* EHCI 4.15.2.4: this is how it ends after an error of the system bus */
    if (Status & USBSTS_HCHALTED)
    {
        /* FIXME: the port driver does not carry out the reset, so the devices lose their addresses without its knowledge */
        EhciPacket.UsbPortInvalidateController(Host, USBPORT_INVALIDATE_CONTROLLER_RESET);
        EhciResetController(Host);
        return;
    }

    EhciRestSchedules(Host);
    if (EhciIsServiceDue(Host))
        EhciServeSchedules(Host);
}
