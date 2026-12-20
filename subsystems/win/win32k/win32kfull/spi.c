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

BOOL
APIENTRY
NtUserSwapMouseButton(
    _In_ BOOL Swap)
{
    BOOL Previous;

    PAGED_CODE();

    /* FIXME: the previous state is read before the update, so two concurrent swaps can both report it */
    Previous = W32kGetSystemMetric(SM_SWAPBUTTON) != 0;
    W32kSystemParametersInfo(SPI_SETMOUSEBUTTONSWAP, Swap != FALSE, NULL, 0, USER_DEFAULT_SCREEN_DPI);
    return Previous;
}

BOOL
APIENTRY
NtUserSetDoubleClickTime(
    _In_ UINT Interval)
{
    PAGED_CODE();

    if (Interval == 0)
        Interval = 500;
    else if (Interval > 5000)
        Interval = 5000;
    return W32kSystemParametersInfo(SPI_SETDOUBLECLICKTIME, Interval, NULL, 0, USER_DEFAULT_SCREEN_DPI);
}
