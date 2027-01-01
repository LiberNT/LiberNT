/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     End, protect and redirect threads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

NTSTATUS
NTAPI
RtlpPrepareRemoteCall(
    _In_ HANDLE Process,
    _Inout_ PCONTEXT Context,
    _In_ PVOID CallSite,
    _In_ ULONG ArgumentCount,
    _In_reads_(ArgumentCount) PULONG_PTR Arguments,
    _In_ BOOLEAN PassContext,
    _In_ BOOLEAN AlreadySuspended);

/* Raises STATUS_INVALID_THREAD when the thread belongs to a thread pool: only the pool may end it */
NTSTATUS
NTAPI
TpCheckTerminateWorker(
    _In_opt_ HANDLE Thread)
{
    THREAD_BASIC_INFORMATION Information;
    BOOLEAN IsWorker = FALSE;
    HANDLE QueryHandle;
    NTSTATUS Status;

    if (Thread == NULL)
    {
        IsWorker = NtCurrentTeb()->ThreadPoolData != 0;
    }
    else
    {
        Status = NtDuplicateObject(NtCurrentProcess(), Thread, NtCurrentProcess(), &QueryHandle, THREAD_QUERY_INFORMATION, 0, 0);
        if (!NT_SUCCESS(Status))
            return STATUS_SUCCESS;

        Status = NtQueryInformationThread(QueryHandle, ThreadBasicInformation, &Information, sizeof(Information), NULL);
        NtClose(QueryHandle);
        if (!NT_SUCCESS(Status) ||
            Information.TebBaseAddress == NULL ||
            Information.ClientId.UniqueProcess != NtCurrentTeb()->ClientId.UniqueProcess)
        {
            return STATUS_SUCCESS;
        }

        _SEH2_TRY
        {
            IsWorker = ((PTEB)Information.TebBaseAddress)->ThreadPoolData != 0;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            IsWorker = FALSE;
        }
        _SEH2_END;
    }

    if (IsWorker)
        RtlRaiseStatus(STATUS_INVALID_THREAD);

    return STATUS_SUCCESS;
}

VOID
NTAPI
RtlExitUserThread(
    _In_ NTSTATUS Status)
{
    ULONG LastThread = FALSE;

    NtQueryInformationThread(NtCurrentThread(), ThreadAmILastThread, &LastThread, sizeof(LastThread), NULL);
    if (LastThread)
        RtlExitUserProcess(Status);

    LdrShutdownThread();
    TpCheckTerminateWorker(NULL);

    /* The kernel frees the stack once the thread no longer runs on it */
    NtCurrentTeb()->ReservedPad1 = TRUE;
    NtTerminateThread(NtCurrentThread(), Status);
    ASSERT(FALSE);
}

static
BOOLEAN
RtlpCriticalBreaksEnabled(
    _In_ BOOLEAN NeedBreaks)
{
    return !NeedBreaks || (NtCurrentPeb()->NtGlobalFlag & FLG_ENABLE_SYSTEM_CRIT_BREAKS) != 0;
}

NTSTATUS
__cdecl
RtlSetThreadIsCritical(
    _In_ BOOLEAN NewValue,
    _Out_opt_ PBOOLEAN OldValue,
    _In_ BOOLEAN NeedBreaks)
{
    ULONG BreakOnTermination = 0;

    if (OldValue != NULL)
        *OldValue = FALSE;

    if (!RtlpCriticalBreaksEnabled(NeedBreaks))
        return STATUS_UNSUCCESSFUL;

    if (OldValue != NULL)
    {
        NtQueryInformationThread(NtCurrentThread(), ThreadBreakOnTermination, &BreakOnTermination, sizeof(BreakOnTermination), NULL);
        *OldValue = BreakOnTermination != 0;
    }

    BreakOnTermination = NewValue;
    return NtSetInformationThread(NtCurrentThread(), ThreadBreakOnTermination, &BreakOnTermination, sizeof(BreakOnTermination));
}

NTSTATUS
__cdecl
RtlSetProcessIsCritical(
    _In_ BOOLEAN NewValue,
    _Out_opt_ PBOOLEAN OldValue,
    _In_ BOOLEAN NeedBreaks)
{
    ULONG BreakOnTermination = 0;

    if (OldValue != NULL)
        *OldValue = FALSE;

    if (!RtlpCriticalBreaksEnabled(NeedBreaks))
        return STATUS_UNSUCCESSFUL;

    if (OldValue != NULL)
    {
        NtQueryInformationProcess(NtCurrentProcess(), ProcessBreakOnTermination, &BreakOnTermination, sizeof(BreakOnTermination), NULL);
        *OldValue = BreakOnTermination != 0;
    }

    BreakOnTermination = NewValue;
    return NtSetInformationProcess(NtCurrentProcess(), ProcessBreakOnTermination, &BreakOnTermination, sizeof(BreakOnTermination));
}

NTSTATUS
NTAPI
RtlRemoteCall(
    _In_ HANDLE Process,
    _In_ HANDLE Thread,
    _In_ PVOID CallSite,
    _In_ ULONG ArgumentCount,
    _In_reads_(ArgumentCount) PULONG_PTR Arguments,
    _In_ BOOLEAN PassContext,
    _In_ BOOLEAN AlreadySuspended)
{
    CONTEXT Context;
    NTSTATUS Status;

    if (ArgumentCount > 4)
        return STATUS_INVALID_PARAMETER;

    if (!AlreadySuspended)
    {
        Status = NtSuspendThread(Thread, NULL);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    Context.ContextFlags = CONTEXT_FULL;
    Status = NtGetContextThread(Thread, &Context);
    if (NT_SUCCESS(Status))
        Status = RtlpPrepareRemoteCall(Process, &Context, CallSite, ArgumentCount, Arguments, PassContext, AlreadySuspended);
    if (NT_SUCCESS(Status))
        Status = NtSetContextThread(Thread, &Context);

    if (!AlreadySuspended)
        NtResumeThread(Thread, NULL);

    return Status;
}
