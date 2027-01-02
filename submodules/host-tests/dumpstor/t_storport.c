/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     storport gives its crash dump interface to kernel callers only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/storport/storport.c"
#include "drivers/storage/port/storport/pdo.c"
#include "dumprequest.h"

int main(void)
{
    static PDO_DEVICE_EXTENSION Disk;
    static DEVICE_OBJECT Object;

    Object.DeviceExtension = &Disk;
    Disk.ExtensionType = PdoExtension;
    return CheckDumpRequest(PortDispatchDeviceControl, &Object, STATUS_INVALID_PARAMETER);
}
