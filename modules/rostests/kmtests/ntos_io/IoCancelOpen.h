/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IoCancelOpen test declarations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define CANCEL_OPEN_DEVICE L"\\Device\\Kmtest-IoCancelOpen-Holder"
#define CANCEL_OPEN_UNC L"\\??\\UNC\\kmtcancelopen"

/* only a test that fails waits this long */
#define CANCEL_OPEN_WAIT_LIMIT 120000

#define IOCTL_CANCEL_OPEN_RESET        1
#define IOCTL_CANCEL_OPEN_WAIT_HELD    2
#define IOCTL_CANCEL_OPEN_RELEASE      3
#define IOCTL_CANCEL_OPEN_QUERY        4
#define IOCTL_CANCEL_OPEN_ALERT        5
#define IOCTL_CANCEL_OPEN_ON_EXIT      6
#define IOCTL_CANCEL_OPEN_TEAR_DOWN    7
#define IOCTL_CANCEL_OPEN_REGISTER     8
#define IOCTL_CANCEL_OPEN_LET_GO       9

typedef struct _CANCEL_OPEN_EXIT
{
    ULONG ThreadId;
    ULONG Alert;
} CANCEL_OPEN_EXIT, *PCANCEL_OPEN_EXIT;

typedef struct _CANCEL_OPEN_STATE
{
    ULONG Held;
    ULONG HeldMarkedCancelled;
    ULONG CancelCalls;
    ULONG Creates;
    ULONG Cleanups;
    ULONG Closes;
    LONG ExitOpenStatus;
} CANCEL_OPEN_STATE, *PCANCEL_OPEN_STATE;
