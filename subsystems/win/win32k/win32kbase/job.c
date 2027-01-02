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

/* TODO: JOB_OBJECT_UILIMIT_GLOBALATOMS, an atom table of the job's own, and JOB_OBJECT_UILIMIT_EXITWINDOWS */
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

typedef struct _W32K_JOB_SESSION
{
    LIST_ENTRY W32kJobs;
    LIST_ENTRY W32kProcesses;
    ULONG_PTR W32kJobLock;
    volatile LONG W32kJobCount;
} W32K_JOB_SESSION;

static
VOID
NTAPI
W32kInitializeJobSession(
    _Inout_ PVOID Part)
{
    W32K_JOB_SESSION *Session = Part;

    InitializeListHead(&Session->W32kJobs);
    InitializeListHead(&Session->W32kProcesses);
}

W32K_DEFINE_SESSION_PART(W32kJobSession, W32K_JOB_SESSION, W32kInitializeJobSession);

#define W32kJobSessionOf() W32K_BASE_SESSION(W32kJobSession, W32K_JOB_SESSION)
#define W32kJobs (W32kJobSessionOf()->W32kJobs)
#define W32kProcesses (W32kJobSessionOf()->W32kProcesses)
#define W32kJobLock (W32kJobSessionOf()->W32kJobLock)
#define W32kJobCount (W32kJobSessionOf()->W32kJobCount)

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

VOID
W32kLinkSessionProcess(
    _Inout_ PW32K_PROCESS W32Process)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Process->SessionLink.Flink == NULL);

    InsertTailList(&W32kProcesses, &W32Process->SessionLink);
}

PW32K_PROCESS
W32kNextSessionProcess(
    _In_opt_ PW32K_PROCESS W32Process)
{
    PLIST_ENTRY Entry = W32Process != NULL ? W32Process->SessionLink.Flink : W32kProcesses.Flink;

    ASSERT(W32kIsUserLocked());

    return Entry != &W32kProcesses ? CONTAINING_RECORD(Entry, W32K_PROCESS, SessionLink) : NULL;
}

BOOLEAN
W32kHasJobRestrictions(
    _In_ PEPROCESS Process)
{
    PW32K_JOB W32Job;
    PEJOB Job;
    BOOLEAN Restricted;

    PAGED_CODE();
    ASSERT(Process != NULL);

    if (ReadAcquire(&W32kJobCount) == 0)
        return FALSE;
    Job = PsGetProcessJob(Process);
    if (Job == NULL)
        return FALSE;

    KeEnterCriticalRegion();
    ExAcquirePushLockShared(&W32kJobLock);
    W32Job = W32kFindJobLocked(Job);
    Restricted = W32Job != NULL && W32Job->Restrictions != 0;
    ExReleasePushLockShared(&W32kJobLock);
    KeLeaveCriticalRegion();
    return Restricted;
}

/* user32 reads in its thread flags whether it has to ask before it uses a handle */
static
VOID
W32kPublishJobProcesses(
    _In_ PEJOB Job)
{
    PW32K_PROCESS W32Process;
    PLIST_ENTRY Entry, ThreadEntry;
    KAPC_STATE ApcState;
    BOOLEAN Attached;

    PAGED_CODE();

    W32kEnterUserExclusive();
    for (Entry = W32kProcesses.Flink; Entry != &W32kProcesses; Entry = Entry->Flink)
    {
        W32Process = CONTAINING_RECORD(Entry, W32K_PROCESS, SessionLink);
        if (PsGetProcessJob(W32Process->Process) != Job || IsListEmpty(&W32Process->Threads))
            continue;

        Attached = W32Process->Process != PsGetCurrentProcess();
        if (Attached)
            KeStackAttachProcess(&W32Process->Process->Pcb, &ApcState);
        for (ThreadEntry = W32Process->Threads.Flink; ThreadEntry != &W32Process->Threads;
             ThreadEntry = ThreadEntry->Flink)
        {
            W32kPublishThreadFlags(CONTAINING_RECORD(ThreadEntry, W32K_THREAD, ProcessLink));
        }
        if (Attached)
            KeUnstackDetachProcess(&ApcState);
    }
    W32kLeaveUser();
}

NTSTATUS
NTAPI
W32kJobCallout(
    _In_ PW32_JOB_CALLOUT Parameters)
{
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Parameters != NULL);
    ASSERT(Parameters->Job != NULL);

    switch (Parameters->Event)
    {
        case W32_JOB_SET_UI_RESTRICTIONS:
            Status = W32kSetJobRestrictions(Parameters->Job, (ULONG)(ULONG_PTR)Parameters->Data);
            if (NT_SUCCESS(Status))
                W32kPublishJobProcesses(Parameters->Job);
            return Status;

        case W32_JOB_ADD_PROCESS:
            W32kPublishJobProcesses(Parameters->Job);
            return STATUS_SUCCESS;

        case W32_JOB_TERMINATE:
            return W32kSetJobRestrictions(Parameters->Job, 0);

        default:
            ASSERT(FALSE);
            return STATUS_INVALID_PARAMETER;
    }
}

/* Whether the job of the calling process carries one of the JOB_OBJECT_UILIMIT_* restrictions */
BOOLEAN
NTAPI
W32kIsJobRestricted(
    _In_ ULONG Restriction)
{
    PW32K_JOB W32Job;
    PEJOB Job;
    BOOLEAN Restricted;

    PAGED_CODE();
    ASSERT(Restriction != 0);
    ASSERT((Restriction & (Restriction - 1)) == 0);

    if (ReadAcquire(&W32kJobCount) == 0)
        return FALSE;
    Job = PsGetProcessJob(PsGetCurrentProcess());
    if (Job == NULL)
        return FALSE;

    KeEnterCriticalRegion();
    ExAcquirePushLockShared(&W32kJobLock);
    W32Job = W32kFindJobLocked(Job);
    Restricted = W32Job != NULL && (W32Job->Restrictions & Restriction) != 0;
    ExReleasePushLockShared(&W32kJobLock);
    KeLeaveCriticalRegion();
    return Restricted;
}

/* Secure is the question user32 asks for a handle it reads itself: any restriction then calls for a grant */
/* FIXME: an object with no owner stays usable by every process of a job that restricts handles until measured */
BOOLEAN
W32kIsUserObjectAccessible(
    _In_ HANDLE Handle,
    _In_opt_ PEPROCESS OwnerProcess,
    _In_ BOOLEAN Secure)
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
                 (!Secure && (W32Job->Restrictions & JOB_OBJECT_UILIMIT_HANDLES) == 0) ||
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
    if (W32Job == NULL)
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
