/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Session state, the USER lock, the calling thread's last error
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "w32kbasep.h"
#include "dxgk/wddm_bridge.h"
#include <pseh/pseh2.h>

#define NDEBUG
#include <debug.h>

W32K_SESSION W32kSession;

static volatile LONG W32kBaseStarted;

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(RegistryPath);
    return STATUS_SUCCESS;
}

W32K_FULL_CALLBACKS W32kFullCallbacks;

VOID
NTAPI
W32kRegisterFullCallbacks(
    _In_ const W32K_FULL_CALLBACKS *Callbacks)
{
    PAGED_CODE();
    ASSERT(W32kFullCallbacks.ThreadExit == NULL);
    ASSERT(Callbacks->ThreadExit != NULL);
    ASSERT(Callbacks->ProcessExit != NULL);
    ASSERT(Callbacks->DesktopCreate != NULL);
    ASSERT(Callbacks->DesktopDelete != NULL);
    ASSERT(Callbacks->WindowStationDelete != NULL);
    ASSERT(Callbacks->TopLevelWindow != NULL);

    W32kFullCallbacks = *Callbacks;
}

PW32K_DESKTOP
NTAPI
W32kGetInputDesktop(VOID)
{
    ASSERT(W32kIsUserLocked());
    return W32kSession.InputDesktop;
}

NTSTATUS
NTAPI
W32kBaseInitialize(VOID)
{
    NTSTATUS Status;
    LONG Started;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Started = InterlockedCompareExchange(&W32kBaseStarted, 1, 0);
    if (Started != 0)
        return STATUS_SUCCESS;

    W32kSession.SessionId = PsGetCurrentProcessSessionId();
    Status = ExInitializeResourceLite(&W32kSession.UserLock);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = W32kInitializeUserHandles();
    if (!NT_SUCCESS(Status))
        return Status;

    Status = W32kInitializeDesktopHeaps();
    if (!NT_SUCCESS(Status))
        return Status;

    Status = W32kInitializeGdiHandles();
    if (!NT_SUCCESS(Status))
        return Status;
    W32kInitializeRegions();

    return W32kEngInitialize();
}

NTSTATUS
NTAPI
W32kBaseCalloutDispatch(
    _In_opt_ PVOID Context,
    _In_opt_ PVOID Operation,
    _In_opt_ PVOID Parameters)
{
    PW32_PROCESS_CALLOUT Process;
    PW32_THREAD_CALLOUT Thread;
    PW32_ATOM_TABLE_CALLOUT AtomTable;

    UNREFERENCED_PARAMETER(Context);
    ASSERT(Parameters != NULL);

    switch ((W32_CALLOUT_OPERATION)(ULONG_PTR)Operation)
    {
        case W32CalloutProcess:
            Process = Parameters;
            return W32kProcessCallout(Process->Process, (Process->Flags & W32_PROCESS_STARTING) != 0);

        case W32CalloutThread:
            Thread = Parameters;
            return W32kThreadCallout(Thread->Thread, Thread->Event);

        case W32CalloutGlobalAtomTable:
            AtomTable = Parameters;
            AtomTable->Table = W32kGlobalAtomTableCallout();
            return STATUS_SUCCESS;

        case W32CalloutJob:
            return W32kJobCallout(Parameters);

        case W32CalloutDesktopOpen:
            return W32kDesktopOpen(Parameters);

        case W32CalloutDesktopOkToClose:
            return W32kDesktopOkToClose(Parameters);

        case W32CalloutDesktopClose:
            return W32kDesktopClose(Parameters);

        case W32CalloutDesktopDelete:
            return W32kDesktopDelete(Parameters);

        case W32CalloutWindowStationOkToClose:
            return W32kWindowStationOkToClose(Parameters);

        case W32CalloutWindowStationClose:
            return W32kWindowStationClose(Parameters);

        case W32CalloutWindowStationDelete:
            return W32kWindowStationDelete(Parameters);

        case W32CalloutWindowStationParse:
            return W32kWindowStationParse(Parameters);

        case W32CalloutWindowStationOpen:
            return W32kWindowStationOpen(Parameters);

        case W32CalloutPowerEvent:
            /* TODO: power events are not handled */
            return STATUS_SUCCESS;

        case W32CalloutBatchFlush:
            return STATUS_SUCCESS;

        case W32CalloutRawInputManagerOpen:
        case W32CalloutRawInputManagerOkToClose:
        case W32CalloutRawInputManagerClose:
            /* TODO: the window manager keeps no raw input manager objects */
            return STATUS_SUCCESS;

        default:
            return STATUS_NOT_IMPLEMENTED;
    }
}

VOID
NTAPI
W32kBaseSetServiceTable(
    _In_reads_(Count) PULONG_PTR Services,
    _In_reads_(Count) PUCHAR Arguments,
    _In_reads_(Count) const PCSTR *Names,
    _In_ ULONG Count)
{
    PAGED_CODE();
    WddmBridgeSetServiceTable(Services, Arguments, Names, Count);
}

VOID
NTAPI
W32kEnterUserExclusive(VOID)
{
    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&W32kSession.UserLock, TRUE);
}

VOID
NTAPI
W32kEnterUserShared(VOID)
{
    KeEnterCriticalRegion();
    ExAcquireResourceSharedLite(&W32kSession.UserLock, TRUE);
}

VOID
NTAPI
W32kLeaveUser(VOID)
{
    ASSERT(ExIsResourceAcquiredSharedLite(&W32kSession.UserLock) != 0);
    ExReleaseResourceLite(&W32kSession.UserLock);
    KeLeaveCriticalRegion();
}

ULONG
NTAPI
W32kLeaveUserForCallout(VOID)
{
    ULONG Depth;
    ULONG Index;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&W32kSession.UserLock));
    Depth = ExIsResourceAcquiredSharedLite(&W32kSession.UserLock);
    ASSERT(Depth != 0);

    for (Index = 0; Index < Depth; Index++)
    {
        ExReleaseResourceLite(&W32kSession.UserLock);
        KeLeaveCriticalRegion();
    }
    ASSERT(ExIsResourceAcquiredSharedLite(&W32kSession.UserLock) == 0);
    return Depth;
}

VOID
NTAPI
W32kEnterUserAfterCallout(
    _In_ ULONG Depth)
{
    ULONG Index;

    ASSERT(Depth != 0);
    ASSERT(ExIsResourceAcquiredSharedLite(&W32kSession.UserLock) == 0);

    for (Index = 0; Index < Depth; Index++)
        W32kEnterUserExclusive();
    ASSERT(ExIsResourceAcquiredSharedLite(&W32kSession.UserLock) == Depth);
}

BOOLEAN
NTAPI
W32kIsUserLockedExclusive(VOID)
{
    return ExIsResourceAcquiredExclusiveLite(&W32kSession.UserLock);
}

BOOLEAN
NTAPI
W32kIsUserLocked(VOID)
{
    return ExIsResourceAcquiredSharedLite(&W32kSession.UserLock) != 0;
}

VOID
NTAPI
W32kSetLastError(
    _In_ ULONG Error)
{
    PTEB Teb;
    struct _TEB32 *Teb32;

    Teb = PsGetCurrentThreadTeb();
    if (Teb == NULL || PsIsSystemThread(PsGetCurrentThread()))
        return;

    _SEH2_TRY
    {
        Teb->LastErrorValue = Error;
        if (PsGetCurrentProcessWow64Process() != NULL)
        {
            Teb32 = (struct _TEB32 *)((PUCHAR)Teb + Teb->WowTebOffset);
            ProbeForWrite(&Teb32->LastErrorValue, sizeof(Teb32->LastErrorValue), sizeof(ULONG));
            Teb32->LastErrorValue = Error;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
    }
    _SEH2_END;
}

VOID
NTAPI
W32kSetLastNtError(
    _In_ NTSTATUS Status)
{
    W32kSetLastError(RtlNtStatusToDosError(Status));
}
