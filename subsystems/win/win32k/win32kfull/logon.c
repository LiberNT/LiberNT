/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Registration of the session's logon process and of the service control manager, and the requests sent to the logon process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

/* WM_LOGONNOTIFY and its LN_LOCK_WORKSTATION request, as the logon process takes them on its notify window */
#define W32K_WM_LOGONNOTIFY 0x004C
#define W32K_LN_LOCK_WORKSTATION 0x0005

typedef struct _W32K_LOGON_SESSION
{
    volatile LONG W32kLogonProcessId;
    volatile LONG W32kServicesProcessId;
    volatile LONG W32kLogonSecure;
} W32K_LOGON_SESSION;

W32K_DEFINE_SESSION_PART(W32kLogonSession, W32K_LOGON_SESSION, NULL);

#define W32kLogonSessionOf() W32K_FULL_SESSION(W32kLogonSession, W32K_LOGON_SESSION)
#define W32kLogonProcessId (W32kLogonSessionOf()->W32kLogonProcessId)
#define W32kServicesProcessId (W32kLogonSessionOf()->W32kServicesProcessId)
#define W32kLogonSecure (W32kLogonSessionOf()->W32kLogonSecure)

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

BOOLEAN
W32kIsLogonProcess(
    _In_ PEPROCESS Process)
{
    LONG LogonProcessId = ReadNoFence(&W32kLogonProcessId);

    ASSERT(Process != NULL);
    return LogonProcessId != 0 && (ULONG)LogonProcessId == HandleToULong(PsGetProcessId(Process));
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

/* FIXME: the last errors of refused calls stand in until measured */
BOOL
NTAPI
NtUserSetWindowStationUser(
    _In_ HANDLE WindowStation,
    _In_ PLUID UserLuid,
    _In_reads_bytes_opt_(SidLength) PSID UserSid,
    _In_ DWORD SidLength)
{
    UCHAR Sid[SECURITY_MAX_SID_SIZE];
    LONG LogonProcessId;
    LUID Luid;
    NTSTATUS Status;

    PAGED_CODE();

    LogonProcessId = ReadNoFence(&W32kLogonProcessId);
    if (LogonProcessId == 0 || (ULONG)LogonProcessId != HandleToULong(PsGetCurrentProcessId()))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (UserLuid == NULL || SidLength > sizeof(Sid) || (UserSid == NULL) != (SidLength == 0))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForRead(UserLuid, sizeof(*UserLuid), sizeof(ULONG));
        Luid = *UserLuid;
        if (SidLength != 0)
        {
            ProbeForRead(UserSid, SidLength, sizeof(UCHAR));
            RtlCopyMemory(Sid, UserSid, SidLength);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    if (SidLength != 0 &&
        (SidLength < RtlLengthRequiredSid(0) || !RtlValidSid(Sid) || RtlLengthSid(Sid) != SidLength))
    {
        W32kSetLastError(ERROR_INVALID_SID);
        return FALSE;
    }

    Status = W32kSetWindowStationUser(WindowStation, &Luid, (SidLength != 0) ? (PSID)Sid : NULL, SidLength);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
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

/* The lock runs in the logon process, which refuses it when no user is logged on or the workstation is locked already */
BOOL
APIENTRY
NtUserLockWorkStation(VOID)
{
    PW32K_WINDOW Notify;
    PW32K_QUEUE Queue;
    BOOL Done = FALSE;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Notify = W32kFindLogonNotifyWindow();
    Queue = (Notify != NULL) ? W32kWindowQueue(Notify) : NULL;
    if (Queue != NULL)
        Done = W32kPostMessage(Queue, W32kWindowHandle(Notify), W32K_WM_LOGONNOTIFY, W32K_LN_LOCK_WORKSTATION, 0);
    if (!Done)
    {
        /* FIXME: the last error of a lock no logon process can take is not measured */
        W32kSetLastError(ERROR_ACCESS_DENIED);
    }
    W32kLeaveUser();
    return Done;
}
