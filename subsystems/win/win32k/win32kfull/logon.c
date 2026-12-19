/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Registration of the session's logon process and of the service control manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _W32KFULL_

#include <ntifs.h>
#include <windef.h>
#include <winerror.h>

#include "../include/w32kbase.h"
#include "../include/w32kfull.h"

static volatile LONG W32kLogonProcessId;
static volatile LONG W32kServicesProcessId;
static volatile LONG W32kLogonSecure;

static
BOOL
W32kRegisterProcess(
    _Inout_ volatile LONG *Registered,
    _In_ DWORD ProcessId)
{
    LONG Previous;

    if (ProcessId == 0 || ProcessId != HandleToULong(PsGetCurrentProcessId()))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    Previous = InterlockedCompareExchange(Registered, (LONG)ProcessId, 0);
    if (Previous != 0 && Previous != (LONG)ProcessId)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return TRUE;
}

BOOL
NTAPI
NtUserRegisterLogonProcess(
    _In_ DWORD ProcessId,
    _In_ BOOL Secure)
{
    PAGED_CODE();

    if (!W32kRegisterProcess(&W32kLogonProcessId, ProcessId))
        return FALSE;
    /* TODO: the secure logon process gets the secure attention sequence and the Winlogon desktop rights */
    InterlockedExchange(&W32kLogonSecure, Secure ? 1 : 0);
    ASSERT(ReadNoFence(&W32kLogonProcessId) == (LONG)ProcessId);
    return TRUE;
}

BOOL
NTAPI
NtUserRegisterServicesProcess(
    _In_ DWORD ProcessId)
{
    PAGED_CODE();

    if (!W32kRegisterProcess(&W32kServicesProcessId, ProcessId))
        return FALSE;
    ASSERT(ReadNoFence(&W32kServicesProcessId) == (LONG)ProcessId);
    return TRUE;
}
