/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Interface between the KbdAccess test and its keyboard port fixture
 * COPYRIGHT:   Copyright 2026 Prashanth Kamath <prashanth_kamath_2001@hotmail.com>
 */

#pragma once

#define KBDACCESS_HARDWARE_ID   L"ROOT\\KMTESTKBDACCESS"
#define KBDACCESS_SERVICE_KEY   L"SYSTEM\\CurrentControlSet\\Services\\KmtestKbdAccess"

#define KBDACCESS_DEVICE_NAME   L"\\Device\\KmtestKbdAccess"
#define KBDACCESS_LINK_NAME     L"\\DosDevices\\KmtestKbdAccess"
#define KBDACCESS_USER_PATH     L"\\\\.\\KmtestKbdAccess"

/* win32k takes the lock-key state from a keyboard that arrives */
#define KBDACCESS_INITIAL_LEDS  L"InitialLedFlags"

#define IOCTL_KBDACCESS_SEND      CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define IOCTL_KBDACCESS_CONNECTED CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_READ_ACCESS)

#define KBDACCESS_MAX_KEYS 64

typedef struct _KBDACCESS_KEY
{
    USHORT MakeCode;
    USHORT Flags;
} KBDACCESS_KEY, *PKBDACCESS_KEY;
