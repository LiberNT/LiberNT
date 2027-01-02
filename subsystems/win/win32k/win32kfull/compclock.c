/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The compositor clock of the session: frame ids, frame and target statistics, boosts and clock waits
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "composep.h"
#include <ntstrsafe.h>
#include <libernt/ntdcomp.h>

#define W32K_CLOCK_DEFAULT_HZ 60

C_ASSERT(NTDCOMP_MAX_CLOCK_WAIT_OBJECTS + 1 <= MAXIMUM_WAIT_OBJECTS);

/* FIXME: the clock times are taken as performance counter ticks; the unit Windows 11 reports is not measured */
static
ULONGLONG
W32kClockNow(
    _Out_opt_ PULONGLONG Frequency)
{
    LARGE_INTEGER Ticks;
    LARGE_INTEGER Rate;

    Ticks = KeQueryPerformanceCounter(&Rate);
    if (Frequency != NULL)
        *Frequency = (ULONGLONG)Rate.QuadPart;
    return (ULONGLONG)Ticks.QuadPart;
}

static
PW32K_CLOCK_FRAME
W32kClockFindFrame(
    _In_ PW32K_COMPOSE_SESSION State,
    _In_ ULONGLONG FrameId)
{
    PW32K_CLOCK_FRAME Frame;

    if (FrameId == 0 || FrameId > State->ClockCreated)
        return NULL;
    Frame = &State->ClockFrames[FrameId % W32K_CLOCK_FRAMES];
    return (Frame->FrameId == FrameId) ? Frame : NULL;
}

/* A frame starts when the compositor pulls it: the clock ticks */
VOID
W32kClockFrameStarted(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ PW32K_PDEV Pdev)
{
    PW32K_CLOCK_FRAME Frame;
    ULONGLONG Frequency;
    ULONGLONG Now;
    ULONG Refresh;
    WCHAR Device[32];
    LUID Luid;
    ULONG Source;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (State->ClockTargetDisplay != Pdev->DeviceNumber + 1)
    {
        State->ClockTargetDisplay = Pdev->DeviceNumber + 1;
        State->ClockTargetKnown = FALSE;
        if (NT_SUCCESS(RtlStringCbPrintfW(Device, sizeof(Device), L"\\\\.\\DISPLAY%lu", Pdev->DeviceNumber + 1)) &&
            NT_SUCCESS(W32kQueryDisplaySource(Device, &Luid, &Source)))
        {
            State->ClockAdapterLuid = Luid;
            State->ClockSourceId = Source;
            State->ClockTargetKnown = TRUE;
        }
    }
    /* A refresh rate of 0 or 1 is the hardware default */
    Refresh = Pdev->GdiInfo.ulVRefresh;
    if (Refresh <= 1)
        Refresh = W32K_CLOCK_DEFAULT_HZ;
    Now = W32kClockNow(&Frequency);

    W32kLockDamage(State);
    State->ClockCreated++;
    ASSERT(State->ClockCreated != 0);
    Frame = &State->ClockFrames[State->ClockCreated % W32K_CLOCK_FRAMES];
    Frame->FrameId = State->ClockCreated;
    Frame->Start = Now;
    Frame->Period = Frequency / Refresh;
    Frame->Target = Now + Frame->Period;
    Frame->Presented = FALSE;
    W32kUnlockDamage(State);
    if (State->ClockTick != NULL)
        KePulseEvent(State->ClockTick, IO_NO_INCREMENT, FALSE);
}

/* FIXME: a pulled frame counts as confirmed and completed when the compositor reports it presented */
VOID
W32kClockFramePresented(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    PW32K_CLOCK_FRAME Frame;

    ASSERT(State->ClockCompleted <= State->ClockCreated);

    if (State->ClockCreated == State->ClockCompleted)
        return;
    State->ClockCompleted = State->ClockCreated;
    State->ClockLastPresent = W32kClockNow(NULL);
    State->ClockPresents++;
    Frame = W32kClockFindFrame(State, State->ClockCompleted);
    if (Frame != NULL)
        Frame->Presented = TRUE;
}

NTSTATUS
APIENTRY
NtDCompositionGetFrameId(
    _In_ ULONG Type,
    _Out_ PULONG64 UserFrameId)
{
    PW32K_COMPOSE_SESSION State;
    ULONGLONG FrameId;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (Type > NTDCOMP_FRAME_ID_COMPLETED || UserFrameId == NULL)
        return STATUS_INVALID_PARAMETER;
    W32kEnterUserShared();
    State = W32kComposeState();
    W32kLockDamage(State);
    FrameId = (Type == NTDCOMP_FRAME_ID_CREATED) ? State->ClockCreated : State->ClockCompleted;
    W32kUnlockDamage(State);
    W32kLeaveUser();
    _SEH2_TRY
    {
        ProbeForWrite(UserFrameId, sizeof(*UserFrameId), sizeof(ULONG));
        *UserFrameId = FrameId;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

/* The session has one target until the clock follows every display: the primary display's source */
static
BOOLEAN
W32kClockTarget(
    _In_ PW32K_COMPOSE_SESSION State,
    _Out_ NTDCOMP_TARGET_ID *Target)
{
    RtlZeroMemory(Target, sizeof(*Target));
    if (!State->ClockTargetKnown)
        return FALSE;
    Target->DisplayAdapterLuid = State->ClockAdapterLuid;
    Target->RenderAdapterLuid = State->ClockAdapterLuid;
    Target->VidPnSourceId = State->ClockSourceId;
    /* TODO: the target of the source, the other displays and a unique id per target */
    Target->VidPnTargetId = State->ClockSourceId;
    return TRUE;
}

/* FIXME: the status for a frame that is no longer kept is not measured */
/* FIXME: the frame id takes one argument slot, so a 32-bit caller passes its low part; a pointer is not ruled out */
NTSTATUS
APIENTRY
NtDCompositionGetStatistics(
    _In_ ULONG_PTR FrameId,
    _Out_ NTDCOMP_FRAME_STATS *UserStats,
    _In_ UINT TargetCount,
    _Out_writes_opt_(TargetCount) NTDCOMP_TARGET_ID *UserTargets,
    _Out_opt_ UINT *UserActual)
{
    PW32K_COMPOSE_SESSION State;
    PW32K_CLOCK_FRAME Frame;
    NTDCOMP_FRAME_STATS Stats;
    NTDCOMP_TARGET_ID Target;
    UINT Actual = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (UserStats == NULL || (TargetCount != 0 && UserTargets == NULL))
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(&Stats, sizeof(Stats));
    W32kEnterUserShared();
    State = W32kComposeState();
    W32kLockDamage(State);
    Frame = W32kClockFindFrame(State, FrameId);
    if (Frame != NULL)
    {
        Stats.StartTime = Frame->Start;
        Stats.TargetTime = Frame->Target;
        Stats.FramePeriod = Frame->Period;
        Actual = W32kClockTarget(State, &Target) ? 1 : 0;
    }
    W32kUnlockDamage(State);
    W32kLeaveUser();
    if (Frame == NULL)
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        ProbeForWrite(UserStats, sizeof(*UserStats), sizeof(ULONG));
        *UserStats = Stats;
        if (Actual != 0 && TargetCount != 0)
        {
            ProbeForWrite(UserTargets, sizeof(*UserTargets), sizeof(ULONG));
            *UserTargets = Target;
        }
        if (UserActual != NULL)
        {
            ProbeForWrite(UserActual, sizeof(*UserActual), sizeof(ULONG));
            *UserActual = Actual;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

/* A target matches as the dcomptypes.h comparison does: a unique id of 0 matches any */
static
BOOLEAN
W32kClockTargetMatches(
    _In_ const NTDCOMP_TARGET_ID *Known,
    _In_ const NTDCOMP_TARGET_ID *Asked)
{
    return Known->DisplayAdapterLuid.LowPart == Asked->DisplayAdapterLuid.LowPart &&
           Known->DisplayAdapterLuid.HighPart == Asked->DisplayAdapterLuid.HighPart &&
           Known->RenderAdapterLuid.LowPart == Asked->RenderAdapterLuid.LowPart &&
           Known->RenderAdapterLuid.HighPart == Asked->RenderAdapterLuid.HighPart &&
           Known->VidPnSourceId == Asked->VidPnSourceId && Known->VidPnTargetId == Asked->VidPnTargetId &&
           (Known->UniqueId == Asked->UniqueId || Known->UniqueId == 0 || Asked->UniqueId == 0);
}

/* FIXME: the refresh counts and the status of an unknown target are not measured */
NTSTATUS
APIENTRY
NtDCompositionGetTargetStatistics(
    _In_ ULONG_PTR FrameId,
    _In_ const NTDCOMP_TARGET_ID *UserTarget,
    _Out_ NTDCOMP_TARGET_STATS *UserStats)
{
    PW32K_COMPOSE_SESSION State;
    PW32K_CLOCK_FRAME Frame;
    NTDCOMP_TARGET_STATS Stats;
    NTDCOMP_TARGET_ID Asked;
    NTDCOMP_TARGET_ID Known;
    BOOLEAN Matches = FALSE;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (UserTarget == NULL || UserStats == NULL)
        return STATUS_INVALID_PARAMETER;
    _SEH2_TRY
    {
        ProbeForRead((PVOID)UserTarget, sizeof(*UserTarget), sizeof(ULONG));
        Asked = *UserTarget;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Stats, sizeof(Stats));
    W32kEnterUserShared();
    State = W32kComposeState();
    W32kLockDamage(State);
    Frame = W32kClockFindFrame(State, FrameId);
    if (Frame != NULL && W32kClockTarget(State, &Known) && W32kClockTargetMatches(&Known, &Asked))
    {
        Matches = TRUE;
        Stats.OutstandingPresents = (State->ClockCreated > State->ClockCompleted) ? 1 : 0;
        Stats.PresentTime = State->ClockLastPresent;
        Stats.VblankDuration = Frame->Period;
        Stats.PresentedStats.PresentCount = State->ClockPresents;
        Stats.PresentedStats.RefreshCount = State->ClockPresents;
        Stats.PresentedStats.Time = State->ClockLastPresent;
        Stats.CompletedStats = Stats.PresentedStats;
    }
    W32kUnlockDamage(State);
    W32kLeaveUser();
    if (Frame == NULL || !Matches)
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        ProbeForWrite(UserStats, sizeof(*UserStats), sizeof(ULONG));
        *UserStats = Stats;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

NTSTATUS
APIENTRY
NtDCompositionBoostCompositorClock(
    _In_ BOOL Enable)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Enable);
    /* TODO: a boost that raises the compositor's frame rate; it composes at the display rate meanwhile */
    return STATUS_SUCCESS;
}

/* The wait ends with the index of the signalled handle, with Count when the clock ticks, or with a timeout */
static
NTSTATUS
W32kClockReferenceWaitObject(
    _In_ HANDLE Handle,
    _Out_ PVOID *Object)
{
    POBJECT_TYPE Types[4];
    NTSTATUS Status = STATUS_OBJECT_TYPE_MISMATCH;
    ULONG Index;

    PAGED_CODE();

    /* FIXME: the objects a clock wait takes are not measured: events, semaphores, processes and threads */
    Types[0] = *ExEventObjectType;
    Types[1] = *ExSemaphoreObjectType;
    Types[2] = *PsProcessType;
    Types[3] = *PsThreadType;
    *Object = NULL;
    for (Index = 0; Index < RTL_NUMBER_OF(Types); Index++)
    {
        Status = ObReferenceObjectByHandle(Handle, SYNCHRONIZE, Types[Index], UserMode, Object, NULL);
        if (Status != STATUS_OBJECT_TYPE_MISMATCH)
            break;
    }
    if (!NT_SUCCESS(Status))
        *Object = NULL;
    return Status;
}

/* FIXME: with no compositor attached the clock does not tick, and a wait without handles lasts until its timeout */
NTSTATUS
APIENTRY
NtDCompositionWaitForCompositorClock(
    _In_ UINT Count,
    _In_reads_opt_(Count) const HANDLE *UserHandles,
    _In_ DWORD TimeoutMs)
{
    HANDLE Handles[NTDCOMP_MAX_CLOCK_WAIT_OBJECTS];
    PVOID Objects[NTDCOMP_MAX_CLOCK_WAIT_OBJECTS + 1];
    PKWAIT_BLOCK WaitBlocks;
    LARGE_INTEGER Timeout;
    PKEVENT Tick;
    UINT Referenced = 0;
    UINT Index;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (Count > NTDCOMP_MAX_CLOCK_WAIT_OBJECTS || (Count != 0 && UserHandles == NULL))
        return STATUS_INVALID_PARAMETER;
    if (Count != 0)
    {
        _SEH2_TRY
        {
            ProbeForRead((PVOID)UserHandles, Count * sizeof(HANDLE), sizeof(ULONG));
            RtlCopyMemory(Handles, UserHandles, Count * sizeof(HANDLE));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
            return Status;
    }
    WaitBlocks = ExAllocatePoolZero(NonPagedPoolNx, (Count + 1) * sizeof(KWAIT_BLOCK), W32K_TAG_COMPOSE);
    if (WaitBlocks == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    for (Index = 0; Index < Count && NT_SUCCESS(Status); Index++)
    {
        Status = W32kClockReferenceWaitObject(Handles[Index], &Objects[Index]);
        if (NT_SUCCESS(Status))
            Referenced++;
    }
    Tick = NULL;
    if (NT_SUCCESS(Status))
    {
        W32kEnterUserExclusive();
        Tick = W32kComposeEventLocked(&W32kComposeState()->ClockTick, FALSE);
        if (Tick != NULL)
            ObReferenceObject(Tick);
        W32kLeaveUser();
        if (Tick == NULL)
            Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    if (NT_SUCCESS(Status))
    {
        ASSERT(Referenced == Count);
        Objects[Count] = Tick;
        Timeout.QuadPart = -(LONGLONG)TimeoutMs * 10000;
        Status = KeWaitForMultipleObjects(Count + 1, Objects, WaitAny, UserRequest, UserMode, FALSE,
                                          (TimeoutMs == INFINITE) ? NULL : &Timeout, WaitBlocks);
    }
    if (Tick != NULL)
        ObDereferenceObject(Tick);
    while (Referenced != 0)
        ObDereferenceObject(Objects[--Referenced]);
    ExFreePoolWithTag(WaitBlocks, W32K_TAG_COMPOSE);
    return Status;
}
