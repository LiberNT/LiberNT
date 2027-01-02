/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The per-DPI and per-user system parameter services
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "dpivirt.h"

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
        W32kEnterUserShared();
        Dpi = W32kCallerVirtualDpi() != 0 ? W32K_DEFAULT_DPI : W32kGetMonitorDpiLocked(NULL);
        W32kLeaveUser();
    }
    return W32kSystemParametersInfo(Action, Param, Buffer, Flags, Dpi);
}

/* SPIF_SENDCHANGE: every top-level window learns of the change with the action and the area of the setting */
VOID
NTAPI
W32kSettingChanged(
    _In_ PW32K_DESKTOP Desktop,
    _In_ UINT Action,
    _In_ PCWSTR Area)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Area != NULL);

    if (W32kGetCurrentThread() == NULL)
        return;
    /* FIXME: the message is sent without waiting for each window to handle it */
    W32kSendNotifyDesktop(Desktop, WM_SETTINGCHANGE, Action, (LPARAM)Area);
}

BOOL
APIENTRY
NtUserUpdatePerUserSystemParameters(
    _In_ BOOL Enable)
{
    PAGED_CODE();

    /* TODO: the input settings and the accessibility features of the user */
    W32kReloadSystemParameters(!Enable);
    return FALSE;
}

BOOL
APIENTRY
NtUserSoundSentry(VOID)
{
    SOUNDSENTRYW Sentry;

    PAGED_CODE();

    RtlZeroMemory(&Sentry, sizeof(Sentry));
    Sentry.cbSize = sizeof(Sentry);
    if (!W32kSystemParametersInfo(SPI_GETSOUNDSENTRY, sizeof(Sentry), &Sentry, 0, USER_DEFAULT_SCREEN_DPI))
        return FALSE;
    /* TODO: the visual signal of SSF_SOUNDSENTRYON: the iWindowsEffect flash of the title bar, window or display */
    return TRUE;
}

BOOL
APIENTRY
NtUserSwapMouseButton(
    _In_ BOOL Swap)
{
    BOOL Previous;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Previous = W32kGetSystemMetric(SM_SWAPBUTTON) != 0;
    W32kSystemParametersInfo(SPI_SETMOUSEBUTTONSWAP, Swap != FALSE, NULL, 0, USER_DEFAULT_SCREEN_DPI);
    W32kLeaveUser();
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

INT
APIENTRY
NtUserScaleSystemMetricForDPIWithoutCache(
    _In_ INT Index,
    _In_ UINT Dpi)
{
    INT Metric;

    PAGED_CODE();

    W32kEnterUserShared();
    Metric = W32kGetSystemMetricForDpi(Index, Dpi);
    W32kLeaveUser();
    return Metric;
}

/* Every DPI-dependent metric is computed when it is asked for, so there is no cache to fill */
BOOL
APIENTRY
NtUserEnsureDpiDepSysMetCacheForPlateau(
    _In_ UINT Dpi)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Dpi);
    return TRUE;
}
