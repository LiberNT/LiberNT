/*
 * PROJECT:     LiberNT Service Control Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Delayed automatic start setting (SERVICE_CONFIG_DELAYED_AUTO_START_INFO)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "services.h"

BOOL
ScmReadDelayedAutoStart(
    _In_ HKEY ServiceKey)
{
    DWORD Value = 0, Size = sizeof(Value), Type = REG_NONE, Error;

    Error = RegQueryValueExW(ServiceKey, L"DelayedAutostart", NULL, &Type, (LPBYTE)&Value, &Size);
    return Error == ERROR_SUCCESS && Type == REG_DWORD && Value != 0;
}

DWORD
ScmSetDelayedAutoStart(
    _In_ HKEY ServiceKey,
    _In_opt_ const SERVICE_DELAYED_AUTO_START_INFO *Info)
{
    DWORD Value;

    if (Info == NULL)
        return ERROR_SUCCESS;
    Value = (DWORD)Info->fDelayedAutostart;
    if (Value > TRUE)
        return ERROR_INVALID_PARAMETER;
    return RegSetValueExW(ServiceKey, L"DelayedAutostart", 0, REG_DWORD, (LPBYTE)&Value, sizeof(Value));
}

DWORD
ScmQueryDelayedAutoStart(
    _In_ HKEY ServiceKey,
    _Out_writes_bytes_opt_(BufferSize) LPBYTE Buffer,
    _In_ DWORD BufferSize,
    _Out_ LPDWORD BytesNeeded)
{
    LPSERVICE_DELAYED_AUTO_START_INFO Info = (LPSERVICE_DELAYED_AUTO_START_INFO)Buffer;

    *BytesNeeded = sizeof(*Info);
    if (BufferSize < sizeof(*Info))
        return ERROR_INSUFFICIENT_BUFFER;
    ASSERT(Buffer != NULL);
    Info->fDelayedAutostart = ScmReadDelayedAutoStart(ServiceKey);
    return ERROR_SUCCESS;
}
