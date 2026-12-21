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
NtUserPlayEventSound(VOID)
{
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
