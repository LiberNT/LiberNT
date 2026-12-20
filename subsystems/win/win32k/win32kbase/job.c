/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The desktop restrictions of jobs and the USER handles granted to them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "w32kbasep.h"

#define W32K_TAG_JOB 'jK3W'
#define W32K_JOB_GRANTS_INITIAL 8UL
#define W32K_JOB_NO_GRANT MAXULONG

/* TODO: the restrictions other than JOB_OBJECT_UILIMIT_HANDLES (desktops, display settings, exit, global atoms, clipboard, system parameters) */
/* FIXME: a job is matched to a process through its innermost job only, so the restrictions of an enclosing job are missed */

typedef struct _W32K_JOB
{
    LIST_ENTRY Link;
    PEJOB Job;
    ULONG Restrictions;
    ULONG GrantCount;
    ULONG GrantCapacity;
    PHANDLE Grants;
} W32K_JOB, *PW32K_JOB;

static LIST_ENTRY W32kJobs = { &W32kJobs, &W32kJobs };
static EX_PUSH_LOCK W32kJobLock;
static volatile LONG W32kJobCount;

C_ASSERT(W32K_USER_HANDLE_LIMIT <= MAXULONG / 2);

static
PW32K_JOB
W32kFindJobLocked(
    _In_ PEJOB Job)
{
    PLIST_ENTRY Entry;

    ASSERT(Job != NULL);

    for (Entry = W32kJobs.Flink; Entry != &W32kJobs; Entry = Entry->Flink)
    {
        PW32K_JOB W32Job = CONTAINING_RECORD(Entry, W32K_JOB, Link);

        ASSERT(W32Job->Restrictions != 0);
        ASSERT(W32Job->GrantCount <= W32Job->GrantCapacity);
        if (W32Job->Job == Job)
            return W32Job;
    }
    return NULL;
}

static
ULONG
W32kFindJobGrantLocked(
    _In_ PW32K_JOB W32Job,
    _In_ HANDLE Handle)
{
    ULONG Index;

    ASSERT(W32Job->GrantCount == 0 || W32Job->Grants != NULL);

    for (Index = 0; Index < W32Job->GrantCount; Index++)
    {
        if (W32Job->Grants[Index] == Handle)
            return Index;
    }
    return W32K_JOB_NO_GRANT;
}

static
VOID
W32kFreeJobLocked(
    _Inout_ PW32K_JOB W32Job)
{
    LONG Count;

    RemoveEntryList(&W32Job->Link);
    Count = InterlockedDecrement(&W32kJobCount);
    ASSERT(Count >= 0);

    if (W32Job->Grants != NULL)
        ExFreePoolWithTag(W32Job->Grants, W32K_TAG_JOB);
    ExFreePoolWithTag(W32Job, W32K_TAG_JOB);
}

static
NTSTATUS
W32kSetJobRestrictions(
    _In_ PEJOB Job,
    _In_ ULONG Restrictions)
{
    PW32K_JOB W32Job;
    NTSTATUS Status = STATUS_SUCCESS;
    LONG Count;

    PAGED_CODE();
    ASSERT(Job != NULL);

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&W32kJobLock);

    W32Job = W32kFindJobLocked(Job);
    if (Restrictions == 0)
    {
        if (W32Job != NULL)
            W32kFreeJobLocked(W32Job);
    }
    else if (W32Job != NULL)
    {
        W32Job->Restrictions = Restrictions;
    }
    else
    {
        W32Job = ExAllocatePoolZero(PagedPool, sizeof(*W32Job), W32K_TAG_JOB);
        if (W32Job == NULL)
        {
            Status = STATUS_NO_MEMORY;
        }
        else
        {
            W32Job->Job = Job;
            W32Job->Restrictions = Restrictions;
            InsertTailList(&W32kJobs, &W32Job->Link);
            Count = InterlockedIncrement(&W32kJobCount);
            ASSERT(Count > 0);
        }
    }

    ExReleasePushLockExclusive(&W32kJobLock);
    KeLeaveCriticalRegion();
    return Status;
}

NTSTATUS
NTAPI
W32kJobCallout(
    _In_ PWIN32_JOBCALLOUT_PARAMETERS Parameters)
{
    PAGED_CODE();
    ASSERT(Parameters != NULL);
    ASSERT(Parameters->Job != NULL);

    switch (Parameters->CalloutType)
    {
        case PsW32JobCalloutSetInformation:
            return W32kSetJobRestrictions(Parameters->Job, (ULONG)(ULONG_PTR)Parameters->Data);

        case PsW32JobCalloutAddProcess:
            /* The restrictions of a process are read from its job each time it uses a handle */
            return STATUS_SUCCESS;

        case PsW32JobCalloutTerminate:
            return W32kSetJobRestrictions(Parameters->Job, 0);

        default:
            ASSERT(FALSE);
            return STATUS_INVALID_PARAMETER;
    }
}

/* FIXME: an object with no owner stays usable by every process of a job that restricts handles until measured */
BOOLEAN
W32kIsUserObjectAccessible(
    _In_ HANDLE Handle,
    _In_opt_ PEPROCESS OwnerProcess)
{
    PW32K_JOB W32Job;
    PEJOB Job;
    BOOLEAN Accessible;

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());
    ASSERT(Handle != NULL);

    if (ReadAcquire(&W32kJobCount) == 0)
        return TRUE;

    Job = PsGetProcessJob(PsGetCurrentProcess());
    if (Job == NULL || OwnerProcess == NULL)
        return TRUE;
    if (PsGetProcessJob(OwnerProcess) == Job)
        return TRUE;

    KeEnterCriticalRegion();
    ExAcquirePushLockShared(&W32kJobLock);

    W32Job = W32kFindJobLocked(Job);
    Accessible = W32Job == NULL ||
                 (W32Job->Restrictions & JOB_OBJECT_UILIMIT_HANDLES) == 0 ||
                 W32kFindJobGrantLocked(W32Job, Handle) != W32K_JOB_NO_GRANT;

    ExReleasePushLockShared(&W32kJobLock);
    KeLeaveCriticalRegion();
    return Accessible;
}

NTSTATUS
NTAPI
W32kGrantJobUserHandle(
    _In_ PEJOB Job,
    _In_ HANDLE Handle,
    _In_ BOOLEAN Grant)
{
    PW32K_JOB W32Job;
    PHANDLE Grants;
    ULONG Capacity;
    ULONG Index;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Job != NULL);
    ASSERT(Handle != NULL);

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&W32kJobLock);

    W32Job = W32kFindJobLocked(Job);
    if (W32Job == NULL || (W32Job->Restrictions & JOB_OBJECT_UILIMIT_HANDLES) == 0)
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    else
    {
        Index = W32kFindJobGrantLocked(W32Job, Handle);
        if (!Grant && Index != W32K_JOB_NO_GRANT)
        {
            ASSERT(W32Job->GrantCount > 0);
            W32Job->GrantCount--;
            W32Job->Grants[Index] = W32Job->Grants[W32Job->GrantCount];
        }
        else if (Grant && Index == W32K_JOB_NO_GRANT)
        {
            if (W32Job->GrantCount >= W32K_USER_HANDLE_LIMIT)
            {
                Status = STATUS_QUOTA_EXCEEDED;
            }
            else if (W32Job->GrantCount == W32Job->GrantCapacity)
            {
                Capacity = W32Job->GrantCapacity != 0 ? W32Job->GrantCapacity * 2 : W32K_JOB_GRANTS_INITIAL;
                ASSERT(Capacity > W32Job->GrantCount);
                Grants = ExAllocatePoolZero(PagedPool, Capacity * sizeof(HANDLE), W32K_TAG_JOB);
                if (Grants == NULL)
                {
                    Status = STATUS_NO_MEMORY;
                }
                else
                {
                    if (W32Job->Grants != NULL)
                    {
                        RtlCopyMemory(Grants, W32Job->Grants, W32Job->GrantCount * sizeof(HANDLE));
                        ExFreePoolWithTag(W32Job->Grants, W32K_TAG_JOB);
                    }
                    W32Job->Grants = Grants;
                    W32Job->GrantCapacity = Capacity;
                }
            }

            if (NT_SUCCESS(Status))
            {
                ASSERT(W32Job->GrantCount < W32Job->GrantCapacity);
                W32Job->Grants[W32Job->GrantCount] = Handle;
                W32Job->GrantCount++;
            }
        }
    }

    ExReleasePushLockExclusive(&W32kJobLock);
    KeLeaveCriticalRegion();
    return Status;
}
