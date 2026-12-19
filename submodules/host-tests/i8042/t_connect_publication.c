/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A PS/2 device is published as connected only after its extension is ready, under the PnP mutex
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/input/i8042prt/keyboard.c"
#include "drivers/input/i8042prt/mouse.c"
#include <hostrt.h>
#include <stdio.h>

static PORT_DEVICE_EXTENSION Controller;
static I8042_KEYBOARD_EXTENSION KeyboardDevice;
static I8042_MOUSE_EXTENSION MouseDevice;
static int Published;

/* The flag that tells the interrupt routines a device is there */
LONG InterlockedOr(LONG volatile *Destination, LONG Value)
{
    LONG Old = *Destination;
    if (Destination == (LONG volatile *)&Controller.Flags)
    {
        HOST_CHECK_MSG(Controller.PnpMutex.Header.SignalState == 0, "connection published outside the PnP mutex");
        if (Value == KEYBOARD_CONNECTED)
            HOST_CHECK_MSG(Controller.KeyboardExtension == &KeyboardDevice && KeyboardDevice.KeyboardAttributes.NumberOfFunctionKeys == 12 &&
                           KeyboardDevice.KeyboardHook.QueueKeyboardPacket == i8042KbdQueuePacket &&
                           KeyboardDevice.KeyboardHook.CallContext == &KeyboardDevice && KeyboardDevice.KeyboardBuffer,
                           "keyboard connection published before initialization");
        else if (Value == MOUSE_CONNECTED)
            HOST_CHECK_MSG(Controller.MouseExtension == &MouseDevice && MouseDevice.MouseState == MouseResetting &&
                           MouseDevice.MouseResetState == ExpectingReset && MouseDevice.MouseHook.IsrWritePort == i8042MouIsrWritePort &&
                           MouseDevice.MouseHook.QueueMousePacket == i8042MouQueuePacket && MouseDevice.MouseHook.CallContext == &MouseDevice &&
                           MouseDevice.MouseBuffer,
                           "mouse connection published before initialization");
        else
            return __atomic_fetch_or(Destination, Value, __ATOMIC_SEQ_CST);
        Published++;
    }
    return __atomic_fetch_or(Destination, Value, __ATOMIC_SEQ_CST) | (Old & 0);
}

static NTSTATUS Connect(PDEVICE_OBJECT Device, ULONG Code, NTSTATUS (NTAPI *Dispatch)(PDEVICE_OBJECT, PIRP))
{
    static CONNECT_DATA Data;
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;
    Stack->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    Stack->Parameters.DeviceIoControl.IoControlCode = Code;
    Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(CONNECT_DATA);
    Stack->Parameters.DeviceIoControl.Type3InputBuffer = &Data;
    Status = Dispatch(Device, Irp);
    HOST_CHECK(Stack->Control & SL_PENDING_RETURNED);
    return Status;
}

int main(void)
{
    static DEVICE_OBJECT Keyboard, Mouse;

    KeInitializeMutex(&Controller.PnpMutex, 0);
    Controller.Settings.KeyboardDataQueueSize = 4;
    Controller.Settings.MouseDataQueueSize = 4;
    KeyboardDevice.Common.PortDeviceExtension = &Controller;
    MouseDevice.Common.PortDeviceExtension = &Controller;
    Keyboard.DeviceExtension = &KeyboardDevice;
    Mouse.DeviceExtension = &MouseDevice;

    HOST_CHECK(Connect(&Mouse, IOCTL_INTERNAL_MOUSE_CONNECT, i8042MouInternalDeviceControl) == STATUS_PENDING);
    HOST_CHECK(Connect(&Keyboard, IOCTL_INTERNAL_KEYBOARD_CONNECT, i8042KbdInternalDeviceControl) == STATUS_PENDING);
    HOST_CHECK(Published == 2 && Controller.PnpMutex.Header.SignalState == 1);
    HOST_CHECK((Controller.Flags & (KEYBOARD_CONNECTED | MOUSE_CONNECTED)) == (KEYBOARD_CONNECTED | MOUSE_CONNECTED));
    return HOST_CHECK_DONE();
}
