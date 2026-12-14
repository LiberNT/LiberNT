/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests shared by the IoQueryDirectory test driver and its caller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define IO_QUERYDIR_DEVICE L"IoQueryDirectoryTarget"

#define IOCTL_QUERYDIR_STATE   CTL_CODE(FILE_DEVICE_UNKNOWN, 0x910, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_QUERYDIR_HOLD    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x911, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_QUERYDIR_RELEASE CTL_CODE(FILE_DEVICE_UNKNOWN, 0x912, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_QUERYDIR_KERNEL  CTL_CODE(FILE_DEVICE_UNKNOWN, 0x913, METHOD_BUFFERED, FILE_ANY_ACCESS)

#define QUERYDIR_TEXT_CHARS 0x110
#define QUERYDIR_LIMIT      0x200

typedef struct _QUERYDIR_STATE
{
    ULONG Calls;
    ULONG HasName;
    ULONG NameInSystemSpace;
    ULONG TextInSystemSpace;
    ULONG NameOnStack;
    ULONG TextIsCallersBuffer;
    ULONG Length;
    ULONG MaximumLength;
    LONG ReadStatus;
    WCHAR Text[QUERYDIR_TEXT_CHARS];
} QUERYDIR_STATE, *PQUERYDIR_STATE;

C_ASSERT(sizeof(((PQUERYDIR_STATE)0)->Text) > QUERYDIR_LIMIT);
