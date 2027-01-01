/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Foreground priority of the foreground process and of the processes boosted with it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_TAG_FOREGROUND_BOOST 'bF3W'
#define W32K_MAX_FOREGROUND_BOOST 32

typedef struct _W32K_FOREGROUND_BOOST
{
    LIST_ENTRY Link;
    PW32K_WINDOW Window;
    ULONG Count;
    PEPROCESS Processes[W32K_MAX_FOREGROUND_BOOST];
} W32K_FOREGROUND_BOOST, *PW32K_FOREGROUND_BOOST;

typedef struct _W32K_FOREGROUND_BOOST_SESSION
{
    LIST_ENTRY W32kForegroundBoosts;
    PEPROCESS W32kBoosted[W32K_MAX_FOREGROUND_BOOST + 1];
    ULONG W32kBoostedCount;
} W32K_FOREGROUND_BOOST_SESSION;

static
VOID
NTAPI
W32kInitializeForegroundBoostSession(
    _Inout_ PVOID Part)
{
    W32K_FOREGROUND_BOOST_SESSION *Session = Part;

    InitializeListHead(&Session->W32kForegroundBoosts);
}

W32K_DEFINE_SESSION_PART(W32kForegroundBoostSession, W32K_FOREGROUND_BOOST_SESSION, W32kInitializeForegroundBoostSession);

#define W32kForegroundBoostSessionOf() W32K_FULL_SESSION(W32kForegroundBoostSession, W32K_FOREGROUND_BOOST_SESSION)
#define W32kForegroundBoosts (W32kForegroundBoostSessionOf()->W32kForegroundBoosts)
#define W32kBoosted (W32kForegroundBoostSessionOf()->W32kBoosted)
#define W32kBoostedCount (W32kForegroundBoostSessionOf()->W32kBoostedCount)

static
PW32K_FOREGROUND_BOOST
W32kFindForegroundBoost(
    _In_ PW32K_WINDOW Window)
{
    PLIST_ENTRY Entry;
    PW32K_FOREGROUND_BOOST Boost;

    ASSERT(W32kIsUserLockedExclusive());
    for (Entry = W32kForegroundBoosts.Flink; Entry != &W32kForegroundBoosts; Entry = Entry->Flink)
    {
        Boost = CONTAINING_RECORD(Entry, W32K_FOREGROUND_BOOST, Link);
        if (Boost->Window == Window)
            return Boost;
    }
    return NULL;
}

static
BOOLEAN
W32kProcessInSet(
    _In_reads_(Count) PEPROCESS *Set,
    _In_ ULONG Count,
    _In_ PEPROCESS Process)
{
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (Set[Index] == Process)
            return TRUE;
    }
    return FALSE;
}

static
VOID
W32kFreeForegroundBoost(
    _In_ PW32K_FOREGROUND_BOOST Boost)
{
    ULONG Index;

    ASSERT(Boost->Count <= W32K_MAX_FOREGROUND_BOOST);
    for (Index = 0; Index < Boost->Count; Index++)
        ObDereferenceObject(Boost->Processes[Index]);
    ExFreePoolWithTag(Boost, W32K_TAG_FOREGROUND_BOOST);
}

static
VOID
W32kApplyForegroundBoost(
    _In_opt_ PW32K_WINDOW Gone)
{
    PEPROCESS Next[W32K_MAX_FOREGROUND_BOOST + 1];
    PW32K_FOREGROUND_BOOST Boost = NULL;
    PW32K_WINDOW Window;
    ULONG Count = 0;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kBoostedCount <= RTL_NUMBER_OF(W32kBoosted));

    Window = W32kGetForegroundWindow();
    if (Window == Gone)
        Window = NULL;
    if (Window != NULL && Window->Thread != NULL && Window->Thread->Process != NULL)
    {
        Next[Count++] = Window->Thread->Process->Process;
        Boost = W32kFindForegroundBoost(Window);
    }
    if (Boost != NULL)
    {
        for (Index = 0; Index < Boost->Count; Index++)
        {
            if (!W32kProcessInSet(Next, Count, Boost->Processes[Index]))
                Next[Count++] = Boost->Processes[Index];
        }
    }
    ASSERT(Count <= RTL_NUMBER_OF(Next));

    for (Index = 0; Index < Count; Index++)
    {
        ObReferenceObject(Next[Index]);
        if (!W32kProcessInSet(W32kBoosted, W32kBoostedCount, Next[Index]))
            PsSetProcessPriorityByClass(Next[Index], PsProcessPriorityForeground);
    }
    for (Index = 0; Index < W32kBoostedCount; Index++)
    {
        if (!W32kProcessInSet(Next, Count, W32kBoosted[Index]))
            PsSetProcessPriorityByClass(W32kBoosted[Index], PsProcessPriorityBackground);
        ObDereferenceObject(W32kBoosted[Index]);
    }
    RtlCopyMemory(W32kBoosted, Next, Count * sizeof(PEPROCESS));
    W32kBoostedCount = Count;
}

VOID
W32kUpdateForegroundBoost(VOID)
{
    W32kApplyForegroundBoost(NULL);
    W32kCompositionForegroundChanged();
}

VOID
W32kForegroundBoostWindowGone(
    _In_ PW32K_WINDOW Window)
{
    PW32K_FOREGROUND_BOOST Boost;

    ASSERT(W32kIsUserLockedExclusive());
    Boost = W32kFindForegroundBoost(Window);
    if (Boost != NULL)
        RemoveEntryList(&Boost->Link);
    W32kApplyForegroundBoost(Window);
    if (Boost != NULL)
        W32kFreeForegroundBoost(Boost);
}

BOOL
APIENTRY
NtUserSetAdditionalForegroundBoostProcesses(
    _In_ HWND Handle,
    _In_ DWORD Count,
    _In_reads_opt_(Count) HANDLE *UserHandles)
{
    HANDLE Handles[W32K_MAX_FOREGROUND_BOOST];
    PW32K_FOREGROUND_BOOST Boost = NULL;
    PW32K_FOREGROUND_BOOST Previous;
    PW32K_WINDOW Window;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index;

    if (Count > W32K_MAX_FOREGROUND_BOOST || (Count == 0) != (UserHandles == NULL))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Count != 0)
    {
        _SEH2_TRY
        {
            ProbeForRead(UserHandles, Count * sizeof(HANDLE), sizeof(HANDLE));
            RtlCopyMemory(Handles, UserHandles, Count * sizeof(HANDLE));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return FALSE;
        }

        Boost = ExAllocatePoolZero(PagedPool, sizeof(*Boost), W32K_TAG_FOREGROUND_BOOST);
        if (Boost == NULL)
        {
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        for (Index = 0; Index < Count; Index++)
        {
            Status = ObReferenceObjectByHandle(Handles[Index], PROCESS_SET_INFORMATION, *PsProcessType, UserMode,
                                               (PVOID *)&Boost->Processes[Boost->Count], NULL);
            if (!NT_SUCCESS(Status))
            {
                W32kFreeForegroundBoost(Boost);
                W32kSetLastNtError(Status);
                return FALSE;
            }
            Boost->Count++;
        }
    }

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        if (Boost != NULL)
            W32kFreeForegroundBoost(Boost);
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Window->Parent != W32kGetDesktopWindow(Window->Desktop))
    {
        W32kLeaveUser();
        if (Boost != NULL)
            W32kFreeForegroundBoost(Boost);
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Window->Thread == NULL || Window->Thread->Process == NULL ||
        Window->Thread->Process->Process != PsGetCurrentProcess())
    {
        W32kLeaveUser();
        if (Boost != NULL)
            W32kFreeForegroundBoost(Boost);
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    Previous = W32kFindForegroundBoost(Window);
    if (Previous != NULL)
        RemoveEntryList(&Previous->Link);
    if (Boost != NULL)
    {
        Boost->Window = Window;
        InsertTailList(&W32kForegroundBoosts, &Boost->Link);
    }
    if (Window == W32kGetForegroundWindow())
        W32kUpdateForegroundBoost();
    W32kLeaveUser();
    if (Previous != NULL)
        W32kFreeForegroundBoost(Previous);
    return TRUE;
}
