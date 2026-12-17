/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The keyboard HID driver hands the class driver a consumed count that starts at zero
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/hid/kbdhid/kbdhid.c"
#include <hostrt.h>

static int Calls;

static VOID NTAPI Callback(PDEVICE_OBJECT Object, PKEYBOARD_INPUT_DATA Start, PKEYBOARD_INPUT_DATA End, PULONG Count)
{
    HOST_CHECK(Object && End == Start + 1);
    Calls++;
    HOST_CHECK_MSG(*Count == 0, "initial consumed count is %u, expected zero", *Count);
    *Count += 1;
}

int main(void)
{
    static KBDHID_DEVICE_EXTENSION Device;
    KEYBOARD_INPUT_DATA Data = { .MakeCode = 1 };

    Device.ClassDeviceObject = (PDEVICE_OBJECT)&Data;
    Device.ClassService = (PVOID)Callback;
    KbdHid_DispatchInputData(&Device, &Data);
    HOST_CHECK(Calls == 1);
    Device.ClassService = NULL;
    KbdHid_DispatchInputData(&Device, &Data);
    HOST_CHECK(Calls == 1);
    HOST_CHECK(HostIrql == PASSIVE_LEVEL);
    return HOST_CHECK_DONE();
}
