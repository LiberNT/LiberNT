/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A UHCI controller that lost its registers in a sleep is not started again as if it had kept them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbuhci/usbuhci.c"
#include <hostcheck.h>

#define FRAME_LIST 0x0109F000

static UHCI_HW_REGISTERS Registers;
static ULONG Starts, Waits;
static BOOLEAN Frozen;

USHORT NTAPI READ_PORT_USHORT(PUSHORT Port) { return *Port; }
ULONG NTAPI READ_PORT_ULONG(PULONG Port) { return *Port; }
VOID NTAPI WRITE_PORT_ULONG(PULONG Port, ULONG Value) { *Port = Value; }

VOID NTAPI WRITE_PORT_USHORT(PUSHORT Port, USHORT Value)
{
    if (Port == &Registers.HcCommand.AsUSHORT && (((UHCI_USB_COMMAND *)&Value)->Run && !Registers.HcCommand.Run))
        Starts++;
    if (!Frozen)
        *Port = Value;
}

static NTSTATUS NTAPI Wait(PVOID Extension, ULONG Milliseconds)
{
    UNREFERENCED_PARAMETER(Extension);
    HOST_CHECK(Milliseconds == 20);
    HOST_CHECK(Frozen || (Registers.HcCommand.GlobalResume && !Registers.HcCommand.GlobalSuspend));
    Waits++;
    return STATUS_SUCCESS;
}

/* UHCI 1.1, 2.1.1: a reset of the controller clears the command register, the suspend bit in it as well */
static VOID Sleep(PUHCI_EXTENSION Extension)
{
    RtlZeroMemory(&Registers, sizeof(Registers));
    Registers.HcCommand.Run = 1;
    Registers.HcCommand.MaxPacket = 1;
    Registers.FrameAddress = FRAME_LIST;
    RtlZeroMemory(Extension, sizeof(*Extension));
    Extension->BaseRegister = &Registers;
    RegPacket.UsbPortWait = Wait;
    UhciSuspendController(Extension);
    HOST_CHECK(Registers.HcCommand.GlobalSuspend);
    HOST_CHECK(Extension->Flags & UHCI_EXTENSION_FLAG_SUSPENDED);
    Starts = Waits = 0;
}

/* UHCI 1.1, 2.1: every value the command register and the ports can have after the sleep */
static VOID EveryState(PUHCI_EXTENSION Extension)
{
    ULONG Command, Port;

    for (Command = 0; Command <= MAXUSHORT; Command++)
    {
        MPSTATUS Status;

        Sleep(Extension);
        Port = (Command * 0x9E37) & MAXUSHORT;
        Registers.HcCommand.AsUSHORT = (USHORT)Command;
        Registers.PortControl[0].AsUSHORT = (USHORT)Port;
        Registers.PortControl[1].AsUSHORT = (USHORT)~Port;
        Frozen = (Port & 1) != 0;
        Status = UhciResumeController(Extension);
        HOST_CHECK(Registers.PortControl[0].AsUSHORT == (USHORT)Port && Registers.PortControl[1].AsUSHORT == (USHORT)~Port);
        if (((UHCI_USB_COMMAND *)&Command)->GlobalSuspend)
        {
            HOST_CHECK(Status == MP_STATUS_SUCCESS && Waits == 1 && Registers.FrameAddress == FRAME_LIST);
            HOST_CHECK(Frozen || (Registers.HcCommand.Run && !Registers.HcCommand.GlobalSuspend && !Registers.HcCommand.GlobalResume));
        }
        else
        {
            HOST_CHECK(Status == MP_STATUS_HW_ERROR && Waits == 0 && Starts == 0);
            HOST_CHECK(Registers.HcCommand.AsUSHORT == (USHORT)Command);
        }
        Frozen = FALSE;
    }
}

int main(void)
{
    static UHCI_EXTENSION Extension;

    EveryState(&Extension);

    Sleep(&Extension);
    HOST_CHECK_MSG(UhciResumeController(&Extension) == MP_STATUS_SUCCESS, "kept: not resumed");
    HOST_CHECK(Waits == 1 && Registers.HcCommand.Run && !Registers.HcCommand.GlobalSuspend && !Registers.HcCommand.GlobalResume);
    HOST_CHECK(Registers.FrameAddress == FRAME_LIST && !(Extension.Flags & UHCI_EXTENSION_FLAG_SUSPENDED));

    Sleep(&Extension);
    RtlZeroMemory(&Registers, sizeof(Registers));
    HOST_CHECK_MSG(UhciResumeController(&Extension) == MP_STATUS_HW_ERROR, "reset: taken for resumed");
    HOST_CHECK_MSG(Starts == 0 && !Registers.HcCommand.Run, "reset: started with the frame list at 0x%x", Registers.FrameAddress);

    Sleep(&Extension);
    RtlZeroMemory(&Registers, sizeof(Registers));
    Registers.HcCommand.Run = 1;
    Registers.HcCommand.ConfigureFlag = 1;
    Registers.FrameAddress = 0x7F000;
    HOST_CHECK_MSG(UhciResumeController(&Extension) == MP_STATUS_HW_ERROR, "set up by the firmware: taken for resumed");
    HOST_CHECK_MSG(Waits == 0, "set up by the firmware: resumed");

    Sleep(&Extension);
    Registers.HcStatus.AsUSHORT = MAXUSHORT;
    HOST_CHECK_MSG(UhciResumeController(&Extension) == MP_STATUS_HW_ERROR, "gone: taken for resumed");
    HOST_CHECK(Starts == 0 && Waits == 0);
    return HOST_CHECK_DONE();
}
