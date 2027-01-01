/*
 * PROJECT:     LiberNT Display Driver Model
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Private retained primary exchange and kernel-only source decisions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define IOCTL_RXGK_FLIPGRANT CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x1DE, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define RXGK_FLIP_GRANT    1u
#define RXGK_FLIP_WITHDRAW 2u
#define RXGK_FLIP_CHECK    3u
#define RXGK_FLIP_SUBMIT   4u

typedef struct _RXGK_PRIMARY_SET
{
    ULONG Device;
    ULONG Count;
    ULONG Format;
    ULONG Allocations[16];
    ULONG Shares[16];
} RXGK_PRIMARY_SET;

typedef struct _RXGK_PRIMARY_FRAME
{
    RXGK_PRIMARY_SET Set;
    ULONG Context;
    ULONG Slot;
    ULONG Interval;
    ULONG Reserved;
    ULONGLONG Released;
} RXGK_PRIMARY_FRAME;

typedef struct _RXGK_FLIP_REQUEST
{
    ULONG Action;
    ULONG Source;
    LUID Adapter;
    ULONGLONG Generation;
    ULONGLONG Revision;
    ULONGLONG Window;
    ULONGLONG Update;
    ULONGLONG Process;
    ULONGLONG Wake;
    RXGK_PRIMARY_FRAME Frame;
} RXGK_FLIP_REQUEST;
