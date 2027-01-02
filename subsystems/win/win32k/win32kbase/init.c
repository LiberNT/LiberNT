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

#define W32K_TAG_BASE_SESSION 'SB3W'

typedef struct _W32K_SESSION_BLOCK
{
    W32K_SESSION Session;
} W32K_SESSION_BLOCK;

W32K_DEFINE_SESSION_PART(W32kSessionBlock, W32K_SESSION_BLOCK, NULL);

W32K_DECLARE_SESSION_PART(W32kUserHandleSession);
W32K_DECLARE_SESSION_PART(W32kInputSession);
W32K_DECLARE_SESSION_PART(W32kPdevSession);
W32K_DECLARE_SESSION_PART(W32kDriverSession);
W32K_DECLARE_SESSION_PART(W32kJobSession);
W32K_DECLARE_SESSION_PART(W32kMonitorSession);
W32K_DECLARE_SESSION_PART(W32kDisplayLayoutSession);
W32K_DECLARE_SESSION_PART(W32kPhysicalMonitorSession);
W32K_DECLARE_SESSION_PART(W32kDesktopIdSession);
W32K_DECLARE_SESSION_PART(W32kLayoutSession);
W32K_DECLARE_SESSION_PART(W32kGdiHandleSession);
W32K_DECLARE_SESSION_PART(W32kSysParamSession);
W32K_DECLARE_SESSION_PART(W32kDCompSession);

static const PCW32K_SESSION_PART W32kBaseSessionParts[] =
{
    &W32kSessionBlockPart,
    &W32kUserHandleSessionPart,
    &W32kInputSessionPart,
    &W32kPdevSessionPart,
    &W32kDriverSessionPart,
    &W32kJobSessionPart,
    &W32kMonitorSessionPart,
    &W32kDisplayLayoutSessionPart,
    &W32kPhysicalMonitorSessionPart,
    &W32kDesktopIdSessionPart,
    &W32kLayoutSessionPart,
    &W32kGdiHandleSessionPart,
    &W32kSysParamSessionPart,
    &W32kDCompSessionPart,
};

static ULONG W32kBaseSessionSize;

PW32K_SESSION
W32kCurrentSession(VOID)
{
    return &W32K_BASE_SESSION(W32kSessionBlock, W32K_SESSION_BLOCK)->Session;
}

/* The first call lays the parts out; the session driver entry makes every call one at a time */
NTSTATUS
NTAPI
W32kCreateSessionArea(
    _In_reads_(Count) const PCW32K_SESSION_PART *Parts,
    _In_ ULONG Count,
    _Inout_ PULONG Size,
    _In_ ULONG Tag,
    _Outptr_ PVOID *Created)
{
    ULONG Offset;
    ULONG Index;
    PVOID Area;

    PAGED_CODE();
    ASSERT(Parts != NULL && Count != 0);
    ASSERT(Size != NULL && Created != NULL);
    *Created = NULL;

    if (*Size == 0)
    {
        Offset = 0;
        for (Index = 0; Index < Count; Index++)
        {
            ASSERT(Parts[Index]->Size != 0 && Parts[Index]->Offset != NULL);
            ASSERT(Parts[Index]->Size <= MAXULONG - MEMORY_ALLOCATION_ALIGNMENT - Offset);
            *Parts[Index]->Offset = Offset;
            Offset += (ULONG)ALIGN_UP_BY(Parts[Index]->Size, MEMORY_ALLOCATION_ALIGNMENT);
        }
        *Size = Offset;
    }
    ASSERT(*Size != 0);

    Area = ExAllocatePoolZero(NonPagedPoolNx, *Size, Tag);
    if (Area == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    for (Index = 0; Index < Count; Index++)
    {
        ASSERT(*Parts[Index]->Offset + Parts[Index]->Size <= *Size);
        if (Parts[Index]->Initialize != NULL)
            Parts[Index]->Initialize((PUCHAR)Area + *Parts[Index]->Offset);
    }

    *Created = Area;
    return STATUS_SUCCESS;
}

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
    ASSERT(Callbacks->ThreadExit != NULL);
    ASSERT(Callbacks->ProcessExit != NULL);
    ASSERT(Callbacks->DesktopCreate != NULL);
    ASSERT(Callbacks->DesktopDelete != NULL);
    ASSERT(Callbacks->WindowStationDelete != NULL);
    ASSERT(Callbacks->TopLevelWindow != NULL);

    /* Every session registers the same table */
    if (W32kFullCallbacks.ThreadExit != NULL)
    {
        ASSERT(RtlEqualMemory(&W32kFullCallbacks, Callbacks, sizeof(*Callbacks)));
        return;
    }

    W32kFullCallbacks = *Callbacks;
}

PW32K_DESKTOP
NTAPI
W32kGetInputDesktop(VOID)
{
    ASSERT(W32kIsUserLocked());
    return W32kSession.InputDesktop;
}

/* Without the user lock the answer may be old by the time it is used */
BOOLEAN
NTAPI
W32kIsInputDesktop(
    _In_ PVOID Desktop)
{
    PVOID Input = ReadPointerNoFence((PVOID volatile *)&W32kSession.InputDesktop);

    /* Until the console has its first desktop all of them draw; a session without the console never has one */
    return Input == Desktop || (Input == NULL && W32kSessionOwnsConsole());
}

/* Programs know these atoms by number: each takes the next free one of a new table, from 0xC001 on */
static const PCWSTR W32kFixedGlobalAtoms[] =
{
    L"StdExit", L"StdNewDocument", L"StdOpenDocument", L"StdEditDocument", L"StdNewfromTemplate", L"StdCloseDocument",
    L"StdShowItem", L"StdDoVerbItem", L"System", L"OLEsystem", L"StdDocumentName", L"Protocols", L"Topics", L"Formats",
    L"Status", L"EditEnvItems", L"True", L"False", L"Change", L"Save", L"Close", L"MSDraw", L"CC32SubclassInfo"
};

NTSTATUS
NTAPI
W32kAddFixedAtoms(
    _Inout_ PVOID Table,
    _In_reads_(Count) const PCWSTR *Names,
    _In_ ULONG Count)
{
    ULONG Index;
    RTL_ATOM Atom;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Table != NULL);

    for (Index = 0; Index < Count; Index++)
    {
        Status = RtlAddAtomToAtomTable(Table, (PWSTR)Names[Index], &Atom);
        if (!NT_SUCCESS(Status))
            return Status;
        ASSERT(Atom == 0xC001 + Index);
        Status = RtlPinAtomInAtomTable(Table, Atom);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
W32kBaseInitialize(
    _In_ PDRIVER_OBJECT DriverObject)
{
    PW32K_SESSION_STATE State;
    PVOID Area;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    State = W32GetSessionState();
    ASSERT(State != NULL);
    if (State == NULL)
        return STATUS_INVALID_PARAMETER;
    ASSERT(State->UserState == NULL);

    Status = W32kCreateSessionArea(W32kBaseSessionParts, RTL_NUMBER_OF(W32kBaseSessionParts), &W32kBaseSessionSize,
                                   W32K_TAG_BASE_SESSION, &Area);
    if (!NT_SUCCESS(Status))
        return Status;
    WritePointerRelease((PVOID volatile *)&State->UserState, Area);
    ASSERT(W32kBaseSessionArea() == Area);

    W32kSession.SessionId = State->SessionId;
    Status = ExInitializeResourceLite(&W32kSession.UserLock);
    if (!NT_SUCCESS(Status))
        return Status;
    ExInitializeFastMutex(&W32kSession.PowerRequestLock);
    InitializeListHead(&W32kSession.PowerRequests);
    InitializeListHead(&W32kSession.Desktops);
    W32kSession.DisplayState = PowerMonitorOn;
    Status = RtlCreateAtomTable(0, (PRTL_ATOM_TABLE *)&W32kSession.AtomTable);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = W32kAddFixedAtoms(W32kSession.AtomTable, W32kFixedGlobalAtoms, RTL_NUMBER_OF(W32kFixedGlobalAtoms));
    if (!NT_SUCCESS(Status))
        return Status;

    Status = W32kInitializeDisplayDevices(DriverObject);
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
            return W32kPowerEventCallout(Parameters);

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
