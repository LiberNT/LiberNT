/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IoPowerData test declarations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The name of the device object to put the filter on */
#define IOCTL_POWER_DATA_ATTACH 1
/* What the filter answers to IRP_MN_QUERY_CAPABILITIES from now on */
#define IOCTL_POWER_DATA_ANSWER 2
#define IOCTL_POWER_DATA_DETACH 3

typedef struct _POWER_DATA_ANSWER
{
    BOOLEAN DeviceD1;
    BOOLEAN DeviceD2;
    /* Bit n: a wake signal from Dn */
    UCHAR WakeFrom;
    BOOLEAN WarmEject;
    SYSTEM_POWER_STATE SystemWake;
    DEVICE_POWER_STATE DeviceWake;
    DEVICE_POWER_STATE DeviceState[PowerSystemMaximum];
    ULONG Latency[3];
} POWER_DATA_ANSWER, *PPOWER_DATA_ANSWER;
