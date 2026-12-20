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

VOID
NTAPI
W32kBaseGetCallouts(
    _Out_ PWIN32_CALLOUTS_FPNS Callouts)
{
    PAGED_CODE();
    ASSERT(Callouts != NULL);

    RtlZeroMemory(Callouts, sizeof(*Callouts));
    Callouts->ProcessCallout = W32kProcessCallout;
    Callouts->ThreadCallout = W32kThreadCallout;
    Callouts->GlobalAtomTableCallout = W32kGlobalAtomTableCallout;
    Callouts->DesktopOpenProcedure = (PKWIN32_SESSION_CALLOUT)W32kDesktopOpen;
    Callouts->DesktopOkToCloseProcedure = (PKWIN32_SESSION_CALLOUT)W32kDesktopOkToClose;
    Callouts->DesktopCloseProcedure = (PKWIN32_SESSION_CALLOUT)W32kDesktopClose;
    Callouts->DesktopDeleteProcedure = (PKWIN32_SESSION_CALLOUT)W32kDesktopDelete;
    Callouts->WindowStationOkToCloseProcedure = (PKWIN32_SESSION_CALLOUT)W32kWindowStationOkToClose;
    Callouts->WindowStationCloseProcedure = (PKWIN32_SESSION_CALLOUT)W32kWindowStationClose;
    Callouts->WindowStationDeleteProcedure = (PKWIN32_SESSION_CALLOUT)W32kWindowStationDelete;
    Callouts->WindowStationParseProcedure = (PKWIN32_SESSION_CALLOUT)W32kWindowStationParse;
    Callouts->WindowStationOpenProcedure = (PKWIN32_SESSION_CALLOUT)W32kWindowStationOpen;
    Callouts->JobCallout = W32kJobCallout;
    /* TODO: the power event, power state, batch flush and data collection callouts */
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

    Teb = PsGetCurrentThreadTeb();
    if (Teb == NULL || PsIsSystemThread(PsGetCurrentThread()))
        return;

    _SEH2_TRY
    {
        Teb->LastErrorValue = Error;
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
