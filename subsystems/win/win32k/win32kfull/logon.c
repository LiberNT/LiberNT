/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Registration of the session's logon process and of the service control manager, and the lock and shutdown requests sent to the logon process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_LN_LOGOFF_CANCELED 0x000B

/* The EWX_ flags between the logon process and csrss; no other caller may set them */
#define W32K_EWX_CALLER_WINLOGON 0x00000200
#define W32K_EWX_INTERNAL 0x00019380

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

BOOL
W32kNotifyLogonProcess(
    _In_ WPARAM Request,
    _In_ LPARAM Parameter)
{
    PW32K_WINDOW Notify;
    PW32K_QUEUE Queue;

    ASSERT(W32kIsUserLockedExclusive());

    Notify = W32kFindLogonNotifyWindow();
    Queue = (Notify != NULL) ? W32kWindowQueue(Notify) : NULL;
    if (Queue == NULL)
        return FALSE;
    return W32kPostMessage(Queue, W32kWindowHandle(Notify), W32K_WM_LOGONNOTIFY, Request, Parameter);
}

/* csrss runs this impersonating the client; the logon process closes the session, so any other caller only hands it the request */
static
NTSTATUS
W32kInitiateShutdown(
    _In_ PETHREAD Client,
    _In_ ULONG Flags)
{
    PEPROCESS Process = PsGetThreadProcess(Client);
    BOOLEAN IsLogonProcess = W32kIsLogonProcess(Process);
    PW32K_PROCESS W32Process;
    PW32K_DESKTOP Input;
    NTSTATUS Status = STATUS_PENDING;

    if (Flags & W32K_EWX_CALLER_WINLOGON)
        return IsLogonProcess ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;

    Flags &= ~W32K_EWX_INTERNAL;
    if (!IsLogonProcess && (Flags & EWX_SHUTDOWN) && !SeSinglePrivilegeCheck(SeExports->SeShutdownPrivilege, UserMode))
        return STATUS_PRIVILEGE_NOT_HELD;

    W32kEnterUserExclusive();
    if (!IsLogonProcess)
    {
        W32Process = PsGetProcessWin32Process(Process);
        Input = W32kGetInputDesktop();
        if (W32Process == NULL || W32Process->WindowStation == NULL)
            Status = STATUS_INVALID_HANDLE;
        else if (!(W32Process->WindowStationAccess & WINSTA_EXITWINDOWS))
            Status = STATUS_ACCESS_DENIED;
        else if (!(Flags & EWX_SHUTDOWN) && (Input == NULL || Input->WindowStation != W32Process->WindowStation))
            Status = STATUS_INVALID_DEVICE_REQUEST;
    }
    /* FIXME: the status of a request no logon process can take is not measured */
    if (Status == STATUS_PENDING && !W32kNotifyLogonProcess(W32K_LN_LOGOFF, (LPARAM)Flags))
        Status = STATUS_NOT_FOUND;
    W32kLeaveUser();
    return Status;
}

static
NTSTATUS
W32kShutdownCanceled(
    _In_ PETHREAD Client,
    _In_ NTSTATUS Reason)
{
    BOOL Posted;

    ASSERT(!NT_SUCCESS(Reason));

    if (!W32kIsLogonProcess(PsGetThreadProcess(Client)))
        return STATUS_ACCESS_DENIED;
    W32kEnterUserExclusive();
    Posted = W32kNotifyLogonProcess(W32K_LN_LOGOFF_CANCELED, (LPARAM)Reason);
    W32kLeaveUser();
    return Posted ? STATUS_SUCCESS : STATUS_NOT_FOUND;
}

NTSTATUS
APIENTRY
NtUserSetInformationThread(
    _In_ HANDLE Thread,
    _In_ DWORD InfoClass,
    _In_reads_bytes_opt_(Size) PVOID Info,
    _In_ ULONG Size)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();
    PETHREAD Client;
    ULONG Value;
    NTSTATUS Status;

    PAGED_CODE();

    if (W32Process == NULL || !(W32Process->Flags & W32K_PROCESS_CSRSS))
        return STATUS_ACCESS_DENIED;
    if (InfoClass != W32K_THREAD_INITIATE_SHUTDOWN && InfoClass != W32K_THREAD_SHUTDOWN_CANCELED)
        return STATUS_INVALID_INFO_CLASS;
    if (Size != sizeof(Value))
        return STATUS_INFO_LENGTH_MISMATCH;
    _SEH2_TRY
    {
        ProbeForRead(Info, sizeof(Value), sizeof(ULONG));
        Value = *(PULONG)Info;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;
    if (InfoClass == W32K_THREAD_SHUTDOWN_CANCELED && NT_SUCCESS((NTSTATUS)Value))
        return STATUS_INVALID_PARAMETER;

    Status = ObReferenceObjectByHandle(Thread, THREAD_SET_INFORMATION, *PsThreadType, UserMode, (PVOID *)&Client, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    if (InfoClass == W32K_THREAD_INITIATE_SHUTDOWN)
        Status = W32kInitiateShutdown(Client, Value);
    else
        Status = W32kShutdownCanceled(Client, (NTSTATUS)Value);
    ObDereferenceObject(Client);
    return Status;
}

/* The lock runs in the logon process, which refuses it when no user is logged on or the workstation is locked already */
BOOL
APIENTRY
NtUserLockWorkStation(VOID)
{
    BOOL Done;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Done = W32kNotifyLogonProcess(W32K_LN_LOCK_WORKSTATION, 0);
    if (!Done)
    {
        /* FIXME: the last error of a lock no logon process can take is not measured */
        W32kSetLastError(ERROR_ACCESS_DENIED);
    }
    W32kLeaveUser();
    return Done;
}
