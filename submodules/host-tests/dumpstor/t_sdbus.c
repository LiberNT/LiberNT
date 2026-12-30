/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     sdbus gives its crash dump interface to kernel callers only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/sd/dump.c"
#include "dumprequest.h"

int main(void)
{
    static PDO_EXTENSION Disk;
    static DEVICE_OBJECT Object;

    Object.DeviceExtension = &Disk;
    return CheckDumpRequest(SdBusDispatchDeviceControl, &Object, STATUS_DEVICE_NOT_READY);
}
