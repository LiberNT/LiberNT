/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The mouse interrupt leaves keyboard bytes alone and hands the port status to the reset check
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/input/i8042prt/mouse.c"
#include <hostrt.h>
#include <stdio.h>

static int WrongSource, ReadCalls, Stalls, PacketCalls, HookCalls, EmptyReads;
static UCHAR SeenStatus, SeenByte;

NTSTATUS i8042ReadDeviceData(PPORT_DEVICE_EXTENSION DeviceExtension, BOOLEAN MouseInput, PUCHAR Data, PUCHAR PortStatus)
{
    (void)DeviceExtension;
    HOST_CHECK(MouseInput);
    ReadCalls++;
    if (WrongSource)
        return STATUS_NOT_FOUND;
    if (EmptyReads > 0)
    {
        EmptyReads--;
        return STATUS_UNSUCCESSFUL;
    }
    *PortStatus = 0x21;
    *Data = 0x08;
    return STATUS_SUCCESS;
}

VOID KeStallExecutionProcessor(ULONG MicroSeconds)
{
    (void)MicroSeconds;
    Stalls++;
}

BOOLEAN i8042PacketIsr(PPORT_DEVICE_EXTENSION DeviceExtension, UCHAR Output, BOOLEAN MouseInput)
{
    (void)DeviceExtension;
    HOST_CHECK(MouseInput && Output == 0x08);
    PacketCalls++;
    return FALSE;
}

/* The hook runs inside the reset check: it sees what that check is given */
static BOOLEAN NTAPI Hook(PVOID Context, PMOUSE_INPUT_DATA CurrentInput, POUTPUT_PACKET CurrentOutput, UCHAR StatusByte, PUCHAR Byte,
                          PBOOLEAN ContinueProcessing, PMOUSE_STATE MouseState, PMOUSE_RESET_SUBSTATE ResetSubState)
{
    (void)Context;
    (void)CurrentInput;
    (void)CurrentOutput;
    (void)MouseState;
    (void)ResetSubState;
    HookCalls++;
    SeenStatus = StatusByte;
    SeenByte = *Byte;
    *ContinueProcessing = TRUE;
    return FALSE;
}

int main(void)
{
    static PORT_DEVICE_EXTENSION Port;
    static I8042_MOUSE_EXTENSION Device;
    static MOUSE_INPUT_DATA Moves[2];

    Port.Settings.PollStatusIterations = 100;
    Device.Common.PortDeviceExtension = &Port;
    Device.MouseTimeoutState = NoChange;
    Device.MouseType = GenericPS2;
    Device.MouseState = MouseIdle;
    Device.MouseBuffer = Moves;
    Device.MouseHook.IsrRoutine = Hook;

    /* A keyboard byte is not polled for and goes nowhere */
    WrongSource = 1;
    HOST_CHECK(!i8042MouInterruptService(NULL, &Device));
    HOST_CHECK(ReadCalls == 1 && Stalls == 0 && PacketCalls == 0 && HookCalls == 0 && Device.MouseState == MouseIdle);

    /* A mouse byte after two empty polls is delivered, with the status it came with */
    WrongSource = 0;
    ReadCalls = Stalls = 0;
    EmptyReads = 2;
    HOST_CHECK(i8042MouInterruptService(NULL, &Device));
    HOST_CHECK(ReadCalls == 3 && Stalls == 2 && PacketCalls == 1 && HookCalls == 1);
    HOST_CHECK(SeenStatus == 0x21 && SeenByte == 0x08);
    HOST_CHECK(Device.MouseState == XMovement);
    return HOST_CHECK_DONE();
}
