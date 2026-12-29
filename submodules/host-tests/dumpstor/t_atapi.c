/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     atapi gives its crash dump interface to kernel callers only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/atapi/ioctl.c"
#include "dumprequest.h"

int main(void)
{
    static ATAPORT_DEVICE_EXTENSION Disk;
    static DEVICE_OBJECT Object;

    Object.DeviceExtension = &Disk;
    IoInitializeRemoveLock(&Disk.Common.RemoveLock, ATAPORT_TAG, 0, 0);
    return CheckDumpRequest(AtaDispatchDeviceControl, &Object, STATUS_NOT_SUPPORTED);
}
