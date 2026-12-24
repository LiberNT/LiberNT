/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What the Vulkan driver of the driver_objects test tells the test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define INSTANCE_COUNT       2
#define DEVICES_PER_INSTANCE 2

typedef struct
{
    ULONG Calls;
    ULONG Overwritten;
    const char *FirstOverwritten;
    ULONG DevicePhysicalIndex;
    BOOL DeviceAlive;
    BOOL InstanceAlive[INSTANCE_COUNT];
} DRIVER_STATE;

HANDLE MediumIntegrityToken(void);
