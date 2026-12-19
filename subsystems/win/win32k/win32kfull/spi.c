/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The per-DPI and per-user system parameter services
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

BOOL
APIENTRY
NtUserSystemParametersInfoForDpi(
    _In_ UINT Action,
    _In_ UINT Param,
    _Inout_opt_ PVOID Buffer,
    _In_ UINT Flags,
    _In_ UINT Dpi)
{
    PAGED_CODE();

    switch (Action)
    {
        case SPI_GETICONTITLELOGFONT:
        case SPI_GETICONMETRICS:
        case SPI_GETNONCLIENTMETRICS:
            break;
        default:
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
    }
    if (Dpi == 0)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    return W32kSystemParametersInfo(Action, Param, Buffer, Flags, Dpi);
}

BOOL
APIENTRY
NtUserUpdatePerUserSystemParameters(
    _In_ BOOL Enable)
{
    PAGED_CODE();

    /* TODO: the keyboard indicators, the input settings and the accessibility features of the user */
    W32kReloadSystemParameters(!Enable);
    return TRUE;
}
