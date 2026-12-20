/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests shared by the IoQueryEa test driver and its caller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define IO_QUERYEA_DEVICE L"IoQueryEaTarget"

#define IOCTL_QUERYEA_STATE  CTL_CODE(FILE_DEVICE_UNKNOWN, 0x920, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_QUERYEA_KERNEL CTL_CODE(FILE_DEVICE_UNKNOWN, 0x921, METHOD_BUFFERED, FILE_ANY_ACCESS)

typedef struct _QUERYEA_STATE
{
    ULONG Calls;
    ULONG BufferFlags;
    ULONG HasSystemBuffer;
    ULONG HasList;
    ULONG ListInSystemSpace;
    ULONG ListIsCallersBuffer;
    ULONG ListLength;
    LONG ReadStatus;
    UCHAR List[64];
} QUERYEA_STATE, *PQUERYEA_STATE;
