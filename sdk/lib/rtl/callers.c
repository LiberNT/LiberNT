/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The addresses that called the caller of a routine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

VOID
NTAPI
RtlGetCallersAddress(
    _Out_ PVOID *CallersAddress,
    _Out_ PVOID *CallersCaller)
{
    PVOID Callers[4];
    ULONG Found;

    /* The walk begins here and in the routine that asks */
    Found = RtlWalkFrameChain(Callers, RTL_NUMBER_OF(Callers), 0);
    *CallersAddress = Found >= 3 ? Callers[2] : NULL;
    *CallersCaller = Found >= 4 ? Callers[3] : NULL;
}
