/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     usbstor gives its crash dump interface to kernel callers only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbstor/disk.c"
#include "drivers/usb/usbstor/usbstor.c"
#include "dumprequest.h"

int main(void)
{
    static PDO_DEVICE_EXTENSION Disk;
    static DEVICE_OBJECT Object;

    Object.DeviceExtension = &Disk;
    IoInitializeRemoveLock(&Disk.RemoveLock, USB_STOR_TAG, 0, 0);
    return CheckDumpRequest(USBSTOR_DispatchDeviceControl, &Object, STATUS_INVALID_PARAMETER);
}
