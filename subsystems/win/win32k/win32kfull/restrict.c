/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     USER handles granted to jobs and the restriction exemption of a process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

/* FIXME: the last errors of a refused grant or exemption stand in until measured */

static
BOOLEAN
W32kIsDeveloperModeEnabled(VOID)
{
    static UNICODE_STRING KeyName =
        RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AppModelUnlock");
    static UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"AllowDevelopmentWithoutDevLicense");
    union
    {
        KEY_VALUE_PARTIAL_INFORMATION Value;
        UCHAR Buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)];
    } Info;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Key;
    ULONG Returned;
    ULONG Enabled = 0;
    NTSTATUS Status;

    PAGED_CODE();

    InitializeObjectAttributes(&Attributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenKey(&Key, KEY_QUERY_VALUE, &Attributes);
    if (!NT_SUCCESS(Status))
        return FALSE;

    Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, &Info, sizeof(Info), &Returned);
    ZwClose(Key);
    if (!NT_SUCCESS(Status) || Info.Value.Type != REG_DWORD || Info.Value.DataLength != sizeof(ULONG))
        return FALSE;

    RtlCopyMemory(&Enabled, Info.Value.Data, sizeof(Enabled));
    return Enabled == 1;
}

BOOL
NTAPI
NtUserUserHandleGrantAccess(
    _In_ HANDLE UserHandle,
    _In_ HANDLE JobHandle,
    _In_ BOOL Grant)
{
    PEPROCESS OwnerProcess;
    HANDLE FullHandle;
    PEJOB Job;
    NTSTATUS Status;
    ULONG Error = ERROR_SUCCESS;

    PAGED_CODE();

    Status = ObReferenceObjectByHandle(JobHandle, JOB_OBJECT_SET_ATTRIBUTES, *PsJobType, UserMode, (PVOID *)&Job, NULL);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }

    if ((PsGetJobUIRestrictionsClass(Job) & JOB_OBJECT_UILIMIT_HANDLES) == 0)
    {
        ObDereferenceObject(Job);
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (PsGetProcessJob(PsGetCurrentProcess()) == Job)
    {
        ObDereferenceObject(Job);
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    W32kEnterUserExclusive();

    Status = W32kQueryUserHandleOwner(UserHandle, &FullHandle, &OwnerProcess);
    if (!NT_SUCCESS(Status))
    {
        Error = ERROR_INVALID_HANDLE;
    }
    else if (OwnerProcess != NULL && PsGetProcessJob(OwnerProcess) == Job)
    {
        Error = ERROR_INVALID_PARAMETER;
    }
    else
    {
        Status = W32kGrantJobUserHandle(Job, FullHandle, Grant != FALSE);
        if (!NT_SUCCESS(Status))
            Error = RtlNtStatusToDosError(Status);
    }

    W32kLeaveUser();
    ObDereferenceObject(Job);

    if (Error != ERROR_SUCCESS)
    {
        W32kSetLastError(Error);
        return FALSE;
    }
    return TRUE;
}

/* FIXME: Developer Mode stands for the developer license the exemption requires, and lifting it is never refused, until measured */
BOOL
NTAPI
NtUserSetProcessRestrictionExemption(
    _In_ BOOL EnableExemption)
{
    PW32K_FULL_PROCESS FullProcess;
    BOOLEAN Allowed;

    PAGED_CODE();

    Allowed = !EnableExemption || W32kIsDeveloperModeEnabled();
    if (!Allowed)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    W32kEnterUserExclusive();
    FullProcess = W32kFullProcess(W32kGetCurrentProcess());
    if (FullProcess == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    /* TODO: the hooks, input attachment and foreground changes between packaged and desktop processes the exemption allows; no process is packaged yet */
    FullProcess->RestrictionExempt = EnableExemption != FALSE;
    W32kLeaveUser();
    return TRUE;
}
