/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Names and codes shared by the input class removal fixture and its tests
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#pragma once

#define IOCTL_CLASS_REMOVE_RELEASE CTL_CODE(FILE_DEVICE_UNKNOWN, 0x900, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_CLASS_REMOVE_QUERY CTL_CODE(FILE_DEVICE_UNKNOWN, 0x901, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define CLASS_REMOVE_MOUSE L"KmtestMouRemove"
#define CLASS_REMOVE_KEYBOARD L"KmtestKbdRemove"

/* Appended to the service name; the test creates these events and the fixture sets them */
#define CLASS_REMOVE_STARTED L"Started"
#define CLASS_REMOVE_REMOVED L"Removed"

typedef struct _CLASS_REMOVE_COUNTS
{
    ULONG Starts;
    ULONG Removals;
    ULONG Connects;
    ULONG Disconnects;
    ULONG RequestsAfterRemove;
    ULONG Attached;
} CLASS_REMOVE_COUNTS, *PCLASS_REMOVE_COUNTS;
