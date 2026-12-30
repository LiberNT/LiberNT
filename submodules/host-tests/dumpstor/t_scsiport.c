/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     scsiport gives its crash dump interface to kernel callers only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/scsiport/ioctl.c"
#include "dumprequest.h"

int main(void)
{
    static SCSI_PORT_DEVICE_EXTENSION Adapter;
    static SCSI_PORT_LUN_EXTENSION Disk;
    static DEVICE_OBJECT Object, AdapterObject;

    AdapterObject.DeviceExtension = &Adapter;
    Object.DeviceExtension = &Disk;
    Disk.Common.LowerDevice = &AdapterObject;
    return CheckDumpRequest(ScsiPortDeviceControl, &Object, STATUS_INVALID_PARAMETER);
}
