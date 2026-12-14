/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests shared by the IoQueryQuota test driver and its caller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define IO_QUERYQUOTA_DEVICE L"IoQueryQuotaTarget"

#define IOCTL_QUERYQUOTA_STATE CTL_CODE(FILE_DEVICE_UNKNOWN, 0x930, METHOD_BUFFERED, FILE_ANY_ACCESS)

typedef struct _QUERYQUOTA_STATE
{
    ULONG Calls;
    ULONG StackFlags;
    ULONG HasList;
    ULONG ListInSystemSpace;
    ULONG ListLength;
    LONG ListReadStatus;
    ULONG HasStartSid;
    ULONG StartSidInSystemSpace;
    LONG StartSidReadStatus;
    UCHAR List[64];
    UCHAR StartSid[12];
} QUERYQUOTA_STATE, *PQUERYQUOTA_STATE;
