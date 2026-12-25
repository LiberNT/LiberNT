/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     COM port interface for serial writer tests
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#pragma once

#include <bl.h>

typedef struct _CPPORT
{
    PUCHAR Address;
    ULONG BaudRate;
    USHORT Flags;
} CPPORT, *PCPPORT;

NTSTATUS
NTAPI
CpInitialize(
    _Inout_ PCPPORT Port,
    _In_ PUCHAR Address,
    _In_ ULONG BaudRate);

VOID
NTAPI
CpPutByte(
    _Inout_ PCPPORT Port,
    _In_ UCHAR Byte);
