/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Kernel debugger provider internals
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once
#include <cportlib/cportlib.h>

#ifdef _NTOSKRNL_

typedef VOID (NTAPI *PKDP_EARLY_SCREEN_ROUTINE)(_In_ PCCH String, _In_ ULONG Length);
extern PKDP_EARLY_SCREEN_ROUTINE KdpEarlyScreenRoutine;

#endif

BOOLEAN
NTAPI
KdPortGetByteEx(
    PCPPORT PortInformation,
    PUCHAR ByteReceived);

BOOLEAN
NTAPI
KdPortInitializeEx(
    PCPPORT PortInformation,
    ULONG ComPortNumber);

BOOLEAN
NTAPI
KdPortIsComPortNumberValid(
    ULONG ComPortNumber);

VOID
NTAPI
KdPortPutBufferEx(
    PCPPORT PortInformation,
    PCCH Buffer,
    ULONG Length);

VOID
NTAPI
KdPortPutByteEx(
    PCPPORT PortInformation,
    UCHAR ByteToSend);
