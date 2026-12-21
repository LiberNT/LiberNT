/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The power thread of csrss: the session's queued power requests, handled one by one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include <libernt/win32callout.h>

static
VOID
W32kHandlePowerRequest(
    _In_ ULONG Event,
    _In_ ULONG_PTR Code,
    _In_ ULONG_PTR Argument)
{
    PW32K_DESKTOP Desktop;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Code);
    UNREFERENCED_PARAMETER(Argument);
    if (Event != W32_POWER_EVENT_TIME_CHANGE)
    {
        /* TODO: the power state, display state and capability events; none is issued yet */
        return;
    }
    W32kEnterUserExclusive();
    Desktop = W32kGetInputDesktop();
    /* FIXME: the top-level windows of the other desktops of the session are not told */
    if (Desktop != NULL && Desktop->FullState != NULL)
        W32kSendNotifyDesktop(Desktop, WM_TIMECHANGE, 0, 0);
    W32kLeaveUser();
}

BOOL
APIENTRY
NtUserUserPowerCalloutWorker(VOID)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();
    ULONG_PTR Argument;
    ULONG_PTR Code;
    ULONG Event;

    PAGED_CODE();

    if (W32Process == NULL || !(W32Process->Flags & W32K_PROCESS_CSRSS))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    while (W32kDequeuePowerRequest(&Event, &Code, &Argument))
        W32kHandlePowerRequest(Event, Code, Argument);
    return TRUE;
}

/* TODO: the media changes csrss is told of through the session's media change event; none is queued, so no drive changed */
DWORD
APIENTRY
NtUserGetDeviceChangeInfo(VOID)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();

    PAGED_CODE();

    if (W32Process == NULL || !(W32Process->Flags & W32K_PROCESS_CSRSS))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return 0;
    }
    return 0;
}

/* TODO: what a failed system thread start releases; no request waits for the system threads to start */
BOOL
APIENTRY
NtUserHandleSystemThreadCreationFailure(VOID)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();

    PAGED_CODE();

    if (W32Process == NULL || !(W32Process->Flags & W32K_PROCESS_CSRSS))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return TRUE;
}

/* TODO: the per-user state a logoff releases before the session's windows close */
BOOL
APIENTRY
NtUserPrepareForLogoff(VOID)
{
    PAGED_CODE();
    return TRUE;
}
