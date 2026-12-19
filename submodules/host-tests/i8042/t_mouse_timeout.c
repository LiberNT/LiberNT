/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A stale mouse reset timeout does not mark an initialized mouse absent
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/input/i8042prt/mouse.c"
#include "i8042test.h"

int main(void)
{
    static PORT_DEVICE_EXTENSION Port;
    static I8042_MOUSE_EXTENSION Device;

    HostIrql = DISPATCH_LEVEL;
    Port.HighestDIRQLInterrupt = (PKINTERRUPT)1;
    Port.Flags = MOUSE_PRESENT;
    Device.Common.PortDeviceExtension = &Port;
    Device.MouseState = MouseIdle;
    Device.MouseTimeoutState = NoChange;
    KeInitializeTimer(&Device.TimerMouseTimeout);
    Device.TimerMouseTimeout.Header.SignalState = 1;

    i8042DpcRoutineMouseTimeout(NULL, &Device, NULL, NULL);
    HOST_CHECK_MSG(Port.Flags & MOUSE_PRESENT, "stale timeout marked an initialized mouse absent");

    Device.MouseState = MouseResetting;
    i8042DpcRoutineMouseTimeout(NULL, &Device, NULL, NULL);
    HOST_CHECK(!(Port.Flags & MOUSE_PRESENT));
    HOST_CHECK(!Locked && !Device.Common.MouseTimerLock);
    return HOST_CHECK_DONE();
}
