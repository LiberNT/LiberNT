/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Sound and telemetry requests, which succeed without effect
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

/* TODO: event sounds and beeps are not played; each request succeeds silently */
BOOL
APIENTRY
NtUserMessageBeep(
    _In_ UINT Type)
{
    UNREFERENCED_PARAMETER(Type);
    return TRUE;
}

BOOL
APIENTRY
NtUserPlayEventSound(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    return TRUE;
}

BOOL
APIENTRY
NtUserDoSoundConnect(VOID)
{
    return TRUE;
}

BOOL
APIENTRY
NtUserDoSoundDisconnect(VOID)
{
    return TRUE;
}

BOOL
APIENTRY
NtUserTraceLoggingSendMixedModeTelemetry(VOID)
{
    /* TODO: telemetry is not collected */
    return TRUE;
}

/* TODO: interaction telemetry is not collected */
BOOL
APIENTRY
NtUserCitSetInfo(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    return TRUE;
}

NTSTATUS
APIENTRY
NtDCompositionTelemetrySetApplicationId(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    return STATUS_SUCCESS;
}

/* TODO: the compositor's debug counters are not kept */
NTSTATUS
APIENTRY
NtDCompositionSetDebugCounter(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    return STATUS_SUCCESS;
}
